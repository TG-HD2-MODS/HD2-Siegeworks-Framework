/* Whether terrain or a building stands between two points: the game's own raycast. How it is found, checked and called was learned from
 * Backtalk by Cookie-oven (CookiesJar), whose folding gun has made thousands of casts with it. Any difference in the game's code: no casts. */
#include "works.h"

#define OUTSIDE 2.5f /* a cast starts this far on, past what the gun sits on */
#define MARGIN 1.5f /* a hit this close to the target is the target's own ground */
typedef struct Hit { float pos[3], normal[3], distance; uint32_t unit, actor, material, flags; } Hit;
_Static_assert(sizeof(Hit) == 0x2C, "the game writes hits of 0x2C bytes");
typedef uint32_t (*CastFn)(uint32_t query, const float* from, const float* dir, float length, uint32_t extra, Hit* hits, uint32_t most);

static CastFn g_cast;
static int g_state; /* 0 not looked up, 1 ready, -1 not this game */
static uintptr_t g_dll, g_exe;

static int Read(HfMod* mod, uintptr_t at, void* out, size_t n) { return at >= 0x10000 && HF_API(mod)->read(at, out, n) == 0; }

static int SetUp(HfMod* mod)
{
    static const uint8_t fetch[20] = {0x48, 0x8B, 0x45, 0x08, 0x33, 0xD2, 0xB9, 0x2B, 0xB8, 0x26, 0x4C, 0xFF, 0xD0, 0x48, 0x89, 0x05, 0x4B, 0x87, 0xE3, 0x02};
    static const uint8_t head[16] = {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x70, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x70};
    const HfApi* hf = HF_API(mod);
    uint8_t b[20];
    uint64_t api = 0, cast = 0;
    if (g_state != 0) return g_state;
    uintptr_t dll = hf->module_base("game.dll", NULL), exe = hf->module_base("helldivers2.exe", NULL);
    if (dll == 0 || exe == 0) return 0;
    if (!Read(mod, dll + 0x4EDBC9u, b, 20) || memcmp(b, fetch, 20) != 0) { hf->log(mod, "sight: the raycast is not where it was, so guns that aim by themselves see through walls"); return g_state = -1; }
    if (!Read(mod, dll + 0x3326328u, &api, 8) || api < 0x10000) return 0;
    if (!Read(mod, (uintptr_t)api + 0x68u, &cast, 8) || cast != exe + 0x77DEC0u || !Read(mod, (uintptr_t)cast, b, 16) || memcmp(b, head, 16) != 0) { hf->log(mod, "sight: the raycast is another function, so guns that aim by themselves see through walls"); return g_state = -1; }
    g_dll = dll; g_exe = exe; g_cast = (CastFn)(uintptr_t)cast;
    return g_state = 1;
}

/* The game frees its query at a mission's end but leaves the number, and a cast with a freed one crashes: its record is read each time. */
static uint32_t Query(HfMod* mod)
{
    uint64_t game = 0, world = 0, scene = 0;
    uint32_t h = 0, rec[5];
    if (SetUp(mod) != 1 || HF_API(mod)->game_state(mod) != HF_STATE_MISSION) return 0;
    if (!Read(mod, g_dll + 0x3326340u, &game, 8) || !Read(mod, (uintptr_t)game + 0x10E8u, &world, 8) || world == 0) return 0;
    if (!Read(mod, (uintptr_t)game + 0x793A5F0u, &h, 4) || !(h & 0x80000000u) || (h & 0x7FFFFFFFu) >= 4096u) return 0;
    if (!Read(mod, g_exe + 0x27B9440u + (uintptr_t)(h & 0x7FFFFFFFu) * 20u, rec, sizeof rec) || rec[0] >= 4u || rec[1] != 1u || rec[2] != 3u || rec[3] != 0x393D9518u || rec[4] != 0x80000009u) return 0;
    if (!Read(mod, g_exe + 0x27BA870u + (uintptr_t)rec[0] * 0xB0u + 0x20u, &scene, 8) || scene < 0x10000) return 0;
    return h;
}

/* The first hit from a point along a direction of length 1: how far it is, or -1: nothing, or it can't be asked now. */
static float Contact(HfMod* mod, const float from[3], const float dir[3], float length, float at[3], uint32_t* unit, uint32_t* actor)
{
    Hit hits[5];
    const uint32_t query = length > 0.05f && length < 2000.0f ? Query(mod) : 0;
    if (query == 0) return -1.0f;
    memset(hits, 0, sizeof hits);
    if (g_cast(query, from, dir, length, 0, hits, 5) == 0 || !(hits[0].distance >= 0.0f)) return -1.0f;
    if (at != NULL) memcpy(at, hits[0].pos, 12);
    if (unit) *unit = hits[0].unit;
    if (actor) *actor = hits[0].actor;
    return hits[0].distance;
}

ShotCast GunCast = Contact;

float SightRay(HfMod* mod, const float from[3], const float dir[3], float length, float at[3])
{
    return GunCast(mod,from,dir,length,at,NULL,NULL);
}

int SightBlocked(HfMod* mod, const float from[3], const float to[3])
{
    float dir[3], length = 0.0f;
    for (int k = 0; k < 3; k++) { dir[k] = to[k] - from[k]; length += dir[k] * dir[k]; }
    length = sqrtf(length);
    if (!(length > 0.05f)) return 0;
    for (int k = 0; k < 3; k++) dir[k] /= length;
    if (length < OUTSIDE + MARGIN) return 0;
    const float start[3] = {from[0] + dir[0] * OUTSIDE, from[1] + dir[1] * OUTSIDE, from[2] + dir[2] * OUTSIDE};
    const float hit = SightRay(mod, start, dir, length - OUTSIDE, NULL);
    return hit >= 0.0f && hit < length - OUTSIDE - MARGIN;
}
