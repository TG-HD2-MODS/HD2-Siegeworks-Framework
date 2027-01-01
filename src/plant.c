/* Feet that stay where they are. A vehicle that digs in, or braces for a shot, is driven by the game all the same: its legs walk and turn
 * it after anything a mod wrote in its update. So its step is undone where the game takes it (MoveObject, on the motion jobs, as
 * HellForge's shield wall does), its turning speed is answered as next to nothing where the game asks for it (RotationSettings), and its
 * facing is held where the game writes it (root.c). */
#include "works.h"
#include <stdatomic.h>

#define HOLDS 8
#define ALIVE 0x14
#define AIRBORNE 0x0D
#define PARENT 0x3C
#define PI 3.14159265f
#define CREEP 0.01f /* degrees a second */

typedef struct Hold { uint32_t entity; Item* item; float at[3], yaw, time, turn[4]; int pinned; } Hold;
static Hold g_hold[MAX_TRACKS];
static _Atomic uint64_t g_still[HOLDS];          /* entity << 32 | motion index */
static _Atomic int g_still_n;
static struct { _Atomic(void*) desc; HfRotation row; } g_slow[HOLDS];
/* How it stands, with the tilt of the ground. */
static void Stands(HfMod* mod, const Track* t, Hold* h)
{
    HfFn_UnitLocalRotation now = hf_fn_UnitLocalRotation(mod);
    const float flat[4] = {0.0f, 0.0f, sinf(h->yaw * 0.5f), cosf(h->yaw * 0.5f)};
    memcpy(h->turn, flat, sizeof flat);
    if (now != NULL) now(h->turn, t->unit, 0);
}
static HfFn_MoveObject g_move;
static HfFn_RotationSettings g_rotation;

static void MoveHook(void* motion, uint32_t index, float dt, uint64_t r9, uint64_t s5, uint64_t s6)
{
    const int n = atomic_load_explicit(&g_still_n, memory_order_acquire);
    for (int k = 0; k < n; k++)
    {
        const uint64_t is = atomic_load_explicit(&g_still[k], memory_order_relaxed);
        if ((uint32_t)is != index) continue;
        const HfMotionManager* m = (const HfMotionManager*)motion;
        const uint8_t* d = ((uint8_t* const*)m->descriptors)[index];
        uint8_t* record = (uint8_t*)m->records + (size_t)index * 0x84u;
        if (d == NULL || !(d[ALIVE] & 1) || *(const uint32_t*)(d + 8) != (uint32_t)(is >> 32) || record[AIRBORNE] != 0) break;
        float* at = (float*)((uint8_t*)m->positions + (size_t)index * 0xA4u);
        const float x = at[0], y = at[1];
        ((float*)record)[0] = ((float*)record)[1] = 0.0f;
        g_move(motion, index, dt, r9, s5, s6);
        at[0] = x; at[1] = y; /* its height stays the game's: it still falls and stands on the ground */
        if (*(const int32_t*)(record + PARENT) == -1)
        {
            float* from = (float*)((uint8_t*)m->sources + (size_t)index * 0x2Cu);
            from[0] = x; from[1] = y;
        }
        return;
    }
    g_move(motion, index, dt, r9, s5, s6);
}

static void* TurnHook(void* desc)
{
    for (int k = 0; desc != NULL && k < HOLDS; k++) if (atomic_load_explicit(&g_slow[k].desc, memory_order_acquire) == desc) return &g_slow[k].row;
    return g_rotation(desc);
}

static int Walks(const Item* it) { return it->mounts_n > 0 && ((it->stance_key != 0 && it->worn_sprint == 0.0f && !it->hand_stance) || it->brace > 0.0f); }

void PlantHook(HfMod* mod)
{
    int any = 0;
    for (int i = 0; i < g_item_count; i++)
    {
        const Item* it = g_items[i];
        any |= it->id != 0 && Walks(it);
        for (int k = 0; it->id != 0 && k < it->mounts_n; k++) any |= it->mounts[k].ref.item != NULL && it->mounts[k].ref.item->brace > 0.0f;
    }
    if (!any) return;
    if (hf_hook_MoveObject(mod, MoveHook, &g_move, 0) != 0) HF_API(mod)->log(mod, "plant: what digs in can still be walked: %s", HF_API(mod)->last_log(mod));
    if (hf_hook_RotationSettings(mod, TurnHook, &g_rotation, 0) != 0) HF_API(mod)->log(mod, "plant: what digs in can still be turned: %s", HF_API(mod)->last_log(mod));
    RootHook(mod);
}

static float Turned(float a, float b) { return remainderf(a - b, 2.0f * PI); }

/* The turning speed answered for this one while it is dug in. */
static void Slow(HfMod* mod, int k, uint32_t entity)
{
    HfFn_EntityDescriptor lookup = hf_fn_EntityDescriptor(mod);
    void* desc = lookup != NULL && g_rotation != NULL ? lookup(entity) : NULL;
    if (desc == atomic_load_explicit(&g_slow[k].desc, memory_order_relaxed)) return;
    atomic_store_explicit(&g_slow[k].desc, NULL, memory_order_release);
    const void* row = desc != NULL ? g_rotation(desc) : NULL;
    if (row == NULL || HF_API(mod)->read((uintptr_t)row, &g_slow[k].row, sizeof g_slow[k].row) != 0) return;
    g_slow[k].row.rotation_turn_speed = CREEP;
    atomic_store_explicit(&g_slow[k].desc, desc, memory_order_release);
}

/* Where the game wanted it to face, and where it keeps that: for the log, as long as that is not known. */
static void Wanted(HfMod* mod, const Track* t, const Hold* h)
{
    static int told;
    float wants = h->yaw, q[4];
    Body b;
    char where[160] = "";
    const unsigned by = RootWrites(t->unit, &wants);
    const float off = Turned(wants, h->yaw);
    if (h->time < 1.0f || t->item->stance_key == 0 || told++ > 7) return;
    if (by != 0 && fabsf(off) > 0.05f && BodyOf(mod, t->entity, &b))
    {
        const HfMotionManager* m = hf_global_MotionManager(mod);
        const struct { const char* name; const uint8_t* at; size_t size; } parts[3] = {{"record", b.record, 0x84}, {"position", (const uint8_t*)b.at, 0xA4}, {"source", m->sources != NULL ? (const uint8_t*)m->sources + (size_t)b.index * 0x2Cu : NULL, 0x2C}};
        for (int i = 0; i < 3; i++) for (size_t o = 0; parts[i].at != NULL && o + sizeof q <= parts[i].size; o += 4)
        {
            memcpy(q, parts[i].at + o, sizeof q);
            const float n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
            if (!(fabsf(n - 1.0f) < 0.001f) || fabsf(Turned(atan2f(2.0f * (q[0] * q[1] + q[2] * q[3]), 1.0f - 2.0f * (q[1] * q[1] + q[2] * q[2])), wants)) > 0.02f) continue;
            snprintf(where + strlen(where), sizeof where - strlen(where), ", %s +0x%zX", parts[i].name, o);
        }
    }
    HF_API(mod)->log(mod, "%s: the game wrote its facing %s%s%s%s%s, and wanted it %.1f degrees round%s", t->item->key, by ? "by" : "another way", by & 1 ? " turn" : "", by & 2 ? " jump" : "", by & 4 ? " pose" : "", by & 8 ? " jump pose" : "", (double)off * 180.0 / (double)PI, where);
}

void PlantTick(HfMod* mod, float dt)
{
    int still = 0, slow = 0;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        Hold* h = &g_hold[i];
        const int ours = t->entity != 0 && t->mine && t->item->mounts_n > 0;
        const int dug = ours && t->dig > 0.0f && !t->item->worn_sprint && !t->item->hand_stance, feet = dug || (ours && t->brace > 0.0f);
        Body b;
        float yaw;
        if (!feet || h->entity != t->entity)
        {
            float at[3];
            if (h->entity != 0 && h->entity == t->entity && h->time > 1.0f && Facing(mod, t->unit, at, &yaw) && t->item->stance_key != 0)
                HF_API(mod)->log(mod, "%s: stood for %.1f s, moved %.2f m and turned %.1f degrees%s", t->item->key, (double)h->time, (double)hypotf(at[0] - h->at[0], at[1] - h->at[1]), (double)fabsf(Turned(yaw, h->yaw)) * 180.0 / (double)PI, h->pinned ? ", turned back" : "");
            if (h->entity != 0 && h->entity == t->entity) Wanted(mod, t, h);
            h->entity = 0;
        }
        if (!feet) continue;
        const int body = BodyOf(mod, t->entity, &b);
        if (body && b.record[AIRBORNE] != 0) { h->entity = 0; continue; }
        if (h->entity == 0)
        {
            *h = (Hold){.entity = t->entity, .item = t->item};
            if (!Facing(mod, t->unit, h->at, &h->yaw)) { h->entity = 0; continue; }
            Stands(mod, t, h);
            if (!body) HF_API(mod)->log(mod, "%s: it has no motion record, so the game still drives it", t->item->key);
        }
        h->time += dt;
        if (body && still < HOLDS) atomic_store_explicit(&g_still[still++], (uint64_t)t->entity << 32 | b.index, memory_order_relaxed);
        if (!dug || slow == HOLDS) { if (!dug && Facing(mod, t->unit, NULL, &h->yaw)) Stands(mod, t, h); continue; }
        Slow(mod, slow++, t->entity);
        RootHold(mod, t->unit, h->yaw);
        if (Facing(mod, t->unit, NULL, &yaw) && fabsf(Turned(yaw, h->yaw)) > 0.01f) /* it turns by another way: back it goes */
        {
            RootPut(mod, t->unit, h->turn);
            t->moved = 1;
            if (!h->pinned) HF_API(mod)->log(mod, "%s: still turns while dug in, so it is turned back", t->item->key);
            h->pinned = 1;
        }
    }
    RootTick(mod, dt);
    atomic_store_explicit(&g_still_n, still, memory_order_release);
    for (; slow < HOLDS; slow++) atomic_store_explicit(&g_slow[slow].desc, NULL, memory_order_release);
}

void PlantClear(void)
{
    RootClear();
    atomic_store(&g_still_n, 0);
    for (int k = 0; k < HOLDS; k++) atomic_store(&g_slow[k].desc, NULL);
    memset(g_hold, 0, sizeof g_hold);
}
