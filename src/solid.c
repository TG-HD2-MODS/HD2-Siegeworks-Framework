/* Invisible solid boxes: a game unit's collision box, stretched by the pose it is spawned with. See solid.h. */
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "solid.h"

#define UNIT_TYPE 0xE0A48D0BE9A7453Full
#define HANDLE_AT 8        /* where a unit object keeps its handle */
#define PLACE_SLACK 0.05f  /* metres a spawned unit may stand from where it was asked for */
#define DEGREES (3.14159265358979f / 180.0f)

/* Everything a box needs from the engine, so nothing is spawned that could not be checked and taken away again. */
typedef struct Engine
{
    HfFn_MainWorld world;
    HfFn_CanGetResource can_get;
    HfFn_WorldSpawnUnit spawn;
    HfFn_UnitFromHandle from_handle;
    HfFn_UnitNumSceneGraphItems nodes;
    HfFn_UnitNodeWorldPosition node_at;
    HfFn_WorldQueueUnitsDestroy destroy;
} Engine;

static int Find(HfMod* mod, Engine* e)
{
    e->world = hf_fn_MainWorld(mod);
    e->can_get = hf_fn_CanGetResource(mod);
    e->spawn = hf_fn_WorldSpawnUnit(mod);
    e->from_handle = hf_fn_UnitFromHandle(mod);
    e->nodes = hf_fn_UnitNumSceneGraphItems(mod);
    e->node_at = hf_fn_UnitNodeWorldPosition(mod);
    e->destroy = hf_fn_WorldQueueUnitsDestroy(mod);
    return e->world && e->can_get && e->spawn && e->from_handle && e->nodes && e->node_at && e->destroy;
}

/* Only the low byte of the answer counts; the type already says so. */
static int Loaded(const Engine* e, uint64_t resource)
{
    return e->can_get(UNIT_TYPE, resource) != 0;
}

SolidState SolidLoad(HfMod* mod, const char* package, const char* unit)
{
    const HfApi* hf = HF_API(mod);
    Engine e;
    int state;
    /* an older HellForge has a shorter table */
    if (hf->size < offsetof(HfApi, load_package) + sizeof(hf->load_package)) return SOLID_FAILED;
    state = hf->load_package(mod, hf->resource_hash(package));
    if (state == HF_PACKAGE_LOADING) return SOLID_LOADING;
    if (state != HF_PACKAGE_RESIDENT || !Find(mod, &e) || !Loaded(&e, hf->resource_hash(unit))) return SOLID_FAILED;
    return SOLID_READY;
}

void SolidPose(const SolidBox* box, float pose[16])
{
    const float shape[3] = {SOLID_SHAPE_X, SOLID_SHAPE_Y, SOLID_SHAPE_Z};
    const float middle[3] = {SOLID_SHAPE_MIDDLE};
    float cy = cosf(box->yaw * DEGREES), sy = sinf(box->yaw * DEGREES);
    float cp = cosf(box->pitch * DEGREES), sp = sinf(box->pitch * DEGREES);
    /* where x, y and z point after the pitch and then the yaw */
    const float axis[3][3] = {{cp * cy, cp * sy, sp}, {-sy, cy, 0.0f}, {-sp * cy, -sp * sy, cp}};
    memset(pose, 0, 16 * sizeof *pose);
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            pose[4 * i + k] = axis[i][k] * (box->half[i] / shape[i]);
    /* the place is set back so that the shape's middle lands on the box's */
    for (int k = 0; k < 3; k++)
        pose[12 + k] = box->middle[k] - (middle[0] * pose[k] + middle[1] * pose[4 + k] + middle[2] * pose[8 + k]);
    pose[15] = 1.0f;
}

void* SolidWorld(HfMod* mod)
{
    HfFn_MainWorld world = hf_fn_MainWorld(mod);
    return world ? world() : NULL;
}

/* Whether node 0 of a new unit is where it was asked for. A unit without nodes has no address to read. */
static int InPlace(HfMod* mod, const Engine* e, uint32_t unit, const float* place)
{
    const float* at;
    float is[3], far2 = 0.0f;
    if (e->nodes(unit) == 0) return 0;
    at = e->node_at(unit, 0);
    if (!at || HF_API(mod)->read((uintptr_t)at, is, sizeof is) != 0) return 0;
    for (int k = 0; k < 3; k++) far2 += (is[k] - place[k]) * (is[k] - place[k]);
    return far2 <= PLACE_SLACK * PLACE_SLACK; /* false for NaN too */
}

uint32_t SolidPut(HfMod* mod, const char* unit, const SolidBox* box)
{
    Engine e;
    void* world;
    void* object;
    float pose[16];
    uint64_t resource, none = 0;
    uint32_t handle;
    if (!(box->half[0] > 0.0f && box->half[1] > 0.0f && box->half[2] > 0.0f)) return 0;
    if (!Find(mod, &e) || !(world = e.world())) return 0;
    resource = HF_API(mod)->resource_hash(unit);
    /* asked before every spawn: spawning what is not loaded crashes the game */
    if (!Loaded(&e, resource)) return 0;
    SolidPose(box, pose);
    object = e.spawn(world, &resource, &none, pose, 0, 0, 1, 0);
    if (!object) return 0;
    memcpy(&handle, (const char*)object + HANDLE_AT, sizeof handle);
    if (InPlace(mod, &e, handle, pose + 12)) return handle;
    if (e.from_handle(handle)) e.destroy(world, &handle, 1);
    return 0;
}

int SolidTake(HfMod* mod, void* world, uint32_t* units, int count)
{
    Engine e;
    /* in another world the old one's units went with it */
    int here = Find(mod, &e) && world && e.world() == world;
    int taken = 0;
    for (int i = 0; i < count; i++)
    {
        /* one at a time, so a handle listed twice is found gone the second time */
        if (here && units[i] && e.from_handle(units[i]))
        {
            e.destroy(world, &units[i], 1);
            taken++;
        }
        units[i] = 0;
    }
    return taken;
}
