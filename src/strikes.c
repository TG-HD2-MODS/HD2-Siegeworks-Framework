/* Strikes that run on a clock: shells, blasts and fires in a pattern, from a thrown beacon or from where one of our own blasts
 * went off. The machine that threw it tells the host, and the host runs it. */
#include "works.h"

#define HEIGHT 260.0f  /* metres above the ground a shell starts at */
#define LEAN 0.18f     /* how far off straight down it comes, from behind the thrower */
#define WAIT_MOST 15.0f  /* seconds for its shells to load */
#define DEAD_MOST 60.0f  /* seconds for the host to be back in the fight: HellForge fires nothing for a player without a Helldiver */
#define DEAD_ASK 1.0f
#define REACH 3.5f     /* metres a bomb sticks across */
#define MAX_BURNT 48

typedef struct Strike { Item* item; uint32_t seed, stuck; int next[MAX_STAGES], warned; float clock, waited, dead, ask, at[3], hx, hy, off[3]; } Strike;
static Strike g_strikes[48];

uint32_t KeyHash(const char* text)
{
    uint32_t h = 2166136261u;
    for (; *text != 0; text++) h = (h ^ (uint8_t)*text) * 16777619u;
    return h;
}
Item* ItemByHash(uint32_t hash)
{
    for (int i = 0; i < g_item_count; i++) if (g_items[i]->kind == K_STRIKE && g_items[i]->id != 0 && KeyHash(g_items[i]->name) == hash) return g_items[i];
    return NULL;
}

static float Chance(uint32_t seed, uint32_t n) /* -1 to 1, the same for the same strike */
{
    uint32_t x = seed ^ n * 0x9E3779B9u;
    x = (x ^ x >> 16) * 0x45D9F3Bu;
    x = (x ^ x >> 16) * 0x45D9F3Bu;
    return (float)((x ^ x >> 16) & 0xFFFF) / 32767.5f - 1.0f;
}

/* line: a metres long, away from the thrower, b wide. across: the same, from side to side. ring: at a metres, b either way.
 * scatter: anywhere within a metres. */
void StrikePlace(const Stage* s, int n, uint32_t seed, float hx, float hy, float out[2])
{
    float along = 0.0f, side = 0.0f, p = s->count > 1 ? (float)n / (float)(s->count - 1) - 0.5f : 0.0f;
    float r1 = Chance(seed, (uint32_t)n * 2u), r2 = Chance(seed, (uint32_t)n * 2u + 1u);
    if (s->shape == SHAPE_SCATTER) { float r = s->a * sqrtf(fabsf(r1)), w = r2 * 3.14159265f; along = r * cosf(w); side = r * sinf(w); }
    if (s->shape == SHAPE_LINE) { along = (p + 0.5f) * s->a; side = r1 * s->b * 0.5f; }
    if (s->shape == SHAPE_ACROSS) { side = p * s->a; along = r1 * s->b * 0.5f; }
    if (s->shape == SHAPE_RING) { float w = (float)n / (float)s->count * 6.2831853f, r = s->a + r1 * s->b; along = r * cosf(w); side = r * sinf(w); }
    out[0] = hx * along + hy * side;
    out[1] = hy * along - hx * side;
}

static void Spare(const Item* it, const float at[3])
{
    float last = 0.0f;
    for (int i = 0; i < it->stages_n; i++) last = fmaxf(last, it->stages[i].at + it->stages[i].every * (float)it->stages[i].count);
    if (it->spares) GuardSpare(at, last + 2.0f);
}

static void Begin(HfMod* mod, Item* it, const StrikeMsg* m)
{
    const HfApi* hf = HF_API(mod);
    Strike* s = NULL;
    for (size_t i = 0; i < sizeof g_strikes / sizeof g_strikes[0] && s == NULL; i++) if (g_strikes[i].item == NULL) s = &g_strikes[i];
    if (s == NULL) { hf->log(mod, "%s: too many strikes at once, this one is dropped", it->key); return; }
    *s = (Strike){.item = it, .seed = m->seed, .at = {m->at[0], m->at[1], m->at[2]}, .hx = m->hx, .hy = m->hy};
    if (it->sticks)
    {
        HfFoundEntity found;
        HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE, .centre = {m->at[0], m->at[1], m->at[2]}, .radius = REACH};
        if (hf->find_entities(mod, &q, &found, 1) == 1)
        {
            s->stuck = found.entity;
            for (int k = 0; k < 3; k++) s->off[k] = m->at[k] - found.position[k];
        }
    }
    hf->log(mod, "%s: starts at %.1f %.1f %.1f%s", it->key, (double)s->at[0], (double)s->at[1], (double)s->at[2], s->stuck != 0 ? ", stuck to an enemy" : "");
}

void StrikeStart(HfMod* mod, Item* it, const float at[3], float hx, float hy)
{
    const HfApi* hf = HF_API(mod);
    StrikeMsg m = {.magic = MSG_STRIKE, .which = KeyHash(it->name), .at = {at[0], at[1], at[2]}, .hx = hx, .hy = hy};
    Spare(it, at);
    HfSession session = {0};
    hf->session(mod, &session);
    if (it->spares && session.role != HF_SESSION_SOLO)
    {
        StrikeMsg all = m;
        all.magic = MSG_SPARE;
        if (hf->send(mod, HF_TO_ALL, &all, sizeof all) != 0) hf->log(mod, "%s: the others were not told: %s", it->key, hf->last_log(mod));
    }
    m.seed = (uint32_t)(int32_t)(at[0] * 31.0f) ^ (uint32_t)(int32_t)(at[1] * 17.0f) << 7;
    if (!IsJoiner(mod)) Begin(mod, it, &m);
    else if (hf->send(mod, HF_TO_HOST, &m, sizeof m) != 0) hf->log(mod, "%s: the host was not told: %s", it->key, hf->last_log(mod));
}

int StrikesUsed(HfMod* mod, const HfStratagemEvent* e)
{
    for (int i = 0; i < g_item_count; i++)
    {
        const Item* call = g_items[i];
        if (call->kind != K_CALL || call->id == 0 || call->id != e->type || call->runs.item == NULL) continue;
        float at[3] = {e->position[0], e->position[1], e->position[2]}, hx = 0.0f, hy = 1.0f;
        Body self;
        if (at[2] > 400.0f) at[2] -= 800.0f; /* some deliveries give the height with 800 m added */
        if (BodyOf(mod, g_body, &self))
        {
            float x = at[0] - self.at[0], y = at[1] - self.at[1], far = hypotf(x, y);
            if (far > 0.5f) { hx = x / far; hy = y / far; }
        }
        StrikeStart(mod, call->runs.item, at, hx, hy);
        return 1;
    }
    return 0;
}

/* Every machine is told of the blasts it makes itself; the one whose player made it goes on. */
void StrikesBlast(HfMod* mod, const HfExplosionEvent* e)
{
    for (int i = 0; i < g_item_count; i++)
    {
        Item* it = g_items[i];
        if (it->kind != K_STRIKE || it->id == 0 || it->after.item == NULL || it->after.item->id != e->type) continue;
        const HfLocalUser* me = hf_global_LocalUser(mod);
        if (e->creditor != 0 ? me == NULL || e->creditor != me->peer : IsJoiner(mod)) return;
        StrikeStart(mod, it, e->position, 0.0f, 1.0f);
    }
}

void StrikesMessage(HfMod* mod, const HfMessageEvent* e)
{
    uint32_t magic = 0;
    if (e->bytes >= sizeof magic) memcpy(&magic, e->data, sizeof magic);
    if (magic == MSG_STRIKE && e->bytes == sizeof(StrikeMsg) && !IsJoiner(mod))
    {
        StrikeMsg m;
        memcpy(&m, e->data, sizeof m);
        Item* it = ItemByHash(m.which);
        float h = m.hx * m.hx + m.hy * m.hy;
        int good = it != NULL && h > 0.98f && h < 1.02f;
        for (int k = 0; k < 3; k++) good = good && fabsf(m.at[k]) < 100000.0f;
        if (good) { Spare(it, m.at); Begin(mod, it, &m); }
        else HF_API(mod)->log(mod, "strike: a message that makes no sense is ignored");
    }
    if (magic == MSG_SPARE && e->bytes == sizeof(StrikeMsg))
    {
        StrikeMsg m;
        memcpy(&m, e->data, sizeof m);
        const Item* it = ItemByHash(m.which);
        if (it != NULL && it->spares && fabsf(m.at[0]) < 1e5f && fabsf(m.at[1]) < 1e5f && fabsf(m.at[2]) < 1e5f) Spare(it, m.at);
    }
    if (magic == MSG_CUE && e->bytes == sizeof(PickMsg)) { PickMsg m; memcpy(&m, e->data, sizeof m); FlameHeard(mod, m.network, m.picked); }
    if (magic == MSG_PICK && e->bytes == sizeof(PickMsg)) { PickMsg m; memcpy(&m, e->data, sizeof m); ArmsPicked(mod, m.network, m.picked); }
    if (magic == MSG_ARC && e->bytes == sizeof(ArcMsg)) ArcReceive(mod, e);
    if (magic == MSG_ARC_ACK && e->bytes == sizeof(ArcMsg)) { ArcMsg m; memcpy(&m, e->data, sizeof m); ArcReply(mod, &m); }
    if (magic == MSG_BEAM && e->bytes == sizeof(BeamMsg)) { BeamMsg m; memcpy(&m, e->data, sizeof m); BeamHeard(mod, m.network, m.firing, m.heat); }
    if (magic == MSG_WARN && e->bytes == sizeof(WarnMsg))
    {
        WarnMsg m;
        memcpy(&m, e->data, sizeof m);
        const Item* it = ItemByHash(m.which);
        if (it != NULL && it->warn > 0.0f) HudWarn(it->warning, it->warn);
    }
}

void StrikesClear(void) { memset(g_strikes, 0, sizeof g_strikes); }

static void Burn(HfMod* mod, const Stage* st, const float at[3], const char* key)
{
    const HfApi* hf = HF_API(mod);
    HfFoundEntity found[MAX_BURNT];
    HfEntityQuery q = {.size = sizeof q, .sides = HF_FIND_HOSTILE | HF_FIND_FRIENDLY, .centre = {at[0], at[1], at[2]}, .radius = st->a > 0.0f ? st->a : 1.0f};
    uint32_t n = hf->find_entities(mod, &q, found, MAX_BURNT), bad = 0;
    for (uint32_t i = 0; i < n; i++) if (hf->apply_status(mod, found[i].entity, (uint32_t)st->ref.value, st->b) == 0) bad++;
    if (bad > 0 && bad == n) hf->log(mod, "%s: nothing burns: %s", key, hf->last_log(mod));
}

/* One blast or shell. HF_ACT_WAITING: its packages load. */
static int Send(HfMod* mod, const Stage* st, const Strike* s, int n)
{
    const HfApi* hf = HF_API(mod);
    float by[2];
    StrikePlace(st, n, s->seed + (uint32_t)(st - s->item->stages) * 977u, s->hx, s->hy, by);
    const float to[3] = {s->at[0] + by[0], s->at[1] + by[1], s->at[2]};
    uint32_t id = (uint32_t)RefId(st->ref);
    if (st->what == WHAT_BLAST) return hf->spawn_explosion(mod, id, to);
    const float down = sqrtf(1.0f - LEAN * LEAN), dir[3] = {s->hx * LEAN, s->hy * LEAN, -down}, back = HEIGHT / down;
    const float from[3] = {to[0] - dir[0] * back, to[1] - dir[1] * back, to[2] + HEIGHT};
    return hf->spawn_projectile(mod, id, from, dir);
}

static void Follow(HfMod* mod, Strike* s)
{
    uint32_t unit = 0;
    float at[3];
    if (s->stuck == 0) return;
    if (TypeOf(mod, s->stuck, &unit) == 0 || !Facing(mod, unit, at, NULL)) { s->stuck = 0; return; } /* it goes off where that last was */
    for (int k = 0; k < 3; k++) s->at[k] = at[k] + s->off[k];
}

void StrikesTick(HfMod* mod, float dt)
{
    const HfApi* hf = HF_API(mod);
    Body self;
    for (size_t i = 0; i < sizeof g_strikes / sizeof g_strikes[0]; i++)
    {
        Strike* s = &g_strikes[i];
        const Item* it = s->item;
        if (it == NULL) continue;
        if (it->warn > 0.0f && !s->warned)
        {
            WarnMsg w = {MSG_WARN, KeyHash(it->name)};
            HfSession session = {0};
            s->warned = 1;
            HudWarn(it->warning, it->warn);
            hf->session(mod, &session);
            if (session.role == HF_SESSION_HOST && hf->send(mod, HF_TO_ALL, &w, sizeof w) != 0) hf->log(mod, "%s: the others were not warned: %s", it->key, hf->last_log(mod));
        }
        Follow(mod, s);
        if (s->ask > 0.0f) { s->ask -= dt; s->dead += dt; continue; }
        s->clock += dt;
        int left = 0, waits = 0;
        for (int k = 0; k < it->stages_n && !waits && s->ask <= 0.0f; k++)
        {
            const Stage* st = &it->stages[k];
            while (s->next[k] < st->count && s->clock >= st->at + (float)s->next[k] * st->every)
            {
                int r = 1;
                if (st->what == WHAT_BURN) Burn(mod, st, s->at, it->key);
                else r = Send(mod, st, s, s->next[k]);
                if (r == HF_ACT_WAITING) { waits = 1; break; }
                if (r == 0 && s->dead < DEAD_MOST && !BodyOf(mod, g_body, &self))
                {
                    if (s->dead == 0.0f) hf->log(mod, "%s: waits until this player is back in the fight", it->key);
                    s->ask = DEAD_ASK;
                    break;
                }
                if (r == 0) hf->log(mod, "%s: number %d of stage %d was refused: %s", it->key, s->next[k], k + 1, hf->last_log(mod));
                s->next[k]++;
            }
            left |= s->next[k] < st->count;
        }
        if (s->ask > 0.0f) s->clock -= dt; /* as below, but without giving up on what is left */
        else if (waits)
        {
            s->clock -= dt; /* the whole strike waits */
            if ((s->waited += dt) > WAIT_MOST) { hf->log(mod, "%s: given up, its shells did not load", it->key); s->item = NULL; }
        }
        else if (!left) s->item = NULL;
    }
}
