/* The driver's view of a vehicle of ours: further back, higher and wider than the game's, for things that are bigger than what they are
 * made from. The game puts its camera in place each frame, before the step that draws; here it is moved on, just before that step. It
 * still looks at what the game's camera looked at, so the aim stays true. */
#include "works.h"
#include <stdatomic.h>

#define RENDER_STEP 0x689BC0u    /* helldivers2.exe */
#define RENDER_STEP_IS "48 83 EC 58 33 C0 4C 8D 05 EB 71 00 01 48 89 44 24 30 48 8D 54 24 40 89 44 24 38 48 81 C1 90 01"
#define WORLD_UNITS 0x2305B8u    /* a count, then (at +8) the units */
#define WORLD_LAST_VIEW 0x230920u
#define CAMERA_GRAPH 0x18u       /* its scene graph, then its joint in it */
#define CAMERA_FOV 0x34u
#define GRAPH_WORLD 0x28u
#define REACH 60.0f              /* metres: where the new view crosses the game's */
#define EASE 0.4f                /* seconds from one view to the other */
#define CAMERAS 8

static HfMod* g_mod;
static void (*g_step)(void* app);
static HfFn_CameraWorldToScreen g_project;
static float g_want[4], g_blend;           /* what the update thread asks for */
static uint32_t g_camera;                  /* the unit that carries the camera, while the view is changed */
static int g_wait, g_told;
static float g_wrote[16], g_game[16];      /* our pose, and the one of the game it was made from */
static int g_away;                         /* frames that were not seen from our pose */
static void* volatile g_seen[CAMERAS];     /* cameras the game drew markers for */
static volatile _Atomic int g_seen_n;
static void* g_lens; static float g_fov_game, g_fov_ours;
static float g_marks[MAX_LOCKS][3];       /* what to mark on the screen */
static volatile _Atomic int g_marks_n;

static int Read(uintptr_t from, void* to, size_t size) { return from >= 0x10000 && HF_API(g_mod)->read(from, to, size) == 0; }

static float* Project(float* out, void* camera, const float* position, int32_t width, int32_t s5)
{
    int n = g_seen_n, known = camera == NULL;
    for (int i = 0; i < CAMERAS && !known; i++) known = g_seen[i] == camera;
    if (!known) { g_seen[n % CAMERAS] = camera; g_seen_n = (n + 1) % CAMERAS; }
    return g_project(out, camera, position, width, s5);
}

/* The unit with a camera that is where the last frame was seen from. */
static uint32_t FindCamera(const uint8_t* world)
{
    HfFn_UnitNumCameras cameras = hf_fn_UnitNumCameras(g_mod);
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(g_mod);
    HfFn_UnitLocalPose pose = hf_fn_UnitLocalPose(g_mod);
    uint32_t count = 0, best = 0;
    uint64_t units = 0;
    float last[16], near = 1.0f;
    if (!cameras || !find || !pose || !Read((uintptr_t)world + WORLD_UNITS, &count, 4) || !Read((uintptr_t)world + WORLD_UNITS + 8, &units, 8) || !Read((uintptr_t)world + WORLD_LAST_VIEW, last, sizeof last) || count > 100000) return 0;
    for (uint32_t i = 0; i < count; i++)
    {
        uint64_t unit;
        uint32_t handle;
        if (!Read((uintptr_t)units + 8u * (uintptr_t)i, &unit, 8) || !Read((uintptr_t)unit + 8, &handle, 4) || handle == 0 || find(handle) != (void*)(uintptr_t)unit || cameras(handle) == 0) continue;
        const float* p = pose(handle, 0);
        if (p == NULL) continue;
        float x = p[9] - last[12], y = p[10] - last[13], z = p[11] - last[14], far = x * x + y * y + z * z;
        if (far < near) { near = far; best = handle; }
    }
    return best;
}

static int Unit3(float v[3])
{
    float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(length > 1e-4f)) return 0;
    for (int i = 0; i < 3; i++) v[i] /= length;
    return 1;
}
static void Cross(const float a[3], const float b[3], float out[3]) { for (int i = 0; i < 3; i++) out[i] = a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3]; }

/* A local pose: right, forward, up, place, size. Never lower than the game's, which is where the ground is. */
int ViewPose(const float game[16], float back, float up, float side, float out[16])
{
    float ahead[3], right[3], above[3];
    memcpy(out, game, 16 * sizeof(float));
    for (int i = 0; i < 3; i++) out[9 + i] = game[9 + i] - game[3 + i] * back + game[i] * side;
    out[11] = fmaxf(out[11], game[11]) + up;
    for (int i = 0; i < 3; i++) ahead[i] = game[9 + i] + game[3 + i] * REACH - out[9 + i];
    if (!Unit3(ahead)) return 0;
    Cross(ahead, game + 6, right);
    if (!Unit3(right)) return 0;
    Cross(right, ahead, above);
    memcpy(out, right, sizeof right); memcpy(out + 3, ahead, sizeof ahead); memcpy(out + 6, above, sizeof above);
    for (int i = 0; i < 12; i++) if (!isfinite(out[i])) return 0;
    return 1;
}

/* The camera's own numbers, once it is known to sit on the unit. */
static void* Lens(const float now[16], const float last[16])
{
    for (int i = 0; i < CAMERAS; i++)
    {
        struct { uint64_t graph; int32_t joint; } at;
        uint64_t poses;
        float p[3], fov;
        uintptr_t camera = (uintptr_t)g_seen[i];
        if (!Read(camera + CAMERA_GRAPH, &at, 12) || at.joint < 0 || at.joint > 4096 || !Read((uintptr_t)at.graph + GRAPH_WORLD, &poses, 8) || !Read((uintptr_t)poses + (uintptr_t)at.joint * 64u + 48u, p, sizeof p)) continue;
        const float* const at_unit[2] = {now + 9, last + 9}; /* it may still be where the last frame had it */
        int here = 0;
        for (int k = 0; k < 2; k++) here |= fabsf(p[0] - at_unit[k][0]) + fabsf(p[1] - at_unit[k][1]) + fabsf(p[2] - at_unit[k][2]) < 0.3f;
        if (!here || !Read(camera + CAMERA_FOV, &fov, 4) || !(fov > 0.05f && fov < 2.6f)) continue;
        return (void*)camera;
    }
    return NULL;
}
static void Widen(void* camera, float times)
{
    HfFn_CameraSyncFrustum sync = hf_fn_CameraSyncFrustum(g_mod);
    float now;
    if (camera == NULL || sync == NULL || !Read((uintptr_t)camera + CAMERA_FOV, &now, 4)) return;
    if (camera != g_lens || now != g_fov_ours) g_fov_game = now; /* the game set it since */
    g_lens = camera;
    g_fov_ours = fminf(g_fov_game * times, 2.2f);
    if (g_fov_ours == now) return;
    memcpy((uint8_t*)camera + CAMERA_FOV, &g_fov_ours, 4);
    sync(camera);
}

/* Where a point is on a screen 1080 high, from its middle. The camera is a local pose. 0: behind it. */
int ViewPlace(const float camera[16], float fov, const float at[3], float out[2])
{
    float in[3] = {0.0f, 0.0f, 0.0f};
    for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) in[r] += (at[k] - camera[9 + k]) * camera[3 * r + k];
    if (!(in[1] > 0.5f) || !(fov > 0.05f && fov < 3.0f)) return 0;
    const float k = 540.0f / tanf(fov * 0.5f) / in[1];
    out[0] = in[0] * k; out[1] = -in[2] * k;
    return 1;
}
void ViewMarks(int n, float (*at)[3])
{
    if (n > MAX_LOCKS) n = MAX_LOCKS;
    g_marks_n = 0;
    if (n > 0) memcpy(g_marks, at, (size_t)n * sizeof g_marks[0]);
    g_marks_n = n;
}
static void Mark(const float camera[16])
{
    float at[MAX_LOCKS][2];
    int n = 0, all = g_marks_n;
    for (int i = 0; i < all && g_lens != NULL; i++) n += ViewPlace(camera, g_fov_ours, g_marks[i], at[n]);
    if (all > 0) HudMarks(n, at);
}

static void Move(void)
{
    if (g_blend <= 0.0f) { if (g_camera != 0 && hf_fn_UnitFromHandle(g_mod) != NULL && hf_fn_UnitFromHandle(g_mod)(g_camera) != NULL) Widen(g_lens, 1.0f); g_camera = 0; g_lens = NULL; return; }
    HfFn_MainWorld main_world = hf_fn_MainWorld(g_mod);
    HfFn_UnitFromHandle find = hf_fn_UnitFromHandle(g_mod);
    HfFn_UnitLocalPose pose = hf_fn_UnitLocalPose(g_mod);
    HfFn_UnitSetLocalPose place = hf_fn_UnitSetLocalPose(g_mod);
    HfFn_UpdateUnit update = hf_fn_UpdateUnit(g_mod);
    uint8_t* world = main_world != NULL ? main_world() : NULL;
    if (world == NULL || !find || !pose || !place || !update) return;
    if (g_camera != 0 && find(g_camera) == NULL) { g_camera = 0; g_lens = NULL; }
    float seen[3];
    if (g_camera != 0 && Read((uintptr_t)world + WORLD_LAST_VIEW + 48, seen, sizeof seen) && fabsf(seen[0] - g_wrote[9]) + fabsf(seen[1] - g_wrote[10]) + fabsf(seen[2] - g_wrote[11]) > 3.0f)
    {
        if (++g_away > 10) { g_camera = 0; g_lens = NULL; g_wait = 2; } /* the game looks through another one now */
    }
    else g_away = 0;
    if (g_camera == 0)
    {
        if (g_wait > 0) { g_wait--; return; }
        g_camera = FindCamera(world);
        if (!g_told) { g_told = 1; HF_API(g_mod)->log(g_mod, "view: the camera is %s", g_camera != 0 ? "found and moved back" : "NOT found yet"); }
        if (g_camera == 0) { g_wait = 30; return; }
        g_away = 0;
    }
    float game[16], ours[16], k = g_blend * g_blend * (3.0f - 2.0f * g_blend);
    const float* p = pose(g_camera, 0);
    if (p == NULL) return;
    memcpy(game, p, 15 * sizeof(float)); game[15] = 0.0f;
    Widen(Lens(game, g_wrote), 1.0f + (g_want[2] - 1.0f) * k);
    if (!memcmp(game, g_wrote, 12 * sizeof(float))) memcpy(game, g_game, sizeof game); /* the game did not touch it: it is ours already */
    memcpy(g_game, game, sizeof game);
    if (!ViewPose(game, g_want[0] * k, g_want[1] * k, g_want[3] * k, ours)) return;
    place(g_camera, 0, ours);
    update(world, find(g_camera));
    memcpy(g_wrote, ours, sizeof ours);
    Mark(ours);
}
static void Step(void* app) { SuitsDraw(g_mod); Move(); g_step(app); }

void ViewTick(HfMod* mod, float dt)
{
    const Track* in = NULL;
    for (int crewed = 1; crewed >= 0; crewed--) /* a gunner of ours before the driver */
        for (int i = 0; i < MAX_TRACKS && in == NULL; i++)
        {
            const Track* t = &g_tracks[i];
            if (t->entity != 0 && t->unit != 0 && t->item->view[2] > 0.0f && t->item->crewed == crewed && Aboard(mod, t->entity)) in = t;
        }
    for (int k = 0; in != NULL && k < 4; k++)
    {
        const float to = in->item->view_dug[2] > 0.0f ? in->item->view[k] + (in->item->view_dug[k] - in->item->view[k]) * in->dig : in->item->view[k];
        g_want[k] = g_blend > 0.0f ? g_want[k] + (to - g_want[k]) * fminf(1.0f, dt * 6.0f) : to;
    }
    g_blend = fmaxf(0.0f, fminf(1.0f, g_blend + (in != NULL ? dt : -dt) / EASE));
}

/* Where the player looks from, and where to. */
int ViewLook(HfMod* mod, float from[3], float dir[3])
{
    HfFn_MainWorld world = hf_fn_MainWorld(mod);
    const uint8_t* w = world != NULL ? world() : NULL;
    float last[16], length;
    if (w == NULL || (uintptr_t)w < 0x10000 || HF_API(mod)->read((uintptr_t)w + WORLD_LAST_VIEW, last, sizeof last) != 0) return 0;
    length = sqrtf(last[4] * last[4] + last[5] * last[5] + last[6] * last[6]);
    if (!(length > 0.5f && length < 2.0f)) return 0;
    for (int k = 0; k < 3; k++) { from[k] = last[12 + k]; dir[k] = last[4 + k] / length; }
    return 1;
}

void ViewClear(void)
{
    g_blend = 0.0f;
    g_camera = 0; g_wait = g_away = 0;
    g_lens = NULL;
    g_marks_n = 0;
    for (int i = 0; i < CAMERAS; i++) g_seen[i] = NULL; /* the world they were in is gone */
}

void ViewAdd(const HfApi* hf, HfMod* mod)
{
    int any = 0;
    for (int i = 0; i < g_item_count; i++) any |= g_items[i]->id != 0 && (g_items[i]->view[2] > 0.0f || g_items[i]->pieces_n > 0);
    if (!any) return;
    g_mod = mod;
    uintptr_t exe = hf->module_base("helldivers2.exe", NULL);
    if (exe == 0 || !hf->code_matches(exe + RENDER_STEP, RENDER_STEP_IS) || hf->hook_ex(mod, exe + RENDER_STEP, (void*)Step, (void**)&g_step, 0) != 0) { hf->log(mod, "view: vehicles keep the game's camera, and suits do NOT open: %s", hf->last_log(mod)); return; }
    if (hf_hook_CameraWorldToScreen(mod, Project, &g_project, 0) != 0) hf->log(mod, "view: it is NOT wider, only further back: %s", hf->last_log(mod));
}
