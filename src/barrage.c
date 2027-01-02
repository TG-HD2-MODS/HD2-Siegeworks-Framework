/* A gun that fires several of its own rounds by itself, each at a point of its own: a salvo that walks forward, a ring, one for each
 * enemy it has marked. Every shot leaves its muzzle, one after the other, and comes out of its magazine. */
#include "works.h"

#define LOOK_EVERY 0.25f
#define SEEN 32
#define CHECKS 12        /* sight checks a look */
#define FAR 400.0f
#define AHEAD 30.0f
#define LOOSE 7.0f       /* metres around where it points, for a gun that marks and has nothing marked */
#define MARK_RANGE 160.0f
#define AUTO_RANGE 110.0f
#define TOGETHER 12.0f   /* metres apart at most, for a gun without a gunner to think two enemies worth it */

int BarrageFires(HfMod* mod, const Track* t, uint32_t type)
{
    (void)mod;
    const Barrage* y = &t->item->barrage;
    return y->shots > 0 && type != 0 && (type == RefId(y->round) || type == RefId(t->item->dug_round) || type == ShotType(t->entity));
}

/* The nearest enemies it points at and sees. */
static int Marks(HfMod* mod, const float from[3], const float dir[3], float cone, float range, int most, float out[][3])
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

/* Where the gun points: on something solid, else the enemy next to that line, else the ground some way ahead. */
static void Pointed(HfMod* mod, const float from[3], const float dir[3], float at[1][3])
{
    const float out[3] = {from[0] + dir[0] * 5.0f, from[1] + dir[1] * 5.0f, from[2] + dir[2] * 5.0f};
    if (SightRay(mod, out, dir, FAR, at[0]) > 4.0f || Marks(mod, from, dir, 0.12f, FAR, 1, at) > 0) return;
    const float flat = hypotf(dir[0], dir[1]), down[3] = {0.0f, 0.0f, -1.0f};
    const float high[3] = {from[0] + (flat > 0.05f ? dir[0] / flat : 0.0f) * AHEAD, from[1] + (flat > 0.05f ? dir[1] / flat : 1.0f) * AHEAD, from[2] + 20.0f};
    if (SightRay(mod, high, down, 120.0f, at[0]) < 0.0f) { memcpy(at[0], high, sizeof high); at[0][2] = from[2] - 1.5f; }
}

/* The middle of the nearest two enemies that stand together. */
static int Pair(HfMod* mod, const float from[3], float at[3])
{
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE, .radius = AUTO_RANGE, .centre = {from[0], from[1], from[2]}};
    HfFoundEntity found[SEEN];
    uint32_t n = HF_API(mod)->find_entities(mod, &q, found, SEEN);
    if (n > SEEN) n = SEEN;
    for (uint32_t i = 0; i < n; i++) for (uint32_t j = i + 1; j < n; j++)
    {
        const float *a = found[i].position, *b = found[j].position;
        if (found[i].health <= 0 || found[j].health <= 0 || hypotf(hypotf(a[0] - b[0], a[1] - b[1]), a[2] - b[2]) > TOGETHER) continue;
        for (int k = 0; k < 3; k++) at[k] = (a[k] + b[k]) * 0.5f;
        return 1;
    }
    return 0;
}

/* The point of the shot it is at. */
static void Aimed(HfMod* mod, const Track* t, float at[3])
{
    const Barrage* y = &t->item->barrage;
    const int i = t->barrage_i;
    const float hx = t->barrage_way[0], hy = t->barrage_way[1];
    float along = 0.0f, side = 0.0f;
    const int loose = y->pattern == AT_MARKS && t->barrage_n == 0;
    memcpy(at, t->locks[y->pattern == AT_MARKS && !loose ? i % t->barrage_n : 0], 12);
    if (y->pattern == AT_SPOT || loose) { const float r = (loose ? LOOSE : y->size) * sqrtf((float)i / (float)y->shots), a = 2.4f * (float)i; along = r * cosf(a); side = r * sinf(a); }
    if (y->pattern == AT_WALK) along = y->size * (float)i;
    if (y->pattern == AT_ACROSS) side = y->size * ((float)i - 0.5f * (float)(y->shots - 1));
    if (y->pattern == AT_RING) { const float a = 6.2831853f * (float)i / (float)y->shots; along = y->size * cosf(a); side = y->size * sinf(a); }
    if (hypotf(along, side) < 1.0f) return;
    at[0] += hx * along + hy * side; at[1] += hy * along - hx * side;
    const float down[3] = {0.0f, 0.0f, -1.0f}, over[3] = {at[0], at[1], at[2] + 6.0f}; /* hills */
    float ground[3];
    if (SightRay(mod, over, down, 30.0f, ground) >= 0.0f) at[2] = ground[2];
}

/* One round out of its magazine, or a spare one where it is loaded shell by shell. 0: empty. */
static int Take(HfMod* mod, Track* t, int take)
{
    int32_t* mag = Magazine(mod, t->entity);
    HfField field = HF_FIELD(WeaponMagazine, capacity);
    HfLiveValue v;
    if (mag == NULL) return 0;
    const int single = HF_API(mod)->get_live(mod, t->item->entity, &field, &v) && v.now.number == 1.0;
    int32_t* from = mag[1] > 0 ? mag + 1 : single && mag[0] > 0 ? mag : NULL;
    if (from != NULL && take) { --*from; if (t->rounds >= 0) t->rounds = mag[1]; }
    return from != NULL;
}

/* 1 it left, 0 it has no way there, -1 it can't fire now. */
static int Shot(HfMod* mod, Track* t)
{
    const HfApi* hf = HF_API(mod);
    const Barrage* y = &t->item->barrage;
    const uint32_t type = RefId(y->round) != 0 ? (uint32_t)RefId(y->round) : ShotType(t->entity);
    const HfProjectileSettings* row = type != 0 ? (const HfProjectileSettings*)hf->projectile_row(type) : NULL;
    float from[3], dir[3], at[3], time;
    if (row == NULL || !GunMuzzle(mod, t, from, dir)) return -1;
    Aimed(mod, t, at);
    /* once from where the barrel is, and again once it has turned up to that */
    for (int turned = 0; turned < 2; turned++)
    {
        if (!ArcSolve(row, from, at, y->high, dir, &time) || !ArcClear(mod, from, dir, row->velocity, 9.81 * row->gravity, time)) return 0;
        if (turned || !y->high || !GunPitch(mod, t, dir)) break;
        if (!GunMuzzle(mod, t, from, dir)) return -1;
    }
    if (IsJoiner(mod))
    {
        ArcMsg m = {MSG_ARC, t->network, type, ++t->arc_seq | ARC_BARRAGE, {from[0], from[1], from[2]}, {dir[0], dir[1], dir[2]}, 0};
        if (hf->send(mod, HF_TO_HOST, &m, sizeof m) != 0) return -1;
    }
    else
    {
        const int sent = hf->spawn_projectile(mod, type, from, dir);
        if (sent == HF_ACT_WAITING) return -1;
        if (sent != HF_ACT_DONE && sent != HF_ACT_REQUESTED) { hf->log(mod, "%s: a shot was refused: %s", t->item->key, hf->last_log(mod)); return 0; }
    }
    Take(mod, t, 1);
    t->motion_shots++;
    if (t->item->heat.shots > 0.0f) t->heat_shots++;
    if (t->item->brace > 0.0f) t->brace = t->item->brace;
    FlameCue(mod, t, WHEN_VOLLEY);
    return 1;
}

static void End(HfMod* mod, Track* t, const char* why)
{
    HF_API(mod)->log(mod, "%s: %s over, %s", t->item->key, t->item->barrage.name, why);
    t->barrage_left = 0;
    GunPitch(mod, t, NULL);
}

static void Firing(HfMod* mod, Track* t, float dt)
{
    const Barrage* y = &t->item->barrage;
    t->barrage_next -= dt;
    if (t->barrage_flip && t->barrage_next <= y->every * 0.5f) { t->side = !t->side; t->barrage_flip = 0; } /* the other barrel of a pair, once the flash is gone */
    if (t->barrage_next > 0.0f) return;
    if (!Take(mod, t, 0)) { End(mod, t, "no rounds left"); return; }
    const int sent = Shot(mod, t);
    if (sent < 0)
    {
        if ((t->barrage_look += 0.1f) > 5.0f) End(mod, t, "its round did not load, or it has no muzzle");
        t->barrage_next = 0.1f;
        return;
    }
    if (sent == 0) HF_API(mod)->log(mod, "%s: shot %d has no way to its point", t->item->key, t->barrage_i + 1);
    t->barrage_i++;
    t->barrage_look = 0.0f;
    t->barrage_next = sent ? y->every : 0.0f;
    t->barrage_flip = sent && t->item->twin > 0.0f;
    t->custom_wait = fmaxf(t->custom_wait, y->every);
    if (--t->barrage_left == 0) End(mod, t, "all fired");
}

static void Start(HfMod* mod, Track* t, const float dir[3], int marks)
{
    const Barrage* y = &t->item->barrage;
    const float flat = hypotf(dir[0], dir[1]);
    t->barrage_way[0] = flat > 0.01f ? dir[0] / flat : 0.0f; t->barrage_way[1] = flat > 0.01f ? dir[1] / flat : 1.0f;
    t->barrage_n = marks; t->barrage_i = 0; t->barrage_left = y->shots;
    t->barrage_next = t->barrage_look = 0.0f; t->barrage_wait = y->wait; t->barrage_flip = 0; t->locks_n = 0;
    HF_API(mod)->log(mod, "%s: %s, %d shots, at %.1f %.1f %.1f", t->item->key, y->name, y->shots, (double)t->locks[0][0], (double)t->locks[0][1], (double)t->locks[0][2]);
}

static void One(HfMod* mod, Track* t, float dt)
{
    const Barrage* y = &t->item->barrage;
    const Track* v = TrackOf(t->carrier);
    float from[3], dir[3];
    char text[96];
    t->barrage_wait = fmaxf(0.0f, t->barrage_wait - dt);
    if (t->arm_off)
    {
        t->barrage_down = 1;
        t->locks_n = 0;
        if (t->barrage_left > 0) End(mod, t, "weapon lost");
        return;
    }
    if (y->key < 0) /* a sentry: the host has it fire */
    {
        if (IsJoiner(mod)) return;
        if (t->barrage_left > 0) { Firing(mod, t, dt); return; }
        if (t->barrage_wait > 0.0f || (t->barrage_look += dt) < LOOK_EVERY) return;
        t->barrage_look = 0.0f;
        if (Take(mod, t, 0) && GunMuzzle(mod, t, from, dir) && Pair(mod, from, t->locks[0])) Start(mod, t, dir, 1);
        return;
    }
    if (!t->mine || v == NULL || !Aboard(mod, v->entity) || !GunMuzzle(mod, t, from, dir))
    {
        t->barrage_down = 1;
        if (t->barrage_left > 0) End(mod, t, "nobody at the gun");
        return;
    }
    const int up = y->dug && !v->dug;
    if (t->barrage_left > 0 && up) End(mod, t, "it stood up");
    if (t->barrage_left > 0) Firing(mod, t, dt);
    const int loaded = Take(mod, t, 0), ready = loaded && !up && t->barrage_wait <= 0.0f && t->barrage_left == 0;
    if (y->pattern == AT_MARKS && t->barrage_left == 0 && (t->barrage_look += dt) >= LOOK_EVERY)
    {
        t->barrage_look = 0.0f;
        t->locks_n = ready ? Marks(mod, from, dir, y->size, MARK_RANGE, MAX_LOCKS, t->locks) : 0;
    }
    if (y->pattern == AT_MARKS) ViewMarks(ready ? t->locks_n : 0, t->locks);
    if (Pressed(mod, y->key, &t->barrage_down))
    {
        if (!ready)
            HF_API(mod)->log(mod, "%s: %s not now, %.1f s left%s%s", t->item->key, y->name, (double)t->barrage_wait, up ? ", dig in first" : "", loaded ? "" : ", no rounds");
        else
        {
            const int marks = y->pattern == AT_MARKS ? t->locks_n : 1;
            if (y->pattern != AT_MARKS || marks == 0) Pointed(mod, from, dir, t->locks);
            Start(mod, t, dir, marks);
        }
    }
    if (up) snprintf(text, sizeof text, "%s: DIG IN FIRST", y->name);
    else if (!loaded) snprintf(text, sizeof text, "%s: EMPTY", y->name);
    else if (y->pattern == AT_MARKS && ready && t->locks_n == 0) snprintf(text, sizeof text, "[%c] %s  WHERE YOU AIM", y->key, y->name);
    else if (y->pattern == AT_MARKS) snprintf(text, sizeof text, "[%c] %s  %d MARKED", y->key, y->name, t->locks_n);
    else snprintf(text, sizeof text, "[%c] %s", y->key, y->name);
    HudKey(1, text, 1.0f - t->barrage_wait / y->wait, ready);
}

void BarrageTick(HfMod* mod, float dt)
{
    ViewMarks(0, NULL); /* the gun that drew them may have lost its driver */
    for (int i = 0; i < MAX_TRACKS; i++) if (g_tracks[i].entity != 0 && g_tracks[i].item->barrage.key != 0) One(mod, &g_tracks[i], dt);
}
