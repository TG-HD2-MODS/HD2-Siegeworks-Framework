/* Runs solid.c against a stand-in for HellForge and the engine. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "solid.h"

static HfApi api;
static struct { const HfApi* hf; } mod_object;
#define MOD ((HfMod*)&mod_object)
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

#define UNIT 0xE0A48D0BE9A7453Full
static uint64_t Hash(const char* n) { uint64_t h = 1469598103934665603ull; while (*n) h = (h ^ (uint8_t)*n++) * 1099511628211ull; return h; }
typedef struct Object { uint32_t head[4]; int alive; float pose[16]; } Object;
static Object objects[64];
static uint32_t n_objects;
static char worlds[2], *world = &worlds[0];
static int package_state = HF_PACKAGE_RESIDENT, can = 1, gives = 1, nodes = 1, drifts, missing;
static int Load(HfMod* m, uint64_t p) { CHECK(p == Hash("a/package")); return package_state; }
static void* World(void) { return world; }
static uint8_t Can(uint64_t t, uint64_t n) { CHECK(t == UNIT && n == Hash("a/collider")); return (uint8_t)can; }
static Object* Of(uint32_t h) { return h >= 100 && h < 100 + n_objects && objects[h - 100].alive ? &objects[h - 100] : NULL; }
static void* FromHandle(uint32_t h) { return Of(h); }
static void* Spawn(void* w, const uint64_t* r, const uint64_t* n, const float* p, uint32_t a, uint64_t b, uint8_t c, uint64_t d)
{
    CHECK(w == world && *r == Hash("a/collider") && *n == 0 && a == 0 && b == 0 && c == 1 && d == 0);
    if (!gives) return NULL;
    Object* o = &objects[n_objects++];
    o->head[2] = 99 + n_objects; o->alive = 1; memcpy(o->pose, p, 64); o->pose[12] += (float)drifts;
    return o;
}
static uint32_t Nodes(uint32_t h) { return (uint32_t)nodes; }
static const float* NodeAt(uint32_t h, int32_t n) { CHECK(nodes > 0 && n == 0); return Of(h) ? Of(h)->pose + 12 : NULL; }
static int destroyed;
static void Destroy(void* w, const uint32_t* u, uint32_t n) { CHECK(w == world && n > 0); for (uint32_t i = 0; i < n; i++) { CHECK(Of(u[i]) != NULL); if (Of(u[i])) Of(u[i])->alive = 0; destroyed++; } }
static uintptr_t Function(HfMod* m, const char* n)
{
    static const struct { const char* name; void* fn; } all[] = {{"MainWorld", (void*)World}, {"CanGetResource", (void*)Can}, {"WorldSpawnUnit", (void*)Spawn}, {"UnitFromHandle", (void*)FromHandle},
        {"UnitNumSceneGraphItems", (void*)Nodes}, {"UnitNodeWorldPosition", (void*)NodeAt}, {"WorldQueueUnitsDestroy", (void*)Destroy}};
    if (missing) return 0;
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) if (!strcmp(all[i].name, n)) return (uintptr_t)all[i].fn;
    printf("FAILED: %s is not among the functions of the brief\n", n); bad++; return 0;
}
static int Read(uintptr_t a, void* b, size_t n) { if (a < 0x10000) return 1; memcpy(b, (void*)a, n); return 0; }
static char last[400];
static void Log(HfMod* m, const char* f, ...) { snprintf(last, sizeof last, "%s", f); }

/* Where a corner of the game's own shape comes to with a pose, against where that corner of the box should be. */
static void Corners(const SolidBox* b)
{
    const double size[3] = {SOLID_SHAPE_X, SOLID_SHAPE_Y, SOLID_SHAPE_Z}, middle[3] = {SOLID_SHAPE_MIDDLE};
    double yaw = b->yaw * 3.14159265358979 / 180, pitch = b->pitch * 3.14159265358979 / 180;
    float m[16];
    SolidPose(b, m);
    CHECK(m[3] == 0 && m[7] == 0 && m[11] == 0 && m[15] == 1);
    for (int c = 0; c < 8; c++)
    {
        double s[3], w[3], at[3];
        for (int k = 0; k < 3; k++) { double sign = c >> k & 1 ? 1 : -1; s[k] = middle[k] + sign * size[k]; w[k] = sign * b->half[k]; }
        for (int k = 0; k < 3; k++) at[k] = s[0] * m[k] + s[1] * m[4 + k] + s[2] * m[8 + k] + m[12 + k];
        double x = w[0] * cos(pitch) - w[2] * sin(pitch), z = w[0] * sin(pitch) + w[2] * cos(pitch);
        double to[3] = {b->middle[0] + x * cos(yaw) - w[1] * sin(yaw), b->middle[1] + x * sin(yaw) + w[1] * cos(yaw), b->middle[2] + z};
        for (int k = 0; k < 3; k++) CHECK(fabs(at[k] - to[k]) < 2e-3);
    }
}

int main(void)
{
    mod_object.hf = &api;
    api.size = sizeof api; api.function = Function; api.read = Read; api.log = Log; api.load_package = Load; api.resource_hash = Hash;
    const SolidBox boxes[] = {{{0, 0, 0}, {1, 1, 1}, 0, 0}, {{10, -4, 500}, {6, 0.15f, 2.2f}, 90, 0}, {{-3, 7, 480}, {12.5f, 3, 0.1f}, 37, 0}, {{1, 2, 3}, {4, 1.5f, 0.05f}, 0, 30}, {{5, 5, 5}, {0.05f, 20, 3}, 37, -22}, {{5, 5, 5}, {40, 0.5f, 8}, 200, 12}};
    for (size_t i = 0; i < sizeof boxes / sizeof boxes[0]; i++) Corners(&boxes[i]);

    package_state = HF_PACKAGE_LOADING; CHECK(SolidLoad(MOD, "a/package", "a/collider") == SOLID_LOADING);
    package_state = 0; CHECK(SolidLoad(MOD, "a/package", "a/collider") == SOLID_FAILED);
    package_state = HF_PACKAGE_RESIDENT; CHECK(SolidLoad(MOD, "a/package", "a/collider") == SOLID_READY);
    can = 0; CHECK(SolidLoad(MOD, "a/package", "a/collider") == SOLID_FAILED && SolidPut(MOD, "a/collider", &boxes[1]) == 0 && n_objects == 0); can = 1;
    missing = 1; CHECK(SolidLoad(MOD, "a/package", "a/collider") == SOLID_FAILED && SolidPut(MOD, "a/collider", &boxes[1]) == 0 && SolidWorld(MOD) == NULL); missing = 0;
    CHECK(SolidWorld(MOD) == world);
    world = NULL; CHECK(SolidPut(MOD, "a/collider", &boxes[1]) == 0); world = &worlds[0];

    uint32_t u[6] = {0};
    for (int i = 0; i < 4; i++) { u[i] = SolidPut(MOD, "a/collider", &boxes[i]); CHECK(u[i] != 0 && Of(u[i]) != NULL); float m[16]; SolidPose(&boxes[i], m); CHECK(Of(u[i]) && !memcmp(Of(u[i])->pose, m, 64)); }
    gives = 0; CHECK(SolidPut(MOD, "a/collider", &boxes[4]) == 0); gives = 1;
    const SolidBox flat = {{0, 0, 0}, {1, 0, 1}, 0, 0}; uint32_t before = n_objects; CHECK(SolidPut(MOD, "a/collider", &flat) == 0 && n_objects == before);
    /* one that stands elsewhere, or has no nodes, is taken away again */
    drifts = 3; destroyed = 0; CHECK(SolidPut(MOD, "a/collider", &boxes[4]) == 0 && destroyed == 1); drifts = 0;
    nodes = 0; destroyed = 0; CHECK(SolidPut(MOD, "a/collider", &boxes[4]) == 0 && destroyed == 1); nodes = 1;

    Of(u[2])->alive = 0; /* gone by itself */
    destroyed = 0; CHECK(SolidTake(MOD, world, u, 6) == 3 && destroyed == 3);
    for (int i = 0; i < 6; i++) CHECK(u[i] == 0);
    CHECK(SolidTake(MOD, world, u, 6) == 0 && destroyed == 3 && SolidTake(MOD, world, u, 0) == 0);
    u[0] = SolidPut(MOD, "a/collider", &boxes[0]); u[1] = SolidPut(MOD, "a/collider", &boxes[1]);
    world = &worlds[1]; CHECK(SolidTake(MOD, &worlds[0], u, 2) == 0 && destroyed == 3 && u[0] == 0 && u[1] == 0);
    printf(bad ? "%d FAILED\n" : "solid: all checks passed\n", bad);
    return bad != 0;
}
