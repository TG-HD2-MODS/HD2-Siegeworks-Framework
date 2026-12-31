/* The game's own tables, read only (moves.c writes a velocity). Every read of a pointer goes through HellForge's checked read. */
#include "works.h"

uint32_t g_body, g_held;
uint64_t g_held_type;

static int Read(HfMod* mod, uintptr_t from, void* to, size_t size) { return from >= 0x10000 && HF_API(mod)->read(from, to, size) == 0; }

/* The game's hash maps: rows of {key, value} from key * multiplier on, until an empty one. */
int MapFind(HfMod* mod, uintptr_t header, uint32_t key, uint32_t* value)
{
    struct { uint64_t rows; uint32_t capacity, empty, multiplier, pad; } h;
    if (!Read(mod, header, &h, sizeof h) || h.rows == 0 || h.capacity == 0 || h.capacity > 1u << 22 || key == h.empty) return 0;
    uint32_t start = key * h.multiplier;
    for (uint32_t i = 0; i < h.capacity; i++)
    {
        uint32_t row[2];
        if (!Read(mod, (uintptr_t)h.rows + (size_t)((start + i) % h.capacity) * sizeof row, row, sizeof row) || row[0] == h.empty) return 0;
        if (row[0] == key) { *value = row[1]; return row[1] != 0xFFFFFFFFu; }
    }
    return 0;
}

/* Through the game's own lookup: HellForge makes room for more entities, and then their records are not where the game had them. */
uint64_t TypeOf(HfMod* mod, uint32_t entity, uint32_t* unit)
{
    struct { uint64_t resource; uint32_t entity, unit; } d;
    HfFn_EntityDescriptor record = hf_fn_EntityDescriptor(mod);
    if (entity == 0 || record == NULL || !Read(mod, (uintptr_t)record(entity), &d, sizeof d) || d.entity != entity) return 0;
    if (unit != NULL) *unit = d.unit;
    return d.resource;
}

int BodyOf(HfMod* mod, uint32_t entity, Body* out)
{
    const HfMotionManager* m = hf_global_MotionManager(mod);
    if (entity == 0 || m == NULL || m->descriptors == NULL || m->records == NULL || m->positions == NULL || m->count > 200000) return 0;
    for (uint32_t i = 0; i < m->count; i++)
    {
        const uint8_t* d = ((uint8_t* const*)m->descriptors)[i];
        if (d == NULL || !(d[0x14] & 1) || *(const uint32_t*)(d + 8) != entity) continue;
        out->index = i;
        out->record = (uint8_t*)m->records + (size_t)i * 0x84u;
        out->velocity = (float*)out->record;
        out->at = (const float*)((const uint8_t*)m->positions + (size_t)i * 0xA4u);
        return 1;
    }
    return 0;
}

int Carries(HfMod* mod, uint32_t carrier, uint32_t child)
{
    uintptr_t m = (uintptr_t)hf_global_MountManager(mod);
    uint64_t records;
    uint32_t at, on[6];
    if (m == 0 || carrier == 0 || child == 0 || !MapFind(mod, m + 0x20, carrier, &at)) return 0;
    if (!Read(mod, m + 0x48, &records, sizeof records) || !Read(mod, (uintptr_t)records + (size_t)at * sizeof on, on, sizeof on)) return 0;
    for (int i = 0; i < 5; i++) if (on[i] == child) return 1;
    return 0;
}

/* Someone seated moves with what they sit in: their motion record names its index. */
/* How a Helldiver sits in a vehicle: 0 not at all, 1 by the game's record of who rides what, 2 the body is where a seat is. In mechs and
 * tanks the record stays empty (seen 2026-12-27), only manned emplacements fill it. */
int Seated(HfMod* mod, uint32_t human, uint32_t vehicle)
{
    static const char* const seats[] = {"attach_driver", "attach_driver_final", "attach_gunner_final", "attach_gunner"};
    Body self, it;
    uint32_t unit = 0, on = 0;
    float me[3], seat[3], best[2] = {99.0f, 99.0f};
    int n = 0;
    if (human == 0 || vehicle == 0) return 0;
    if (BodyOf(mod, human, &self) && BodyOf(mod, vehicle, &it) && (on = *(const uint32_t*)(self.record + 0x3C)) == it.index) return 1;
    Track* t = TrackOf(vehicle);
    /* a manned gun does have the record, and who only stands beside it is not its gunner */
    if (t == NULL || t->item->swaps_n > 0 || t->item->heat.shots > 0.0f || t->item->barrage.key != 0 || t->item->crewed) return 0;
    if (t->unit == 0 || TypeOf(mod, human, &unit) == 0 || !Facing(mod, unit, me, NULL)) return 0;
    for (int i = 0; i < 4; i++)
    {
        if (!JointAt(mod, t->unit, JointId(mod, seats[i]), seat)) continue;
        const float far = hypotf(seat[0] - me[0], seat[1] - me[1]), above = me[2] - seat[2];
        n++;
        if (far < best[0]) { best[0] = far; best[1] = above; }
        if (far < 0.7f && fabsf(above) < 1.2f) return 2;
    }
    if (human == g_body && best[0] < 3.0f && t->seat_told < 3 && t->seat_wait <= 0.0f) /* for the log: near, and not in it */
    {
        t->seat_told++; t->seat_wait = 5.0f;
        HF_API(mod)->log(mod, "%s: near, not aboard: record %08x, wants %08x, %d seats, the nearest %.2f m away and %.2f m up", t->item->key, on, it.index, n, (double)best[0], (double)best[1]);
    }
    return 0;
}

/* This player. Worked out once a tick for each thing (AboardTick), and asked many times. */
int Aboard(HfMod* mod, uint32_t vehicle)
{
    const Track* t = TrackOf(vehicle);
    (void)mod;
    return t != NULL && t->aboard != 0;
}

void AboardTick(HfMod* mod, float dt)
{
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0 || (t->carrier != 0 && !t->item->crewed)) { t->aboard = 0; continue; }
        t->seat_wait = fmaxf(0.0f, t->seat_wait - dt);
        const int now = t->item->kind == K_PART ? Seated(mod, g_body, t->entity) : 0;
        if ((now != 0) != (t->aboard != 0)) HF_API(mod)->log(mod, now ? "%s: you are aboard (%s)" : "%s: you got out%s", t->item->key, !now ? "" : now == 1 ? "the game's record" : "at a seat");
        t->aboard = now;
    }
}

uint32_t WornBy(HfMod* mod, uint32_t human)
{
    uintptr_t m = (uintptr_t)hf_global_InventoryManager(mod);
    uint64_t records;
    uint32_t at, pack;
    if (m == 0 || human == 0 || !MapFind(mod, m + 0x28, human, &at)) return 0;
    if (!Read(mod, m + 0x50, &records, sizeof records) || !Read(mod, (uintptr_t)records + (size_t)at * 0x30u + 0x0C, &pack, sizeof pack)) return 0;
    return pack == 0xFFFFFFFFu ? 0 : pack;
}
uint32_t Worn(HfMod* mod) { return WornBy(mod, g_body); }

int MenuOpen(HfMod* mod)
{
    const HfMenuStates* m = hf_global_MenuStates(mod);
    return m == NULL || m->presenter != 0; /* not depth: that is 1 to 5, also with no menu open */
}

int IsJoiner(HfMod* mod)
{
    HfSession s = {0};
    HF_API(mod)->session(mod, &s);
    return s.role == HF_SESSION_JOINER;
}

/* A joint of a unit, in the world. */
int JointAt(HfMod* mod, uint32_t unit, uint32_t name, float at[3])
{
    HfFn_UnitFromHandle there = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitWorldPose pose = hf_fn_UnitWorldPose(mod);
    if (unit == 0 || !there || !has || !node || !pose || there(unit) == NULL || !has(unit, name)) return 0;
    const float* p = pose(unit, (int32_t)node(unit, name));
    if (p == NULL) return 0;
    memcpy(at, p + 12, 3 * sizeof(float));
    return 1;
}

int Facing(HfMod* mod, uint32_t unit, float at[3], float* yaw)
{
    HfFn_UnitFromHandle there = hf_fn_UnitFromHandle(mod);
    HfFn_UnitWorldPose pose = hf_fn_UnitWorldPose(mod);
    const float* p = unit != 0 && there != NULL && pose != NULL && there(unit) != NULL ? pose(unit, 0) : NULL;
    if (p == NULL) return 0;
    if (at != NULL) memcpy(at, p + 12, 3 * sizeof(float));
    if (yaw != NULL) *yaw = atan2f(p[1], p[0]);
    return 1;
}
