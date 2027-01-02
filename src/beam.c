/* WeaponHeatInstanceStep documents the 12-byte live row behind WeaponHeats +0x58. */
#include "works.h"

typedef struct Gauge { uint32_t spare; float heat; uint8_t locked, pad[3]; } Gauge;

static Gauge* HeatRow(HfMod* mod, const Track* t, Gauge* value)
{
    const HfApi* hf = HF_API(mod);
    HfWeaponHeats* m = hf_global_WeaponHeats(mod);
    uintptr_t rows;
    if (!m || !m->descriptors || m->count > 200000 || hf->read((uintptr_t)m+0x58,&rows,sizeof rows) || rows < 0x10000) return NULL;
    HfFn_EntityDescriptor describe = hf_fn_EntityDescriptor(mod);
    void* desc = describe ? describe(t->entity) : NULL;
    if (!desc) return NULL;
    for (uint32_t i = 0; i < m->count; i++)
    {
        void* slot = NULL;
        if (hf->read((uintptr_t)m->descriptors+i*sizeof slot,&slot,sizeof slot) || slot != desc) continue;
        Gauge* row = (Gauge*)rows+i;
        if (hf->read((uintptr_t)row,value,sizeof *value) || !(value->heat >= 0 && value->heat <= 1e7f) || value->locked > 1) return NULL;
        return row;
    }
    return NULL;
}

/* The game asks for a reload on a heat weapon it has locked, and a mech arm can't be reloaded. So an arm's wind-up is put out of
 * reach instead, which ought to stop the beam the ordinary way. If the heat still climbs it did not, and the lock is used. */
#define OUT_OF_REACH 1e9f
#define BLINK 0.08f /* seconds the wind-up stays shut to start a beam afresh */
static HfWeaponHeat* Record(HfMod* mod, uint32_t entity)
{
    HfFn_EntityDescriptor describe = hf_fn_EntityDescriptor(mod);
    HfFn_WeaponHeatRecord record = hf_fn_WeaponHeatRecord(mod);
    void* desc = describe ? describe(entity) : NULL;
    return desc && record ? record(desc) : NULL;
}

/* The record is the arm's own copy or its type's shared one, so the record itself says whether it is shut. */
static int Shut(HfMod* mod, const Track* t)
{
    HfWeaponHeat* r = Record(mod, t->entity);
    if (r == NULL) return 0;
    if (r->firing_charge != OUT_OF_REACH) { t->item->gate_was = r->firing_charge; r->firing_charge = OUT_OF_REACH; }
    t->item->gated = 1; /* gate_was holds what to put back */
    return 1;
}

/* Puts back the wind-up of a cool arm, unless another arm that shares the record is still cooling. A record left shut by an
 * arm that is gone (shot off, or the mission ended) is put back by the next arm that uses it. */
static void Open(HfMod* mod, const Track* t)
{
    HfWeaponHeat* r = Record(mod, t->entity);
    if (r == NULL || r->firing_charge != OUT_OF_REACH) return;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        const Track* o = &g_tracks[i];
        if (o->entity != 0 && !o->arm_off && o->item == t->item && (o->heat_lock > 0.0f || o->blink > 0.0f) && Record(mod, o->entity) == r) return;
    }
    r->firing_charge = t->item->gate_was;
}

int BeamCharging(HfMod* mod, Track* t)
{
    /* a mech's right arm fires by the right button */
    if (t->arm_off || !KeyDown(t->carrier && ArmSide(t) == 1 ? 2 : 1) || t->heat_lock > 0 || MenuOpen(mod)) return 0;
    /* An arm answers to whoever sits in its mech; the game's weapon event may name the mech itself as its holder. */
    if (t->carrier ? !Aboard(mod, t->carrier) : g_held != t->entity) return 0;
    Gauge value;
    if (!HeatRow(mod, t, &value))
    {
        if (!t->charge_warned) HF_API(mod)->log(mod, "%s: charging refused, no live heat row", t->item->key);
        t->charge_warned = 1;
        return 0;
    }
    return !value.locked;
}

void BeamHeard(HfMod* mod, uint32_t network, int firing, float heat)
{
    (void)mod;
    if (!(heat >= 0.0f && heat <= 1.0f)) return;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity != 0 && t->network == network && t->item->build_time > 0.0f)
        {
            t->beam_synced = 1;
            t->beam_firing = firing ? 1 : 0;
            t->heat = heat;
            t->beam_age = 0.0f;
            return;
        }
    }
}

/* A mech arm lays its own muzzle level with the sight, not on it: from the side of the mech the beam then passes the crosshair.
 * So the joint the beam starts at is turned, every tick, to what the crosshair is on. */
#define AIM_REACH 300.0f
#define AIM_MOST 0.35f /* radians. Further off than this, the arm is still swinging round and is left as it is */
/* The joint as it was built: when the crosshair is too far round, and when nobody sits in the mech. */
static void BeamRest(HfMod* mod, Track* t)
{
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    if (!t->aim_on || t->aim_unit != t->unit || !alive || !node || !place || !t->unit || !alive(t->unit)) return;
    place(t->unit, node(t->unit, JointId(mod, t->item->beam_from)), t->aim_rest);
    t->aim_on = 0; t->moved = 1; UnitsApply(mod);
}

void BeamAim(HfMod* mod, Track* t)
{
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    const uint32_t name = JointId(mod, t->item->beam_from);
    if (!alive || !has || !node || !world || !local || !place || !t->unit || !alive(t->unit) || !has(t->unit, name)) return;
    const uint32_t n = node(t->unit, name);
    const float* p = world(t->unit, n);
    float eye[3], look[3], from[3], at[3], before[16], goal[16], was[16] = {0}, out[16];
    if (!p || !ViewLook(mod, eye, look)) return;
    memcpy(before, p, sizeof before);
    if (!(p = local(t->unit, n))) return;
    memcpy(was, p, 15 * sizeof(float));
    if (t->aim_unit != t->unit) { memcpy(t->aim_rest, was, sizeof t->aim_rest); t->aim_unit = t->unit; }
    /* the ray starts past the muzzle, so the mech itself is not what the crosshair is on */
    float past = 1.0f;
    for (int k = 0; k < 3; k++) past += (before[12 + k] - eye[k]) * look[k];
    for (int k = 0; k < 3; k++) from[k] = eye[k] + look[k] * fmaxf(0.0f, past);
    if (SightRay(mod, from, look, AIM_REACH, at) < 0.0f) for (int k = 0; k < 3; k++) at[k] = from[k] + look[k] * AIM_REACH;
    float f[3], d[3], lf = 0.0f, ld = 0.0f;
    for (int k = 0; k < 3; k++) { f[k] = before[4 + k]; d[k] = at[k] - before[12 + k]; lf += f[k] * f[k]; ld += d[k] * d[k]; }
    if (!(lf > 0.0001f) || !(ld > 9.0f)) return;
    for (int k = 0; k < 3; k++) { f[k] /= sqrtf(lf); d[k] /= sqrtf(ld); }
    float a[3] = {f[1] * d[2] - f[2] * d[1], f[2] * d[0] - f[0] * d[2], f[0] * d[1] - f[1] * d[0]};
    const float s = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), c = f[0] * d[0] + f[1] * d[1] + f[2] * d[2];
    if (atan2f(s, c) >= AIM_MOST) { BeamRest(mod, t); return; }
    if (!(s > 0.0005f)) return;
    for (int k = 0; k < 3; k++) a[k] /= s;
    memcpy(goal, before, sizeof goal);
    for (int r = 0; r < 12; r += 4) /* each of the joint's axes, turned about `a` */
    {
        const float* v = before + r;
        const float dot = a[0] * v[0] + a[1] * v[1] + a[2] * v[2];
        const float cross[3] = {a[1] * v[2] - a[2] * v[1], a[2] * v[0] - a[0] * v[2], a[0] * v[1] - a[1] * v[0]};
        for (int k = 0; k < 3; k++) goal[r + k] = v[k] * c + cross[k] * s + a[k] * dot * (1.0f - c);
    }
    if (!MuzzlePose(goal, before, was, out)) return;
    /* nor may the corrections of many ticks add up to more than that from how the joint was built */
    float turned = 0.0f, a2 = 0.0f, b2 = 0.0f;
    for (int k = 0; k < 3; k++) { turned += out[3 + k] * t->aim_rest[3 + k]; a2 += out[3 + k] * out[3 + k]; b2 += t->aim_rest[3 + k] * t->aim_rest[3 + k]; }
    if (turned < cosf(AIM_MOST) * sqrtf(a2 * b2)) { BeamRest(mod, t); return; }
    place(t->unit, n, out);
    t->aim_on = 1; t->moved = 1; UnitsApply(mod);
}

void BeamTick(HfMod* mod, Track* t, float dt)
{
    const HfApi* hf = HF_API(mod);
    const Item* it = t->item;
    /* An arm answers to whoever sits in its mech, and fires by its own button, so only its rising heat says that it fires. */
    const int held = t->carrier ? Aboard(mod, t->carrier) : g_body && g_held == t->entity && g_held_type == it->entity;
    if (!held && t->beam_synced)
    {
        t->beam_age += dt;
        if (t->beam_firing && t->beam_age > 1.0f) { t->beam_firing = 0; t->beam_synced = 0; t->heat = 0.0f; }
        else t->heat = fminf(1.0f, fmaxf(0.0f, t->heat + (t->beam_firing ? dt : -dt) / it->build_time));
        return;
    }
    if (held) t->beam_synced = 0;
    if (t->carrier && it->beam_from[0]) { if (held) BeamAim(mod, t); else BeamRest(mod, t); }
    Gauge value = {0};
    Gauge* row = held || t->heat_lock > 0 ? HeatRow(mod,t,&value) : NULL;
    t->beam_rose = row && value.heat > t->beam_last ? 0.25f : fmaxf(0.0f, t->beam_rose - dt);
    int firing = held && row && !value.locked && t->heat_lock <= 0 && !MenuOpen(mod) &&
        (t->carrier ? t->beam_rose > 0.0f : value.heat > t->beam_last || (KeyDown(1) && value.heat > 0));
    if (held && KeyDown(1) && !row && !t->custom_state) { hf->log(mod,"%s: beam refused, no live heat row",it->key); t->custom_state = 1; }
    if (!held || !KeyDown(1)) t->custom_state = 0;
    const int was_firing = t->beam_firing;
    if (firing != was_firing) hf->log(mod,"%s: beam %s, live heat %.2f",it->key,firing ? "building" : "ended",(double)value.heat);
    t->beam_firing = firing; t->beam_last = value.heat;
    if (t->heat_lock > 0)
    {
        t->heat_lock = fmaxf(0,t->heat_lock-dt);
        if (t->carrier && !t->gate_stuck && (t->gate_age += dt) > 0.4f && t->beam_rose > 0.0f)
        {
            t->gate_stuck = 1;
            hf->log(mod,"%s: the beam fired on through its shut wind-up, so it is locked",it->key);
        }
        if (row && (!t->carrier || t->gate_stuck)) row->locked = t->heat_lock > 0;
        if (!t->heat_lock) hf->log(mod,"%s: beam ready",it->key);
    }
    else
    {
        t->heat = fminf(1,fmaxf(0,t->heat + (firing ? dt : -dt)/it->build_time));
        if (t->heat >= 1 && row)
        {
            float at[3], dir[3];
            t->heat = 0; t->heat_lock = it->build.lock;
            t->gate_age = 0.0f;
            t->gate_stuck = t->carrier && !Shut(mod, t);
            if (!t->carrier || t->gate_stuck) row->locked = 1;
            if (it->build.strike.item == NULL) { FlameCue(mod, t, WHEN_VENT); hf->log(mod,"%s: beam too hot, locked %.1fs",it->key,(double)t->heat_lock); }
            else if (GunMuzzle(mod,t,at,dir))
            {
                float hx = dir[0], hy = dir[1], h = hypotf(hx, hy);
                if (h > 0.01f) { hx /= h; hy /= h; } else { hx = 0.0f; hy = 1.0f; }
                StrikeStart(mod,it->build.strike.item,at,hx,hy);
                hf->log(mod,"%s: beam burst at %.1f %.1f %.1f, locked %.1fs",it->key,(double)at[0],(double)at[1],(double)at[2],(double)t->heat_lock);
            }
            else hf->log(mod,"%s: burst refused, muzzle missing",it->key);
        }
    }
    /* A beam's own effect may die before its arm overheats. The wind-up is shut for a moment, which ends the beam, and with the
     * button still held the game starts a new one. */
    if (t->blink > 0.0f) { if ((t->blink = fmaxf(0.0f, t->blink - dt)) == 0.0f) t->beam_run = 0.0f; }
    else if (!firing) t->beam_run = 0.0f;
    else if (t->carrier && it->beam_lasts > 0.0f && t->heat_lock <= 0 && (t->beam_run += dt) >= it->beam_lasts && Shut(mod, t)) t->blink = BLINK;
    if (t->item->gated && t->heat_lock <= 0 && t->blink <= 0.0f) Open(mod, t);
    /* where it rests it sets fire, once it is half built up */
    if (firing && it->build.burn.item != NULL && t->heat >= 0.5f && (t->burn_wait -= dt) <= 0)
    {
        float from[3], dir[3], end[3];
        t->burn_wait = 0.4f;
        if (GunMuzzle(mod,t,from,dir) && SightRay(mod,from,dir,300,end) > 2.0f)
        {
            const float h = hypotf(dir[0],dir[1]);
            StrikeStart(mod,it->build.burn.item,end,h > .01f ? dir[0]/h : 0,h > .01f ? dir[1]/h : 1);
        }
    }
    t->beam_tell += dt;
    if ((firing != was_firing) || (firing && t->beam_tell >= 0.15f))
    {
        t->beam_tell = 0.0f;
        HfSession s = {0};
        hf->session(mod, &s);
        BeamMsg m = {MSG_BEAM, t->network, firing, t->heat};
        if (s.role != HF_SESSION_SOLO) hf->send(mod, HF_TO_ALL, &m, sizeof m);
    }
    if (held) HudHeat(1,it->build.name,t->heat_lock > 0 ? t->heat_lock/it->build.lock : t->heat,t->heat_lock > 0);
}
