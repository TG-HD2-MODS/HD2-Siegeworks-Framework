/* The gear that is in the world now: every machine keeps its own list, from the game's spawns. */
#include "works.h"

Track g_tracks[MAX_TRACKS];
#define LOOK_EVERY 0.25f /* seconds between checks that they are still there */

Track* TrackOf(uint32_t entity)
{
    if (entity != 0) for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity == entity) return &g_tracks[i];
    return NULL;
}

/* Whether anything of it runs here. The rest is the game's own business once HellForge has added it. */
static int Special(const Item* it)
{
    return it->steady[0] || it->pieces_n > 0 || it->build_time || it->motions_n > 0 || it->copies_n > 0 || it->swaps_n > 0 || it->jump[0] > 0.0f || it->brace > 0.0f || it->clip >= 0 || it->spare >= 0 || it->hide_base || it->looks_n > 0 || it->solids_n > 0 || it->feeds_n > 0 || it->mounts_n > 0 || it->crewed || it->view[2] > 0.0f || FireJoint(it) != NULL || it->watch.rate > 0.0f || it->flames_n > 0 || it->barrage.key != 0 || it->heat.shots > 0.0f || it->charge > 0.0f || it->stance_key != 0 || it->dug_name[0] != 0;
}

void TracksSpawned(HfMod* mod, const HfSpawnEvent* e)
{
    Item* it = NULL;
    for (int i = 0; i < g_item_count && it == NULL; i++) if (g_items[i]->entity == e->resource && e->resource != 0) it = g_items[i];
    if (it == NULL || !Special(it)) return;
    Track* old = TrackOf(e->entity);
    if (old != NULL)
    {
        if (old->item == it && old->network == e->network) return;
        ChargeOff(mod, old); FlamesOff(mod, old);
        WearsOff(mod, old, 0); /* gone since the last look, and the game gave its number to this one */
        memset(old, 0, sizeof *old);
    }
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity != 0) continue;
        *t = (Track){.entity = e->entity, .network = e->network, .item = it, .mine = e->authority != 0, .fuel = it->jump[2], .rounds = -1};
        HF_API(mod)->log(mod, "%s: here, entity %u, %s", it->key, e->entity, t->mine ? "ours" : "another machine's");
        return;
    }
    HF_API(mod)->log(mod, "%s: too much gear at once, so its extras do not run", it->key);
}

void TracksTick(HfMod* mod, float dt)
{
    const HfApi* hf = HF_API(mod);
    static float clock;
    clock += dt;
    int look = clock >= LOOK_EVERY;
    if (look) clock = 0.0f;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0) continue;
        t->age += dt;
        if (!look) continue;
        if (TypeOf(mod, t->entity, &t->unit) != t->item->entity)
        {
            if (t->age < 2.0f && t->unit == 0) continue; /* not registered yet */
            hf->log(mod, "%s: gone after %.0f s, entity %u%s", t->item->key, (double)t->age, t->entity, t->unit == 0 ? ", and its model was NEVER found, so nothing of it moved" : "");
            ChargeOff(mod, t); FlamesOff(mod, t);
            WearsOff(mod, t, 0);
            memset(t, 0, sizeof *t);
            continue;
        }
        int mine = hf->is_authority(mod, t->entity);
        if (mine >= 0) t->mine = mine; /* -1 is that HellForge cannot tell: then what it said when the thing came stays */
        if (t->carrier != 0 && TrackOf(t->carrier) == NULL) t->carrier = 0;
        for (int k = 0; k < MAX_TRACKS && t->carrier == 0 && (t->item->swaps_n > 0 || t->item->brace > 0.0f || t->item->crewed || t->item->barrage.key != 0 || t->item->heat.shots > 0.0f || t->item->dug_name[0] != 0 || t->item->arc_every > 0.0f); k++)
        {
            const Track* v = &g_tracks[k];
            if (v->entity == 0 || v->item->mounts_n == 0 || !Carries(mod, v->entity, t->entity)) continue;
            t->carrier = v->entity;
            hf->log(mod, "%s: on %s", t->item->key, v->item->key);
        }
    }
}

/* A joint that was set only marks its unit as changed. This works out where all of it is now, as the game does after its own animations. */
void UnitsApply(HfMod* mod)
{
    HfFn_UpdateUnit update = hf_fn_UpdateUnit(mod);
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_MainWorld main_world = hf_fn_MainWorld(mod);
    void* world = main_world != NULL ? main_world() : NULL;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (!t->moved) continue;
        t->moved = 0;
        void* unit = t->entity != 0 && t->unit != 0 && find != NULL ? find(t->unit) : NULL;
        if (unit != NULL && world != NULL && update != NULL) update(world, unit);
    }
}

void TracksClear(HfMod* mod, int world_gone)
{
    for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0) { ChargeOff(mod, &g_tracks[i]); FlamesOff(mod, &g_tracks[i]); WearsOff(mod, &g_tracks[i], world_gone); }
    memset(g_tracks, 0, sizeof g_tracks);
}
