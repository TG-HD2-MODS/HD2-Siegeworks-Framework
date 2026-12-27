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
    t->flame_unit = 0;
}

static int Burning(const Track* t, When when)
{
    switch (when)
    {
    case WHEN_JETS: return t->flying;
    case WHEN_FIRES: return t->firing_window > 0.0f && t->motion_age < t->firing_window;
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
    if (when >= WHEN_JUMP && when < WHEN_COUNT)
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

static uint32_t ShotSound(HfMod* mod, uint32_t unit, uint64_t donor)
{
    HfField field = HF_FIELD(ProjectileWeapon, fire_single_audio_event);
    HfLiveValue value;
    if (!HF_API(mod)->get_live(mod,donor,&field,&value) || value.now.type != HF_TYPE_U32 || !(value.now.number >= 1 && value.now.number <= UINT32_MAX)) return 0;
    return UnitSound(mod,unit,(uint32_t)value.now.number);
}

void FlamesTick(HfMod* mod, float dt)
{
    const HfApi* hf = HF_API(mod);
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0 || t->item->flames_n == 0) continue;
        if (t->flame_unit != t->unit) { FlamesOff(mod, t); t->flame_unit = t->unit; }
        for (int n = 0; n < t->item->flames_n && t->unit != 0; n++)
        {
            Flame* f = &t->item->flames[n];
            t->flame_wait[n] -= dt;
            if (f->when >= WHEN_JUMP)
            {
                const int start = (t->cues & (1u << f->when)) != 0;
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
                    uint32_t playing = ShotSound(mod, t->unit, f->sound_from);
                    hf->log(mod, "%s: burst %d, effect %u, sound %u%s", t->item->key, f->when, t->flames[n], playing, playing && t->flames[n] ? "" : " refused");
                }
                continue;
            }
            if (!Burning(t, f->when) || (f->picked > 0 && t->picked != f->picked - 1) || (f->ahead > 0.0f && !Clear(mod, t, f)))
            {
                if (t->flames[n] != 0) hf->stop_effect(mod, t->flames[n], HF_EFFECT_STOP);
                t->flames[n] = 0;
                continue;
            }
            if (t->flames[n] != 0 || t->flame_wait[n] > 0.0f) continue;
            const HfEffect fx = {.size = sizeof fx, .particles = f->effect, .entity = t->entity, .node = f->joint, .position = {0.0f, f->ahead, 0.0f}};
            t->flames[n] = hf->play_effect(mod, &fx);
            if (t->flames[n] != 0) continue;
            t->flame_wait[n] = 1.0f;
            if (!f->warned++) hf->log(mod, "%s: effect %016llx on %s was refused: %s", t->item->key, (unsigned long long)f->effect, f->joint, hf->last_log(mod));
        }
        if (t->unit) t->cues = 0;
    }
}
