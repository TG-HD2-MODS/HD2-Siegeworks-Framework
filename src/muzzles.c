/* A weapon of ours that fires from a joint of its own (set ProjectileWeapon.fire_node joint:NAME). Its base may have several barrels, and
 * its flash, smoke and light may hang on their ends. Those joints are kept on ours, so that everything leaves from the barrel that is seen. */
#include <stdatomic.h>
#include "works.h"

static const char* const kEnds[MUZZLES] = {"muzzle", "barrel_01_muzzle", "barrel_02_muzzle", "attach_muzzle", "0x6B5DF8D9", "0x9E6F0E3C", "igniter"}; /* the manned emplacement's two, and a flamethrower's pilot light */

const char* FireJoint(const Item* it)
{
    if (it->beam_from[0]) return it->beam_from;
    for (int i = 0; i < it->edits_n; i++) if (it->edits[i].joint[0] && !strcmp(it->edits[i].name, "ProjectileWeapon.fire_node")) return it->edits[i].joint;
    return it->has_reach ? "muzzle" : NULL;
}

/* The local pose that puts a joint where `goal` is. world = local x parent, so parent^-1 = world^-1 x local. */
int MuzzlePose(const float goal[16], const float world[16], const float local[16], float out[16])
{
    float m[4][3];
    const float move[3] = {goal[12] - world[12], goal[13] - world[13], goal[14] - world[14]};
    for (int r = 0; r < 4; r++)
    {
        const float* row = r < 3 ? goal + 4 * r : move;
        float in[3];
        for (int k = 0; k < 3; k++) in[k] = row[0] * world[4 * k] + row[1] * world[4 * k + 1] + row[2] * world[4 * k + 2];
        for (int k = 0; k < 3; k++) m[r][k] = in[0] * local[k] + in[1] * local[3 + k] + in[2] * local[6 + k];
    }
    /* square again: it is worked out from itself each time, and a small error would grow */
    float d = 0.0f, a = sqrtf(m[1][0] * m[1][0] + m[1][1] * m[1][1] + m[1][2] * m[1][2]), b = 0.0f;
    if (!(a > 0.01f)) return 0;
    for (int k = 0; k < 3; k++) m[1][k] /= a;
    for (int k = 0; k < 3; k++) d += m[2][k] * m[1][k];
    for (int k = 0; k < 3; k++) { m[2][k] -= d * m[1][k]; b += m[2][k] * m[2][k]; }
    b = sqrtf(b);
    if (!(b > 0.01f)) return 0;
    for (int k = 0; k < 3; k++) m[2][k] /= b;
    for (int k = 0; k < 3; k++) m[0][k] = m[1][(k + 1) % 3] * m[2][(k + 2) % 3] - m[1][(k + 2) % 3] * m[2][(k + 1) % 3];
    memcpy(out, local, 16 * sizeof(float));
    memcpy(out, m, 9 * sizeof(float));
    for (int k = 0; k < 3; k++) out[9 + k] = local[9 + k] + m[3][k];
    for (int k = 0; k < 12; k++) if (!isfinite(out[k])) return 0;
    return 1;
}

static void Bind(HfMod* mod, Track* t, const char* joint, HfFn_UnitHasNode has, HfFn_UnitNode node)
{
    const uint32_t own = JointId(mod, joint);
    int n = 0;
    t->fire = has(t->unit, own) ? (int16_t)node(t->unit, own) : -1;
    for (int i = 0; i < MUZZLES; i++)
    {
        const uint32_t end = JointId(mod, kEnds[i]);
        t->ends[i] = t->fire >= 0 && end != own && has(t->unit, end) ? (int16_t)node(t->unit, end) : -1;
        n += t->ends[i] >= 0;
    }
    t->fire_unit = t->unit;
    const float* p = t->fire >= 0 ? hf_fn_UnitLocalPose(mod)(t->unit, t->fire) : NULL;
    if (p != NULL) memcpy(t->fire_rest, p + 9, sizeof t->fire_rest);
    if (!t->item->fire_logged) HF_API(mod)->log(mod, t->fire >= 0 ? "%s: %d barrel ends of its base are kept on %s" : "%s: %d barrel ends, it has NO joint %s to fire from", t->item->key, n, joint);
    t->item->fire_logged = 1;
}

static void Other(HfMod* mod, Track* t, HfFn_UnitWorldPose world)
{
    const float* p = world(t->unit, t->fire);
    float at[3], dir[3];
    if (p == NULL || t->item->twin_turns || IsJoiner(mod) || t->twin_type == 0) return;
    for (int k = 0; k < 3; k++) { at[k] = p[12 + k] + p[k] * (t->side ? 2.0f : -2.0f) * t->item->twin; dir[k] = p[4 + k]; }
    const int sent = HF_API(mod)->spawn_projectile(mod, t->twin_type, at, dir);
    if (sent <= 0 && t->twin_told++ < 3) HF_API(mod)->log(mod, "%s: the second barrel's shell was refused, answer %d", t->item->key, sent);
    else if (t->twin_told == 0) { t->twin_told = 1; HF_API(mod)->log(mod, "%s: both barrels fire, %.2f m apart", t->item->key, 2.0 * (double)t->item->twin); }
}

void MuzzlesTick(HfMod* mod, float dt)
{
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    if (!alive || !has || !node || !local || !world || !place) return;
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        const char* joint = t->entity != 0 && t->unit != 0 ? FireJoint(t->item) : NULL;
        if (joint == NULL || !alive(t->unit)) continue;
        if (t->fire_unit != t->unit) Bind(mod, t, joint, has, node);
        if (t->fire >= 0 && (t->item->twin > 0.0f || t->item->has_reach))
        {
            /* the game fires from one barrel and we fire the same from the other; they change sides once the flash is gone */
            const int shots = atomic_exchange(&t->side_shots, 0);
            if (shots > 0) { Other(mod, t, world); t->side_wait = t->item->twin_turns ? 0.05f : 0.35f; }
            const float* p = local(t->unit, t->fire);
            if (shots == 0 && t->side_wait > 0.0f && (t->side_wait -= dt) <= 0.0f) t->side = !t->side;
            if (p != NULL)
            {
                float to[16];
                const float off = t->side ? -t->item->twin : t->item->twin;
                memcpy(to, p, 15 * sizeof(float)); to[15] = 0.0f;
                for (int k = 0; k < 3; k++) to[9 + k] = t->fire_rest[k] + p[k] * off + p[3 + k] * t->item->swaps[t->picked].reach;
                place(t->unit, t->fire, to);
                t->moved = 1;
            }
        }
        for (int k = 0; k < MUZZLES && t->fire >= 0; k++)
        {
            float goal[16], was[16], from[16], to[16] = {0};
            const float* p;
            if (t->ends[k] < 0) continue;
            if ((p = world(t->unit, t->fire)) == NULL) break;
            memcpy(goal, p, sizeof goal);
            if ((p = world(t->unit, t->ends[k])) == NULL) continue;
            memcpy(was, p, sizeof was);
            if ((p = local(t->unit, t->ends[k])) == NULL) continue;
            memcpy(from, p, 15 * sizeof(float)); from[15] = 0.0f;
            if (!MuzzlePose(goal, was, from, to)) continue;
            place(t->unit, t->ends[k], to);
            t->moved = 1;
        }
    }
}
