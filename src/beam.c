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
        if (o->entity != 0 && o->item == t->item && o->heat_lock > 0.0f && Record(mod, o->entity) == r) return;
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
    if (t->item->gated && t->heat_lock <= 0) Open(mod, t);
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
