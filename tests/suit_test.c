/* The suit by itself: a pack with the real model's joints on a body that stands, bends, jumps and drops it. It shows that the pieces
 * end where the bones carry them, unfold in order, never jump, and are back in the pack at the end. */
#include "works.h"
#include <stdarg.h>
Track g_tracks[MAX_TRACKS]; uint32_t g_body = 1;
static HfApi api; static struct { const HfApi* hf; } object; 
#define MOD ((HfMod*)&object)
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
#define NODES 128
typedef struct Unit { uint32_t id[NODES]; int parent[NODES], n; float local[NODES][16], world[NODES][16]; } Unit;
static Unit pack, body; static int updates, sounds; static uint32_t wears; static float eye[3] = {0, -3, 2};
static Unit* Of(uint32_t u) { return u == 10 ? &pack : u == 11 ? &body : NULL; }
static uint32_t Hash(const char* n) { uint32_t h = 7; while (*n) h = h * 131 + (uint8_t)*n++; return h; }
uint32_t JointId(HfMod* m, const char* n) { return Hash(n); }
static int hides, shows, body_gone;
static void* Find(uint32_t u) { return u == 11 && body_gone ? NULL : Of(u); }
static void Show(uint32_t u, uint8_t visible, uint8_t recursive)
{
    CHECK(u == 11 && Find(u) && recursive == 1 && visible <= 1);
    if (visible) shows++;
    else hides++;
}
static uint8_t Has(uint32_t u, uint32_t id) { for (int i = 0; i < Of(u)->n; i++) if (Of(u)->id[i] == id) return 1; return 0; }
static uint32_t Node(uint32_t u, uint32_t id) { for (int i = 0; i < Of(u)->n; i++) if (Of(u)->id[i] == id) return (uint32_t)i; return 0; }
static const float* World(uint32_t u, int32_t n) { return Of(u)->world[n]; }
static const float* Local(uint32_t u, int32_t n) { return Of(u)->local[n]; }
static void Work(Unit* u)
{
    for (int i = 1; i < u->n; i++)
    {
        const float *l = u->local[i], *p = u->world[u->parent[i]]; float* w = u->world[i];
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) w[4 * r + c] = (l[3 * r] * p[c] + l[3 * r + 1] * p[4 + c] + l[3 * r + 2] * p[8 + c]) * (r < 3 ? l[12 + r] : 1) + (r == 3) * p[12 + c];
    }
}
static void Place(uint32_t u, int32_t n, const float* p) { memcpy(Of(u)->local[n], p, 60); }
static void Update(void* w, void* u) { updates++; Work(u); }
static void Move(uint32_t u, int32_t n, const float* p) { memcpy(Of(u)->local[n] + 9, p, 12); }
static void* Main(void) { return &pack; }
static uintptr_t Function(HfMod* m, const char* n)
{
    static const struct { const char* name; void* fn; } all[] = {{"UnitFromHandle", (void*)Find}, {"UnitSetUnitVisibility", (void*)Show}, {"UnitHasNode", (void*)Has}, {"UnitNode", (void*)Node}, {"UnitWorldPose", (void*)World}, {"UnitLocalPose", (void*)Local}, {"UnitSetLocalPose", (void*)Place}, {"UnitSetLocalPosition", (void*)Move}, {"UpdateUnit", (void*)Update}, {"MainWorld", (void*)Main}};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) if (!strcmp(all[i].name, n)) return (uintptr_t)all[i].fn;
    return 0;
}
static void Log(HfMod* m, const char* f, ...) { va_list a; char t[300]; va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a); if (strstr(t, "NOT")) { bad++; puts(t); } }
static int Live(HfMod* m, uint64_t e, const HfField* f, HfLiveValue* v) { memset(v, 0, sizeof *v); v->now = (HfValue)HF_U32(5); return 1; } /* not 0: it could be read */
static float foe[3], when[400]; static int foe_there, shots, airborne; static float mate[3], now_is;
static uint32_t Query(HfMod* m, const HfEntityQuery* q, HfFoundEntity* out, uint32_t room)
{
    memset(out, 0, 2 * sizeof *out);
    if (q->resource) return 0;
    out[0].health = out[0].max_health = 100;
    if (q->sides == HF_FIND_HOSTILE) { out[0].entity = 7; memcpy(out[0].position, foe, 12); return (uint32_t)foe_there; }
    out[0].entity = 1; out[0].health = g_body ? 100 : 0; out[1].entity = 8; out[1].health = 100; memcpy(out[1].position, mate, 12); /* its wearer, and a teammate who is close */
    return 2;
}
static int Fire(HfMod* m, uint32_t type, const float at[3], const float dir[3]) { if (shots < 400) when[shots] = now_is; shots++; CHECK(type == 77 && dir[1] > 0.9f && fabsf(at[0] - 0.215f) < 0.05f && at[2] > 1.85f); return HF_ACT_REQUESTED; }
static int cues; void FlameCue(HfMod* m, Track* t, When w) { cues += w == WHEN_VOLLEY; }
int IsJoiner(HfMod* m) { return 0; }
int Aboard(HfMod* m, uint32_t v) { return 0; }
int Seated(HfMod* m, uint32_t h, uint32_t v) { return 0; }
int SightBlocked(HfMod* m, const float a[3], const float b[3]) { return 0; }
uint64_t RefId(Ref r) { return r.value; }
static char hud[64]; void HudKey(int row, const char* t, float share, int ready) { snprintf(hud, sizeof hud, "%s", t); }
static uint8_t record[0x84];
static int lying;
static float leaning; /* radians the torso leans forward */
int BodyOf(HfMod* m, uint32_t e, Body* b) { record[0x0D] = (uint8_t)airborne; b->record = record; return 1; }
int JointAt(HfMod* m, uint32_t u, uint32_t n, float at[3])
{
    CHECK(u == 11);
    if (n == 0x8C5570C9u) { const float* w = Of(u)->world[Node(u, n)]; memcpy(at, w + 12, 12); return 1; }
    /* the hips, and the chest: above them, or level with them when its wearer lies flat */
    const int chest = n == 0x37EF0820u;
    CHECK(chest || n == 0x9B115563u);
    at[0] = 0; at[1] = chest && lying ? 0.5f : chest ? 0.5f * tanf(leaning) : 0; at[2] = chest && !lying ? 1.5f : 1.0f;
    return 1;
}
uint32_t WornBy(HfMod* m, uint32_t human) { return human == 1 ? wears : 0; }
uint64_t TypeOf(HfMod* m, uint32_t e, uint32_t* unit) { if (unit) *unit = 11; return HELLDIVER; }
int Facing(HfMod* m, uint32_t u, float at[3], float* yaw) { memcpy(at, pack.world[0] + 12, 12); return 1; }
Track* TrackOf(uint32_t e) { return g_tracks[0].entity == e ? &g_tracks[0] : NULL; }
uint32_t UnitSound(HfMod* m, uint32_t u, uint32_t e) { sounds++; return 1; }
int ViewLook(HfMod* m, float from[3], float dir[3]) { memcpy(from, eye, 12); dir[0] = dir[2] = 0; dir[1] = 1; return 1; }

static int Add(Unit* u, const char* name, uint32_t id, int parent, const float at[3], const float turn[9], float size)
{
    const int i = u->n++;
    u->id[i] = id ? id : Hash(name); u->parent[i] = parent;
    memcpy(u->local[i], turn, 36); memcpy(u->local[i] + 9, at, 12);
    for (int k = 0; k < 3; k++) u->local[i][12 + k] = size;
    return i;
}
static const float straight[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, about[9] = {-1, 0, 0, 0, -1, 0, 0, 0, 1};
static const struct { const char *name, *bone; uint32_t id; int order; float at[3], in[3]; } parts[] = {
    {"chest", "chest", 0x37ef0820, 1, {0, 0.1f, 1.4f}, {0, 0.1f, 0.2f}}, {"back", "chest", 0x37ef0820, 0, {0, -0.18f, 1.33f}, {0, 0.15f, 0.18f}},
    {"arm_r", "r_shoulder", 0x1620b2ce, 2, {0.341f, -0.06f, 1.4f}, {-0.1f, 0.09f, 0.15f}}, {"shin_l", "l_knee", 0x8fd2dfec, 5, {-0.167f, -0.03f, 0.3f}, {0.085f, 0.11f, -0.06f}},
    {"helmet", "head", 0x8c5570c9, 6, {0, -0.05f, 1.815f}, {0, 0.12f, 0.32f}}};
#define PARTS 5
static void Back(float x, float z) /* the pack on the back of a body at x, z */
{
    const float w[16] = {-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, x, -0.22f, z + 1.28f, 1};
    memcpy(pack.world[0], w, 64); Work(&pack);
}
static void Tick(void) { now_is += 1 / 60.0f; SuitsTick(MOD, 1 / 60.0f); WatchTick(MOD, 1 / 60.0f); Work(&pack); SuitsDraw(MOD); }
static float Off(int i, float x, float z) { const float* w = pack.world[Node(10, Hash(i == 0 ? "suit_chest" : i == 1 ? "suit_back" : i == 2 ? "suit_arm_r" : i == 3 ? "suit_shin_l" : "suit_helmet"))]; return hypotf(hypotf(w[12] - parts[i].at[0] - x, w[13] - parts[i].at[1]), w[14] - parts[i].at[2] - z); }

static float stowed[3][15];
static void TestWrap(void)
{
    const float up[3] = {0, 0, 1}, forward[3] = {0, 1, 0}, knee[3] = {-0.2f, 0.1f, 0.5f};
    const float fold[12] = {1,0,0, 0,1,0, 0,0,1, 0,-0.3f,1.4f};
    /* Slightly inboard of the left knee, so the shortest path would go between the legs. */
    const float front[12] = {2,0,0, 0,2,0, 0,0,2, -0.17f,0.2f,0.3f};
    const float radius = hypotf(0.03f, 0.1f);
    float out[12];
    SuitWrap(fold, front, knee, up, forward, -1, 0, out);
    CHECK(!memcmp(out, fold, sizeof out));
    SuitWrap(fold, front, knee, up, forward, -1, 0.15f, out);
    CHECK(out[10] < fold[10] && fabsf(hypotf(out[0], out[1]) - 2) < 0.0001f);
    SuitWrap(fold, front, knee, up, forward, -1, 0.55f, out);
    CHECK(fabsf(out[9] - knee[0]) < 0.0001f && fabsf(out[10] - knee[1] + radius) < 0.0001f);
    for (int i = 0; i <= 20; i++)
    {
        SuitWrap(fold, front, knee, up, forward, -1, 0.55f + 0.45f * i / 20, out);
        const float x = out[9] - knee[0], y = out[10] - knee[1];
        CHECK(fabsf(hypotf(x, y) - radius) < 0.0001f && fabsf(out[11] - front[11]) < 0.0001f);
        CHECK(fabsf(0.03f * out[0] + 0.1f * out[3] - 2 * x) < 0.0001f);
        if (i == 10) CHECK(x < -0.1f);
    }
    SuitWrap(fold, front, knee, up, forward, -1, 1, out);
    CHECK(!memcmp(out, front, sizeof out));

    /* Chest tipped forward, up along +y and facing -z. */
    const float down[3] = {0, 0, -1};
    SuitWrap(fold, front, knee, forward, down, 1, 0.55f, out);
    CHECK(fabsf(out[9] - knee[0]) < 0.0001f && out[11] > knee[2] && fabsf(out[10] - front[10]) < 0.0001f);
    SuitWrap(fold, front, knee, forward, down, 1, 0.775f, out);
    CHECK(out[9] > knee[0] + 0.1f);
    const float back[12] = {1,0,0, 0,1,0, 0,0,1, -0.2f,-0.1f,0.3f};
    SuitWrap(fold, back, knee, up, forward, -1, 0.775f, out);
    for (int i = 0; i < 12; i++) CHECK(fabsf(out[i] - back[i]) < 0.0001f);
}

/* A stowed piece goes past two places to where it is worn, whatever its bone does. */
static void TestPath(void)
{
    const float moved[12] = {0,1,0, -1,0,0, 0,0,1, 5,6,7}; /* the bone: a quarter turn and a step */
    const float worn[12] = {1,0,0, 0,1,0, 0,0,1, 0,0,1};
    const float vias[24] = {1,0,0, 0,1,0, 0,0,1, 0,-1,2,   -1,0,0, 0,-1,0, 0,0,1, 0,1,2};
    const float fold_bind[12] = {1,0,0, 0,1,0, 0,0,1, 0,-1,1};
    float fold[12], turn[4] = {0}, out[12], last[3] = {0};
    for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) fold[3*r+c] = fold_bind[3*r]*moved[c] + fold_bind[3*r+1]*moved[3+c] + fold_bind[3*r+2]*moved[6+c] + (r == 3)*moved[9+c];
    CHECK(SuitPath(fold, moved, worn, vias, 2, 0, turn, NULL, NULL, NULL, 0, out));
    for (int i = 0; i < 12; i++) CHECK(fabsf(out[i] - fold[i]) < 0.001f);
    CHECK(SuitPath(fold, moved, worn, vias, 2, 0.42f, turn, NULL, NULL, NULL, 0, out) && fabsf(out[9] - 6) < 0.01f && fabsf(out[10] - 6) < 0.01f && fabsf(out[11] - 9) < 0.01f); /* at the first place */
    CHECK(SuitPath(fold, moved, worn, vias, 2, 0.72f, turn, NULL, NULL, NULL, 0, out) && fabsf(out[9] - 4) < 0.01f && fabsf(out[10] - 6) < 0.01f); /* at the second */
    CHECK(SuitPath(fold, moved, worn, vias, 2, 1, turn, NULL, NULL, NULL, 0, out) && fabsf(out[9] - 5) < 0.001f && fabsf(out[10] - 6) < 0.001f && fabsf(out[11] - 8) < 0.001f);
    for (int i = 0; i <= 200; i++)
    {
        turn[0] = turn[1] = turn[2] = turn[3] = 0;
        CHECK(SuitPath(fold, moved, worn, vias, 2, i / 200.0f, turn, NULL, NULL, NULL, 0, out));
        if (i) CHECK(hypotf(hypotf(out[9] - last[0], out[10] - last[1]), out[11] - last[2]) < 0.1f); /* no jump between the legs */
        memcpy(last, out + 9, sizeof last);
    }
    CHECK(SuitPath(fold, moved, worn, vias, 0, 0.5f, turn, NULL, NULL, NULL, 0, out) && fabsf(out[10] - 6) < 0.01f);
    { /* a joint on a hinge: a piece swung a quarter turn about its own joint keeps the joint where it is, all the way */
        const float still[12] = {1,0,0, 0,1,0, 0,0,1, 0,0,0}, hinge[12] = {1,0,0, 0,1,0, 0,0,1, 2,0,0};
        const float open[12] = {0,1,0, -1,0,0, 0,0,1, 2,0,0};
        memset(turn, 0, sizeof turn);
        CHECK(SuitPath(open, still, hinge, NULL, 0, 0.5f, turn, NULL, NULL, NULL, 0, out) && fabsf(out[9] - 2) < 0.001f && fabsf(out[10]) < 0.001f && fabsf(out[0] - 0.707f) < 0.01f);
        /* and what hangs on another goes along with it: the other is a step off, and this one, stowed in place on it, follows */
        const float under[24] = {1,0,0, 0,1,0, 0,0,1, 0,0,5,   1,0,0, 0,1,0, 0,0,1, 0,0,3};
        const float stowed[12] = {1,0,0, 0,1,0, 0,0,1, 2,0,5};
        float own[24];
        for (int i = 0; i <= 4; i++)
        {
            memset(turn, 0, sizeof turn);
            CHECK(SuitPath(stowed, still, hinge, NULL, 0, i / 4.0f, turn, under, own, NULL, 0, out) && fabsf(out[9] - 2) < 0.001f && fabsf(out[11] - 3) < 0.001f);
        }
        CHECK(fabsf(own[11] - 5) < 0.001f && fabsf(own[23] - 3) < 0.001f);
    }
    { /* a loose place: the way ends there, and only the clamp brings it on to where it is worn, joint straight and turning */
        const float still[12] = {1,0,0, 0,1,0, 0,0,1, 0,0,0}, home[12] = {1,0,0, 0,1,0, 0,0,1, 2,0,0};
        const float start[12] = {1,0,0, 0,1,0, 0,0,1, 2,0,4}, loose[12] = {0,1,0, -1,0,0, 0,0,1, 2,1,0};
        memset(turn, 0, sizeof turn);
        CHECK(SuitPath(start, still, home, NULL, 0, 1, turn, NULL, NULL, loose, 0, out) && fabsf(out[10] - 1) < 0.001f && fabsf(out[0]) < 0.001f);
        CHECK(SuitPath(start, still, home, NULL, 0, 1, turn, NULL, NULL, loose, 0.5f, out) && fabsf(out[9] - 2) < 0.001f && fabsf(out[10] - 0.5f) < 0.001f && fabsf(out[0] - 0.707f) < 0.01f);
        CHECK(SuitPath(start, still, home, NULL, 0, 1, turn, NULL, NULL, loose, 1, out) && fabsf(out[10]) < 0.001f && fabsf(out[0] - 1) < 0.001f);
        CHECK(SuitPath(start, still, home, NULL, 0, 0.5f, turn, NULL, NULL, loose, 1, out) && out[11] > 1); /* still on its way: the clamp waits */
    }
}

/* suit_reach: a joint goes `d` along the world's way `way`, whatever its parent's turn, once however often it is asked */
static void Reaching(void)
{
    /* the joint is turned a quarter about up in its parent, the parent a quarter about up in the world */
    const float local[15] = {0, 1, 0, -1, 0, 0, 0, 0, 1, 2, 3, 4, 1, 1, 1}, world[16] = {-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 9, 9, 9, 1}, way[3] = {0, 1, 0};
    SuitReach r = {0};
    float to[3], again[15];
    CHECK(!SuitReachStep(&r, local, world, way, 0.04f, to)); /* fresh: nothing of ours to have kept */
    /* the parent's right is the world's forward here: +x of the parent */
    CHECK(fabsf(to[0] - 2.04f) < 1e-5f && fabsf(to[1] - 3) < 1e-5f && fabsf(to[2] - 4) < 1e-5f);
    memcpy(again, local, sizeof again); memcpy(again + 9, to, sizeof to);
    float more[3];
    CHECK(SuitReachStep(&r, again, world, way, 0.04f, more) && !memcmp(more, to, sizeof to)); /* kept: not added twice */
    CHECK(!SuitReachStep(&r, local, world, way, 0.04f, more) && !memcmp(more, to, sizeof to)); /* put back by the game: again */
    float back[3];
    memcpy(again + 9, r.wrote, sizeof r.wrote);
    CHECK(SuitReachBack(&r, again, back) && !memcmp(back, local + 9, sizeof back) && !r.on); /* off: where it was */
    CHECK(!SuitReachBack(&r, again, back)); /* nothing left to undo */
    r.on = 1; again[11] += 1;
    CHECK(!SuitReachBack(&r, again, back) && !r.on); /* the game moved it since: leave it */
}

/* suit_hides also takes off what the wearer wears: every armor and accessory piece but the cape, never the undergarment (the hands) */
static uint8_t avatars[0x548000]; static void* avatars_at = avatars;
static int Read(uintptr_t a, void* out, size_t n) { memcpy(out, (void*)a, n); return 0; }
static uintptr_t Global(HfMod* m, const char* n) { return strcmp(n, "AvatarManager") ? 0 : (uintptr_t)&avatars_at; }
static void Stripping(void)
{
    static uint64_t descriptor[4]; uint32_t out[SUIT_PIECES];
    void* d = descriptor; const uint32_t who = 777;
    memcpy((uint8_t*)descriptor + 8, &who, 4);
    memcpy(avatars + 0x110 + 8 * 2, &d, sizeof d);
    for (int t = 0; t < 3; t++) for (int i = 0; i < 10; i++) { const uint32_t u = (uint32_t)(100 * t + i + 1); memcpy(avatars + 0x546A70 + 440 * 2 + 220 + 40 * t + 4 * i, &u, 4); }
    memset(avatars + 0x546A70 + 440 * 2 + 220 + 4 * 5, 0xFF, 4); /* one slot with nothing in it */
    api.global = Global; api.read = Read;
    const int n = SuitPieceUnits((HfMod*)&object, 777, out);
    CHECK(n == 17);
    for (int i = 0; i < n; i++) CHECK(out[i] % 100 != 2 && (out[i] < 100 || out[i] > 200)); /* no cape, no undergarment */
    CHECK(SuitPieceUnits((HfMod*)&object, 5, out) == 0);
    api.global = NULL; api.read = NULL;
    CHECK(SuitPieceUnits((HfMod*)&object, 777, out) == 0);
}

int main(void)
{ Reaching();
    api.size = sizeof api; object.hf = &api; Stripping();
    TestWrap();
    TestPath();
    api.version = 23; api.size = sizeof api; api.function = Function; api.log = Log; api.get_live = Live; api.find_entities = Query; api.spawn_projectile = Fire; object.hf = &api;
    static Item it; it.key[0] = 's'; it.suit_on = 2.5f; it.suit_off = 1.2f; it.suit_sound = 9; it.suit_hides = 1;
    const float none[3] = {0, 0, 0}, boss[3] = {0, 0.03f, 0.109f};
    Add(&pack, "root", 0, 0, none, straight, 1); Add(&pack, "boss", 0, 0, boss, straight, 1);
    Add(&body, "root", 0, 0, none, straight, 1);
    for (int i = 0; i < PARTS; i++)
    {
        char n[40]; float at[3];
        snprintf(n, sizeof n, "suit_%s", parts[i].name); for (int k = 0; k < 3; k++) at[k] = parts[i].in[k] - boss[k]; Add(&pack, n, 0, 1, at, about, 1);
        snprintf(n, sizeof n, "worn_%s", parts[i].name); for (int k = 0; k < 3; k++) at[k] = parts[i].at[k] - boss[k]; Add(&pack, n, 0, 1, at, straight, 1 / 0.42f);
        Piece* p = &it.pieces[it.pieces_n++]; strcpy(p->name, parts[i].name); p->order = parts[i].order; p->bone = SuitBone(parts[i].bone); CHECK(p->bone >= 0);
        if (!Has(11, parts[i].id)) Add(&body, "", parts[i].id, 0, none, straight, 1);
    }
    /* the bones in their bind pose: a body bone's world is then the inverse of what suit.c holds, found by asking where a piece goes */
    const float at0[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    memcpy(body.world[0], at0, 64);
    extern void SuitBind(int bone, float world[16]);
    for (int i = 0; i < PARTS; i++) SuitBind(SuitBone(parts[i].bone), body.world[Node(11, parts[i].id)]);
    CHECK(SuitBone("tail") == -1);
    { /* the gun on the right shoulder */
        const float yaw[3] = {-0.115f - boss[0], 0.12f - boss[1], 0.59f - boss[2]}, pitch[3] = {0.1f, 0.03f, 0.15f}, muzzle[3] = {0, 0.415f, 0.008f};
        /* a jointed arm, put away by its folds. The swivel rides on it, so folded the swivel is tipped far over: the gun must wake all the same */
        const float here[3] = {0, 0, 0}; const int a = Add(&pack, "garm1", 0, 1, yaw, straight, 1);
        const int y = Add(&pack, "gyaw", 0, a, here, about, 1), z = Add(&pack, "gpitch", 0, y, pitch, straight, 1); Add(&pack, "gmuz", 0, z, muzzle, straight, 1);
        it.watch = (Watch){.yaw = "gyaw", .pitch = "gpitch", .muzzle = "gmuz", .round = {NULL, 77}, .rate = 420, .range = 35, .arc = 1.75f, .ammo = 24, .worn = 1, .burst = 4, .pause = 1.2f};
        it.watch.folds_n = 2; strcpy(it.watch.folds[0].joint, "garm1"); it.watch.folds[0].angle = 1.5f; strcpy(it.watch.folds[1].joint, "gpitch"); it.watch.folds[1].angle = -1.4f;
    }
    g_tracks[0] = (Track){.entity = 2, .unit = 10, .item = &it};
    Back(0, 0);
    for (int i = 0; i < 30; i++) Tick();
    CHECK(updates == 0 && SuitClosed(2) == 0 && SuitWearer(2, NULL) == 0);
    wears = 2;
    float was[PARTS][3], big[PARTS] = {0}, most = 0, first[PARTS] = {0};
    for (int i = 0; i < 180; i++)
    {
        for (int k = 0; k < PARTS; k++) memcpy(was[k], pack.world[2 + 2 * k] + 12, 12);
        const float before = SuitClosed(2);
        Tick();
        CHECK(SuitClosed(2) >= before);
        if (before < 1) CHECK(hides == 0);
        for (int k = 0; k < PARTS; k++)
        {
            const float* w = pack.world[2 + 2 * k] + 12; const float* row = pack.world[2 + 2 * k]; const float size = hypotf(hypotf(row[0], row[1]), row[2]);
            if (size > 0.1f && big[k] > 0.1f) most = fmaxf(most, hypotf(hypotf(w[0] - was[k][0], w[1] - was[k][1]), w[2] - was[k][2])); /* what can be seen never jumps */
            big[k] = size;
            if (first[k] == 0 && Off(k, 0, 0) < 0.001f) first[k] = (float)i / 60;
            CHECK(!(size > 0.1f && strcmp(parts[k].name, "helmet") && hypotf(w[0], w[1]) < 0.09f && w[2] > 0.9f && w[2] < 1.75f)); /* never through the body; the helmet comes up out of the collar */
        }
        if (i == 60) CHECK(SuitClosed(2) > 0.1f && SuitClosed(2) < 0.9f);
    }
    CHECK(SuitClosed(2) == 1 && SuitWearer(2, NULL) == 1 && sounds == 2 && most < 0.12f);
    CHECK(first[1] < first[0] && first[0] < first[2] && first[2] < first[3] && first[3] < first[4] && first[4] > 2.2f && first[4] < 2.8f);
    for (int k = 0; k < PARTS; k++) { const float* w = pack.world[2 + 2 * k]; CHECK(Off(k, 0, 0) < 0.001f && fabsf(w[0] - 1 / 0.42f) < 0.01f && fabsf(w[5] - 1 / 0.42f) < 0.01f && fabsf(w[10] - 1 / 0.42f) < 0.01f); }
    { /* suit_reach: the shoulders move only after the game's animation has posed them, or it puts them back */
        const float stands[2][3] = {{-0.2f, 0, 1.5f}, {0.2f, 0, 1.5f}}; int n[2];
        for (int i = 0; i < 2; i++) { n[i] = Add(&body, i ? "r_shoulder" : "l_shoulder", 0, 0, stands[i], straight, 1); memcpy(body.world[n[i]], at0, 64); }
        it.suit_reach = 0.04f;
        Tick();
        for (int i = 0; i < 2; i++) CHECK(body.local[n[i]][10] == 0);
        const int before = updates;
        SuitsAnimated(MOD);
        for (int i = 0; i < 2; i++) CHECK(fabsf(body.local[n[i]][10] - 0.04f) < 1e-5f);
        CHECK(updates == before); /* the world works out its poses right after */
        SuitsAnimated(MOD); /* a pose the game left alone: not added twice */
        for (int i = 0; i < 2; i++) CHECK(fabsf(body.local[n[i]][10] - 0.04f) < 1e-5f);
        it.suit_reach = 0; body.n -= 2;
    }
    /* the gun was down until the suit was closed. It fires in fours, not past its wearer's head or at a teammate, not in the air, and runs out */
    CHECK(hides == 1 && shows == 0);
    CHECK(shots == 0);
    foe_there = 1; foe[0] = 2; foe[1] = 20; foe[2] = 0; mate[0] = 9; mate[1] = -9;
    for (int i = 0; i < 180; i++) Tick();
    CHECK(hides == 4 && shows == 0);
    CHECK(shots >= 8 && shots <= 12 && when[3] - when[0] < 0.6f && when[4] - when[3] > 1.1f && !strncmp(hud, "SHOULDER GUN ", 13));
    { const float* w = pack.world[Node(10, Hash("garm1"))]; CHECK(fabsf(w[6]) < 0.01f); } /* unfolded while it fires */
    { /* with nothing to shoot it looks about after a while, and fires at nothing */
        const int before = shots; foe_there = 0;
        const float* w = pack.world[Node(10, Hash("gyaw"))]; float most_side = 0;
        for (int i = 0; i < 600; i++) { Tick(); most_side = fmaxf(most_side, fabsf(w[4])); }
        CHECK(most_side > 0.4f && shots <= before + 4 && g_tracks[0].aim.out == 1);
    }
    { /* After twelve seconds it folds away, then raises fully before firing again. */
        const int before = shots;
        const Aim* aim = &g_tracks[0].aim;
        for (int i = 0; i < 180; i++) Tick();
        CHECK(aim->out == 0 && pack.world[Node(10, Hash("garm1"))][6] > 0.95f);
        for (int i = 0; i < 60; i++) { Tick(); CHECK(aim->out == 0 && aim->angle[0] == 0); }
        float folded[3][15];
        const char* const arm_joints[3] = {"garm1", "gyaw", "gpitch"};
        for (int k = 0; k < 3; k++) memcpy(folded[k], pack.local[Node(10, Hash(arm_joints[k]))], sizeof folded[k]);
        memcpy(stowed, folded, sizeof stowed);
        foe_there = 1;
        for (int i = 0; i < 120; i++)
        {
            const float out = aim->out;
            Tick();
            if (out < 1) CHECK(shots == before);
            if (i == 14) CHECK(aim->out > 0 && aim->out < 1);
        }
        CHECK(aim->out == 1 && shots > before);
    }
    int had = shots; mate[0] = 0.5f; mate[1] = 3; for (int i = 0; i < 120; i++) Tick(); CHECK(shots == had); mate[0] = 9; mate[1] = -9;
    { /* its wearer leans into the line of fire: held */
        float* h = body.world[Node(11, 0x8C5570C9u)] + 12; const float was_x = h[0], was_y = h[1]; h[0] = 0.3f; h[1] = 0.8f;
        for (int i = 0; i < 180; i++) Tick();
        CHECK(shots == had); h[0] = was_x; h[1] = was_y;
    }
    foe[0] = 2; foe[1] = 20; airborne = 1; for (int i = 0; i < 90; i++) Tick();
    had = shots; { const float* w = pack.local[Node(10, Hash("gpitch"))]; CHECK(w[5] < -0.95f); } for (int i = 0; i < 60; i++) Tick(); CHECK(shots == had); /* its barrel is down */
    { const float* w = pack.world[Node(10, Hash("garm1"))]; CHECK(w[6] > 0.95f); } /* and its arm folded */
    airborne = 0; for (int i = 0; i < 900; i++) Tick(); CHECK(shots == 24 && cues == 24); foe_there = 0;
    { /* with a magazine it folds down to the pack after so many shots, holds there without firing, and comes back up with the rest */
        Aim* aim = &g_tracks[0].aim;
        it.watch.mag = 4; it.watch.dock = 1.0f; aim->spent = aim->loaded = 0; foe_there = 1;
        int docked = 0, reloads = 0; const int was = shots;
        for (int i = 0; i < 1500; i++)
        {
            const float before = aim->reload; const int fired = shots;
            Tick();
            if (before == 0 && aim->reload > 0) reloads++;
            if (aim->reload > 0) CHECK(shots == fired);
            if (aim->reload > 0 && aim->out == 0)
            { /* folded for a reload it is just as it lies when the suit is put on */
                docked++;
                for (int k = 0; k < 3; k++) { const float* w = pack.local[Node(10, Hash(k == 0 ? "garm1" : k == 1 ? "gyaw" : "gpitch"))]; for (int j = 0; j < 9; j++) CHECK(fabsf(w[j] - stowed[k][j]) < 0.001f); }
            }
        }
        CHECK(shots - was == 24 && reloads == 5 && docked > 5 * 45 && aim->loaded == 20);
        it.watch.mag = 0; foe_there = 0;
    }
    { /* a reload moves joints on the pack through keys: a move in the parent's own space, applied to the joint as built */
        Aim* aim = &g_tracks[0].aim;
        const float at[3] = {1, 0, 0};
        const int lift = Add(&pack, "rlift", 0, 0, at, straight, 1), full = Add(&pack, "rmag", 0, 0, at, straight, 1), held = Add(&pack, "rgunmag", 0, 0, at, straight, 1);
        const float same[12] = {1,0,0,0, 0,1,0,0, 0,0,1,0}, up[12] = {1,0,0,0, 0,1,0,0, 0,0,1,0.5f}, turned[12] = {0,-1,0,0, 1,0,0,0, 0,0,1,0}, none[12] = {0};
        const struct { int joint; float at; const float* m; } keys[] = {{0, 0, same}, {0, 1, up}, {0, 2, turned}, {1, 0, none}, {1, 1, same}, {1, 2, none}};
        strcpy(it.reload_joints[0], "rlift"); strcpy(it.reload_joints[1], "rmag"); it.reload_joints_n = 2;
        for (int i = 0; i < 6; i++) { static ReloadKey room[8]; if (it.reload_keys == NULL) it.reload_keys = room; ReloadKey* k = &it.reload_keys[it.reload_keys_n++]; k->joint = keys[i].joint; k->at = keys[i].at; memcpy(k->m, keys[i].m, sizeof k->m); }
        strcpy(it.reload_hidden, "rgunmag"); it.reload_hide_from = 1.0f; it.reload_hide_to = 2.5f;
        it.watch.mag = 4; it.watch.dock = 10.0f; aim->spent = aim->loaded = 0; aim->reload = 0; foe_there = 0; aim->unit = 0;
        const float* l = pack.local[lift]; const float* m = pack.local[full]; const float* g = pack.local[held];
        Tick();
        CHECK(fabsf(l[9] - 1) < 1e-4f && fabsf(l[11]) < 1e-4f && m[12] < 0.01f && fabsf(g[12] - 1) < 1e-4f);
        aim->reload = 0.5f - 1 / 60.0f; Tick(); CHECK(fabsf(l[9] - 1) < 1e-4f && fabsf(l[11] - 0.25f) < 1e-3f && m[12] < 0.01f);
        aim->reload = 0.25f - 1 / 60.0f; Tick(); CHECK(fabsf(l[11] - 0.125f) < 1e-3f); /* plainly between keys: any easing is in the keys */
        aim->reload = 1.5f - 1 / 60.0f; Tick(); CHECK(m[12] > 0.9f && fabsf(m[9] - 1) < 1e-4f && g[12] < 0.01f);
        aim->reload = 3.0f - 1 / 60.0f; Tick();
        CHECK(fabsf(l[9]) < 1e-4f && fabsf(l[10] - 1) < 1e-4f && fabsf(l[0]) < 1e-4f && fabsf(l[1] - 1) < 1e-4f && m[12] < 0.01f && fabsf(g[12] - 1) < 1e-4f);
        aim->reload = 0; Tick(); CHECK(fabsf(l[9] - 1) < 1e-4f && fabsf(l[0] - 1) < 1e-4f && fabsf(g[12] - 1) < 1e-4f); /* over: as outside a reload */
        it.watch.mag = 0; it.reload_joints_n = it.reload_keys_n = 0; it.reload_hidden[0] = 0; pack.n -= 3; aim->unit = 0;
        for (int i = 0; i < 90; i++) Tick();
    }
    { /* level is the helldiver's own: with nothing to shoot the gun leans with their torso, as a jump pack leans them, not with the ground */
        const float* w = pack.world[Node(10, Hash("gpitch"))];
        foe_there = 0; for (int i = 0; i < 150; i++) Tick();
        CHECK(g_tracks[0].aim.out == 1 && fabsf(w[9]) < 0.03f);
        leaning = 0.3f; for (int i = 0; i < 150; i++) Tick();
        CHECK(g_tracks[0].aim.out == 1 && fabsf(w[9] - sinf(0.3f)) < 0.05f);
        leaning = 0; for (int i = 0; i < 150; i++) Tick();
        CHECK(fabsf(w[9]) < 0.03f);
        foe_there = 1; for (int i = 0; i < 120; i++) Tick(); foe_there = 0;
    }
    { /* lying flat, as in a dive, it folds away until there is something to shoot; after the air it waits a moment */
        Aim* aim = &g_tracks[0].aim;
        aim->spent = aim->loaded = 0; aim->reload = 0;
        for (int i = 0; i < 120; i++) Tick();
        CHECK(aim->out == 1);
        lying = 1; for (int i = 0; i < 420; i++) Tick();
        CHECK(aim->out == 0 && aim->angle[0] == 0); /* nor does it look about under there */
        foe_there = 1; const int was = shots; for (int i = 0; i < 180; i++) Tick();
        CHECK(aim->out == 1 && shots > was);
        foe_there = 0; for (int i = 0; i < 180; i++) Tick();
        CHECK(aim->out == 0);
        lying = 0; for (int i = 0; i < 120; i++) Tick();
        CHECK(aim->out == 1);
        airborne = 1; for (int i = 0; i < 90; i++) Tick();
        airborne = 0; for (int i = 0; i < 20; i++) Tick();
        CHECK(aim->out == 0);
        for (int i = 0; i < 90; i++) Tick();
        CHECK(aim->out == 1);
    }
    /* it goes where the body goes, also when the pack lags behind, and a piece at the eye is not shown */
    for (int i = 0; i < body.n; i++) { body.world[i][12] += 3; body.world[i][14] += 1; }
    Tick(); CHECK(Off(2, 3, 1) < 0.001f && Off(4, 3, 1) < 0.001f);
    Back(3, 1); eye[0] = 3; eye[1] = 0.05f; eye[2] = 2.75f; Tick();
    CHECK(pack.local[Node(10, Hash("suit_helmet"))][12] < 0.01f && pack.local[Node(10, Hash("suit_shin_l"))][12] > 2);
    eye[1] = -3; Tick(); CHECK(pack.local[Node(10, Hash("suit_helmet"))][12] > 2);
    /* half off and on again: no jump. Then off for good, onto the ground */
    wears = 0;
    for (int i = 0; i < 40; i++)
    {
        Tick();
        if (!SuitWearer(2, NULL)) CHECK(shows == 1);
    }
    CHECK(SuitClosed(2) > 0 && SuitClosed(2) < 1);
    wears = 2; for (int i = 0; i < 200; i++) Tick();
    CHECK(SuitClosed(2) == 1 && Off(0, 3, 1) < 0.001f);
    wears = 0; Back(5, -1.28f); const int n = updates;
    for (int i = 0; i < 100; i++) Tick();
    CHECK(SuitClosed(2) == 0 && SuitWearer(2, NULL) == 0 && updates < n + 85);
    for (int k = 0; k < PARTS; k++) { const float* l = pack.local[2 + 2 * k]; for (int a = 0; a < 3; a++) CHECK(fabsf(l[9 + a] - (parts[k].in[a] - boss[a])) < 0.001f && fabsf(l[12 + a] - 1) < 0.001f); CHECK(l[0] < -0.999f && l[4] < -0.999f); }
    /* a half turn that a moving body pushes over the line keeps turning the same way */
    float a[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, b[12], turn[4] = {0}, out[12], last = 0;
    for (int i = 0; i <= 40; i++)
    {
        const float angle = 3.0f + 0.01f * (float)i;
        const float r[12] = {cosf(angle), sinf(angle), 0, -sinf(angle), cosf(angle), 0, 0, 0, 1}; memcpy(b, r, sizeof b);
        CHECK(SuitBlend(a, b, NULL, 0.5f, turn, out));
        const float now = atan2f(out[1], out[0]); CHECK(i == 0 || fabsf(now - last) < 0.02f); CHECK(fabsf(now - angle / 2) < 0.01f); last = now;
    }
    CHECK(shows == 2);
    wears = 2;
    const int before_drop = hides;
    for (int i = 0; i < 180; i++) Tick();
    CHECK(hides == before_drop + 1 && shows == 2);
    g_tracks[0].entity = 0; Tick();
    CHECK(SuitClosed(2) == 0 && shows == 3);

    /* Reuse the slot, then lose the local wearer before the next pack check. */
    g_tracks[0].entity = wears = 3;
    for (int i = 0; i < 180; i++) Tick();
    CHECK(hides == before_drop + 2);
    g_body = 0; Tick(); CHECK(shows == 4);
    g_body = 1;
    for (int i = 0; i < 180; i++) Tick();
    SuitsClear(); SuitsClear(); CHECK(shows == 5);
    Tick();
    for (int i = 0; i < 180; i++) Tick();
    body_gone = 1; SuitsClear(); CHECK(shows == 5);
    body_gone = 0; it.suit_hides = 0;
    const int without = hides;
    Tick();
    for (int i = 0; i < 180; i++) Tick();
    CHECK(SuitClosed(3) == 1 && hides == without);
    puts(bad ? "suit FAILED" : "suit ok");
    return bad != 0;
}
