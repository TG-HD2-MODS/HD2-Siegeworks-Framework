/* A pack that turns into armor over the whole body: put on, its first piece grows out of the pack and every other one opens out from
 * under the piece before it, nothing flies, and then all of it moves with the bones of who wears it; taken off, they fold back into the pack. After EXO-K Destrier by Cookie-oven (CookiesJar): the bones and where they are in
 * the body's bind pose, placing pieces in the step before the picture is drawn, and keeping the last pose of a pack that comes off. */
#include "works.h"
#include <stdatomic.h>

#define SUITS 8
#define LOOK_EVERY 0.1f
#define NEAR_EYE 0.42f   /* metres: a piece this close to the camera is not shown, so it can't cover the sights */
#define GONE 0.001f
#define CHEST 18

typedef struct Xf { float r[3][3], t[3]; } Xf; /* row vectors: p' = p * r + t */
/* The Helldiver's bones: the inverse of where each is in the bind pose, facing +y, feet on 0. */
static const struct Bone { const char* name; uint32_t id; Xf unbind; } kBones[] = {
    {"head", 0x8c5570c9u, {{{0.0f, -1.0f, 0.0f}, {0.00813f, 0.0f, -0.99997f}, {0.99997f, 0.0f, 0.00813f}}, {-1.69049f, 0.0f, -0.03881f}}},
    {"l_shoulder", 0x03752c98u, {{{-0.8657f, -0.057f, -0.49731f}, {0.04942f, -0.99837f, 0.02839f}, {-0.49812f, -0.0f, 0.86711f}}, {0.55598f, -0.08074f, -1.38108f}}},
    {"r_shoulder", 0x1620b2ceu, {{{0.86568f, -0.057f, 0.49735f}, {0.04942f, 0.99837f, 0.02839f}, {-0.49816f, 0.0f, 0.86709f}}, {0.55604f, 0.08074f, -1.38106f}}},
    {"l_elbow", 0x1ca2cd66u, {{{-0.6413f, -0.5694f, -0.51431f}, {0.67526f, -0.73713f, -0.0259f}, {-0.36437f, -0.3639f, 0.85721f}}, {0.21581f, 0.17301f, -1.37894f}}},
    {"r_elbow", 0x31e34dacu, {{{0.64132f, -0.48792f, 0.59215f}, {0.67525f, 0.72539f, -0.13361f}, {-0.36435f, 0.48554f, 0.79467f}}, {0.21578f, -0.37295f, -1.33771f}}},
    {"l_thigh", 0x8e1c9de6u, {{{-0.13386f, -0.13675f, 0.98152f}, {-0.03614f, 0.99045f, 0.13307f}, {-0.99034f, -0.01766f, -0.13752f}}, {0.92024f, 0.02351f, 0.2174f}}},
    {"r_thigh", 0x748f4281u, {{{0.13386f, 0.13675f, 0.98152f}, {-0.03614f, 0.99045f, -0.13307f}, {-0.99034f, -0.01766f, 0.13752f}}, {0.92024f, 0.02351f, -0.2174f}}},
    {"l_knee", 0x8fd2dfecu, {{{-0.10873f, -0.15747f, 0.98152f}, {-0.20359f, 0.96997f, 0.13307f}, {-0.973f, -0.18536f, -0.13752f}}, {0.47963f, 0.10639f, 0.2174f}}},
    {"r_knee", 0x3ac8154au, {{{0.10873f, 0.15747f, 0.98152f}, {-0.20359f, 0.96997f, -0.13307f}, {-0.973f, -0.18536f, 0.13752f}}, {0.47963f, 0.10639f, -0.2174f}}},
    {"l_hand", 0x5c0c68d3u, {{{-0.6413f, -0.5694f, -0.51431f}, {0.67526f, -0.73713f, -0.0259f}, {-0.36437f, -0.3639f, 0.85721f}}, {-0.07155f, 0.17301f, -1.37894f}}},
    {"r_hand", 0x248004f5u, {{{0.64132f, -0.48792f, 0.59215f}, {0.67525f, 0.72539f, -0.13361f}, {-0.36435f, 0.48554f, 0.79467f}}, {-0.07158f, -0.37313f, -1.33872f}}},
    {"l_foot", 0x8eb19d6au, {{{-0.01942f, -0.9997f, -0.0148f}, {0.7182f, -0.02424f, 0.69542f}, {-0.69557f, 0.00288f, 0.71846f}}, {0.15316f, -0.19392f, 0.00404f}}},
    {"r_foot", 0x46ddad11u, {{{0.01942f, 0.9997f, -0.0148f}, {0.7182f, -0.02424f, -0.69542f}, {-0.69557f, 0.00288f, -0.71846f}}, {0.15316f, -0.19392f, -0.00404f}}},
    {"l_ball", 0xecd5bb39u, {{{-0.0243f, -0.9997f, 0.00241f}, {0.99952f, -0.02424f, 0.01931f}, {-0.01925f, 0.00288f, 0.99981f}}, {-0.01555f, -0.19392f, -0.0078f}}},
    {"r_ball", 0x68bbeb52u, {{{0.0243f, 0.9997f, 0.00241f}, {0.99952f, -0.02424f, -0.01931f}, {-0.01925f, 0.00288f, -0.99981f}}, {-0.01555f, -0.19392f, 0.0078f}}},
    {"boss", 0x9b115563u, {{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}, {0.0f, 0.02145f, -0.97347f}}},
    {"spine1", 0x58d886fbu, {{{0.0f, -1.0f, 0.0f}, {0.17129f, 0.0f, -0.98522f}, {0.98522f, 0.0f, 0.17129f}}, {-0.95541f, 0.0f, -0.18788f}}},
    {"spine2", 0x5a4bbaa2u, {{{0.0f, 1.0f, 0.0f}, {-0.22127f, 0.0f, 0.97521f}, {0.97521f, 0.0f, 0.22127f}}, {-1.13194f, 0.0f, -0.26868f}}},
    {"chest", 0x37ef0820u, {{{0.0f, 1.0f, 0.0f}, {-0.05716f, 0.0f, 0.99836f}, {0.99836f, 0.0f, 0.05716f}}, {-1.34322f, 0.0f, -0.04749f}}},
};
#define BONES ((int)(sizeof kBones / sizeof kBones[0]))

/* What the update thread says. entity is written last, and cleared first. */
typedef struct Slot
{
    _Atomic uint32_t entity, unit, body;
    _Atomic int worn, local;
    _Atomic float closed;
    const Item* item;
    uint32_t wearer, hidden;
    uint32_t stripped[SUIT_PIECES]; int stripped_n, said_pieces; float strip_clock; /* the wearer's armor pieces we hid */
    int said, refused;
    float since, hide_clock;
    SuitReach reach[2]; uint32_t reached; int reach_ticks, reach_kept;
    HfMod* mod; /* for SuitsClear, which has no mod argument */
} Slot;
static Slot g_slots[SUITS];
static _Atomic uint32_t g_clock; /* microseconds of game time */
/* What only the render thread touches. */
typedef struct Drawn
{
    uint32_t entity, unit, body, clock;
    int bound, node[MAX_PIECES], from[MAX_PIECES], up[MAX_PIECES], bone[BONES], have[MAX_PIECES], worn, still, tries;
    Xf last_bone[BONES]; /* joints relative to the pack while a wrapping suit folds off the body */
    int saved[BONES];
    Xf fold[MAX_PIECES], bind[MAX_PIECES], last[MAX_PIECES];
    Xf via[MAX_PIECES][2]; int vias[MAX_PIECES]; /* with suit_paths: where a piece passes on its way, in the bind pose like its place */
    Xf loose[MAX_PIECES]; int looses[MAX_PIECES]; float clamp; /* suit_clamp: where a piece waits, and how far they are all pulled home */
    float blend[MAX_PIECES], turn[MAX_PIECES][4], since;
    int drag[4]; Xf drag_rest[4]; /* suit_drags: the joints that go along with a piece, and their places as built */
    Xf own[MAX_PIECES][2]; /* the change to each piece as built, stowed and now: what hangs on it goes along */
} Drawn;
static Drawn g_drawn[SUITS];
static int LastOrder(const Item* it) { int most = 0; for (int i = 0; i < it->pieces_n; i++) if (it->pieces[i].order > most) most = it->pieces[i].order; return most; }

int SuitBone(const char* name)
{
    for (int i = 0; i < BONES; i++) if (!strcmp(kBones[i].name, name)) return i;
    return -1;
}

/* ---- poses */
static void World(const float w[16], Xf* o) { for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o->r[i][j] = w[4 * i + j]; memcpy(o->t, w + 12, 12); }
static void Local(const float l[16], Xf* o) { for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o->r[i][j] = l[3 * i + j] * l[12 + i]; memcpy(o->t, l + 9, 12); }
static void Mul(const Xf* a, const Xf* b, Xf* o)
{
    Xf c;
    for (int j = 0; j < 3; j++)
    {
        for (int i = 0; i < 3; i++) c.r[i][j] = a->r[i][0] * b->r[0][j] + a->r[i][1] * b->r[1][j] + a->r[i][2] * b->r[2][j];
        c.t[j] = a->t[0] * b->r[0][j] + a->t[1] * b->r[1][j] + a->t[2] * b->r[2][j] + b->t[j];
    }
    *o = c;
}
static int Inverse(const Xf* a, Xf* o)
{
    const float (*m)[3] = a->r;
    Xf v;
    float det = 0.0f;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) v.r[j][i] = m[(i + 1) % 3][(j + 1) % 3] * m[(i + 2) % 3][(j + 2) % 3] - m[(i + 1) % 3][(j + 2) % 3] * m[(i + 2) % 3][(j + 1) % 3];
    for (int j = 0; j < 3; j++) det += m[0][j] * v.r[j][0];
    if (!isfinite(det) || fabsf(det) < 1e-10f) return 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) v.r[i][j] /= det;
    for (int j = 0; j < 3; j++) v.t[j] = -(a->t[0] * v.r[0][j] + a->t[1] * v.r[1][j] + a->t[2] * v.r[2][j]);
    *o = v;
    return 1;
}
static int Sound(const Xf* a) { float all = 0.0f; for (int j = 0; j < 3; j++) { all += a->t[j]; for (int i = 0; i < 3; i++) all += a->r[i][j]; } return isfinite(all); }
/* Its size, and its turn as a quaternion. 0: it has none. */
static int Split(const Xf* a, float* size, float q[4])
{
    float r[3][3], n[3];
    for (int i = 0; i < 3; i++)
    {
        n[i] = sqrtf(a->r[i][0] * a->r[i][0] + a->r[i][1] * a->r[i][1] + a->r[i][2] * a->r[i][2]);
        if (!(n[i] > 1e-6f)) return 0;
        for (int j = 0; j < 3; j++) r[i][j] = a->r[i][j] / n[i];
    }
    *size = (n[0] + n[1] + n[2]) / 3.0f;
    const float w = 1.0f + r[0][0] + r[1][1] + r[2][2], x = 1.0f + r[0][0] - r[1][1] - r[2][2], y = 1.0f - r[0][0] + r[1][1] - r[2][2], z = 1.0f - r[0][0] - r[1][1] + r[2][2];
    if (w >= x && w >= y && w >= z) { q[0] = w; q[1] = r[1][2] - r[2][1]; q[2] = r[2][0] - r[0][2]; q[3] = r[0][1] - r[1][0]; }
    else if (x >= y && x >= z) { q[0] = r[1][2] - r[2][1]; q[1] = x; q[2] = r[0][1] + r[1][0]; q[3] = r[2][0] + r[0][2]; }
    else if (y >= z) { q[0] = r[2][0] - r[0][2]; q[1] = r[0][1] + r[1][0]; q[2] = y; q[3] = r[1][2] + r[2][1]; }
    else { q[0] = r[0][1] - r[1][0]; q[1] = r[2][0] + r[0][2]; q[2] = r[1][2] + r[2][1]; q[3] = z; }
    const float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(l > 1e-6f)) return 0;
    for (int k = 0; k < 4; k++) q[k] /= l;
    return 1;
}
static void Join(const float q[4], float size, Xf* o)
{
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    const float r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)}, {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)}, {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)}};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o->r[i][j] = r[i][j] * size;
}

/* From a to b: along a bow through `past` (NULL: straight), turning the way it began to. was: the end turn of the frame before, so a
 * half turn never changes its mind when the body moves. */
int SuitBlend(const float a[12], const float b[12], const float* past, float s, float was[4], float out[12])
{
    Xf from, to, o;
    float q0[4], q1[4], q[4], size0, size1, dot = 0.0f, keep = 0.0f, length = 0.0f;
    memcpy(&from, a, sizeof from); memcpy(&to, b, sizeof to);
    if (!Split(&from, &size0, q0) || !Split(&to, &size1, q1)) return 0;
    for (int k = 0; k < 4; k++) { dot += q0[k] * q1[k]; keep += was[k] * q1[k]; }
    if (keep != 0.0f ? keep < 0.0f : dot < 0.0f) { dot = -dot; for (int k = 0; k < 4; k++) q1[k] = -q1[k]; }
    memcpy(was, q1, 4 * sizeof(float));
    const float angle = acosf(fmaxf(-1.0f, fminf(1.0f, dot))), sine = sinf(angle);
    float k0 = 1.0f - s, k1 = s;
    if (sine > 0.01f) { k0 = sinf(k0 * angle) / sine; k1 = sinf(k1 * angle) / sine; }
    for (int k = 0; k < 4; k++) { q[k] = k0 * q0[k] + k1 * q1[k]; length += q[k] * q[k]; }
    if (!(length > 1e-6f)) memcpy(q, s < 0.5f ? q0 : q1, sizeof q), length = 1.0f;
    length = sqrtf(length);
    for (int k = 0; k < 4; k++) q[k] /= length;
    Join(q, size0 + (size1 - size0) * s, &o);
    for (int k = 0; k < 3; k++) o.t[k] = past == NULL ? from.t[k] + (to.t[k] - from.t[k]) * s : (1 - s) * (1 - s) * from.t[k] + 2 * s * (1 - s) * past[k] + s * s * to.t[k];
    if (!Sound(&o)) return 0;
    memcpy(out, &o, sizeof o);
    return 1;
}

/* ---- the picture's side */
static int Bind(HfMod* mod, Drawn* d, const Item* it)
{
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    Xf root, unroot, at;
    const float* p = world(d->unit, 0);
    if (p == NULL) return 0;
    World(p, &root);
    if (!Inverse(&root, &unroot)) return 0;
    for (int i = 0; i < it->pieces_n; i++)
    {
        char name[72];
        snprintf(name, sizeof name, "suit_%s", it->pieces[i].name);
        const uint32_t moves = JointId(mod, name);
        snprintf(name, sizeof name, "worn_%s", it->pieces[i].name);
        const uint32_t stands = JointId(mod, name);
        d->node[i] = -1;
        if (!has(d->unit, moves) || !has(d->unit, stands)) { if (d->tries == 120) HF_API(mod)->log(mod, "%s: piece %s does NOT move, the model has no suit_ or worn_ joint for it", it->key, it->pieces[i].name); if (d->tries++ < 120) return 0; continue; }
        const int a = (int)node(d->unit, moves), b = (int)node(d->unit, stands);
        const float *folded = local(d->unit, a), *worn;
        if (folded == NULL) return 0;
        Local(folded, &d->fold[i]);
        if ((worn = world(d->unit, b)) == NULL) return 0;
        World(worn, &at);
        Mul(&at, &unroot, &d->bind[i]);
        if (!Sound(&d->bind[i])) return 0;
        d->node[i] = a; d->from[i] = b;
        d->vias[i] = 0;
        for (int v = 0; it->suit_paths && v < 2; v++)
        {
            snprintf(name, sizeof name, "%s_%s", v ? "via2" : "via", it->pieces[i].name);
            const uint32_t passes = JointId(mod, name);
            if (!has(d->unit, passes)) break;
            if ((worn = world(d->unit, (int)node(d->unit, passes))) == NULL) return 0;
            World(worn, &at);
            Mul(&at, &unroot, &d->via[i][v]);
            if (!Sound(&d->via[i][v])) return 0;
            d->vias[i] = v + 1;
        }
        d->looses[i] = 0;
        snprintf(name, sizeof name, "loose_%s", it->pieces[i].name);
        const uint32_t waits = JointId(mod, name);
        if (it->suit_clamp > 0.0f && has(d->unit, waits))
        {
            if ((worn = world(d->unit, (int)node(d->unit, waits))) == NULL) return 0;
            World(worn, &at);
            Mul(&at, &unroot, &d->loose[i]);
            if (!Sound(&d->loose[i])) return 0;
            d->looses[i] = 1;
        }
    }
    for (int k = 0; k < it->drags_n; k++)
    {
        const uint32_t id = JointId(mod, it->drags[k].joint);
        const float* l;
        d->drag[k] = -1;
        if (!has(d->unit, id)) { HF_API(mod)->log(mod, "%s: joint %s does NOT go along, the model has none", it->key, it->drags[k].joint); continue; }
        d->drag[k] = (int)node(d->unit, id);
        if ((l = local(d->unit, d->drag[k])) == NULL) return 0;
        Local(l, &d->drag_rest[k]);
    }
    if (it->suit_wraps || it->suit_paths) return d->bound = 1;
    /* each piece opens from the nearest one that unfolds before it */
    for (int i = 0; i < it->pieces_n; i++)
    {
        float near = 1e9f;
        d->up[i] = -1;
        for (int k = 0; d->node[i] >= 0 && k < it->pieces_n; k++)
        {
            if (d->node[k] < 0 || it->pieces[k].order >= it->pieces[i].order) continue;
            const float far = hypotf(hypotf(d->bind[k].t[0] - d->bind[i].t[0], d->bind[k].t[1] - d->bind[i].t[1]), d->bind[k].t[2] - d->bind[i].t[2]);
            if (far < near) near = far, d->up[i] = k;
        }
    }
    return d->bound = 1;
}

/* A piece's way from where it is stowed, past up to two places, to where it is worn: s from 0 to 1. fold is in the world; the
 * others are in the bind pose, and moved carries the bind pose onto the piece's bone. What is blended is the change to the piece
 * as built in its worn place: its joint goes straight from place to place and turns the shortest way, so a joint put on a hinge
 * stays on it. Each leg eases in and out. `under` (2 x 12) is the same change, stowed and now, of the piece this one hangs on:
 * the way is then worked out against that piece and goes along with it. `own` (2 x 12) gets this piece's. */
int SuitPath(const float fold[12], const float moved[12], const float worn[12], const float* vias, int n, float s, float was[4], const float* under, float* own, const float* loose, float clamp, float out[12])
{
    static const float share[3][3] = {{1.0f}, {0.5f, 0.5f}, {0.42f, 0.30f, 0.28f}};
    Xf keys[4], unmoved, unworn, carried, place, a, b, m, stowed, parent[2], undo;
    float turn[4] = {0}, from[3], to[3];
    if (n < 0 || n > 2) return 0;
    memcpy(&carried, moved, sizeof carried); memcpy(&place, worn, sizeof place); memcpy(&a, fold, sizeof a);
    if (!Inverse(&carried, &unmoved) || !Inverse(&place, &unworn)) return 0;
    Mul(&a, &unmoved, &keys[0]);
    for (int i = 0; i < n; i++) memcpy(&keys[i + 1], vias + 12 * i, sizeof(Xf));
    keys[n + 1] = place;
    const float clamped = loose != NULL && s >= 1.0f ? fmaxf(0.0f, fminf(1.0f, clamp)) : 0.0f; /* only once it has arrived */
    if (loose != NULL) memcpy(&keys[n + 1], loose, sizeof(Xf));
    Mul(&unworn, &keys[0], &stowed);
    if (own != NULL) memcpy(own, &stowed, sizeof stowed);
    if (under != NULL)
    {
        memcpy(parent, under, sizeof parent);
        if (!Inverse(&parent[0], &undo)) return 0;
        Mul(&stowed, &undo, &stowed);
    }
    int leg = 0;
    while (leg < n && s > share[n][leg]) s -= share[n][leg++];
    float u = fmaxf(0.0f, fminf(1.0f, s / share[n][leg]));
    u = u * u * (3.0f - 2.0f * u);
    if (leg == 0) a = stowed; else Mul(&unworn, &keys[leg], &a);
    Mul(&unworn, &keys[leg + 1], &b);
    if (clamped > 0.0f)
    {
        a = b; leg = n + 1; /* the last leg: from the loose place home */
        Mul(&unworn, &place, &b);
        u = clamped * clamped * (3.0f - 2.0f * clamped);
    }
    if (!SuitBlend((const float*)&a, (const float*)&b, NULL, u, leg == 0 ? was : turn, (float*)&m)) return 0;
    for (int k = 0; k < 3; k++) /* the joint itself goes straight */
    {
        from[k] = place.t[0] * a.r[0][k] + place.t[1] * a.r[1][k] + place.t[2] * a.r[2][k] + a.t[k];
        to[k] = place.t[0] * b.r[0][k] + place.t[1] * b.r[1][k] + place.t[2] * b.r[2][k] + b.t[k];
        m.t[k] = from[k] + (to[k] - from[k]) * u - (place.t[0] * m.r[0][k] + place.t[1] * m.r[1][k] + place.t[2] * m.r[2][k]);
    }
    if (under != NULL) Mul(&m, &parent[1], &m);
    if (own != NULL) memcpy(own + 12, &m, sizeof m);
    Mul(&place, &m, &m);
    Mul(&m, &carried, &m);
    if (!Sound(&m)) return 0;
    memcpy(out, &m, sizeof m);
    return 1;
}

/* Turns v about the unit axis k. */
static void Turn(const float k[3], float c, float n, float v[3])
{
    const float dot = (k[0] * v[0] + k[1] * v[1] + k[2] * v[2]) * (1.0f - c);
    const float out[3] = {v[0] * c + (k[1] * v[2] - k[2] * v[1]) * n + k[0] * dot, v[1] * c + (k[2] * v[0] - k[0] * v[2]) * n + k[1] * dot,
                          v[2] * c + (k[0] * v[1] - k[1] * v[0]) * n + k[2] * dot};
    memcpy(v, out, sizeof out);
}

/* A piece opening out from under the one it comes from: it starts there, small and tipped up, slides round the body (never through
 * it) and lays itself down in its place. middle, up: the body's upright line. */
void SuitOpen(const float place[12], const float from[3], const float middle[3], const float up[3], float s, float out[12])
{
    Xf o;
    float h[2], r[2][3], far[2], at[2][3];
    memcpy(&o, place, sizeof o);
    memcpy(at[0], from, sizeof at[0]); memcpy(at[1], o.t, sizeof at[1]);
    for (int e = 0; e < 2; e++)
    {
        for (int i = 0; i < 3; i++) r[e][i] = at[e][i] - middle[i];
        h[e] = r[e][0] * up[0] + r[e][1] * up[1] + r[e][2] * up[2];
        for (int i = 0; i < 3; i++) r[e][i] -= h[e] * up[i];
        far[e] = sqrtf(r[e][0] * r[e][0] + r[e][1] * r[e][1] + r[e][2] * r[e][2]);
        for (int i = 0; i < 3 && far[e] > 1e-4f; i++) r[e][i] /= far[e];
    }
    float angle = 0.0f;
    if (far[0] > 0.03f && far[1] > 0.03f)
    {
        const float cross[3] = {r[0][1] * r[1][2] - r[0][2] * r[1][1], r[0][2] * r[1][0] - r[0][0] * r[1][2], r[0][0] * r[1][1] - r[0][1] * r[1][0]};
        angle = atan2f(cross[0] * up[0] + cross[1] * up[1] + cross[2] * up[2], r[0][0] * r[1][0] + r[0][1] * r[1][1] + r[0][2] * r[1][2]);
    }
    const float *side = far[1] > 1e-4f ? r[1] : r[0], left = (1.0f - s) * angle;
    float out_of[3] = {side[0], side[1], side[2]};
    Turn(up, cosf(left), -sinf(left), out_of);
    const float radius = far[0] + (far[1] - far[0]) * s + 0.14f * sinf(3.14159265f * s) * fabsf(angle) / 3.14159265f;
    const float size = 0.25f + 0.75f * s, tip = (1.0f - s) * 1.6f;
    float hinge[3] = {up[1] * out_of[2] - up[2] * out_of[1], up[2] * out_of[0] - up[0] * out_of[2], up[0] * out_of[1] - up[1] * out_of[0]};
    const float length = sqrtf(hinge[0] * hinge[0] + hinge[1] * hinge[1] + hinge[2] * hinge[2]);
    for (int i = 0; i < 3; i++)
    {
        Turn(up, cosf(left), -sinf(left), o.r[i]);
        if (length > 1e-4f) { const float k[3] = {hinge[0] / length, hinge[1] / length, hinge[2] / length}; Turn(k, cosf(tip), sinf(tip), o.r[i]); }
        for (int j = 0; j < 3; j++) o.r[i][j] *= size;
    }
    for (int i = 0; i < 3; i++) o.t[i] = middle[i] + (h[0] + (h[1] - h[0]) * s) * up[i] + radius * out_of[i];
    memcpy(out, &o, sizeof o);
}

/* Chest up and forward are unit vectors. side is -1 for a left limb, +1 for a right limb, 0 for the torso. */
void SuitWrap(const float fold[12], const float place[12], const float joint[3], const float up[3], const float forward[3], int side, float s, float out[12])
{
    const float slide = 0.55f, pi = 3.14159265f;
    if (s <= 0.0f) { memcpy(out, fold, sizeof(Xf)); return; }
    if (s >= 1.0f) { memcpy(out, place, sizeof(Xf)); return; }
    Xf pose;
    memcpy(&pose, place, sizeof pose);
    float offset[3], x = 0.0f, y = 0.0f;
    for (int i = 0; i < 3; i++)
    {
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        offset[i] = pose.t[i] - joint[i];
        x += offset[i] * (forward[j] * up[k] - forward[k] * up[j]);
        y += offset[i] * forward[i];
    }
    /* Undo the remaining swing. A front panel may need the longer arc to clear the other limb. */
    float arc = hypotf(x, y) > 1e-6f ? atan2f(x, -y) : 0.0f;
    if (y > 0.0f && side * arc < 0.0f) arc += side * 2.0f * pi;
    const float angle = -arc * fminf(1.0f, (1.0f - s) / (1.0f - slide));
    const float c = cosf(angle), n = sinf(angle);
    Turn(up, c, n, offset);
    for (int i = 0; i < 3; i++)
    {
        pose.t[i] = joint[i] + offset[i];
        Turn(up, c, n, pose.r[i]);
    }
    if (s >= slide) { memcpy(out, &pose, sizeof pose); return; }

    /* Bow the slide behind both endpoints. Use the slide fraction for the turn, but finish growing earlier. */
    float past[3], turn[4] = {0};
    for (int i = 0; i < 3; i++) past[i] = 0.5f * (fold[9 + i] + pose.t[i]) - 0.40f * forward[i];
    const float t = s / slide, grow = fminf(1.0f, s / 0.15f);
    if (!SuitBlend(fold, (const float*)&pose, past, t, turn, out)) { memcpy(out, fold, sizeof pose); return; }
    for (int i = 0; i < 9; i += 3)
    {
        const float a = hypotf(hypotf(fold[i], fold[i + 1]), fold[i + 2]);
        const float b = hypotf(hypotf(place[i], place[i + 1]), place[i + 2]);
        const float size = hypotf(hypotf(out[i], out[i + 1]), out[i + 2]);
        for (int j = i; j < i + 3; j++) out[j] *= (a + grow * (b - a)) / size;
    }
}

/* A pose as the game takes it: the axes, the place, and their lengths. */
static int Pose(const Xf* o, float size, float set[16])
{
    if (!Sound(o)) return 0;
    for (int r = 0; r < 3; r++)
    {
        const float n = sqrtf(o->r[r][0] * o->r[r][0] + o->r[r][1] * o->r[r][1] + o->r[r][2] * o->r[r][2]);
        if (!(n > 1e-6f)) return 0;
        for (int k = 0; k < 3; k++) set[3 * r + k] = o->r[r][k] / n;
        set[9 + r] = o->t[r]; set[12 + r] = n * size;
    }
    return 1;
}

/* A joint of the game's that goes along with a piece (a jetpack's nozzles): moved in the world as the piece has moved from stowed. */
static void Drag(HfFn_UnitWorldPose world, HfFn_UnitLocalPose local, HfFn_UnitSetLocalPose place, uint32_t unit, int node, const Xf* rest, const Xf* from, const Xf* to)
{
    const float *l = local(unit, node), *w;
    Xf now, at, parent, unparent, change, out;
    float set[16] = {0};
    if (l == NULL) return;
    Local(l, &now);
    if ((w = world(unit, node)) == NULL) return;
    World(w, &at);
    if (!Inverse(&now, &now) || !Inverse(from, &change)) return;
    Mul(&now, &at, &parent);
    if (!Inverse(&parent, &unparent)) return;
    Mul(&change, to, &change);
    Mul(rest, &parent, &out);
    Mul(&out, &change, &out);
    Mul(&out, &unparent, &out);
    if (Pose(&out, 1.0f, set)) place(unit, node, set);
}

static void Draw(HfMod* mod, Slot* s, Drawn* d)
{
    const uint32_t entity = s->entity;
    if (entity == 0) { d->entity = 0; return; }
    if (d->entity != entity) { memset(d, 0, sizeof *d); d->entity = entity; d->clock = g_clock; }
    const Item* it = s->item;
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UpdateUnit update = hf_fn_UpdateUnit(mod);
    HfFn_MainWorld main_world = hf_fn_MainWorld(mod);
    const uint32_t unit = s->unit, now = g_clock;
    if (!find || !world || !local || !place || !has || !node || !update || !main_world || unit == 0 || find(unit) == NULL) return;
    void* const all = main_world();
    if (all == NULL) return;
    if (d->unit != unit) { d->unit = unit; d->bound = d->tries = 0; }
    if (!d->bound && !Bind(mod, d, it)) return;
    const float dt = fminf(0.1f, (float)(now - d->clock) * 1e-6f);
    d->clock = now;

    /* the bones, if someone wears it */
    Xf root, unroot, moved[BONES], joints[BONES];
    int ok[BONES] = {0}, live = 0;
    const float* p = world(unit, 0);
    if (p == NULL) return;
    World(p, &root);
    if (!Inverse(&root, &unroot)) return;
    const uint32_t body = s->body;
    if (body != 0 && find(body) != NULL)
        for (int b = 0; b < BONES; b++)
        {
            Xf bone;
            if (d->body != body) d->bone[b] = -1;
            if (d->bone[b] < 0 && has(body, kBones[b].id)) d->bone[b] = (int)node(body, kBones[b].id);
            if (d->bone[b] < 0 || (p = world(body, d->bone[b])) == NULL) continue;
            World(p, &bone);
            Mul(&kBones[b].unbind, &bone, &moved[b]);
            ok[b] = Sound(&moved[b]);
            live += ok[b];
            if (it->suit_wraps && ok[b])
            {
                joints[b] = bone;
                Mul(&bone, &unroot, &d->last_bone[b]);
                d->saved[b] = 1;
            }
        }
    if (it->suit_wraps)
        for (int b = 0; b < BONES; b++)
            if (!ok[b] && d->saved[b])
            {
                Mul(&d->last_bone[b], &root, &joints[b]);
                Mul(&kBones[b].unbind, &joints[b], &moved[b]);
                ok[b] = Sound(&moved[b]);
            }
    d->body = body;
    const int worn = s->worn && live > 0;
    if (worn != d->worn) { d->worn = worn; d->since = 0.0f; d->still = 0; }
    else d->since += dt;
    if (d->still > 2) return; /* folded away */

    float eye[3], dir[3], sum = 0.0f;
    const int looks = s->local && worn && ViewLook(mod, eye, dir);
    const float all_time = worn ? it->suit_on : it->suit_off, each = all_time * (worn ? 0.3f : 0.45f);
    const int most = LastOrder(it);
    /* where every piece belongs now */
    Xf place_of[MAX_PIECES];
    int known[MAX_PIECES] = {0};
    for (int i = 0; i < it->pieces_n; i++)
    {
        const int bone = it->pieces[i].bone;
        if (d->node[i] < 0) continue;
        if (ok[bone]) { Mul(&d->bind[i], &moved[bone], &place_of[i]); Mul(&place_of[i], &unroot, &d->last[i]); d->have[i] = known[i] = 1; }
        else if (d->have[i]) { Mul(&d->last[i], &root, &place_of[i]); known[i] = 1; }
    }
    if (it->suit_clamp > 0.0f) /* the last of the suit's time on; taken off, the first of it */
    {
        const float takes = it->suit_clamp * (worn ? 1.0f : it->suit_off / it->suit_on);
        int waiting = 1; /* not before every piece with a loose place has come to it, whatever its times */
        for (int i = 0; i < it->pieces_n; i++) if (d->looses[i] && d->blend[i] < 1.0f) waiting = 0;
        if (!worn || (d->since > it->suit_on - it->suit_clamp && (waiting || d->clamp > 0.0f))) d->clamp = fmaxf(0.0f, fminf(1.0f, d->clamp + (worn ? dt : -dt) / takes));
    }
    float middle[3] = {root.t[0], root.t[1], root.t[2]}, axis[3] = {0.0f, 0.0f, 1.0f};
    if (ok[CHEST]) for (int k = 0; k < 3; k++) axis[k] = moved[CHEST].r[2][k];
    const float tall = sqrtf(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    for (int k = 0; k < 3 && tall > 1e-6f; k++) axis[k] /= tall;
    float forward[3] = {0, 1, 0};
    if (it->suit_wraps && ok[CHEST])
    {
        const float* f = moved[CHEST].r[1];
        const float length = hypotf(hypotf(f[0], f[1]), f[2]);
        if (length > 1e-6f) for (int k = 0; k < 3; k++) forward[k] = f[k] / length;
    }
    if (ok[CHEST]) for (int k = 0; k < 3; k++) middle[k] = -0.029f * moved[CHEST].r[1][k] + 1.344f * moved[CHEST].r[2][k] + moved[CHEST].t[k];
    for (int i = 0; i < it->pieces_n; i++)
    {
        const Piece* piece = &it->pieces[i];
        const float part = most > 0 ? (float)piece->order / (float)most : 0.0f;
        float begin = (all_time - each) * (worn ? part : 1.0f - part), takes = each;
        if (piece->lasts > 0.0f) /* times of its own; taken off it goes the other way round, in the time the suit takes */
        {
            const float pace = worn ? 1.0f : it->suit_off / it->suit_on;
            begin = (worn ? piece->at : it->suit_on - piece->at - piece->lasts) * pace;
            takes = piece->lasts * pace;
        }
        if (d->blend[i] <= 0.0f) memset(d->turn[i], 0, sizeof d->turn[i]);
        if (d->since > begin && (worn || !d->looses[i] || d->clamp <= 0.0f)) d->blend[i] = fmaxf(0.0f, fminf(1.0f, d->blend[i] + (worn ? dt : -dt) / takes));
        sum += d->blend[i];
        if (d->node[i] < 0) continue;
        Xf parent, unparent, stands, folded, target, out;
        const float *here = local(unit, d->from[i]), *there;
        if (here == NULL) continue;
        Local(here, &stands);
        if ((there = world(unit, d->from[i])) == NULL) continue;
        World(there, &parent);
        if (!Inverse(&stands, &stands)) continue;
        Mul(&stands, &parent, &parent);
        if (!Inverse(&parent, &unparent)) continue;
        Mul(&d->fold[i], &parent, &folded);
        float blend = d->blend[i], size = 1.0f;
        if (known[i]) target = place_of[i];
        else { target = folded; blend = 0.0f; }
        blend = blend * blend * (3.0f - 2.0f * blend);
        const int up = d->up[i];
        if (it->suit_paths && known[i] && ok[piece->bone])
        {
            const float* under = piece->on ? (const float*)d->own[piece->on - 1] : NULL;
            if (!SuitPath((const float*)&folded, (const float*)&moved[piece->bone], (const float*)&d->bind[i], (const float*)d->via[i], d->vias[i], d->blend[i], d->turn[i], under, (float*)d->own[i], d->looses[i] ? (const float*)&d->loose[i] : NULL, d->clamp, (float*)&out)) out = folded;
        }
        else if (blend >= 1.0f) out = target;
        else if (it->suit_wraps)
        {
            const char hand = kBones[piece->bone].name[0];
            const int side = hand == 'l' ? -1 : hand == 'r' ? 1 : 0;
            const float* joint = side && ok[piece->bone] ? joints[piece->bone].t : middle;
            SuitWrap((const float*)&folded, (const float*)&target, joint, axis, forward, side, blend, (float*)&out);
        }
        else if (up >= 0 && known[i] && known[up])
        {
            if (blend > 0.0f) SuitOpen((const float*)&target, place_of[up].t, middle, axis, blend, (float*)&out);
            else if (worn) { out = folded; size = GONE; } /* not out yet */
            else out = folded;
        }
        else if (!SuitBlend((const float*)&folded, (const float*)&target, NULL, blend, d->turn[i], (float*)&out)) out = folded;
        if (looks && hypotf(hypotf(out.t[0] - eye[0], out.t[1] - eye[1]), out.t[2] - eye[2]) < NEAR_EYE) size = GONE;
        for (int k = 0; k < it->drags_n; k++)
            if (it->drags[k].piece == i && d->drag[k] >= 0) Drag(world, local, place, unit, d->drag[k], &d->drag_rest[k], &folded, &out);
        Mul(&out, &unparent, &out);
        float set[16] = {0};
        const int good = Pose(&out, size, set);
        if (good) place(unit, d->node[i], set);
    }
    float parts = (float)it->pieces_n;
    if (it->suit_clamp > 0.0f) { sum += d->clamp; parts += 1.0f; } /* not closed before the plates are pulled home */
    s->closed = it->pieces_n > 0 ? sum / parts : 0.0f;
    d->still = !worn && sum == 0.0f ? d->still + 1 : 0;
    update(all, find(unit));
}
static void Reached(HfMod* mod, Slot* s);
void SuitsDraw(HfMod* mod) { for (int i = 0; i < SUITS; i++) { Draw(mod, &g_slots[i], &g_drawn[i]); Reached(mod, &g_slots[i]); } }

/* ---- the game's side */
static Slot* SlotOf(uint32_t pack) { for (int i = 0; i < SUITS && pack != 0; i++) if (g_slots[i].entity == pack) return &g_slots[i]; return NULL; }
float SuitClosed(uint32_t pack) { const Slot* s = SlotOf(pack); return s != NULL ? s->closed : 0.0f; }
uint32_t SuitWearer(uint32_t pack, uint32_t* unit)
{
    const Slot* s = SlotOf(pack);
    if (s == NULL || !s->worn) return 0;
    if (unit != NULL) *unit = s->body;
    return s->wearer;
}

static uint32_t Wearer(HfMod* mod, const Track* t)
{
    HfFoundEntity found[8];
    float at[3];
    if (g_body != 0 && WornBy(mod, g_body) == t->entity) return g_body;
    if (!Facing(mod, t->unit, at, NULL)) return 0;
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_FRIENDLY, .centre = {at[0], at[1], at[2]}, .radius = 4.0f, .resource = HELLDIVER};
    const uint32_t n = HF_API(mod)->find_entities(mod, &q, found, 8);
    for (uint32_t i = 0; i < n && i < 8; i++) if (found[i].entity != g_body && found[i].health > 0 && WornBy(mod, found[i].entity) == t->entity) return found[i].entity;
    return 0;
}
/* The sound a weapon of the game makes when it is drawn or put away. */
static void Clank(HfMod* mod, const Slot* s, int away)
{
    const HfField field[2] = {HF_FIELD(Equipment, switch_wield_audio_event), HF_FIELD(Equipment, switch_holster_audio_event)};
    HfLiveValue v;
    if (s->item->suit_sound == 0 || !HF_API(mod)->get_live(mod, s->item->suit_sound, &field[away], &v) || v.now.type != HF_TYPE_U32 || !(v.now.number >= 1)) return;
    UnitSound(mod, s->unit, (uint32_t)v.now.number);
}

/* Keep the handle we hid even when the pack changes hands. */
/* Where the game keeps what a Helldiver wears (AvatarManager, game.dll+0x3326D20; the layout as in HellForge's own example
 * Match Your Colors, 0BSD, build 25480438): a descriptor per avatar at +0x110 (+8 its entity), and per avatar a record with
 * three rows of ten units: armor, undergarment, accessories; slot 0 the helmet, 1 the cape. */
#define AV_DESCRIPTORS 0x110
#define AV_RECORDS 0x546A70
#define AV_RECORD 440
#define AV_UNITS 220
int SuitPieceUnits(HfMod* mod, uint32_t entity, uint32_t out[SUIT_PIECES])
{
    const HfApi* hf = HF_API(mod);
    if (entity == 0 || hf->size < offsetof(HfApi, global) + sizeof(void*) || !hf->global || !hf->read) return 0;
    const uintptr_t manager = (uintptr_t)hf_global_AvatarManager(mod);
    if (manager == 0) return 0;
    for (int i = 0; i < 8; i++)
    {
        uintptr_t descriptor = 0;
        uint32_t who = 0, units[3][10];
        int n = 0;
        if (hf->read(manager + AV_DESCRIPTORS + 8 * (uintptr_t)i, &descriptor, sizeof descriptor) != 0 || descriptor == 0) continue;
        if (hf->read(descriptor + 8, &who, 4) != 0 || who != entity) continue;
        if (hf->read(manager + AV_RECORDS + (uintptr_t)AV_RECORD * i + AV_UNITS, units, sizeof units) != 0) return 0;
        for (int row = 0; row < 3; row += 2) /* the undergarment stays: the bare hands are in it */
            for (int k = 0; k < 10; k++)
                if (k != 1 && units[row][k] != 0 && units[row][k] != 0xFFFFFFFFu) out[n++] = units[row][k];
        return n;
    }
    return 0;
}

static void ShowPieces(Slot* s)
{
    if (!s->stripped_n) return;
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(s->mod);
    HfFn_UnitSetUnitVisibility show = hf_fn_UnitSetUnitVisibility(s->mod);
    for (int i = 0; i < s->stripped_n; i++) if (find && show && find(s->stripped[i]) != NULL) show(s->stripped[i], 1, 1);
    s->stripped_n = 0;
}

static void HidePieces(HfMod* mod, Slot* s)
{
    s->mod = mod;
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_UnitSetUnitVisibility show = hf_fn_UnitSetUnitVisibility(mod);
    uint32_t units[SUIT_PIECES];
    int n = SuitPieceUnits(mod, s->wearer, units), hid = 0;
    if (!find || !show) return;
    if (s->stripped_n && (n != s->stripped_n || memcmp(units, s->stripped, (size_t)n * 4))) ShowPieces(s); /* changed clothes */
    for (int i = 0; i < n; i++) if (find(units[i]) != NULL) { show(units[i], 0, 1); s->stripped[i] = units[i]; hid++; } else s->stripped[i] = 0;
    if (!s->stripped_n && !s->said_pieces) { s->said_pieces = 1; HF_API(mod)->log(mod, "%s: hid %d pieces of what %u wears", s->item->key, hid, s->wearer); }
    s->stripped_n = n;
}

static void ShowBody(Slot* s)
{
    ShowPieces(s);
    if (!s->hidden) return;
    HfMod* mod = s->mod;
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_UnitSetUnitVisibility show = hf_fn_UnitSetUnitVisibility(mod);
    const int found = find && show && find(s->hidden) != NULL;
    if (found) show(s->hidden, 1, 1);
    HF_API(mod)->log(mod, "%s: body %u %s", s->item->key, s->hidden, found ? "shown" : "no longer found");
    s->hidden = 0;
}

static void BodyVisibility(HfMod* mod, Slot* s, float dt)
{
    const uint32_t body = s->body;
    if (s->hidden && s->hidden != body) ShowBody(s);
    if (!s->worn || !(s->closed >= 1.0f) || (s->local && s->wearer != g_body))
    {
        ShowBody(s);
        s->refused = 0;
        return;
    }
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_UnitSetUnitVisibility show = hf_fn_UnitSetUnitVisibility(mod);
    if (!find || !show || !s->unit || !find(s->unit) || !body || !find(body))
    {
        if (!s->hidden && !s->refused) HF_API(mod)->log(mod, "%s: cannot hide body %u, check pack %u, body and visibility functions", s->item->key, body, s->unit);
        ShowBody(s);
        s->refused = 1;
        return;
    }
    s->refused = 0;
    if (!s->hidden || (s->strip_clock -= dt) <= 0.0f) { HidePieces(mod, s); s->strip_clock = 0.2f; } /* the game may show them again soon */
    if (s->hidden && (s->hide_clock -= dt) > 0.0f) return;
    show(body, 0, 1);
    if (!s->hidden) HF_API(mod)->log(mod, "%s: body %u hidden", s->item->key, body);
    s->mod = mod;
    s->hidden = body;
    s->hide_clock = 1.0f; /* the game may show it again */
}

int SuitReachStep(SuitReach* r, const float local[15], const float world[16], const float way[3], float d, float to[3])
{
    const int kept = r->on && fabsf(local[9] - r->wrote[0]) < 1e-5f && fabsf(local[10] - r->wrote[1]) < 1e-5f && fabsf(local[11] - r->wrote[2]) < 1e-5f;
    if (!kept) memcpy(r->base, local + 9, sizeof r->base);
    float in[3]; /* the way in the joint's own frame, then in its parent's */
    for (int m = 0; m < 3; m++) in[m] = world[4 * m] * way[0] + world[4 * m + 1] * way[1] + world[4 * m + 2] * way[2];
    for (int i = 0; i < 3; i++) to[i] = r->wrote[i] = r->base[i] + d * (local[i] * in[0] + local[3 + i] * in[1] + local[6 + i] * in[2]);
    r->on = 1;
    return kept;
}

int SuitReachBack(SuitReach* r, const float local[15], float to[3])
{
    const int ours = r->on && fabsf(local[9] - r->wrote[0]) < 1e-5f && fabsf(local[10] - r->wrote[1]) < 1e-5f && fabsf(local[11] - r->wrote[2]) < 1e-5f;
    if (ours) memcpy(to, r->base, sizeof r->base);
    r->on = 0;
    return ours;
}

static const char* const kShoulders[2] = {"l_shoulder", "r_shoulder"};

/* Put the shoulders we moved back, on whichever body we moved them. */
static void Unreach(HfMod* mod, Slot* s)
{
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    HfFn_UnitSetLocalPosition move = hf_fn_UnitSetLocalPosition(mod);
    const uint32_t body = s->reached;
    s->reached = 0;
    for (int i = 0; i < 2; i++)
    {
        float to[3];
        if (s->reach[i].on && body && find && has && node && local && move && find(body) != NULL && has(body, JointId(mod, kShoulders[i])))
        {
            const int n = (int)node(body, JointId(mod, kShoulders[i]));
            const float* l = local(body, n);
            if (l != NULL && SuitReachBack(&s->reach[i], l, to)) move(body, n, to);
        }
        s->reach[i].on = 0;
    }
}

/* suit_reach: while the suit is closed, this player's arms stand a little further forward, so a held gun clears the chest. Both
 * shoulders move alike, so the hand on the gun stays on it. Whether the game's animation leaves it there is logged once. */
static void Reach(HfMod* mod, Slot* s)
{
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    HfFn_UnitWorldPose world = hf_fn_UnitWorldPose(mod);
    HfFn_UnitSetLocalPosition move = hf_fn_UnitSetLocalPosition(mod);
    if (!find || !has || !node || !local || !world || !move) return;
    const uint32_t body = s->body;
    const float* root = s->worn && s->local && s->wearer == g_body && s->closed >= 1.0f && body && find(body) != NULL ? world(body, 0) : NULL;
    const float flat = root ? hypotf(root[4], root[5]) : 0.0f;
    if (flat < 0.5f || (s->reached && s->reached != body)) Unreach(mod, s); /* off, lying flat, or another body */
    if (flat < 0.5f) return;
    const float way[3] = {root[4] / flat, root[5] / flat, 0.0f};
    int moved = 0;
    for (int i = 0; i < 2; i++)
    {
        const uint32_t id = JointId(mod, kShoulders[i]);
        if (!has(body, id)) continue;
        const int n = (int)node(body, id);
        const float *l = local(body, n), *w = world(body, n);
        if (l == NULL || w == NULL) continue;
        float to[3];
        SuitReachStep(&s->reach[i], l, w, way, s->item->suit_reach, to);
        move(body, n, to);
        moved = 1;
    }
    s->mod = mod;
    if (moved) s->reached = body;
}

/* The game's animation poses the arms afresh each frame, so they are moved right after it, before the world works out where the
 * arms, and the gun in the hand, are. */
void SuitsAnimated(HfMod* mod)
{
    for (int i = 0; i < SUITS; i++) { Slot* s = &g_slots[i]; if (s->entity && s->item->suit_reach > 0.0f) Reach(mod, s); }
}

/* Whether that is still so when the frame is drawn is logged once. */
static void Reached(HfMod* mod, Slot* s)
{
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    if (s->entity == 0 || s->reached == 0 || s->reach_ticks > 200 || !find || !node || !local || find(s->reached) == NULL) return;
    int kept = 1;
    for (int i = 0; i < 2; i++)
    {
        const float* l = local(s->reached, (int)node(s->reached, JointId(mod, kShoulders[i])));
        kept &= l != NULL && fabsf(l[9] - s->reach[i].wrote[0]) < 1e-5f && fabsf(l[10] - s->reach[i].wrote[1]) < 1e-5f && fabsf(l[11] - s->reach[i].wrote[2]) < 1e-5f;
    }
    s->reach_kept += kept;
    if (++s->reach_ticks == 200) { s->reach_ticks = 201; HF_API(mod)->log(mod, "%s: arms held forward, still so when drawn on %d of 200", s->item->key, s->reach_kept); }
}

static void (*g_animate)(void* world, float dt);
static HfMod* g_animating;
static void Animate(void* world, float dt) { g_animate(world, dt); SuitsAnimated(g_animating); }
void SuitsAdd(const HfApi* hf, HfMod* mod)
{
    g_animating = mod;
    if (hf_hook_WorldUpdateAnimations(mod, Animate, &g_animate, 0) != 0) hf->log(mod, "suit: arms are NOT held clear of the chest: %s", hf->last_log(mod));
}

void SuitsTick(HfMod* mod, float dt)
{
    static float clock;
    g_clock += (uint32_t)(dt * 1e6f);
    const int look = (clock += dt) >= LOOK_EVERY;
    if (look) clock = 0.0f;
    for (int i = 0; i < SUITS; i++)
    {
        Slot* s = &g_slots[i];
        if (s->entity == 0) continue;
        const Track* t = TrackOf(s->entity);
        if (t == NULL || t->item != s->item || (s->item->suit_hides && !t->unit)) { Unreach(mod, s); ShowBody(s); s->entity = 0; continue; }
        const int open = s->closed <= 0.0f, shut = s->closed >= 1.0f;
        if (s->said == 0 && s->worn && !open) { s->said = 1; Clank(mod, s, 0); HF_API(mod)->log(mod, "%s: closes around %u%s", t->item->key, s->wearer, s->local ? ", you" : ""); }
        else if (s->said == 1 && shut) { s->said = 2; Clank(mod, s, 1); HF_API(mod)->log(mod, "%s: closed", t->item->key); }
        else if (s->said != 0 && !s->worn) { s->said = 0; Clank(mod, s, 0); HF_API(mod)->log(mod, "%s: folds back", t->item->key); }
    }
    for (int i = 0; look && i < MAX_TRACKS; i++)
    {
        const Track* t = &g_tracks[i];
        if (t->entity == 0 || t->unit == 0 || t->item->pieces_n == 0) continue;
        Slot* s = SlotOf(t->entity);
        const uint32_t who = Wearer(mod, t);
        uint32_t unit = 0;
        if (who != 0) TypeOf(mod, who, &unit);
        if (s == NULL)
        {
            if (who == 0) continue; /* it stands as it was made: folded */
            for (int k = 0; k < SUITS && s == NULL; k++) if (g_slots[k].entity == 0) s = &g_slots[k];
            if (s == NULL) continue;
            s->item = t->item; s->closed = 0.0f; s->said = s->refused = s->said_pieces = 0; s->reached = 0; s->reach_ticks = s->reach_kept = 0; s->reach[0].on = s->reach[1].on = 0;
        }
        s->unit = t->unit; s->body = who != 0 ? unit : 0; s->local = who != 0 && who == g_body; s->wearer = who;
        s->worn = who != 0 && unit != 0;
        s->entity = t->entity;
    }
    for (int i = 0; i < SUITS; i++)
    {
        Slot* s = &g_slots[i];
        if (s->entity && s->item->suit_hides) BodyVisibility(mod, s, dt);
    }
}
void SuitsClear(void)
{
    for (int i = 0; i < SUITS; i++)
    {
        if (g_slots[i].reached) Unreach(g_slots[i].mod, &g_slots[i]);
        ShowBody(&g_slots[i]);
        g_slots[i].entity = 0;
    }
}
/* Where a bone is in the bind pose, for the tests. */
void SuitBind(int bone, float world[16]);
void SuitBind(int bone, float world[16])
{
    Xf x;
    if (!Inverse(&kBones[bone].unbind, &x)) return;
    for (int i = 0; i < 4; i++) { for (int j = 0; j < 3; j++) world[4 * i + j] = i < 3 ? x.r[i][j] : x.t[j]; world[4 * i + 3] = i == 3 ? 1.0f : 0.0f; }
}
