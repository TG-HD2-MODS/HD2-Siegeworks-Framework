/* The game's own muzzle flash on a shot that a gun of ours fires by itself. After Backtalk by Cookie-oven (CookiesJar): the effect is
 * made once in a copy of ours, then placed and set off for each shot through the engine's world functions, the table at
 * [[game.dll+3326308]+8], in the order the game's fire code does it:
 *   +280 make(world, effect, pose) -> id   +330 place(world, id, pose)   +2F8 set off(world, id, event, 0, how fast it moves)
 *   +2B8 alive(world, id)                  +2A0 take away(world, id)     +300 does this effect know this event
 * Each but alive and +300 puts one order in the world's queue. Every function is checked by its bytes first; if one differs: no flash. */
#include "works.h"

#define FX_WORLD 0x346BFA0u  /* game.dll: the world its own effects go into */
#define FX_ENGINE 0x3326308u /* game.dll: the engine's API */
#define FX_QUEUE 0x230048u
#define FX_SYSTEM 0x230888u
#define FX_EVENT 0xF5EACFD8u /* what sets a muzzle flash off */
#define QUEUE_ROOM 4000u     /* the engine stops the game at 8192 orders */
#define YOUNG 0.1f           /* seconds: just ordered, the engine has not made it yet */

typedef uint32_t (*FxMake)(uintptr_t world, uint64_t effect, const float* pose);
typedef void (*FxPlace)(uintptr_t world, uint32_t id, const float* pose);
typedef void (*FxFire)(uintptr_t world, uint32_t id, uint32_t event, const float* at, const float* velocity);
typedef uint8_t (*FxAlive)(uintptr_t world, uint32_t id);
typedef void (*FxAway)(uintptr_t world, uint32_t id);
typedef uint8_t (*FxKnows)(uintptr_t world, uint64_t effect, uint32_t event);
static struct { int state; FxMake make; FxPlace place; FxFire fire; FxAlive alive; FxAway away; FxKnows knows; uintptr_t game, world; } g_fx;
static struct { uint32_t id; float age; uintptr_t world; } g_flash[MAX_TRACKS][MAX_BURNS];

static int Read(HfMod* mod, uintptr_t at, void* out, size_t n) { return at >= 0x10000 && HF_API(mod)->read(at, out, n) == 0; }

static int Ready(HfMod* mod)
{
    static const struct { uint32_t at, is; const char* pin; } fn[6] = {
        {0x280u, 0x337D60u, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 49 8B F0 48 8B EA"},
        {0x330u, 0x337F10u, "4C 8D 89 40 00 17 00 B8 01 00 00 00 F0 41 0F C1 81 08 00 0C 00 3D 00 20"},
        {0x2F8u, 0x337E50u, "4C 8D 91 40 00 17 00 B8 01 00 00 00 F0 41 0F C1 82 08 00 0C 00 3D 00 20"},
        {0x2B8u, 0x338270u, "48 83 EC 28 48 8B 89 88 08 23 00 48 8B 01 FF 90 B0 00 00 00"},
        {0x2A0u, 0x3380C0u, "4C 8D 81 40 00 17 00 B8 01 00 00 00 F0 41 0F C1 80 08 00 0C 00 3D 00 20 00 00 72 0B C7 04 25 00 00 00 00 4F"},
        {0x300u, 0x338250u, "48 8B 89 88 08 23 00 48 8B 01 48 FF A0 C0 00 00 00"}};
    const HfApi* hf = HF_API(mod);
    uint64_t engine = 0, api = 0, f[6] = {0};
    if (g_fx.state != 0) return g_fx.state > 0;
    g_fx.state = -1;
    const uintptr_t exe = hf->module_base != NULL ? hf->module_base("helldivers2.exe", NULL) : 0;
    g_fx.game = exe != 0 ? hf->module_base("game.dll", NULL) : 0;
    int ok = g_fx.game != 0 && hf->code_matches != NULL && Read(mod, g_fx.game + FX_ENGINE, &engine, 8) && Read(mod, (uintptr_t)engine + 8u, &api, 8);
    for (int k = 0; ok && k < 6; k++) ok = Read(mod, (uintptr_t)api + fn[k].at, &f[k], 8) && f[k] == exe + fn[k].is && hf->code_matches(exe + fn[k].is, fn[k].pin);
    if (ok)
    {
        g_fx.make = (FxMake)(uintptr_t)f[0]; g_fx.place = (FxPlace)(uintptr_t)f[1]; g_fx.fire = (FxFire)(uintptr_t)f[2];
        g_fx.alive = (FxAlive)(uintptr_t)f[3]; g_fx.away = (FxAway)(uintptr_t)f[4]; g_fx.knows = (FxKnows)(uintptr_t)f[5];
        g_fx.state = 1;
    }
    hf->log(mod, "muzzle flashes: %s", ok ? "the engine's functions are as read" : "OFF this session, an engine function is not the one that was read");
    return ok;
}

/* The world for effects now, or 0. What was made in another one went with it. */
static uintptr_t FxWorld(HfMod* mod)
{
    uint64_t w = 0, system = 0;
    uint32_t queued = 0;
    if (!Read(mod, g_fx.game + FX_WORLD, &w, 8) || w < 0x10000 || (w & 7) != 0) return 0;
    if (!Read(mod, (uintptr_t)w + FX_SYSTEM, &system, 8) || system < 0x10000) return 0;
    return Read(mod, (uintptr_t)w + FX_QUEUE, &queued, 4) && queued < QUEUE_ROOM ? (uintptr_t)w : 0;
}

static void Why(HfMod* mod, const Track* t, const char* why)
{
    static int told;
    if (told++ < 20) HF_API(mod)->log(mod, "%s: no flash: %s", t->item->key, why);
}

/* One shot of track t, for its line n. weapon: whose flash. pose: the muzzle in the world, 4x4. 0: it could not be shown. */
int FlashShot(HfMod* mod, const Track* t, int n, uint64_t weapon, const float pose[16])
{
    static const float still[3] = {0.0f, 0.0f, 0.0f};
    if (!Ready(mod)) return 0;
    const uintptr_t world = FxWorld(mod);
    const HfProjectileWeapon* gun = world != 0 ? hf_record(mod, weapon, HfProjectileWeapon) : NULL; /* get_live reads no field of eight bytes */
    const uint64_t effect = gun != NULL ? gun->muzzle_flash : 0;
    const int slot = (int)(t - g_tracks);
    if (effect == 0) { Why(mod, t, world == 0 ? "the effects' world is not there or full" : gun == NULL ? "that weapon's record could not be read" : "that weapon has no flash"); return 0; }
    if (g_flash[slot][n].world != world) g_flash[slot][n].id = 0;
    if (g_flash[slot][n].id == 0 || (g_flash[slot][n].age > YOUNG && !g_fx.alive(world, g_flash[slot][n].id)))
    {
        g_flash[slot][n].id = 0;
        if (!g_fx.knows(world, effect, FX_EVENT)) { Why(mod, t, "the engine does not know its flash, its package may not be held"); return 0; }
        const uint32_t id = g_fx.make(world, effect, pose);
        if (id == 0 || id == UINT32_MAX) { Why(mod, t, "the engine refused it"); return 0; }
        g_flash[slot][n].id = id; g_flash[slot][n].age = 0.0f; g_flash[slot][n].world = world;
    }
    g_fx.place(world, g_flash[slot][n].id, pose);
    g_fx.fire(world, g_flash[slot][n].id, FX_EVENT, NULL, still);
    return 1;
}

void FlashAge(const Track* t, int n, float dt) { g_flash[t - g_tracks][n].age += dt; }

void FlashOff(HfMod* mod, const Track* t)
{
    for (int n = 0; n < MAX_BURNS; n++)
    {
        const uint32_t id = g_flash[t - g_tracks][n].id;
        g_flash[t - g_tracks][n].id = 0;
        if (id != 0 && g_fx.state > 0 && FxWorld(mod) == g_flash[t - g_tracks][n].world) g_fx.away(g_flash[t - g_tracks][n].world, id);
    }
}
