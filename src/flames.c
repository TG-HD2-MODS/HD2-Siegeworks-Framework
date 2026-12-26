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
            if (!Burning(t, f->when))
            {
                if (t->flames[n] != 0) hf->stop_effect(mod, t->flames[n], HF_EFFECT_STOP);
                t->flames[n] = 0;
                continue;
            }
            if (t->flames[n] != 0 || t->flame_wait[n] > 0.0f) continue;
            const HfEffect fx = {.size = sizeof fx, .particles = f->effect, .entity = t->entity, .node = f->joint};
            t->flames[n] = hf->play_effect(mod, &fx);
            if (t->flames[n] != 0) continue;
            t->flame_wait[n] = 1.0f;
            if (!f->warned++) hf->log(mod, "%s: effect %016llx on %s was refused: %s", t->item->key, (unsigned long long)f->effect, f->joint, hf->last_log(mod));
        }
    }
}
