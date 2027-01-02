/* What a piece of gear has around it: models of ours that move with it, solid boxes where it stands, and ammo it hands out. Each
 * machine puts its own copies there. */
#include "works.h"
#include "solid.h"
#include <stdlib.h>

#define UNIT_TYPE 0xE0A48D0BE9A7453Full
#define PARTS "tg/siegeworks/parts"
#define COLLIDER "tg/siegeworks/collider"
#define STANDS 1.0f  /* seconds without moving before its boxes are put up */
#define HIDE_EVERY 1.0f
#define UNFOLD_AFTER 0.3f

typedef struct Engine
{
    void* world;
    HfFn_CanGetResource can; HfFn_WorldSpawnUnit spawn; HfFn_UnitFromHandle unit; HfFn_WorldQueueUnitsDestroy destroy; HfFn_WorldLinkUnitHandles link;
    HfFn_UnitSetLocalPose place; HfFn_UnitHasNode has; HfFn_UnitNode node; HfFn_UnitSetUnitVisibility show; HfFn_UnitWorldPose pose; HfFn_UnitSetLocalPosition move;
} Engine;
static int Calls(HfMod* mod, Engine* e)
{
    HfFn_MainWorld world = hf_fn_MainWorld(mod);
    *e = (Engine){world != NULL ? world() : NULL, hf_fn_CanGetResource(mod), hf_fn_WorldSpawnUnit(mod), hf_fn_UnitFromHandle(mod), hf_fn_WorldQueueUnitsDestroy(mod), hf_fn_WorldLinkUnitHandles(mod),
                  hf_fn_UnitSetLocalPose(mod), hf_fn_UnitHasNode(mod), hf_fn_UnitNode(mod), hf_fn_UnitSetUnitVisibility(mod), hf_fn_UnitWorldPose(mod), hf_fn_UnitSetLocalPosition(mod)};
    return e->world && e->can && e->spawn && e->unit && e->destroy && e->link && e->place && e->has && e->node && e->show && e->pose;
}

static uint32_t Spawn(HfMod* mod, const Engine* e, const char* name, const float pose[16])
{
    const uint64_t resource = HF_API(mod)->resource_hash(name), none = 0;
    if (!(e->can(UNIT_TYPE, resource) & 0xFF)) return 0;
    const uint8_t* unit = e->spawn(e->world, &resource, &none, pose, 0, 0, 1, 0);
    uint32_t handle = unit != NULL ? *(const uint32_t*)(unit + 8) : 0;
    return handle != 0 && e->unit(handle) != NULL ? handle : 0;
}

static const Gear* GearOf(const Item* it)
{
    for (int g = 0; g < g_gear_count; g++) for (int i = g_gear[g].first; i < g_gear[g].first + g_gear[g].count; i++) if (g_items[i] == it) return &g_gear[g];
    return NULL;
}

/* Puts its models on. 1: done, or given up for good; 0: its package still loads. */
static int OnGround(const Item* it)
{
    for (int i = 0; i < it->looks_n; i++) if (!strcmp(it->looks[i].node, "ground")) return 1;
    return 0;
}

static int Dress(HfMod* mod, const Engine* e, Track* t)
{
    const HfApi* hf = HF_API(mod);
    const Gear* gear = GearOf(t->item);
    int got = gear != NULL && gear->package[0] != 0 ? hf->load_package(mod, hf->resource_hash(gear->package)) : 0;
    if (got == HF_PACKAGE_LOADING) return 0;
    if (got != HF_PACKAGE_RESIDENT) { hf->log(mod, "%s: keeps the game's look, its models' package did not load", t->item->key); return -1; }
    const float* at = e->pose(t->unit, 0);
    if (at == NULL) return 0;
    if (OnGround(t->item) && t->still <= STANDS) return 0; /* what stands on the ground waits until it has landed */
    for (int i = 0; i < t->item->looks_n; i++)
    {
        const Look* k = &t->item->looks[i];
        uint32_t node = 0, name = (uint32_t)(hf->resource_hash(k->node) >> 32), unit;
        float start[16], a = k->yaw * 0.017453293f, c = cosf(a) * k->scale, s = sinf(a) * k->scale;
        const float turned[16] = {c, s, 0, 0, -s, c, 0, 0, 0, 0, k->scale, 0, 0, 0, 0, 1};
        /* On the node: three rows of a turn, the place and the size, which is not the matrix a unit is spawned with. */
        const float local[16] = {cosf(a), sinf(a), 0, -sinf(a), cosf(a), 0, 0, 0, 1, k->at[0], k->at[1], k->at[2], k->scale, k->scale, k->scale, 0};
        if (!strcmp(k->node, "ground"))
        {
            /* Spawned where it stands, not linked: a game unit's collision is made where and as big as it is spawned. */
            float pose[16] = {0};
            for (int r = 0; r < 4; r++) for (int j = 0; j < 3; j++)
            {
                const float x = r == 0 ? c : r == 1 ? -s : r == 2 ? 0.0f : k->at[0];
                const float y = r == 0 ? s : r == 1 ? c : r == 2 ? 0.0f : k->at[1];
                const float z = r == 2 ? k->scale : r == 3 ? k->at[2] : 0.0f;
                pose[4 * r + j] = x * at[j] + y * at[4 + j] + z * at[8 + j] + (r == 3 ? at[12 + j] : 0.0f);
            }
            pose[15] = 1.0f;
            unit = Spawn(mod, e, k->unit, pose);
            if (unit == 0) { hf->log(mod, "%s: its model %s is NOT there", t->item->key, k->unit); continue; }
            t->units[t->units_n++] = unit;
            t->looks_up++;
            continue;
        }
        if (strcmp(k->node, "-") != 0)
        {
            if (!e->has(t->unit, name)) { hf->log(mod, "%s: has NO node %s for %s", t->item->key, k->node, k->unit); continue; }
            node = e->node(t->unit, name);
        }
        memcpy(start, turned, sizeof start);
        memcpy(start + 12, at + 12, 3 * sizeof(float));
        unit = Spawn(mod, e, k->unit, start);
        if (unit == 0) { hf->log(mod, "%s: its model %s is NOT there", t->item->key, k->unit); continue; }
        e->link(e->world, unit, 0, t->unit, node);
        e->place(unit, 0, local);
        t->units[t->units_n++] = unit;
        t->looks_up++;
    }
    hf->log(mod, "%s: wears %d of %d models", t->item->key, t->looks_up, t->item->looks_n);
    return t->looks_up > 0 ? 1 : -1;
}

/* What stands folded is sent its event: a name from the unit's own state machine, or its number. */
static void Unfold(HfMod* mod, const Track* t)
{
    HfFn_UnitAnimationHasEvent has = hf_fn_UnitAnimationHasEvent(mod);
    HfFn_UnitAnimationEvent send = hf_fn_UnitAnimationEvent(mod);
    HfFn_UnitAnimationFindVariable find = hf_fn_UnitAnimationFindVariable(mod);
    HfFn_UnitAnimationSetVariable set = hf_fn_UnitAnimationSetVariable(mod);
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    if (has == NULL || send == NULL || alive == NULL) { HF_API(mod)->log(mod, "%s: cannot unfold, no animation calls", t->item->key); return; }
    for (int i = 0; i < t->item->looks_n; i++)
    {
        const char* name = t->item->looks[i].event;
        if (!name[0]) continue;
        const uint32_t event = !strncmp(name, "0x", 2) ? (uint32_t)strtoul(name, NULL, 16) : (uint32_t)(HF_API(mod)->resource_hash(name) >> 32);
        int sent = 0;
        const Look* k = &t->item->looks[i];
        for (int u = 0; u < t->looks_up; u++)
        {
            if (alive(t->units[u]) == NULL || !has(t->units[u], event)) continue;
            for (int v = 0; v < k->vars && find != NULL && set != NULL; v++)
            {
                const int32_t at = find(t->units[u], (uint32_t)(HF_API(mod)->resource_hash(k->var[v]) >> 32));
                if (at >= 0) set(t->units[u], at, k->value[v]);
                else HF_API(mod)->log(mod, "%s: %s is NOT a variable of its models", t->item->key, k->var[v]);
            }
            send(t->units[u], event); sent++;
        }
        HF_API(mod)->log(mod, "%s: %s %s", t->item->key, name, sent ? "sent" : "is NOT an event of its models");
    }
}

static int Wall(HfMod* mod, Track* t)
{
    float at[3], yaw;
    int up = 0;
    const SolidState got = SolidLoad(mod, PARTS, COLLIDER);
    if (got == SOLID_LOADING || !Facing(mod, t->unit, at, &yaw)) return 0;
    const float c = cosf(yaw), s = sinf(yaw);
    for (int i = 0; got == SOLID_READY && i < t->item->solids_n; i++)
    {
        const Solid* b = &t->item->solids[i];
        const SolidBox box = {{at[0] + c * b->at[0] - s * b->at[1], at[1] + s * b->at[0] + c * b->at[1], at[2] + b->at[2]},
                              {b->half[0], b->half[1], b->half[2]}, yaw / 0.017453293f + b->yaw, 0.0f};
        const uint32_t unit = SolidPut(mod, COLLIDER, &box);
        if (unit != 0) { t->units[t->units_n++] = unit; up++; }
    }
    HF_API(mod)->log(mod, "%s: %d of %d solid boxes stand", t->item->key, up, t->item->solids_n);
    return 1;
}

/* Spare magazines and rounds of a weapon together, -1 when it has none. */
static int64_t Ammo(HfMod* mod, uint32_t weapon)
{
    const HfWeaponMagazines* m = hf_global_WeaponMagazines(mod);
    uint32_t at;
    if (m == NULL || m->live == NULL || !MapFind(mod, (uintptr_t)m + 0x20, weapon, &at)) return -1;
    const int32_t* row = (const int32_t*)((const uint8_t*)m->live + (size_t)at * 12u);
    return (int64_t)row[0] * 100000 + row[1];
}

/* The spare rounds or heatsinks of a gun without magazines, as the game counts them. -1: not known. */
static int64_t Spare(HfMod* mod, uint32_t weapon)
{
    HfFn_OwnSpareAmmo spare = hf_fn_OwnSpareAmmo(mod);
    HfWeaponManager* m = hf_global_WeaponManager(mod);
    return spare != NULL && m != NULL ? (int64_t)spare(m, weapon) : -1;
}

/* Fills up the gun this player holds, when they stand close. A gun that was full costs nothing. */
static void Feed(HfMod* mod, Track* t, float dt)
{
    const float* f = t->item->feeds;
    HfFn_WeaponRefill refill = hf_fn_WeaponRefill(mod);
    Body self;
    float at[3];
    if (refill == NULL || t->fed >= t->item->feeds_n || (t->feed_clock += dt) < f[1]) return;
    if (g_held == 0 || !Facing(mod, t->unit, at, NULL) || !BodyOf(mod, g_body, &self)) return;
    float x = self.at[0] - at[0], y = self.at[1] - at[1], z = self.at[2] - at[2];
    if (x * x + y * y + z * z > f[0] * f[0]) return;
    int64_t before = Ammo(mod, g_held);
    int magazines = before >= 0;
    if (!magazines) before = Spare(mod, g_held);
    t->feed_clock = 0.0f;
    refill(0, g_held, f[2]);
    if (before >= 0 && (magazines ? Ammo(mod, g_held) : Spare(mod, g_held)) == before) return;
    t->fed++;
    HF_API(mod)->log(mod, "%s: ammo handed out, %d of %d", t->item->key, t->fed, t->item->feeds_n);
}

void WearsTick(HfMod* mod, float dt)
{
    Engine e;
    int calls = -1;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0 || t->unit == 0) continue;
        const Item* it = t->item;
        if (it->feeds_n > 0) Feed(mod, t, dt);
        if (it->looks_n == 0 && it->solids_n == 0 && !it->sinks[0]) continue;
        if (calls < 0) calls = Calls(mod, &e);
        if (!calls || e.unit(t->unit) == NULL) continue;
        if (t->wears_unit != t->unit) /* the game gave it another unit: what it wore goes with the old one */
        {
            WearsOff(mod, t, 0);
            t->dressed = t->walled = t->looks_up = 0;
            t->wears_unit = t->unit;
        }
        if ((it->solids_n > 0 && !t->walled) || (t->dressed == 0 && OnGround(it)))
        {
            float at[3];
            if (!Facing(mod, t->unit, at, NULL)) continue;
            float moved = fabsf(at[0] - t->last[0]) + fabsf(at[1] - t->last[1]) + fabsf(at[2] - t->last[2]);
            t->still = moved < 0.01f ? t->still + dt : 0.0f;
            memcpy(t->last, at, sizeof t->last);
        }
        if (it->looks_n > 0 && t->dressed == 0 && t->age > 0.3f) { t->dressed = Dress(mod, &e, t); t->unfold = t->dressed > 0 ? UNFOLD_AFTER : 0.0f; }
        if (t->unfold > 0.0f && (t->unfold -= dt) <= 0.0f) Unfold(mod, t);
        if (it->sinks[0] && e.move != NULL && t->age > 0.3f)
        {
            const uint32_t name = JointId(mod, it->sinks);
            static const float down[3] = {0.0f, 0.0f, -1000.0f};
            if (e.has(t->unit, name)) e.move(t->unit, (int)e.node(t->unit, name), down); /* every frame: its animation may put it back */
        }
        if (it->hide_base && t->dressed > 0 && (t->hide_clock -= dt) <= 0.0f) { t->hide_clock = HIDE_EVERY; e.show(t->unit, 0, 1); } /* the game may show it again */
        if (it->solids_n > 0 && !t->walled && t->still > STANDS) t->walled = Wall(mod, t);
    }
}

void WearsOff(HfMod* mod, Track* t, int world_gone)
{
    Engine e;
    uint32_t left[MAX_LOOKS + MAX_SOLIDS];
    int n = 0;
    if (t->units_n > 0 && !world_gone && Calls(mod, &e))
    {
        for (int i = 0; i < t->units_n; i++) if (e.unit(t->units[i]) != NULL) left[n++] = t->units[i];
        if (n > 0) e.destroy(e.world, left, (uint32_t)n);
    }
    t->units_n = 0;
}
