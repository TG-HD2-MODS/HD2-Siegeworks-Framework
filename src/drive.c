/* Keys of a vehicle's driver: digging in, and volleys that come down where a gun points or on what it has locked. */
#include "works.h"

#define LOOK_EVERY 0.25f
#define APART 0.15f  /* seconds between the strikes of one volley */
#define SEEN 32
#define CHECKS 12    /* sight checks a look */
#define FAR 400.0f
#define AHEAD 30.0f

/* 1 once for each time a key goes down. */
static int Pressed(HfMod* mod, int key, int* down)
{
    const int now = KeyDown(key), was = *down;
    *down = now;
    if (now && !was && MenuOpen(mod)) { HF_API(mod)->log(mod, "key %c: a menu is open", key); return 0; }
    return now && !was;
}

static void Stance(HfMod* mod, Track* t, float dt)
{
    const Item* it = t->item;
    if (t->mine || it->worn_sprint > 0.0f)
    {
        char text[80];
        const int worn = it->worn_sprint > 0.0f;
        Body body;
        const int hand = it->hand_stance;
        const int driver = hand ? g_held == t->entity && g_held_type == it->entity && BodyOf(mod,g_body,&body) && !body.record[0x0D] && t->hand_low != 2 : worn ? Worn(mod) == t->entity : Aboard(mod, t->entity), was = t->digs;
        if (!driver) { if (hand || worn) t->dig = 0; t->digs = 0; t->stance_down = 1; }
        else if (Pressed(mod, it->stance_key, &t->stance_down) && !t->flying) t->digs = !t->digs;
        if (hand && !t->digs) t->dig = 0;
        if (t->digs && !was) FlameCue(mod, t, WHEN_DIG);
        if (t->digs != was)
        {
            if (!worn && !hand) ArmsTell(mod, t, t->digs);
            HF_API(mod)->log(mod, "%s: %s", it->key, t->digs ? it->stance : "released");
        }
        snprintf(text, sizeof text, "[%c] %s", it->stance_key, t->digs ? (worn ? "UNBRACE" : "GET UP") : it->stance);
        if (driver) HudKey(0, text, t->digs ? t->dig : 1.0f - t->dig, 1);
    }
    t->dig = t->digs ? fminf(1.0f, t->dig + dt / it->stance_time) : fmaxf(0.0f, t->dig - dt / it->stance_time);
    t->dug = t->dig >= 1.0f;
}

/* Where the gun is and where it points. */
static int Barrel(HfMod* mod, const Track* t, float from[3], float dir[3])
{
    HfFn_UnitFromHandle alive = hf_fn_UnitFromHandle(mod);
    HfFn_UnitWorldPose pose = hf_fn_UnitWorldPose(mod);
    if (t->unit == 0 || !alive || !pose || alive(t->unit) == NULL) return 0;
    const float* p = pose(t->unit, t->fire_unit == t->unit && t->fire > 0 ? t->fire : 0);
    float length = 0.0f;
    if (p == NULL) return 0;
    for (int k = 0; k < 3; k++) { from[k] = p[12 + k]; dir[k] = p[4 + k]; length += dir[k] * dir[k]; }
    length = sqrtf(length);
    if (!(length > 0.01f)) return 0;
    for (int k = 0; k < 3; k++) dir[k] /= length;
    return 1;
}

/* The nearest enemies it points at and sees. */
static int Locks(HfMod* mod, const float from[3], const float dir[3], float cone, float range, int most, float out[][3])
{
    HfFoundEntity found[SEEN];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE, .centre = {from[0], from[1], from[2]}, .radius = range};
    const uint32_t all = HF_API(mod)->find_entities(mod, &q, found, SEEN);
    int n = 0, checks = 0;
    for (uint32_t i = 0; i < all && i < SEEN && n < most && checks < CHECKS; i++)
    {
        float at[3], away = 0.0f, ahead = 0.0f;
        if (found[i].health <= 0) continue;
        memcpy(at, found[i].position, 12); at[2] += 1.0f;
        for (int k = 0; k < 3; k++) { away += (at[k] - from[k]) * (at[k] - from[k]); ahead += (at[k] - from[k]) * dir[k]; }
        if (ahead < cosf(cone) * sqrtf(away)) continue;
        checks++;
        if (SightBlocked(mod, from, at)) continue;
        memcpy(out[n++], at, 12);
    }
    return n;
}

static void Fire(HfMod* mod, Track* t, float dt)
{
    if (t->volley_left <= 0 || (t->volley_next -= dt) > 0.0f) return;
    const float* at = t->locks[--t->volley_left];
    StrikeStart(mod, t->item->volley.strike.item, at, t->volley_way[0], t->volley_way[1]);
    t->volley_next = APART;
}

/* The SDK returns nearest first. A lone enemy does not earn a ring. */
static void GroupVolley(HfMod* mod, Track* t, float dt)
{
    const Volley* y = &t->item->volley;
    if (IsJoiner(mod) || t->volley_used >= y->charges || (t->volley_wait -= dt) > 0.0f) return;
    float at[3];
    t->volley_wait = LOOK_EVERY;
    if (!Facing(mod, t->unit, at, NULL)) return;
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE, .radius = y->range, .centre = {at[0], at[1], at[2]}};
    HfFoundEntity found[SEEN];
    uint32_t n = HF_API(mod)->find_entities(mod, &q, found, SEEN);
    if (n > SEEN) n = SEEN;
    for (uint32_t i = 0; i < n; i++) for (uint32_t j = i + 1; j < n; j++)
    {
        const float *a = found[i].position, *b = found[j].position;
        if (found[i].health <= 0 || found[j].health <= 0 || hypotf(hypotf(a[0]-b[0], a[1]-b[1]), a[2]-b[2]) > 12.0f) continue;
        for (int k = 0; k < 3; k++) at[k] = (a[k] + b[k]) * 0.5f;
        FlameCue(mod, t, WHEN_VOLLEY);
        StrikeStart(mod, y->strike.item, at, 0, 1);
        t->volley_wait = y->wait;
        t->volley_used++;
        HF_API(mod)->log(mod, "%s: ring on two of %u enemies at %.1f %.1f %.1f, %d left", t->item->key, n, (double)at[0], (double)at[1], (double)at[2], y->charges - t->volley_used);
        return;
    }
}

static void VolleyTick(HfMod* mod, Track* t, float dt)
{
    const Volley* y = &t->item->volley;
    const Track* v = TrackOf(t->carrier);
    float from[3], dir[3];
    char text[96];
    t->volley_wait = fmaxf(0.0f, t->volley_wait - dt);
    Fire(mod, t, dt); /* what was called comes, also when the driver gets out */
    const int hand = t->carrier == 0 && t->entity == g_held;
    if (!t->mine || !(hand || (v != NULL && Aboard(mod, v->entity))) || !((hand && ViewLook(mod, from, dir)) || Barrel(mod, t, from, dir))) { t->volley_down = 1; return; }
    const int left = y->charges - t->volley_used, up = y->dug && (v == NULL || !v->dug), ready = left > 0 && !up && t->volley_wait <= 0.0f && t->volley_left == 0;
    if (y->locks > 0 && t->volley_left == 0 && (t->volley_look += dt) >= LOOK_EVERY)
    {
        t->volley_look = 0.0f;
        t->locks_n = ready ? Locks(mod, from, dir, y->cone, y->range, y->locks, t->locks) : 0;
    }
    if (y->locks > 0) ViewMarks(ready ? t->locks_n : 0, t->locks);
    const int pressed = Pressed(mod, y->key, &t->volley_down);
    if (pressed && !ready) HF_API(mod)->log(mod, "%s: %s unavailable, %d charges, %.1f s left%s", t->item->key, y->name, left, (double)t->volley_wait, up ? ", dig in first" : "");
    if (pressed && ready)
    {
        int n = t->locks_n;
        if (y->locks == 0)
        {
            const float out[3] = {from[0] + dir[0] * 5.0f, from[1] + dir[1] * 5.0f, from[2] + dir[2] * 5.0f};
            const float hit = SightRay(mod, out, dir, FAR, t->locks[0]);
            n = hit > 4.0f ? 1 : Locks(mod, from, dir, 0.12f, FAR, 1, t->locks); /* the enemy it points at */
            if (n == 0) /* at the sky, or too near: the ground some way ahead */
            {
                const float flat = hypotf(dir[0], dir[1]), down[3] = {0.0f, 0.0f, -1.0f};
                const float high[3] = {from[0] + (flat > 0.05f ? dir[0] / flat : 0.0f) * AHEAD, from[1] + (flat > 0.05f ? dir[1] / flat : 1.0f) * AHEAD, from[2] + 20.0f};
                if (SightRay(mod, high, down, 120.0f, t->locks[0]) < 0.0f) { memcpy(t->locks[0], high, sizeof high); t->locks[0][2] = from[2] - 1.5f; }
                n = 1;
            }
        }
        if (n > 0)
        {
            const float flat = hypotf(dir[0], dir[1]);
            t->volley_way[0] = flat > 0.01f ? dir[0] / flat : 0.0f; t->volley_way[1] = flat > 0.01f ? dir[1] / flat : 1.0f;
            FlameCue(mod, t, WHEN_VOLLEY);
            t->volley_left = n; t->volley_next = 0.0f; t->locks_n = 0;
            t->volley_used++; t->volley_wait = y->wait;
        }
        HF_API(mod)->log(mod, "%s: %s, %d targets, %d left", t->item->key, y->name, n, y->charges - t->volley_used);
    }
    if (up) snprintf(text, sizeof text, "%s: DIG IN FIRST", y->name);
    else if (left <= 0) snprintf(text, sizeof text, "%s: EMPTY", y->name);
    else if (y->locks > 0) snprintf(text, sizeof text, "[%c] %s  %d LOCKED  x%d", y->key, y->name, t->locks_n, left);
    else snprintf(text, sizeof text, "[%c] %s  x%d", y->key, y->name, left);
    HudKey(1, text, left > 0 ? 1.0f - t->volley_wait / y->wait : 1.0f, ready);
}

void DriveTick(HfMod* mod, float dt)
{
    ViewMarks(0, NULL); /* the gun that drew them may have lost its driver */
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        Track* t = &g_tracks[i];
        if (t->entity == 0) continue;
        if (t->item->stance_key != 0) Stance(mod, t, dt);
        if (t->item->volley.key == 0) continue;
        if (t->item->volley.group) GroupVolley(mod, t, dt);
        else VolleyTick(mod, t, dt);
    }
}
