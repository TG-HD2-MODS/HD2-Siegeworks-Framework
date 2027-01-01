/* Which way a unit as a whole faces, held where the game writes it. The game keeps a facing of its own for a vehicle and writes it to
 * the unit every frame. Turning the unit back after that shows both by turns, and when the hold ends the unit jumps. So the
 * write itself is changed on its way, and a unit that is let go turns to where the game has it at a walker's pace. */
#include "works.h"
#include <stdatomic.h>

#define ROOTS 8
#define PI 3.14159265f
#define EASE 1.6f      /* radians a second */
#define EASE_MOST 4.0f /* seconds */
#define THERE 0.03f

/* Written by this tick, read where the game writes, on whatever thread that is. */
static struct { _Atomic uint32_t unit; _Atomic(void*) object; _Atomic float yaw, wants; _Atomic unsigned by; } g_root[ROOTS];
static struct { int held; float free; } g_own[ROOTS];
static _Atomic int g_any;
static HfFn_UnitSetLocalRotation g_turn;
static HfFn_UnitTeleportLocalRotation g_jump;
static HfFn_UnitSetLocalPose g_pose;
static HfFn_UnitTeleportLocalPose g_jump_pose;

static float Apart(float a, float b) { return remainderf(a - b, 2.0f * PI); }

static int Of(uint32_t unit, const void* object)
{
    if (atomic_load_explicit(&g_any, memory_order_acquire) == 0) return -1;
    for (int k = 0; k < ROOTS; k++)
        if (unit != 0 ? atomic_load_explicit(&g_root[k].unit, memory_order_acquire) == unit : object != NULL && atomic_load_explicit(&g_root[k].object, memory_order_acquire) == object) return k;
    return -1;
}

/* How far to turn what the game writes, which faces `wants`. */
static float Delta(int k, float wants, unsigned by)
{
    atomic_store_explicit(&g_root[k].wants, wants, memory_order_relaxed);
    atomic_fetch_or_explicit(&g_root[k].by, by, memory_order_relaxed);
    return Apart(atomic_load_explicit(&g_root[k].yaw, memory_order_relaxed), wants);
}

static const float* Quaternion(int k, const float* q, unsigned by, float out[4])
{
    const float d = 0.5f * Delta(k, atan2f(2.0f * (q[0] * q[1] + q[2] * q[3]), 1.0f - 2.0f * (q[1] * q[1] + q[2] * q[2])), by), s = sinf(d), c = cosf(d);
    out[0] = c * q[0] - s * q[1]; out[1] = c * q[1] + s * q[0]; out[2] = c * q[2] + s * q[3]; out[3] = c * q[3] - s * q[2];
    return out;
}

static const float* Pose(int k, const float* p, unsigned by, float out[16])
{
    const float d = Delta(k, atan2f(p[1], p[0]), by), s = sinf(d), c = cosf(d);
    memcpy(out, p, 15 * sizeof(float));
    out[15] = 0.0f;
    for (int r = 0; r < 9; r += 3) { out[r] = c * p[r] - s * p[r + 1]; out[r + 1] = s * p[r] + c * p[r + 1]; }
    return out;
}

static void TurnHook(uint32_t unit, int32_t node, const float* q)
{
    float to[4];
    const int k = node == 0 && q != NULL && unit != 0 ? Of(unit, NULL) : -1;
    g_turn(unit, node, k < 0 ? q : Quaternion(k, q, 1, to));
}
static void JumpHook(uint32_t unit, int32_t node, const float* q)
{
    float to[4];
    const int k = node == 0 && q != NULL && unit != 0 ? Of(unit, NULL) : -1;
    g_jump(unit, node, k < 0 ? q : Quaternion(k, q, 2, to));
}
static void PoseHook(uint32_t unit, int32_t node, const float* p)
{
    float to[16];
    const int k = node == 0 && p != NULL && unit != 0 ? Of(unit, NULL) : -1;
    g_pose(unit, node, k < 0 ? p : Pose(k, p, 4, to));
}
static void JumpPoseHook(void* unit, int32_t node, const float* p)
{
    float to[16];
    const int k = node == 0 && p != NULL && unit != NULL ? Of(0, unit) : -1;
    g_jump_pose(unit, node, k < 0 ? p : Pose(k, p, 8, to));
}

void RootHook(HfMod* mod)
{
    const HfApi* hf = HF_API(mod);
    if (hf_hook_UnitSetLocalRotation(mod, TurnHook, &g_turn, 0) != 0) hf->log(mod, "root: a unit's turning is not held: %s", hf->last_log(mod));
    if (hf_hook_UnitTeleportLocalRotation(mod, JumpHook, &g_jump, 0) != 0) hf->log(mod, "root: a unit's sudden turning is not held: %s", hf->last_log(mod));
    if (hf_hook_UnitSetLocalPose(mod, PoseHook, &g_pose, 0) != 0) hf->log(mod, "root: a unit's pose is not held: %s", hf->last_log(mod));
    if (hf_hook_UnitTeleportLocalPose(mod, JumpPoseHook, &g_jump_pose, 0) != 0) hf->log(mod, "root: a unit's sudden pose is not held: %s", hf->last_log(mod));
}

static void Drop(int k)
{
    if (atomic_load_explicit(&g_root[k].unit, memory_order_relaxed) == 0) return;
    atomic_store_explicit(&g_root[k].unit, 0, memory_order_release);
    atomic_store_explicit(&g_root[k].object, NULL, memory_order_release);
    atomic_fetch_sub_explicit(&g_any, 1, memory_order_release);
}

/* To be asked every tick for as long as it is to face that way. */
void RootHold(HfMod* mod, uint32_t unit, float yaw)
{
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    void* object = unit != 0 && find != NULL ? find(unit) : NULL;
    int k = unit != 0 ? Of(unit, NULL) : -1;
    if (object == NULL) { if (k >= 0) Drop(k); return; }
    if (k < 0)
    {
        for (k = 0; k < ROOTS && atomic_load_explicit(&g_root[k].unit, memory_order_relaxed) != 0; k++) {}
        if (k == ROOTS) return;
        atomic_store_explicit(&g_root[k].yaw, yaw, memory_order_relaxed);
        atomic_store_explicit(&g_root[k].wants, yaw, memory_order_relaxed);
        atomic_store_explicit(&g_root[k].by, 0, memory_order_relaxed);
        atomic_store_explicit(&g_root[k].object, object, memory_order_release);
        atomic_store_explicit(&g_root[k].unit, unit, memory_order_release);
        atomic_fetch_add_explicit(&g_any, 1, memory_order_release);
    }
    g_own[k].held = 1; g_own[k].free = 0.0f;
    atomic_store_explicit(&g_root[k].yaw, yaw, memory_order_relaxed);
}

/* This mod's own turn of a held unit, which is not the game's wish. */
void RootPut(HfMod* mod, uint32_t unit, const float q[4])
{
    HfFn_UnitSetLocalRotation turn = g_turn != NULL ? g_turn : hf_fn_UnitSetLocalRotation(mod);
    if (turn != NULL) turn(unit, 0, q);
}

/* How the game wrote its facing while it was held: 0 not at all, so it has another way. */
unsigned RootWrites(uint32_t unit, float* wants)
{
    const int k = unit != 0 ? Of(unit, NULL) : -1;
    if (k >= 0 && wants != NULL) *wants = atomic_load_explicit(&g_root[k].wants, memory_order_relaxed);
    return k < 0 ? 0 : atomic_load_explicit(&g_root[k].by, memory_order_relaxed);
}

void RootTick(HfMod* mod, float dt)
{
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    for (int k = 0; k < ROOTS; k++)
    {
        const uint32_t unit = atomic_load_explicit(&g_root[k].unit, memory_order_relaxed);
        if (unit == 0) continue;
        if (find == NULL || find(unit) != atomic_load_explicit(&g_root[k].object, memory_order_relaxed)) { Drop(k); continue; }
        if (g_own[k].held) { g_own[k].held = 0; continue; }
        const float yaw = atomic_load_explicit(&g_root[k].yaw, memory_order_relaxed), left = Apart(atomic_load_explicit(&g_root[k].wants, memory_order_relaxed), yaw);
        if (atomic_load_explicit(&g_root[k].by, memory_order_relaxed) == 0 || fabsf(left) < THERE || (g_own[k].free += dt) > EASE_MOST) { Drop(k); continue; }
        atomic_store_explicit(&g_root[k].yaw, yaw + (left > 0.0f ? fminf(left, EASE * dt) : fmaxf(left, -EASE * dt)), memory_order_relaxed);
    }
}

void RootClear(void)
{
    for (int k = 0; k < ROOTS; k++) Drop(k);
    memset(g_own, 0, sizeof g_own);
}
