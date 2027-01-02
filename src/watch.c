/* A gun on a vehicle that finds, follows and fires at enemies by itself. Every machine turns the joints; the host's fires.
 * The idea, the bursts and the check for teammates in the line of fire come from Backtalk by Cookie-oven (CookiesJar). */
#include "works.h"
#include "heavy.h"

#define LOOK_EVERY 0.1f
#define TURN 2.6f        /* the most it turns, radians a second */
#define TURN_WORN 7.0f   /* light, and its wearer turns under it */
#define FOLD 1.0f
#define LEVEL_PITCH 0.8f /* a levelling gun goes no further: past these it cuts into its own arm and fork */
#define LEVEL_ROLL 0.35f
#define ARM_LEAN 0.9f    /* a gun arm makes up for this much lean either way */
#define ARM_TURN 0.8f    /* and neither of its joints turns further than this from where the model has it */
#define ARM_SPEED 2.5f   /* radians a second: a little behind the body, as a machine is */
#define ARM_REACH 0.07f  /* metres it leans toward its target */
#define FLAT 0.54f       /* its wearer's chest this level with their hips: they dive or lie (the cosine of the torso's lean) */
#define SETTLE 0.6f      /* seconds it stays folded after its wearer comes down */
#define HOT 1.0f         /* and, on a wearer lying flat, out after it last had something to shoot */
#define BEHIND 0.2f     /* radians: what it holds level to is never further than this from its wearer's torso */
#define HIPS 0x9B115563u
#define CHEST 0x37EF0820u
#define ON_TARGET 0.055f /* it fires within about 3 degrees */
#define SEEN 48
#define TRIES 12
#define BONES 64
#define LOAD_TRIES 30 /* half a second apart */
#define DOWN 1.35f       /* a worn gun that is put away: its barrel down, and so far down into the pack */
#define SUNK 0.26f
#define RAISE 2.0f       /* a second */
#define HIDDEN 0.001f    /* as small as this a part is not seen */
#define QUIET 3.0f       /* seconds with nothing to shoot before a worn gun starts looking about */
#define STOW 12.0f       /* seconds without a target before a jointed arm folds away */
#define GLANCE 0.7f      /* how far to each side it then looks, radians */
#define HEAD 0x8C5570C9u
#define HEAD_GAP 0.19f   /* its wearer's helmet this close to the line of fire holds it */
#define NEAR 4.0f        /* its own crew is closer than this */
#define GAP 1.0f         /* a teammate this close to the line of fire holds it */
#define PAST 8.0f
#define LEAD 1.0f / 700.0f

static float Toward(float is, float want, float step) { return want > is + step ? is + step : want < is - step ? is - step : want; }
static float Limit(float v, float low, float high) { return v < low ? low : v > high ? high : v; }

/* `rest` turned about its own right (axis 0), forward (1) or up (2), rows of a local pose. */
void WatchTurn(const float rest[16], int axis, float angle, float out[16])
{
    const float c = cosf(angle), s = sinf(angle);
    const int a = axis == 0 ? 1 : 0, b = axis == 2 ? 1 : 2;
    memcpy(out, rest, 15 * sizeof(float));
    for (int k = 0; k < 3; k++)
    {
        out[a * 3 + k] = c * rest[a * 3 + k] + s * rest[b * 3 + k];
        out[b * 3 + k] = -s * rest[a * 3 + k] + c * rest[b * 3 + k];
    }
}

static float Along(const float row[3], const float to[3]) { return row[0] * to[0] + row[1] * to[1] + row[2] * to[2]; }

void WatchLevel(const float world[16], const float top[3], float* up, float* roll)
{
    *up = atan2f(-Along(world + 4, top), Along(world + 8, top));
    *roll = -asinf(Limit(Along(world, top), -1.0f, 1.0f));
}

void WatchArm(const float u[2], const float v[2], float lean, const float more[2], float turn[2])
{
    /* the goal, in the leaning frame of the arm */
    const float y = u[0] + v[0] + more[0], z = u[1] + v[1] + more[1], c = cosf(lean), s = sinf(lean);
    const float to[2] = {c * y + s * z, -s * y + c * z};
    const float one = hypotf(u[0], u[1]), two = hypotf(v[0], v[1]);
    turn[0] = turn[1] = 0.0f;
    if (!(one > 0.01f) || !(two > 0.01f)) return;
    const float far = Limit(hypotf(to[0], to[1]), fabsf(one - two) + 0.005f, one + two - 0.005f);
    const float rest = atan2f(u[0] * v[1] - u[1] * v[0], u[0] * v[0] + u[1] * v[1]); /* the elbow's bend, and which way */
    const float bend = copysignf(acosf(Limit((far * far - one * one - two * two) / (2.0f * one * two), -1.0f, 1.0f)), rest);
    turn[1] = bend - rest;
    const float end[2] = {u[0] + cosf(turn[1]) * v[0] - sinf(turn[1]) * v[1], u[1] + sinf(turn[1]) * v[0] + cosf(turn[1]) * v[1]};
    turn[0] = atan2f(to[1], to[0]) - atan2f(end[1], end[0]);
    turn[0] = atan2f(sinf(turn[0]), cosf(turn[0]));
}

/* How far a joint (its place in the world, 4x4) is from looking at a point: to its left, or up. */
float WatchOff(const float world[16], int axis, const float at[3])
{
    float in[3];
    for (int r = 0; r < 3; r++)
    {
        in[r] = 0.0f;
        for (int k = 0; k < 3; k++) in[r] += (at[k] - world[12 + k]) * world[4 * r + k];
    }
    return axis == 2 ? atan2f(-in[0], in[1]) : atan2f(in[2], sqrtf(in[0] * in[0] + in[1] * in[1]));
}

/* Someone stands in or close to the line, up to a little behind the target. */
int WatchRisk(const float from[3], const float dir[3], float length, const float who[3])
{
    for (int i = 0; i < 4; i++)
    {
        const float p[3] = {who[0] - from[0], who[1] - from[1], who[2] + 0.1f + 0.55f * (float)i - from[2]};
        const float s = p[0] * dir[0] + p[1] * dir[1] + p[2] * dir[2];
        float d = 0.0f;
        if (s < 0.0f || s > length + PAST) continue;
        for (int k = 0; k < 3; k++) d += (p[k] - dir[k] * s) * (p[k] - dir[k] * s);
        const float gap = GAP + 0.012f * s;
        if (d < gap * gap) return 1;
    }
    return 0;
}

/* The joint as built, then the key's move, both in its parent's own space (rows of rotation, position, size). Twelve zeros: hidden. */
static int Moved(const float rest[15], const float m[12], float out[15])
{
    float all = 0.0f;
    for (int i = 0; i < 12; i++) all += fabsf(m[i]);
    if (all == 0.0f) return 0;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) out[3 * i + j] = rest[3 * i] * m[4 * j] + rest[3 * i + 1] * m[4 * j + 1] + rest[3 * i + 2] * m[4 * j + 2] + (i == 3 ? m[4 * j + 3] : 0.0f);
    memcpy(out + 12, rest + 12, 3 * sizeof(float));
    return 1;
}

/* A reload's moving parts, `at` seconds into it; 0 outside one, which is every joint's first key. */
static void Parts(Track* t, float at, HfFn_UnitSetLocalPose place)
{
    const Item* it = t->item;
    for (int i = 0; i < it->reload_joints_n; i++)
    {
        if (t->aim.reload_node[i] < 0) continue;
        const ReloadKey *was = NULL, *next = NULL;
        for (int k = 0; k < it->reload_keys_n; k++) /* a joint's keys are in the order of their times */
        {
            const ReloadKey* key = &it->reload_keys[k];
            if (key->joint != i) continue;
            if (was == NULL || key->at <= at) was = key;
            else { next = key; break; }
        }
        if (was == NULL) continue;
        const float* rest = t->aim.reload_rest[i];
        float from[15], to[15], out[16] = {0};
        const int shown = Moved(rest, was->m, from);
        if (!shown) { memcpy(from, rest, sizeof from); from[12] = from[13] = from[14] = HIDDEN; }
        memcpy(out, from, sizeof from);
        if (shown && next != NULL && at > was->at && Moved(rest, next->m, to))
        {
            float s = (at - was->at) / (next->at - was->at), a[12], b[12], turn[4] = {0}, mixed[12];
            s = s * s * (3.0f - 2.0f * s);
            memcpy(a, from, sizeof a); memcpy(b, to, sizeof b);
            if (SuitBlend(a, b, NULL, s, turn, mixed)) memcpy(out, mixed, sizeof mixed);
        }
        place(t->unit, t->aim.reload_node[i], out);
    }
    if (t->aim.reload_node[RELOAD_JOINTS] >= 0)
    {
        float out[16] = {0};
        memcpy(out, t->aim.reload_rest[RELOAD_JOINTS], 15 * sizeof(float));
        if (at > 0.0f && at >= it->reload_hide_from && at < it->reload_hide_to) out[12] = out[13] = out[14] = HIDDEN;
        place(t->unit, t->aim.reload_node[RELOAD_JOINTS], out);
    }
}

static int Bind(HfMod* mod, Track* t, const Watch* w)
{
    HfFn_UnitHasNode has = hf_fn_UnitHasNode(mod);
    HfFn_UnitNode node = hf_fn_UnitNode(mod);
    HfFn_UnitLocalPose local = hf_fn_UnitLocalPose(mod);
    const char* const names[3] = {w->yaw, w->pitch, w->muzzle};
    if (!has || !node || !local) return 0;
    t->aim.unit = t->unit; t->aim.ok = 0;
    for (int i = 0; i < 3; i++)
    {
        const uint32_t id = JointId(mod, names[i]);
        const float* p;
        if (!has(t->unit, id)) { if (!t->item->watch_logged++) HF_API(mod)->log(mod, "%s: its own gun does NOT work, the model has no joint %s", t->item->key, names[i]); return 0; }
        t->aim.node[i] = (int)node(t->unit, id);
        if (i == 2) break;
        if ((p = local(t->unit, t->aim.node[i])) == NULL) { t->aim.unit = 0; return 0; }
        memcpy(t->aim.rest[i], p, 15 * sizeof(float)); t->aim.rest[i][15] = 0.0f;
    }
    for (int i = 0; i < w->folds_n; i++)
    {
        const uint32_t id = JointId(mod, w->folds[i].joint);
        const float* p;
        t->aim.fold_node[i] = -1;
        if (!has(t->unit, id)) { HF_API(mod)->log(mod, "%s: the model has no joint %s to fold", t->item->key, w->folds[i].joint); continue; }
        if ((p = local(t->unit, (int)node(t->unit, id))) == NULL) { t->aim.unit = 0; return 0; }
        t->aim.fold_node[i] = (int)node(t->unit, id);
        if (t->aim.fold_node[i] == t->aim.node[0] || (t->aim.fold_node[i] == t->aim.node[1] && strcmp(w->folds[i].joint, w->pitch))) t->aim.fold_node[i] = -1; /* it would undo the aim */
        memcpy(t->aim.fold_rest[i], p, 15 * sizeof(float)); t->aim.fold_rest[i][15] = 0.0f;
    }
    for (int i = 0; i <= RELOAD_JOINTS; i++)
    {
        const Item* it = t->item;
        const char* name = i < it->reload_joints_n ? it->reload_joints[i] : i == RELOAD_JOINTS ? it->reload_hidden : "";
        const float* p;
        t->aim.reload_node[i] = -1;
        if (name[0] == 0) continue;
        if (!has(t->unit, JointId(mod, name))) { HF_API(mod)->log(mod, "%s: the reload does NOT move %s, the model has no such joint", t->item->key, name); continue; }
        if ((p = local(t->unit, (int)node(t->unit, JointId(mod, name)))) == NULL) { t->aim.unit = 0; return 0; }
        t->aim.reload_node[i] = (int)node(t->unit, JointId(mod, name));
        memcpy(t->aim.reload_rest[i], p, 15 * sizeof(float));
    }
    if (!t->item->watch_logged++) HF_API(mod)->log(mod, "%s: its own gun is on watch", t->item->key);
    t->aim.angle[0] = t->aim.angle[1] = t->aim.roll = 0.0f;
    return t->aim.ok = 1;
}

static int Smaller(const void* a, const void* b) { const float x = *(const float*)a, y = *(const float*)b; return (x > y) - (x < y); }

static int Heavy(uint64_t kind)
{
    size_t lo = 0, hi = sizeof k_heavy / sizeof k_heavy[0];
    while (lo < hi) { const size_t mid = (lo + hi) / 2; if (k_heavy[mid] < kind) lo = mid + 1; else hi = mid; }
    return lo < sizeof k_heavy / sizeof k_heavy[0] && k_heavy[lo] == kind;
}

/* The middle of a body's upper part, from where its skeleton's joints are now: a soldier's chest, the cabin of a walker and not the air
 * between its legs. After BtMiddle in Backtalk, which takes the middle of them all. 0 without a skeleton. */
int WatchBody(HfMod* mod, uint32_t unit, float at[3])
{
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitNumSceneGraphItems count = hf_fn_UnitNumSceneGraphItems(mod);
    HfFn_UnitWorldPose pose = hf_fn_UnitWorldPose(mod);
    float in[BONES][3], line[BONES], root[3];
    int n = 0, m = 0;
    if (unit == 0 || !alive || !count || !pose || alive(unit) == NULL) return 0;
    const uint32_t joints = count(unit);
    const float* p = joints >= 5 && joints < 20000 ? pose(unit, 0) : NULL;
    if (p == NULL) return 0;
    memcpy(root, p + 12, sizeof root);
    for (uint32_t i = 1, step = (joints + BONES - 2) / BONES; i < joints && n < BONES; i += step ? step : 1)
    {
        float d = 0.0f;
        if ((p = pose(unit, (int32_t)i)) == NULL) continue;
        for (int k = 0; k < 3; k++) d += (p[12 + k] - root[k]) * (p[12 + k] - root[k]);
        if (!(d > 0.0004f && d < 400.0f)) continue; /* a helper on the root, or nowhere near */
        memcpy(in[n++], p + 12, sizeof in[0]);
    }
    if (n < 4) return 0;
    for (int i = 0; i < n; i++) line[i] = in[i][2];
    qsort(line, (size_t)n, sizeof line[0], Smaller);
    const float middle = line[n / 2], high = root[2] + 0.8f * (line[n * 9 / 10] - root[2]);
    for (int k = 0; k < 2; k++)
    {
        m = 0;
        for (int i = 0; i < n; i++) if (in[i][2] >= middle) line[m++] = in[i][k];
        qsort(line, (size_t)m, sizeof line[0], Smaller);
        at[k] = line[m / 2];
    }
    at[2] = fmaxf(middle, high);
    return isfinite(at[0]) && isfinite(at[1]) && isfinite(at[2]);
}

static void AimAt(HfMod* mod, const HfFoundEntity* e, float at[3])
{
    if (WatchBody(mod, e->unit, at)) return;
    memcpy(at, e->position, 12); at[2] += e->max_health > 1200 ? 2.4f : 0.9f;
}

/* The nearest enemy it can turn to, see and hurt. It keeps the one it has until another is less than half as far. */
static void Seek(HfMod* mod, Track* t, const Watch* w, const float world[16])
{
    const HfApi* hf = HF_API(mod);
    HfFoundEntity found[SEEN];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE, .centre = {world[12], world[13], world[14]}, .radius = w->range};
    const uint32_t n = hf->find_entities(mod, &q, found, SEEN), had = t->aim.target;
    float at[3], now[3] = {0}, far = 1e9f;
    int best = -1, tried = 0;
    for (uint32_t i = 0; i < n && i < SEEN; i++) if (found[i].entity == had) far = found[i].distance;
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (uint32_t i = 0; i < n && i < SEEN && best < 0 && tried < TRIES; i++)
        {
            /* first the one it has and whatever is much closer, then the rest */
            if (found[i].health <= 0 || (pass == 0) != (found[i].entity == had || found[i].distance < 0.5f * far)) continue;
            if (w->worn && Heavy(found[i].resource)) continue;
            AimAt(mod, &found[i], at);
            if (fabsf(t->aim.angle[0] + WatchOff(world, 2, at)) > w->arc && w->arc < 3.1f) continue;
            tried++;
            if (!SightBlocked(mod, world + 12, at)) { best = (int)i; memcpy(now, at, sizeof now); }
        }
    if (best < 0) { t->aim.target = 0; return; }
    const HfFoundEntity* e = &found[best];
    for (int k = 0; k < 3; k++)
    {
        /* how fast its root moves: the joints also sway */
        const float speed = had == e->entity ? Limit((e->position[k] - t->aim.root[k]) / fmaxf(t->aim.age, LOOK_EVERY), -20.0f, 20.0f) : 0.0f;
        t->aim.speed[k] = had == e->entity ? 0.6f * t->aim.speed[k] + 0.4f * speed : 0.0f;
        t->aim.root[k] = e->position[k];
        t->aim.at[k] = now[k];
    }
    if (w->worn && had != e->entity && t->item->watch_logged < 25 && t->item->watch_logged++)
        hf->log(mod, "%s: aims at %016llx, %d health, %.0f m away, %.1f m above its feet", t->item->key, (unsigned long long)e->resource, (int)e->health, (double)e->distance, (double)(now[2] - e->position[2]));
    t->aim.target = e->entity; t->aim.age = 0.0f;
}

static int Held(HfMod* mod, const Track* t, const float from[3], const float dir[3], float length)
{
    uint32_t unit = 0;
    const uint32_t wearer = t->item->watch.worn ? SuitWearer(t->entity, &unit) : 0;
    float head[3];
    if (wearer != 0 && JointAt(mod, unit, HEAD, head))
    {
        float s = 0.0f, d = 0.0f;
        head[2] += 0.12f;
        for (int k = 0; k < 3; k++) s += (head[k] - from[k]) * dir[k];
        for (int k = 0; k < 3; k++) d += (head[k] - from[k] - dir[k] * s) * (head[k] - from[k] - dir[k] * s);
        if (s > 0.0f && d < HEAD_GAP * HEAD_GAP) return 1;
    }
    HfFoundEntity found[SEEN];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_FRIENDLY, .centre = {from[0], from[1], from[2]}, .radius = length + PAST};
    const uint32_t n = HF_API(mod)->find_entities(mod, &q, found, SEEN);
    for (uint32_t i = 0; i < n && i < SEEN; i++)
        if (found[i].entity != t->entity && (wearer != 0 ? found[i].entity != wearer : !(found[i].distance < NEAR)) && WatchRisk(from, dir, length, found[i].position)) return 1;
    return 0;
}

/* Someone rides it: this player, or another one as the host sees them. */
static int Crewed(HfMod* mod, const Track* t, const float at[3])
{
    HfFoundEntity found[8];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_FRIENDLY, .centre = {at[0], at[1], at[2]}, .radius = 14.0f, .resource = HELLDIVER};
    if (Aboard(mod, t->entity)) return 1;
    const uint32_t n = HF_API(mod)->find_entities(mod, &q, found, 8);
    for (uint32_t i = 0; i < n && i < 8; i++) if (Seated(mod, found[i].entity, t->entity)) return 1;
    return 0;
}

/* A gun on a suit can be up while the suit is closed and its wearer is on the ground, standing, crouched or prone, and not in a
 * vehicle. Its own joints say nothing of the wearer's stance: folded away, they are tipped far over. */
static int Up(HfMod* mod, const Track* t)
{
    Body b;
    const uint32_t wearer = SuitWearer(t->entity, NULL);
    if (wearer == 0 || SuitClosed(t->entity) < 1.0f) return 0;
    if (BodyOf(mod, wearer, &b) && b.record[0x0D] != 0) return 0;
    if (wearer == g_body) for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].aboard) return 0;
    return 1;
}

/* Which way its wearer's torso points, from hips to chest. 0 without one. */
static int Torso(HfMod* mod, const Track* t, float way[3])
{
    uint32_t unit = 0;
    float hips[3], chest[3], length;
    if (SuitWearer(t->entity, &unit) == 0 || !JointAt(mod, unit, HIPS, hips) || !JointAt(mod, unit, CHEST, chest)) return 0;
    for (int k = 0; k < 3; k++) way[k] = chest[k] - hips[k];
    length = sqrtf(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
    if (!(length > 0.05f)) return 0;
    for (int k = 0; k < 3; k++) way[k] /= length;
    return 1;
}

static int Flat(HfMod* mod, const Track* t)
{
    float way[3];
    return Torso(mod, t, way) && way[2] < FLAT;
}

/* What a worn gun holds level to: its wearer's torso, smoothed so that steps don't shake it, and never far behind it, or a
 * leap would swing the gun into their body. */
static void Steady(HfMod* mod, Track* t, float dt)
{
    float way[3] = {0.0f, 0.0f, 1.0f}, gap = 0.0f, length = 0.0f;
    if (t->item->watch.worn) Torso(mod, t, way);
    const int fresh = !(Along(t->aim.body, t->aim.body) > 0.25f);
    for (int k = 0; k < 3; k++)
    {
        if (!fresh) t->aim.body[k] += (way[k] - t->aim.body[k]) * fminf(1.0f, 6.0f * dt);
        else t->aim.body[k] = way[k];
        gap += (t->aim.body[k] - way[k]) * (t->aim.body[k] - way[k]);
    }
    gap = sqrtf(gap);
    for (int k = 0; k < 3; k++)
    {
        if (gap > BEHIND) t->aim.body[k] = way[k] + (t->aim.body[k] - way[k]) * (BEHIND / gap);
        length += t->aim.body[k] * t->aim.body[k];
    }
    length = sqrtf(length);
    for (int k = 0; k < 3; k++) t->aim.body[k] /= fmaxf(length, 0.01f);
}

static void One(HfMod* mod, Track* t, float dt)
{
    const Watch* w = &t->item->watch;
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitWorldPose pose = hf_fn_UnitWorldPose(mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(mod);
    float world[16], muzzle[16], lead[3], to[16], want[2] = {0.0f, 0.0f}, off = 9.0f;
    const float* p;
    if (!alive || !pose || !place || alive(t->unit) == NULL) return;
    if (t->aim.unit != t->unit && !Bind(mod, t, w)) return;
    if (!t->aim.ok || (p = pose(t->unit, t->aim.node[0])) == NULL) return;
    memcpy(world, p, sizeof world);
    const int look = (t->aim.look += dt) >= LOOK_EVERY;
    if (look) t->aim.crewed = !w->driver || Crewed(mod, t, world + 12);
    const int up = !w->worn || Up(mod, t);
    const int folds = w->worn && w->folds_n > 0;
    const float raised = Limit(t->aim.out + dt * RAISE, 0.0f, 1.0f);
    Steady(mod, t, dt);
    /* A diving or prone wearer has it folded away until there is something to shoot, and a landing one until they have settled. */
    const int flat = folds && up && Flat(mod, t);
    t->aim.settle = !up ? SETTLE : fmaxf(0.0f, t->aim.settle - dt);
    t->aim.hot = t->aim.target != 0 ? HOT : fmaxf(0.0f, t->aim.hot - dt);
    const int down = folds && (t->aim.settle > 0.0f || (flat && t->aim.hot <= 0.0f));
    /* Keep searching through an idle fold and the rise that follows a sighting. */
    const int searching = !w->worn || raised >= 1.0f || flat || (folds && (t->aim.quiet >= STOW || t->aim.target != 0));
    /* A magazine: after `mag` shots the gun folds to its ammo on the pack, just as it lies when the suit is put on, waits there
     * `dock` seconds and comes back up. */
    if (t->aim.reload > 0.0f) t->aim.reload += dt;
    else if (folds && w->mag && t->aim.out >= 1.0f && t->aim.spent - t->aim.loaded >= w->mag && t->aim.spent < w->ammo) t->aim.reload = dt;
    if (t->aim.reload >= 1.0f / RAISE + w->dock) { t->aim.reload = 0.0f; t->aim.loaded = t->aim.spent; }
    const int reloading = t->aim.reload > 0.0f;
    if (w->worn) Parts(t, t->aim.reload, place);
    const int awake = !reloading && up && searching && t->aim.loading < LOAD_TRIES && t->aim.spent < w->ammo && !(w->driver && !t->aim.crewed) && !(w->dug && !t->dug);
    if (look)
    {
        t->aim.look = 0.0f;
        if (awake) Seek(mod, t, w, world);
    }
    if (!awake) t->aim.target = 0;
    t->aim.quiet = awake && t->aim.target == 0 && w->worn ? t->aim.quiet + dt : 0.0f;
    const int idle = folds && t->aim.quiet >= STOW;
    /* The world poses still reflect the previous tick's folds. */
    const int ready = !folds || t->aim.out >= 1.0f;
    if (w->worn) t->aim.out = up && !idle && !reloading && !down ? raised : fmaxf(0.0f, t->aim.out - dt * RAISE);
    /* Put away, it lies straight: what it searches from and rises at is its rest, not where it last looked. */
    if (folds && t->aim.out <= 0.0f) t->aim.angle[0] = t->aim.angle[1] = t->aim.roll = 0.0f;
    if (t->aim.target != 0) t->aim.age += dt;
    if (ready && t->aim.target != 0)
    {
        const float away = sqrtf((t->aim.at[0] - world[12]) * (t->aim.at[0] - world[12]) + (t->aim.at[1] - world[13]) * (t->aim.at[1] - world[13]));
        for (int k = 0; k < 3; k++) lead[k] = t->aim.at[k] + t->aim.speed[k] * (t->aim.age + away * LEAD);
        const float side = WatchOff(world, 2, lead);
        want[0] = t->aim.angle[0] + side;
        if (w->arc < 3.1f) want[0] = Limit(want[0], -w->arc, w->arc);
        if ((p = pose(t->unit, t->aim.node[1])) == NULL) return;
        const float up = WatchOff(p, 0, lead);
        want[1] = Limit(t->aim.angle[1] + up, w->worn ? -0.6f : -0.4f, 1.2f);
        off = fmaxf(fabsf(side), fabsf(up));
    }
    else while (fabsf(t->aim.angle[0]) > 3.1416f) t->aim.angle[0] -= t->aim.angle[0] > 0.0f ? 6.2832f : -6.2832f;
    /* A worn gun with nothing to do looks about: one side, then the other, slowly. */
    if (!idle && !down && t->aim.quiet > QUIET) want[0] = fminf(GLANCE, w->arc) * sinf((t->aim.quiet - QUIET) * 0.8f);
    /* A gun on a jointed arm, out and with nothing to shoot, keeps level with its wearer's own body, like a stabilised camera. */
    float roll = 0.0f;
    if (folds && t->aim.target == 0 && !idle && t->aim.out >= 1.0f && (p = pose(t->unit, t->aim.node[1])) != NULL)
    {
        float up_by, roll_by;
        WatchLevel(p, t->aim.body, &up_by, &roll_by);
        want[1] = Limit(t->aim.angle[1] + up_by, -LEVEL_PITCH, LEVEL_PITCH);
        roll = Limit(t->aim.roll + roll_by, -LEVEL_ROLL, LEVEL_ROLL);
    }
    t->aim.roll = Toward(t->aim.roll, roll, TURN * dt);
    /* Folding and unfolding ease in and out, and folded it is just as the model's folds have it, wherever it was aiming. */
    const float open = folds ? t->aim.out * t->aim.out * (3.0f - 2.0f * t->aim.out) : t->aim.out;
    const int still = !w->worn && t->aim.target == 0 && t->aim.angle[0] == 0.0f && t->aim.angle[1] == 0.0f;
    for (int i = 0; i < 2; i++)
    {
        t->aim.angle[i] = Toward(t->aim.angle[i], want[i], (idle || t->aim.target != 0 ? w->worn ? TURN_WORN : TURN : FOLD) * dt);
        if (still) continue;
        to[15] = 0.0f;
        /* a gun on a jointed arm is put away by its folds, any other by dipping into the pack */
        float away = w->worn && i == 1 && w->folds_n == 0 ? -DOWN : 0.0f;
        for (int k = 0; k < w->folds_n; k++) if (i == 1 && !strcmp(w->folds[k].joint, w->pitch)) away = w->folds[k].angle;
        WatchTurn(t->aim.rest[i], i == 0 ? 2 : 0, t->aim.angle[i] * (folds ? open : 1.0f) + away * (1.0f - open), to);
        if (i == 1 && t->aim.roll != 0.0f)
        {
            float rolled[16];
            WatchTurn(to, 1, t->aim.roll * open, rolled); memcpy(to, rolled, 15 * sizeof(float));
        }
        if (w->worn && w->folds_n == 0 && i == 0) for (int k = 0; k < 3; k++) to[9 + k] -= SUNK * (1.0f - t->aim.out) * t->aim.rest[0][6 + k];
        place(t->unit, t->aim.node[i], to);
        t->moved = 1;
    }
    /* A gun on a two-joint arm (its first two folds but the gun's own): the arm too holds it where it was, upright, however its
     * wearer leans, and reaches a little toward what it shoots at. */
    int link[2] = {-1, -1};
    for (int i = 0, n = 0; i < w->folds_n && n < 2; i++) if (t->aim.fold_node[i] >= 0 && strcmp(w->folds[i].joint, w->pitch)) link[n++] = i;
    float turn[2] = {0.0f, 0.0f};
    if (folds && link[1] >= 0 && !idle && t->aim.out >= 1.0f && (p = pose(t->unit, t->aim.fold_node[link[0]])) != NULL)
    {
        const float *upper = t->aim.fold_rest[link[1]], *gun = t->aim.rest[0];
        const float u[2] = {upper[10], upper[11]};
        const float v[2] = {gun[9] * upper[1] + gun[10] * upper[4] + gun[11] * upper[7], gun[9] * upper[2] + gun[10] * upper[5] + gun[11] * upper[8]};
        const float lean = Limit(atan2f(Along(p + 4, t->aim.body), Along(p + 8, t->aim.body)) - t->aim.arm[0], -ARM_LEAN, ARM_LEAN);
        const float reach = t->aim.target != 0 ? ARM_REACH : 0.0f, more[2] = {reach * cosf(t->aim.angle[0]), reach * sinf(t->aim.angle[1])};
        WatchArm(u, v, lean, more, turn);
    }
    for (int i = 0; i < 2; i++) t->aim.arm[i] = Toward(t->aim.arm[i], Limit(turn[i], -ARM_TURN, ARM_TURN), ARM_SPEED * dt);
    for (int i = 0; i < w->folds_n; i++)
    {
        if (t->aim.fold_node[i] < 0 || !strcmp(w->folds[i].joint, w->pitch)) continue;
        to[15] = 0.0f;
        const float arm = i == link[0] ? t->aim.arm[0] : i == link[1] ? t->aim.arm[1] : 0.0f;
        WatchTurn(t->aim.fold_rest[i], 0, w->folds[i].angle * (1.0f - open) + arm * open, to);
        place(t->unit, t->aim.fold_node[i], to);
        t->moved = 1;
    }
    if (w->worn && up && SuitWearer(t->entity, NULL) == g_body)
    {
        char text[40];
        snprintf(text, sizeof text, IsJoiner(mod) ? "SHOULDER GUN" : "SHOULDER GUN %d", w->ammo - t->aim.spent);
        HudKey(1, text, (float)(w->ammo - t->aim.spent) / (float)w->ammo, t->aim.spent < w->ammo);
    }
    t->aim.wait = fmaxf(0.0f, t->aim.wait - dt);
    if (!ready || t->aim.target == 0 || off > ON_TARGET || t->aim.wait > 0.0f || IsJoiner(mod) || (p = pose(t->unit, t->aim.node[2])) == NULL) return;
    memcpy(muzzle, p, sizeof muzzle);
    float dir[3], length = 0.0f;
    for (int k = 0; k < 3; k++) { dir[k] = lead[k] - muzzle[12 + k]; length += dir[k] * dir[k]; }
    length = sqrtf(length);
    if (!(length > 1.0f)) return;
    const float jitter = 0.008f * sinf((float)t->aim.spent * 12.9898f);
    for (int k = 0; k < 3; k++) dir[k] = dir[k] / length + jitter * muzzle[k];
    if (Held(mod, t, muzzle + 12, dir, length)) { t->aim.wait = 0.3f; return; }
    const int sent = HF_API(mod)->spawn_projectile(mod, (uint32_t)RefId(w->round), muzzle + 12, dir);
    if (sent == HF_ACT_WAITING)
    {
        t->aim.loading++;
        if (t->aim.loading == 1 || t->aim.loading == LOAD_TRIES)
            HF_API(mod)->log(mod, "%s: watch round loading, answer %d, try %d of %d", t->item->key, sent, t->aim.loading, LOAD_TRIES);
        t->aim.wait = 0.5f;
        return;
    }
    t->aim.loading = 0;
    if (sent <= 0) { HF_API(mod)->log(mod, "%s: watch shot refused, answer %d", t->item->key, sent); t->aim.wait = 0.5f; return; }
    t->aim.spent++;
    FlameCue(mod, t, WHEN_VOLLEY);
    if (t->item->motions_n > 0 || t->item->flames_n > 0) t->motion_shots++;
    t->aim.wait = t->aim.spent % w->burst == 0 ? w->pause : 60.0f / w->rate;
}

void WatchTick(HfMod* mod, float dt)
{
    for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].unit != 0 && g_tracks[i].item->watch.rate > 0.0f) One(mod, &g_tracks[i], dt);
}
