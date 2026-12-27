/* A gun on a vehicle that finds, follows and fires at enemies by itself. Every machine turns the joints; the host's fires.
 * The idea, the bursts and the check for teammates in the line of fire come from Backtalk by Cookie-oven (CookiesJar). */
#include "works.h"

#define LOOK_EVERY 0.25f
#define TURN 2.6f        /* the most it turns, radians a second */
#define FOLD 1.0f
#define ON_TARGET 0.055f /* it fires within about 3 degrees */
#define SEEN 24
#define LOAD_TRIES 30 /* half a second apart */
#define BURST 7
#define PAUSE 0.7f
#define NEAR 4.0f        /* its own crew is closer than this */
#define GAP 1.0f         /* a teammate this close to the line of fire holds it */
#define PAST 8.0f
#define LEAD 1.0f / 350.0f

static float Toward(float is, float want, float step) { return want > is + step ? is + step : want < is - step ? is - step : want; }
static float Limit(float v, float low, float high) { return v < low ? low : v > high ? high : v; }

/* `rest` turned about its own up (axis 2) or right (axis 0), rows of a local pose. */
void WatchTurn(const float rest[16], int axis, float angle, float out[16])
{
    const float c = cosf(angle), s = sinf(angle);
    const int a = axis == 2 ? 0 : 1, b = axis == 2 ? 1 : 2;
    memcpy(out, rest, 15 * sizeof(float));
    for (int k = 0; k < 3; k++)
    {
        out[a * 3 + k] = c * rest[a * 3 + k] + s * rest[b * 3 + k];
        out[b * 3 + k] = -s * rest[a * 3 + k] + c * rest[b * 3 + k];
    }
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
    if (!t->item->watch_logged++) HF_API(mod)->log(mod, "%s: its own gun is on watch", t->item->key);
    t->aim.angle[0] = t->aim.angle[1] = 0.0f;
    return t->aim.ok = 1;
}

/* The nearest enemy it can turn to and see. It keeps the one it has while that holds. */
static void Seek(HfMod* mod, Track* t, const Watch* w, const float world[16])
{
    const HfApi* hf = HF_API(mod);
    HfFoundEntity found[SEEN];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE, .centre = {world[12], world[13], world[14]}, .radius = w->range};
    const uint32_t n = hf->find_entities(mod, &q, found, SEEN), had = t->aim.target;
    int best = -1, tried = 0;
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (uint32_t i = 0; i < n && i < SEEN && best < 0 && tried < 6; i++)
        {
            float at[3];
            if (found[i].health <= 0 || (pass == 0) != (found[i].entity == had)) continue;
            memcpy(at, found[i].position, 12); at[2] += found[i].max_health > 1200 ? 2.4f : 0.9f;
            if (fabsf(t->aim.angle[0] + WatchOff(world, 2, at)) > w->arc && w->arc < 3.1f) continue;
            tried++;
            if (!SightBlocked(mod, world + 12, at)) best = (int)i;
        }
    if (best < 0) { t->aim.target = 0; return; }
    const HfFoundEntity* e = &found[best];
    for (int k = 0; k < 3; k++)
    {
        const float now = e->position[k] + (k == 2 ? e->max_health > 1200 ? 2.4f : 0.9f : 0.0f);
        t->aim.speed[k] = had == e->entity ? Limit((now - t->aim.at[k]) / LOOK_EVERY, -20.0f, 20.0f) : 0.0f;
        t->aim.at[k] = now;
    }
    t->aim.target = e->entity; t->aim.age = 0.0f;
}

static int Held(HfMod* mod, const Track* t, const float from[3], const float dir[3], float length)
{
    HfFoundEntity found[SEEN];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_FRIENDLY, .centre = {from[0], from[1], from[2]}, .radius = length + PAST};
    const uint32_t n = HF_API(mod)->find_entities(mod, &q, found, SEEN);
    for (uint32_t i = 0; i < n && i < SEEN; i++)
        if (found[i].entity != t->entity && !(found[i].distance < NEAR) && WatchRisk(from, dir, length, found[i].position)) return 1;
    return 0;
}

/* Someone rides it: this player, or another one as the host sees them. */
static int Crewed(HfMod* mod, const Track* t, const float at[3])
{
    HfFoundEntity found[8];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_FRIENDLY, .centre = {at[0], at[1], at[2]}, .radius = 14.0f, .resource = HELLDIVER};
    Body it, who;
    if (Aboard(mod, t->entity)) return 1;
    if (!BodyOf(mod, t->entity, &it)) return 0;
    const uint32_t n = HF_API(mod)->find_entities(mod, &q, found, 8);
    for (uint32_t i = 0; i < n && i < 8; i++) if (BodyOf(mod, found[i].entity, &who) && *(const uint32_t*)(who.record + 0x3C) == it.index) return 1;
    return 0;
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
    const int awake = t->aim.loading < LOAD_TRIES && t->aim.spent < w->ammo && !(w->driver && !t->aim.crewed) && !(w->dug && !t->dug);
    if (look)
    {
        t->aim.look = 0.0f;
        if (awake) Seek(mod, t, w, world);
        else t->aim.target = 0;
    }
    if (!awake) t->aim.target = 0;
    if (t->aim.target != 0)
    {
        const float away = sqrtf((t->aim.at[0] - world[12]) * (t->aim.at[0] - world[12]) + (t->aim.at[1] - world[13]) * (t->aim.at[1] - world[13]));
        t->aim.age += dt;
        for (int k = 0; k < 3; k++) lead[k] = t->aim.at[k] + t->aim.speed[k] * (t->aim.age + away * LEAD);
        const float side = WatchOff(world, 2, lead);
        want[0] = t->aim.angle[0] + side;
        if (w->arc < 3.1f) want[0] = Limit(want[0], -w->arc, w->arc);
        if ((p = pose(t->unit, t->aim.node[1])) == NULL) return;
        const float up = WatchOff(p, 0, lead);
        want[1] = Limit(t->aim.angle[1] + up, -0.4f, 1.2f);
        off = fmaxf(fabsf(side), fabsf(up));
    }
    else while (fabsf(t->aim.angle[0]) > 3.1416f) t->aim.angle[0] -= t->aim.angle[0] > 0.0f ? 6.2832f : -6.2832f;
    const int still = t->aim.target == 0 && t->aim.angle[0] == 0.0f && t->aim.angle[1] == 0.0f;
    for (int i = 0; i < 2; i++)
    {
        t->aim.angle[i] = Toward(t->aim.angle[i], want[i], (t->aim.target != 0 ? TURN : FOLD) * dt);
        if (still) continue;
        to[15] = 0.0f;
        WatchTurn(t->aim.rest[i], i == 0 ? 2 : 0, t->aim.angle[i], to);
        place(t->unit, t->aim.node[i], to);
        t->moved = 1;
    }
    t->aim.wait = fmaxf(0.0f, t->aim.wait - dt);
    if (t->aim.target == 0 || off > ON_TARGET || t->aim.wait > 0.0f || IsJoiner(mod) || (p = pose(t->unit, t->aim.node[2])) == NULL) return;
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
    if (t->item->motions_n > 0 || t->item->flames_n > 0) t->motion_shots++;
    t->aim.wait = t->aim.spent % BURST == 0 ? PAUSE : 60.0f / w->rate;
}

void WatchTick(HfMod* mod, float dt)
{
    for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].unit != 0 && g_tracks[i].item->watch.rate > 0.0f) One(mod, &g_tracks[i], dt);
}
