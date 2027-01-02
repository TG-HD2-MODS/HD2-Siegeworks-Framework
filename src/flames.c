/* Particle effects of the game on joints of ours: fire from jets, smoke from a gun that is too hot. Every machine knows by itself when
 * they burn, so each plays its own. */
#include "works.h"

void FlamesOff(HfMod* mod, Track* t)
{
    for (int n = 0; n < MAX_BURNS; n++)
    {
        if (t->flames[n] != 0) HF_API(mod)->stop_effect(mod, t->flames[n], HF_EFFECT_STOP);
        t->flames[n] = 0; t->flame_wait[n] = 0.0f;
    }
    FlashOff(mod, t);
    t->flame_unit = 0;
}

static int Burning(HfMod* mod, Track* t, When when)
{
    switch (when)
    {
    case WHEN_JETS: return t->flying;
    case WHEN_FIRES: return t->firing_window > 0.0f && t->motion_age < t->firing_window;
    case WHEN_CHARGING: return BeamCharging(mod, t);
    case WHEN_HOT: return t->heat > 0.6f;
    case WHEN_DUG: return t->dig > 0.0f && t->dig < 1.0f; /* the dust of going down and up */
    default: return 1;
    }
}

/* Whether nothing solid stands between a joint and the place ahead of it where a flame goes on. */
static int Clear(HfMod* mod, const Track* t, const Flame* f)
{
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    const uint32_t joint = JointId(mod, f->joint);
    float hit[3];
    if (!has || !node || !world || !has(t->unit, joint)) return 0;
    const float* p = world(t->unit, (int)node(t->unit, joint));
    return p != NULL && SightRay(mod, p + 12, p + 4, f->ahead, hit) < 0.0f;
}

static int JointPose(HfMod* mod, uint32_t unit, const char* joint, float out[16])
{
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    const uint32_t id = JointId(mod, joint);
    if (!has || !node || !world || !has(unit, id)) return 0;
    const float* p = world(unit, (int)node(unit, id));
    if (p == NULL) return 0;
    memcpy(out, p, 16 * sizeof(float));
    return 1;
}
/* The named joint. `muzzle` also stands for the joint the gun fires from, however its model calls it. */
static int MuzzleIn(HfMod* mod, const Track* t, const char* joint, float out[16])
{
    const char* const own = FireJoint(t->item);
    if (strcmp(joint, "muzzle")) return JointPose(mod, t->unit, joint, out);
    return (own != NULL && JointPose(mod, t->unit, own, out)) || JointPose(mod, t->unit, joint, out) || JointPose(mod, t->unit, "barrel_01_muzzle", out) || JointPose(mod, t->unit, "attach_muzzle", out);
}

/* A burst starts on the machine that made the decision. Peers play it on their next tick. */
void FlameCue(HfMod* mod, Track* t, When when)
{
    for (int i = 0; i < t->item->flames_n; i++) if (t->item->flames[i].when == when)
    {
        t->cues |= 1u << when;
        HfSession session = {0};
        HF_API(mod)->session(mod, &session);
        PickMsg msg = {MSG_CUE, t->network, when};
        if (session.role != HF_SESSION_SOLO && HF_API(mod)->send(mod, HF_TO_ALL, &msg, sizeof msg) != 0)
            HF_API(mod)->log(mod, "%s: could not send burst %d", t->item->key, when);
        break;
    }
}

void FlameHeard(HfMod* mod, uint32_t network, int when)
{
    if (IsBurst(when))
        for (int i = 0; i < MAX_TRACKS; i++)
            if (g_tracks[i].entity && g_tracks[i].network == network)
            {
                g_tracks[i].cues |= 1u << when;
                return;
            }
    HF_API(mod)->log(mod, "burst %d: no matching gear for network %u", when, network);
}

/* The stock gun's single shot, heard from the gear, as HellForge's own abilities do it. On the world's default source, which has no
 * place, only where the gear has none. */
uint32_t UnitSound(HfMod* mod, uint32_t unit, uint32_t event)
{
    HfGame* game = hf_global_Game(mod);
    HfWwiseApi* api = hf_global_WwiseApi(mod);
    void* (*find)(uint32_t) = (void* (*)(uint32_t))hf_fn_UnitFromHandle(mod);
    void *place = unit != 0 && find != NULL ? find(unit) : NULL, *object = NULL;
    uint32_t source;
    if (!game || !game->wwise_world || !api || !api->post || !event) return 0;
    if (place != NULL && api->unit_source != NULL && api->source_object != NULL)
    {
        source = ((uint32_t (*)(void*, void*, uint32_t))api->unit_source)(game->wwise_world, place, 0);
        if (source != UINT32_MAX) object = ((void* (*)(void*, uint32_t))api->source_object)(game->wwise_world, source);
        if (object == (void*)(intptr_t)-1) object = NULL;
    }
    if (object == NULL)
    {
        if (HF_API(mod)->read((uintptr_t)game->wwise_world + 0x4148, &source, sizeof source) != 0 || source == 0 || source == UINT32_MAX) return 0;
        object = (void*)(uintptr_t)source;
    }
    return ((uint32_t (*)(void*, uint32_t, void*, uint32_t))api->post)(game->wwise_world, event, object, 0);
}

static uint32_t SoundOf(HfMod* mod, uint32_t unit, uint64_t donor)
{
    HfField field = HF_FIELD(ProjectileWeapon, fire_single_audio_event);
    HfLiveValue value;
    if (!HF_API(mod)->get_live(mod,donor,&field,&value) || value.now.type != HF_TYPE_U32 || !(value.now.number >= 1 && value.now.number <= UINT32_MAX)) return 0;
    return UnitSound(mod,unit,(uint32_t)value.now.number);
}

/* The donor's shot. Where its sounds are not loaded: the gun's own, or for a vehicle one of its guns', which always are. */
static uint32_t ShotSound(HfMod* mod, const Track* t, uint64_t donor)
{
    uint32_t playing = SoundOf(mod, t->unit, donor);
    if (playing == 0) playing = SoundOf(mod, t->unit, t->item->entity);
    for (int i = 0; playing == 0 && i < t->item->mounts_n; i++) playing = SoundOf(mod, t->unit, RefId(t->item->mounts[i].ref));
    return playing;
}

/* An effect that plays follows its joint's place, but keeps the direction it was started in: the stream of a flamethrower that turns
 * stays behind. So one that points the wrong way stops, what it threw burns out, and the next goes on in the new direction. */
#define ASTRAY 0.9976f    /* cosine of 4 degrees */
#define TURN_WAIT 0.08f   /* seconds between two of them */
static int Astray(HfMod* mod, const Track* t, int n, const char* joint)
{
    float now[16];
    const float* was = t->flame_dir[n];
    if (t->flame_age[n] < TURN_WAIT || !JointPose(mod, t->unit, joint, now)) return 0;
    const float *y = now + 4, size = sqrtf((y[0] * y[0] + y[1] * y[1] + y[2] * y[2]) * (was[0] * was[0] + was[1] * was[1] + was[2] * was[2]));
    return size > 1e-6f && (y[0] * was[0] + y[1] * was[1] + y[2] * was[2]) / size < ASTRAY;
}

/* A flamethrower on a vehicle hits the ground but, as TG saw in game, not the enemy. So while one with `sears` fires, every enemy in
 * front of its nozzle is set on fire by the framework itself. Statuses are the host's to give. */
#define SEAR_EVERY 0.25f
static void Sear(HfMod* mod, Track* t, float dt)
{
    const HfApi* hf = HF_API(mod);
    const Item* it = t->item;
    float pose[16];
    t->sear_wait -= dt;
    if (!t->unit || !Burning(mod, t, WHEN_FIRES) || IsJoiner(mod) || t->sear_wait > 0.0f) return;
    t->sear_wait = SEAR_EVERY;
    if (!JointPose(mod, t->unit, it->sear_joint, pose)) return;
    const float* from = pose + 12;
    const float ahead = hypotf(pose[4], pose[5]);
    if (ahead < 0.1f) return;
    HfFoundEntity found[48];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE, .centre = {from[0], from[1], from[2]}, .radius = it->sear_reach};
    const uint32_t n = hf->find_entities(mod, &q, found, 48);
    int burnt = 0;
    for (uint32_t i = 0; i < n && i < 48; i++)
    {
        const float d[3] = {found[i].position[0] - from[0], found[i].position[1] - from[1], found[i].position[2] + 1.0f - from[2]};
        const float flat = hypotf(d[0], d[1]), far = hypotf(flat, d[2]);
        if (found[i].health <= 0 || far < 0.5f || fabsf(d[2]) > 6.0f) continue;
        if ((d[0] * pose[4] + d[1] * pose[5]) / (fmaxf(flat, 0.01f) * ahead) < (flat > 2.0f ? it->sear_cos : 0.0f)) continue; /* close up: anything not behind */
        const float chest[3] = {from[0] + d[0], from[1] + d[1], from[2] + d[2]};
        if (SightBlocked(mod, from, chest)) continue; /* something solid is in the way */
        if (hf->apply_status(mod, found[i].entity, HF_STATUS_FIRE, it->sear_strength) == HF_ACT_REQUESTED) burnt++;
        const uint32_t round = RoundId(it->sear_round);
        if (round != 0)
        {
            /* the line's round carries the damage: from a little way short of them, so it is them it hits */
            const float way[3] = {d[0] / far, d[1] / far, d[2] / far}, out = fmaxf(far - 3.0f, fminf(far * 0.5f, 1.0f));
            const float start[3] = {from[0] + way[0] * out, from[1] + way[1] * out, from[2] + way[2] * out};
            if (hf->spawn_projectile(mod, round, start, way) != HF_ACT_REQUESTED && t->shot_told < 3) { t->shot_told++; hf->log(mod, "%s: the fire's damage round was refused", it->key); }
        }
    }
    if (burnt && t->sear_told < 5) { t->sear_told++; hf->log(mod, "%s: set %d enemies on fire", it->key, burnt); }
}

/* The stream meets the ground at no one distance, so fires are left at several in turn, across the width of the cone: where a
 * line from past the muzzle down to under the stream's reach first hits. */
static void Scorch(HfMod* mod, Track* t, float dt)
{
    const Item* it = t->item;
    float pose[16], base[3];
    t->scorch_wait -= dt;
    if (!t->unit || !Burning(mod, t, WHEN_FIRES) || IsJoiner(mod) || t->scorch_wait > 0.0f) return;
    t->scorch_wait = it->scorch_every;
    uint32_t stands = t->unit; /* the ground is where its walker's feet are, not where the arm hangs on it */
    if (t->carrier != 0 && TypeOf(mod, t->carrier, &stands) == 0) return;
    if (!JointPose(mod, t->unit, it->sear_joint, pose) || !Facing(mod, stands, base, NULL)) return;
    const float ahead = hypotf(pose[4], pose[5]);
    if (ahead < 0.1f) return;
    const float* from = pose + 12;
    static const float part[5] = {0.45f, 0.75f, 0.6f, 0.95f, 0.35f}, side[5] = {0.0f, 0.7f, -0.6f, 0.2f, -0.9f};
    const int n = t->scorch_n++ % 5;
    const float turn = side[n] * acosf(it->sear_cos), far = part[n] * it->sear_reach;
    const float x = pose[4] / ahead, y = pose[5] / ahead, c = cosf(turn), s = sinf(turn);
    float dir[3] = {(x * c - y * s) * far, (x * s + y * c) * far, base[2] - 1.0f - from[2]}, at[3];
    const float length = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    if (length < 4.0f) return;
    for (int k = 0; k < 3; k++) dir[k] /= length;
    const float start[3] = {from[0] + dir[0] * 2.5f, from[1] + dir[1] * 2.5f, from[2] + dir[2] * 2.5f}; /* past the walker itself */
    if (SightRay(mod, start, dir, length - 2.5f, at) < 0.0f) return; /* nothing there to burn */
    at[2] += 0.1f;
    StrikeStart(mod, it->scorch.item, at, x, y);
}

void FlamesTick(HfMod* mod, float dt)
{
    const HfApi* hf = HF_API(mod);
    for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].item->sear_reach > 0.0f) Sear(mod, &g_tracks[i], dt);
    for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].item->scorch.item != NULL) Scorch(mod, &g_tracks[i], dt);
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0 || t->item->flames_n == 0) continue;
        if (t->flame_unit != t->unit) { FlamesOff(mod, t); t->flame_unit = t->unit; }
        unsigned heard = 0; /* one sound for each kind of burst */
        for (int n = 0; n < t->item->flames_n && t->unit != 0; n++)
        {
            Flame* f = &t->item->flames[n];
            t->flame_wait[n] -= dt;
            if (IsBurst(f->when))
            {
                const int start = (t->cues & (1u << f->when)) != 0;
                uint32_t playing = 1;
                if (start && !(heard & (1u << f->when))) { playing = ShotSound(mod, t, f->sound_from); heard |= 1u << f->when; }
                if (f->flash)
                {
                    float muzzle[16];
                    FlashAge(t, n, dt);
                    if (!start) continue;
                    const int shown = MuzzleIn(mod, t, f->joint, muzzle) && (FlashShot(mod, t, n, f->sound_from, muzzle) || FlashShot(mod, t, n, t->item->entity, muzzle)); /* the donor's, else its own */
                    if (f->warned++ < 5)
                    { /* midi 1: the donor's shot plays through the game's MIDI system, and posting its event alone is silent */
                        HfField field = HF_FIELD(ProjectileWeapon, use_midi_event_system);
                        HfLiveValue midi;
                        const int through = hf->get_live(mod, f->sound_from, &field, &midi) ? (int)midi.now.number : -1;
                        hf->log(mod, "%s: flash on %s %s, sound %u, midi %d", t->item->key, f->joint, shown ? "shown" : "NOT shown", playing, through);
                    }
                    continue;
                }
                if (t->flames[n] && (start || t->flame_wait[n] <= 0.0f))
                {
                    if (!hf->stop_effect(mod, t->flames[n], HF_EFFECT_STOP)) hf->log(mod, "%s: burst stop refused", t->item->key);
                    t->flames[n] = 0;
                }
                if (start)
                {
                    HfEffect fx = {.size = sizeof fx, .particles = f->effect, .entity = t->entity, .node = strcmp(f->joint, "-") ? f->joint : NULL};
                    t->flames[n] = hf->play_effect(mod, &fx);
                    t->flame_wait[n] = 0.35f;
                    if (f->warned++ < 5) hf->log(mod, "%s: burst %d, effect %u, sound %u%s", t->item->key, f->when, t->flames[n], playing, playing && t->flames[n] ? "" : " refused");
                }
                continue;
            }
            if (!Burning(mod, t, f->when) || (f->picked > 0 && t->picked != f->picked - 1) || (f->ahead > 0.0f && !Clear(mod, t, f)))
            {
                if (t->flames[n] != 0) hf->stop_effect(mod, t->flames[n], HF_EFFECT_STOP);
                t->flames[n] = 0;
                continue;
            }
            t->flame_age[n] += dt;
            if (t->flames[n] != 0 && Astray(mod, t, n, f->joint)) { hf->stop_effect(mod, t->flames[n], HF_EFFECT_STOP); t->flames[n] = 0; }
            if (t->flames[n] != 0 || t->flame_wait[n] > 0.0f) continue;
            const HfEffect fx = {.size = sizeof fx, .particles = f->effect, .entity = t->entity, .node = f->joint, .position = {0.0f, f->ahead, 0.0f}};
            t->flames[n] = hf->play_effect(mod, &fx);
            if (t->flames[n] != 0)
            {
                float pose[16] = {0};
                JointPose(mod, t->unit, f->joint, pose);
                memcpy(t->flame_dir[n], pose + 4, sizeof t->flame_dir[n]);
                t->flame_age[n] = 0.0f;
                continue;
            }
            t->flame_wait[n] = 1.0f;
            if (!f->warned++) hf->log(mod, "%s: effect %016llx on %s was refused: %s", t->item->key, (unsigned long long)f->effect, f->joint, hf->last_log(mod));
        }
        if (t->unit) t->cues = 0;
    }
}
