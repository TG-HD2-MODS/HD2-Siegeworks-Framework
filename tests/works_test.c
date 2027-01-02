/* Runs Siegeworks Framework and the real gear files against a stand-in for HellForge and the game: everything is added, called down, driven,
 * swapped, jumped with, thrown and worn. It shows the mod's own logic is right, not that the game does what the stand-in does. */
#include <stdarg.h>
#include "works.h"
#include "table_image.h"

int hellforge_mod_init(const HfApi* hf, HfMod* mod);
extern int g_test_key;
static HfApi api;
static int Matches(uintptr_t at, const char* pattern) { return pattern[0] != 0; }
static int loader_hooks; static uintptr_t loader_at;
static int HookAt(HfMod* m, uintptr_t at, void* detour, void** original, int32_t priority) { loader_hooks += at == loader_at; return 0; }
static int UnhookAt(HfMod* m, uintptr_t at) { return 0; }
static struct { const HfApi* hf; } mod_object;
#define MOD ((HfMod*)&mod_object)
static int bad, quiet = 1;
#define CHECK(x) do { if (!(x)) { bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static HfListener listeners[32];
static HfTickCallback tick;
static HfEventCallback code_ready, rows_ready, entities_ready;
static uint32_t state = HF_STATE_SHIP, role = HF_SESSION_SOLO;
static char last[600]; static int complaints, missing_joints;
static void Log(HfMod* m, const char* f, ...)
{
    va_list a;
    va_start(a, f); vsnprintf(last, sizeof last, f, a); va_end(a);
    int wrong = strstr(last, "NOT") != NULL || strstr(last, "REFUSED") != NULL || strstr(last, "refused") != NULL;
    if (strstr(last, ": flash on ")) wrong = 0; /* the units here have no muzzle to show it on */
    missing_joints += strstr(last, "has NO joint") != NULL;
    complaints += wrong;
    if (!quiet || wrong) printf("  log: %s\n", last);
}
static const char* LastLog(HfMod* m) { return "(why)"; }
static int On(HfMod* m, HfEvent e, HfEventCallback c, void* u) { if (e == HF_EVENT_GAME_LOADED) code_ready = c; if (e == HF_EVENT_PROJECTILES_READY) rows_ready = c; if (e == HF_EVENT_ENTITIES_READY) entities_ready = c; return 0; }
static int Subscribe(HfMod* m, uint32_t k, HfListener l, void* u, int32_t p) { CHECK(k < 32); listeners[k] = l; return 1; }
static int OnThread(HfMod* m, HfTickCallback c, void* u) { tick = c; return 1; }
static uint32_t GameState(HfMod* m) { return state; }
static void Session(HfMod* m, HfSession* s) { s->role = role; }
static uint64_t Hash(const char* n) { uint64_t h = 1469598103934665603ull; while (*n) h = (h ^ (uint8_t)*n++) * 1099511628211ull; return h; }

static HfModInfo mods[6]; static uint32_t mods_n;
static int Mods(HfMod* m, uint32_t i, HfModInfo* o) { CHECK(o->size == sizeof *o); if (i >= mods_n) return 0; *o = mods[i]; o->size = sizeof *o; return 1; }

/* ---- what is added: every name once, bases there, HellForge's own limits */
static char names[600][128]; static int names_n;
static void Name(const char* n) { CHECK(n != NULL && n[0] != 0 && strlen(n) < 128); for (int i = 0; i < names_n; i++) CHECK(strcmp(names[i], n) != 0); strcpy(names[names_n++], n); }
static uint8_t hurts[128][256], blasts[128][256], shots[128][1024]; static HfBeamSettings beams[8], game_beam;
static uint32_t n_hurt, n_blast, n_shot, n_beam, n_call, n_head, n_plan, n_boost, n_part, n_gun; static char codes[64][12];
static HfStratagem calls[64]; static uint64_t payloads[64][8];
static uint32_t AddDamage(HfMod* m, const HfDamage* d) { Name(d->name); CHECK(d->base != 0 && d->scale > 0 && n_hurt < 128); return 700 + n_hurt++; }
static uint32_t AddBlast(HfMod* m, const HfExplosion* e) { Name(e->name); CHECK(e->base != 0 && e->inner_radius <= e->outer_radius && n_blast < 128); return 500 + n_blast++; }
static uint32_t AddShot(HfMod* m, const HfProjectile* p) { Name(p->name); CHECK(p->base != 0 && n_shot < 128); return 360 + n_shot++; }
static uint32_t AddBeam(HfMod* m, const HfBeam* b) { Name(b->name); return 31 + n_beam++; }
static uint32_t AddPlan(HfMod* m, const HfBehaviour* b) { CHECK(b->base != 0 && n_plan < 8); return 90 + n_plan++; }
static uint32_t AddBooster(HfMod* m, const HfBooster* b) { Name(b->name); CHECK(b->title != NULL && n_boost < 10); return 60 + n_boost++; }
static uint32_t AddHeading(HfMod* m, const HfStratagemCategory* c) { Name(c->name); CHECK(c->title[0] != 0); return 40 + n_head++; }
static uint32_t AddCall(HfMod* m, const HfStratagem* s)
{
    Name(s->name);
    CHECK(s->base != 0 && s->code != NULL && s->title != NULL && s->payload_count >= 1 && n_call < 48 && s->selection_category == 40);
    for (uint32_t i = 0; i < n_call; i++) CHECK(strcmp(codes[i], s->code) != 0);
    strcpy(codes[n_call], s->code);
    calls[n_call] = *s;
    memcpy(payloads[n_call], s->payload, s->payload_count * sizeof(uint64_t));
    for (uint32_t i = 0; i < s->payload_count; i++) CHECK(s->payload[i] != 0 || (i == 0 && s->payload_count == 2)); /* no cargo under a dropship */
    return 150 + n_call++;
}
static struct Entity { uint64_t id, base; } entities[80];
static uint64_t AddEntity(HfMod* m, const HfEntity* d) { Name(d->name); CHECK(d->size == sizeof *d && d->base != 0 && n_part < 80); entities[n_part].id = Hash(d->name); entities[n_part].base = d->base; return entities[n_part++].id; }
static int saw_aim;
static uint64_t AddArm(HfMod* m, const HfEntity* d)
{
    saw_aim = d->parts != NULL;
    return AddEntity(m, d);
}
static int Mount(HfMod* m, uint64_t e, uint32_t slot, uint64_t carried) { CHECK(e && carried && slot < 16); return 0; }
static uint32_t AddWeapon(HfMod* m, const HfWeapon* w) { CHECK(w->base != 0 && w->name[0] && w->unit != NULL); entities[n_part].id = Hash(w->unit); Name(w->unit); n_part++; return 0x80000000u + n_gun++; }
static uint64_t WeaponEntity(uint32_t w) { static uint64_t of[32]; uint32_t i = w - 0x80000000u; if (of[i] == 0) of[i] = entities[n_part - 1].id; return of[i]; }
static int fields;
static int SetTag(HfMod* m, uint64_t e, uint64_t tag, int present) { CHECK(e != 0 && tag == HF_TAG_NO_KILL_CREDIT && !present); fields++; return 0; }
/* the game's own stratagems, and ours once they are loaded */
static uint8_t game_rows[150][400], our_rows[64][400], *game_dll; static int calls_loaded;
static uintptr_t Base(const char* n, size_t* size) { if (size) *size = 0x37CB600 + 150 * 8; return (uintptr_t)game_dll; }
static uintptr_t CallRow(uint32_t t) { return calls_loaded ? (uintptr_t)our_rows[t - 150] : 0; }
static struct { uint64_t entity; const char* component; uint32_t offset; double number; } set_to[900]; static int set_n; /* every number set */
static int SetField(HfMod* m, uint64_t e, const HfField* f, const HfValue* v)
{
    CHECK(e != 0 && f->size > 0 && v->type == f->type && set_n < 900);
    set_to[set_n].entity = e; set_to[set_n].component = f->component; set_to[set_n].offset = f->offset; set_to[set_n++].number = v->number;
    fields++;
    return 0;
}
static double SetTo(uint64_t e, HfField f) { for (int i = 0; i < set_n; i++) if (set_to[i].entity == e && !strcmp(set_to[i].component, f.component) && set_to[i].offset == f.offset) return set_to[i].number; return -12345; }
static int CopyField(HfMod* m, uint64_t e, uint64_t from, const HfField* f) { CHECK(e != 0 && from != 0); fields++; return 0; }
/* one record for each entity and component, all of its values as floats of 10, or 10 whole ones */
static struct Rec { uint64_t entity; const char* component; uint8_t bytes[65536]; } records[200]; static int records_n;
static void* Record(HfMod* m, uint64_t e, const char* c, uint32_t layout, uint32_t size)
{
    CHECK(size <= 65536);
    for (int i = 0; i < records_n; i++) if (records[i].entity == e && !strcmp(records[i].component, c)) return records[i].bytes;
    CHECK(records_n < 200);
    struct Rec* r = &records[records_n++];
    r->entity = e; r->component = c;
    for (int i = 0; i < 16384; i++) ((float*)r->bytes)[i] = 10.0f;
    *(uint32_t*)r->bytes = 7; /* a beam weapon's record starts with its type */
    return r->bytes;
}
static uintptr_t HurtRow(uint32_t i) { CHECK(i >= 700 && i < 700 + n_hurt); return (uintptr_t)hurts[i - 700]; }
static uintptr_t BlastRow(uint32_t i) { CHECK(i >= 500 && i < 500 + n_blast); return (uintptr_t)blasts[i - 500]; }
static uintptr_t ShotRow(uint32_t i) { CHECK(i >= 360 && i < 360 + n_shot); return (uintptr_t)shots[i - 360]; }
static uintptr_t BeamRow(uint32_t i) { return (uintptr_t)&beams[i - 31]; }
static void* BeamInfoOf(uint32_t t) { CHECK(t == 7); return &game_beam; }
static int Read(uintptr_t a, void* b, size_t n) { CHECK(a > 0x10000); memcpy(b, (void*)a, n); return 0; }
static int packages = HF_PACKAGE_RESIDENT;
static int Load(HfMod* m, uint64_t p) { CHECK(p != 0); return packages; }

/* ---- the world: up to 60 entities; an entity's number is also its row in every table, its unit's handle is 1000 more */
#define ROOM 64
static uint8_t* manager; static struct { uint64_t rows; uint32_t capacity, empty, multiplier, pad; } map;
static uint32_t map_rows[ROOM][2];
static uint8_t mounts_blob[0x100], bags_blob[0x100]; static uint32_t mounted[ROOM][6]; static uint8_t bags[ROOM][0x30];
static HfWeaponMagazines magazines; static int32_t live[ROOM][3];
static HfDepositManager deposits; static uint32_t supplies[ROOM][2]; /* what a supply pack holds */
static HfMotionManager motion; static uint8_t descriptor[ROOM][0x20]; static void* descriptors[ROOM]; static uint8_t motions[ROOM][0x84]; static uint8_t places[ROOM][0xA4], starts[ROOM][0x2C];
static float poses[ROOM][16];
static HfMenuStates menu; static HfLocalUser me;
static int others, cannot_tell; /* whose they are: entities from this number on belong to another machine */
static int Authority(HfMod* m, uint32_t e) { return cannot_tell ? -1 : (int)e < others; }
static float* Speed(uint32_t e) { return (float*)motions[e]; }
static void Put(uint32_t e, uint64_t type, float x, float y, float z)
{
    uint8_t* d = descriptor[e]; /* not at a fixed place of the manager: HellForge moves the records */
    memcpy(d, &type, 8); memcpy(d + 8, &e, 4); uint32_t unit = 1000 + e; memcpy(d + 12, &unit, 4);
    map_rows[e][0] = e; map_rows[e][1] = e;
    memcpy(descriptor[e] + 8, &e, 4); descriptor[e][0x14] = 1;
    const float pose[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    memcpy(poses[e], pose, 64); memcpy(places[e], pose + 12, 12); memset(motions[e], 0, 0x84); *(uint32_t*)(motions[e] + 0x3C) = 0xFFFFFFFF;
    HfSpawnEvent s = {{sizeof s, HF_ON_SPAWN}, .entity = e, .resource = type, .network = 5000 + e, .authority = Authority(MOD, e)};
    listeners[HF_ON_SPAWN](MOD, &s.info, NULL);
}
static void Remove(uint32_t e) { map_rows[e][0] = 0xFFFFFFFE; memset(descriptor[e], 0, 24); }
static void Hold(uint32_t e, uint64_t type) { HfWeaponEvent w = {{sizeof w, HF_ON_WEAPON}, .entity = e, .resource = type}; listeners[HF_ON_WEAPON](MOD, &w.info, NULL); }

static uint8_t world[0x230980], box[64][64]; static int boxes, gone, linked;
static float spawned[64][3];
static void* World(void) { return world; }
static const float* SpawnedAt(uint32_t h, int32_t n) { return spawned[h - 2000]; }
static uint8_t Can(uint64_t t, uint64_t r) { return 1; }
static void* SpawnUnit(void* w, const uint64_t* r, const uint64_t* n, const float* p, uint32_t a, uint64_t b, uint8_t c, uint64_t d) { CHECK(w == world && p[15] == 1.0f); uint32_t h = 2000 + (uint32_t)boxes; memcpy(box[boxes] + 8, &h, 4); memcpy(spawned[boxes], p + 12, sizeof spawned[0]); return box[boxes++]; }
static void* Unit(uint32_t h) { if (h >= 2000) return box[h - 2000]; return h > 1000 && h < 1000 + ROOM && map_rows[h - 1000][0] == h - 1000 ? poses[h - 1000] : NULL; }
static float bones[21][16]; static uint32_t bones_of;
static uint32_t Joints(uint32_t h) { return h == bones_of ? 21 : 2; }
static const float* Pose(uint32_t h, int32_t n) /* node 1 is a metre above the unit */
{
    static float up[16];
    if (h == bones_of) return bones[n];
    CHECK(Unit(h) != NULL);
    if (n == 0) return poses[h - 1000];
    memcpy(up, poses[h - 1000], sizeof up); up[14] += 1.0f;
    return up;
}
static void Destroy(void* w, const uint32_t* u, uint32_t n) { gone += (int)n; }
static void Link(void* w, uint32_t c, int32_t cn, uint32_t p, uint32_t n) { linked++; }
static const char* const joint_names[] = {"wheel", "drum", "shell", "plume"};
typedef struct TestNode { float pose[15], rotation[4]; int reads, writes; } TestNode;
static TestNode all_nodes[ROOM][4], (*const nodes)[4] = all_nodes + 50; /* of every unit; most checks use the handles 1050 and 1051 */
static uint32_t rides_on[ROOM]; static int placed, stuck, no_node; /* what a gun is mounted on; stuck: the game puts it back each time */
static TestNode* TestJoint(uint32_t u, int n)
{
    CHECK(Unit(u) && u >= 1000 && u < 1000 + ROOM && n >= 0 && n < 4);
    return &all_nodes[u-1000][n];
}
static TestNode* nodes_of(uint32_t u) { return TestJoint(u, 0); }
static float worn_pose[15];
static void SetPose(uint32_t u, int32_t n, const float* p)
{
    if (u >= 2000) { memcpy(worn_pose, p, 60); return; }
    if (u == 1050 || n > 0) { TestNode* j = TestJoint(u, n); j->writes++; memcpy(j->pose, p, 60); return; }
    CHECK(n == 0 && rides_on[u - 1000] != 0);
    placed++;
    if (stuck) return;
    const float* v = poses[rides_on[u - 1000]]; float* to = poses[u - 1000];
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) to[r * 4 + c] = p[r * 3] * v[c] + p[r * 3 + 1] * v[4 + c] + p[r * 3 + 2] * v[8 + c] + (r == 3) * v[12 + c];
    to[14] += 1.0f;
}
static int pose_late;
static const float* LocalPose(uint32_t u, int n) { TestNode* j = TestJoint(u, n); j->reads++; return pose_late && n == 0 ? NULL : j->pose; }
static void LocalPosition(uint32_t u, int n, const float* p) { TestNode* j = TestJoint(u, n); j->writes++; memcpy(j->pose+9, p, 12); }
static void LocalScale(uint32_t u, int n, const float* p) { TestNode* j = TestJoint(u, n); j->writes++; memcpy(j->pose+12, p, 12); }
static void LocalRotation(uint32_t u, int n, const float* q) { TestNode* j = TestJoint(u, n); j->writes++; memcpy(j->rotation, q, 16); }
static uint8_t HasNode(uint32_t u, uint32_t n) { return !no_node && n != (uint32_t)(Hash("absent") >> 32); }
static uint32_t Node(uint32_t u, uint32_t n)
{
    for (uint32_t i = 0; i < 4; i++) if (n == (uint32_t)(Hash(joint_names[i]) >> 32)) return i;
    return 1;
}
static void Show(uint32_t u, uint8_t v, uint8_t r) {}
static int refills;
static uint32_t heatsinks; /* the spares of gun 700, which has no magazines, and of which it holds 3 */
static void Refill(uint64_t x, uint32_t w, float share) { refills++; if (w != 700) live[w][0]++; else if (heatsinks < 3) heatsinks++; }
static uint32_t OwnSpare(void* weapons, uint32_t w) { CHECK(weapons == world && w == 700); return heatsinks; }

/* the gun as the game fires it: asks for the type, then fires; what leaves is counted and the round is spent */
static HfFn_WeaponProjectileType type_hook; static HfFn_ProjectileFire fire_hook;
static HfFn_CanReload can_reload; static uint8_t OwnReload(void* r, uint32_t w, uint8_t a, uint8_t b) { (void)r; (void)w; (void)a; (void)b; return 1; }
static HfWeaponHeat heat_record, heat_copy; static uint32_t copy_of; /* an arm with a record of its own, not its type's */
static void* HeatRecordOf(void* desc) { return copy_of && ((uint32_t*)desc)[2] == copy_of ? &heat_copy : &heat_record; }
static HfFn_ProjectileWeaponRecord proj_rec;
static HfProjectileWeapon base_proj = {.projectile = 9, .fire_loop_start_audio_event = 12, .fire_loop_stop_audio_event = 13, .fire_single_audio_event = 11, .muzzle_flash = 0x1111, .casing_effect = 0x2222, .casing_audio_event = 14, .casing_impact_type = 15, .shockwave_type = 16, .use_faint_shockwave = 1};
static void* null_proj_desc;
static void* ProjData(void* d) { return d && d != null_proj_desc ? &base_proj : NULL; }
static uint32_t own_type = 9, left_type; static int left_n;
static uint32_t OwnType(uint64_t x, uint32_t w) { return own_type; }
static void OwnFire(void* p, uint32_t w, uint8_t a, uint64_t b, uint32_t c, uint32_t type, uint64_t d, uint32_t e, float f, float g, float h) { left_type = type; left_n++; }
static void Shoot(uint32_t w) { fire_hook(NULL, w, 0, 0, 0, type_hook(0, w), 0, 0, 0, 0, 0); live[w][1]--; }
static HfFn_WeaponDataRecord held_row;
/* the game walks a vehicle on a job of its own, after what a mod wrote: 2 m/s ahead whatever its record says, and its ground is at 0 */
static HfFn_MoveObject move_hook; static HfFn_RotationSettings turn_hook;
static HfRotation own_turn = {.rotation_turn_speed = 39};
static void* OwnTurn(void* d) { return d ? &own_turn : NULL; }
static float walk_speed;
static HfFn_UnitSetLocalRotation root_turn; static HfFn_UnitSetLocalPose root_pose; static HfFn_UnitTeleportLocalRotation root_jump; static HfFn_UnitTeleportLocalPose root_jump_pose;
static float root_yaw;
static void OwnJump(uint32_t u, int32_t n, const float* q) { root_yaw = 2 * atan2f(q[2], q[3]); }
static void OwnPose(uint32_t u, int32_t n, const float* p) { root_yaw = atan2f(p[1], p[0]); }
static void OwnJumpPose(void* u, int32_t n, const float* p) { root_yaw = atan2f(p[1], p[0]); }
static void OwnMove(void* m, uint32_t i, float dt, uint64_t a, uint64_t b, uint64_t c)
{
    float* p = (float*)places[i]; p[0] += walk_speed * dt + ((float*)motions[i])[0] * dt; p[2] -= 0.1f; if (p[2] < 0) p[2] = 0;
}
static void Walk(uint32_t i, float dt) { move_hook(&motion, i, dt, 1, 2, 3); }
static HfWeaponData base_hand = {.horizontal_spread=1,.vertical_spread=1,.recoil_multiplier_horizontal=1,.recoil_multiplier_vertical=1};
static void* HandData(void* d) { return d ? &base_hand : NULL; }
static void (*animate_hook)(void*, float); static int animated;
static void OwnAnimate(void* w, float dt) { animated++; }
static int Hook(HfMod* m, const char* n, void* d, void** o, int32_t p)
{
    if (!strcmp(n, "WeaponProjectileType")) { type_hook = (HfFn_WeaponProjectileType)d; *o = (void*)OwnType; }
    else if (!strcmp(n, "CanReload")) { can_reload = (HfFn_CanReload)d; *o = (void*)OwnReload; }
    else if (!strcmp(n, "ProjectileFire")) { fire_hook = (HfFn_ProjectileFire)d; *o = (void*)OwnFire; }
    else if (!strcmp(n,"WeaponDataRecord")) { held_row = (HfFn_WeaponDataRecord)d; *o = (void*)HandData; }
    else if (!strcmp(n, "ProjectileWeaponRecord")) { proj_rec = (HfFn_ProjectileWeaponRecord)d; *o = (void*)ProjData; }
    else if (!strcmp(n, "MoveObject")) { move_hook = (HfFn_MoveObject)d; *o = (void*)OwnMove; }
    else if (!strcmp(n, "RotationSettings")) { turn_hook = (HfFn_RotationSettings)d; *o = (void*)OwnTurn; }
    else if (!strcmp(n, "UnitSetLocalRotation")) { root_turn = (HfFn_UnitSetLocalRotation)d; *o = (void*)LocalRotation; }
    else if (!strcmp(n, "UnitTeleportLocalRotation")) { root_jump = (HfFn_UnitTeleportLocalRotation)d; *o = (void*)OwnJump; }
    else if (!strcmp(n, "UnitSetLocalPose")) { root_pose = (HfFn_UnitSetLocalPose)d; *o = (void*)OwnPose; }
    else if (!strcmp(n, "UnitTeleportLocalPose")) { root_jump_pose = (HfFn_UnitTeleportLocalPose)d; *o = (void*)OwnJumpPose; }
    else if (!strcmp(n, "WorldUpdateAnimations")) { animate_hook = (void (*)(void*, float))d; *o = (void*)OwnAnimate; }
    else CHECK(!strcmp(n, "CameraWorldToScreen"));
    return 0;
}
static int updates; static void Update(void* w, void* u) { CHECK(w == world && u != NULL); updates++; }
static uint8_t* DescriptorOf(uint32_t e) { return e < ROOM && map_rows[e][0] == e ? descriptor[e] : NULL; }
static int reloading;
static uint8_t Busy(uint64_t unused, uint32_t weapon) { return weapon == 50 && reloading; }
/* Every unit stands on a slope. */
static float* Tilt(float* out, uint32_t unit, int32_t node) { memcpy(out, (float[4]){.1f, 0, 0, .995f}, 16); return out; }
static HfHealthManager health_manager;
static uint32_t dead_weapon;
static uint8_t DeadWeapon(void* health, uint32_t entity)
{
    CHECK(health == &health_manager);
    return entity == dead_weapon;
}

static uint32_t AnimHas(uint32_t unit, uint32_t event) { (void)unit; (void)event; return 0; }
static void AnimSend(uint32_t unit, uint32_t event) { (void)unit; (void)event; }
static int32_t AnimFind(uint32_t unit, uint32_t name) { (void)unit; (void)name; return -1; }
static void AnimSet(uint32_t unit, int32_t index, float value) { (void)unit; (void)index; (void)value; }
static uintptr_t Function(HfMod* m, const char* n)
{
    static const struct { const char* name; void* fn; } all[] = {{"IsDead", (void*)DeadWeapon}, {"WeaponHeatRecord", (void*)HeatRecordOf}, {"UnitAnimationHasEvent", (void*)AnimHas}, {"UnitAnimationEvent", (void*)AnimSend}, {"UnitAnimationFindVariable", (void*)AnimFind}, {"UnitAnimationSetVariable", (void*)AnimSet}, {"EntityDescriptor", (void*)DescriptorOf}, {"UpdateUnit", (void*)Update}, {"WeaponReloadBusy", (void*)Busy}, {"MainWorld", (void*)World}, {"CanGetResource", (void*)Can}, {"WorldSpawnUnit", (void*)SpawnUnit}, {"UnitFromHandle", (void*)Unit}, {"UnitWorldPose", (void*)Pose}, {"UnitNumSceneGraphItems", (void*)Joints}, {"UnitNodeWorldPosition", (void*)SpawnedAt},
        {"WorldQueueUnitsDestroy", (void*)Destroy}, {"WorldLinkUnitHandles", (void*)Link}, {"UnitSetLocalPose", (void*)SetPose}, {"UnitHasNode", (void*)HasNode}, {"UnitNode", (void*)Node}, {"UnitSetUnitVisibility", (void*)Show},
        {"UnitLocalPose", (void*)LocalPose}, {"UnitSetLocalPosition", (void*)LocalPosition}, {"UnitSetLocalRotation", (void*)LocalRotation}, {"UnitLocalRotation", (void*)Tilt}, {"UnitSetLocalScale", (void*)LocalScale},
        {"WeaponRefill", (void*)Refill}, {"OwnSpareAmmo", (void*)OwnSpare}, {"BeamInfoOf", (void*)BeamInfoOf}};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) if (!strcmp(all[i].name, n)) return (uintptr_t)all[i].fn;
    printf("no function %s\n", n); bad++;
    return 0;
}
static uint8_t sound_world[0x4148 + 4];
static HfGame sound_game;
static HfWwiseApi sound_api;
static int sounds_played;
static int sound_near; /* the gear has a place to sound from */
static uint32_t UnitSource(void* w, void* unit, uint32_t node) { CHECK(unit != NULL && node == 0); return sound_near ? 7 : UINT32_MAX; }
static void* SourceObject(void* w, uint32_t source) { CHECK(source == 7); return (void*)77; }
static uint32_t Post(void* world_at, uint32_t event, uint64_t object, uint32_t flags)
{
    CHECK(world_at == sound_world && (event == 123 || event == 0xc663dd29u || event == 0x21221a4fu) && object == (sound_near ? 77 : 42) && flags == 0);
    return (uint32_t)++sounds_played;
}

static struct { HfWeaponHeats m; char pad[16]; void* rows; } heat_manager;
static struct { uint32_t spare; float value; uint32_t locked; } heat_live[ROOM];
static uintptr_t Global(HfMod* m, const char* n)
{
    static HfCombatQueues queues; static void* cell[14];
    const struct { const char* name; void* object; } all[14] = {{"HealthManager", &health_manager}, {"DepositManager", &deposits}, {"CombatQueues",&queues},{"WeaponHeats", &heat_manager},{"Game", &sound_game}, {"WwiseApi", &sound_api}, {"EntityManager", manager}, {"MotionManager", &motion}, {"MountManager", mounts_blob}, {"InventoryManager", bags_blob}, {"WeaponMagazines", &magazines}, {"MenuStates", &menu}, {"LocalUser", &me}, {"WeaponManager", world}};
    for (int i = 0; i < 14; i++) if (!strcmp(all[i].name, n)) { cell[i] = all[i].object; return (uintptr_t)&cell[i]; }
    printf("no global %s\n", n); bad++;
    return 0;
}

/* ---- what the host may do, messages, the panel */
static struct { uint32_t id; float at[3]; } booms[400]; static int booms_n, falls, waits, burns;
static int Boom(HfMod* m, uint32_t t, const float p[3])
{
    CHECK(role != HF_SESSION_JOINER && t != 0);
    if (map_rows[1][0] != 1) return 0; /* this machine's player has no Helldiver */
    if (waits > 0) { waits--; return HF_ACT_WAITING; }
    if (booms_n < 400) { booms[booms_n].id = t; memcpy(booms[booms_n].at, p, 12); }
    booms_n++;
    HfExplosionEvent e = {{sizeof e, HF_ON_EXPLOSION}, .type = t, .position = {p[0], p[1], p[2]}};
    if (listeners[HF_ON_EXPLOSION] != NULL) listeners[HF_ON_EXPLOSION](MOD, &e.info, NULL);
    return HF_ACT_REQUESTED;
}
static int wait_for_round;
static float launch[3], velocity_dir[3], reticle[3] = {20,105,2};
static int beam_end, ceiling_hit, mid_arc_hit, tail_arc_hit, ahead_block;
static float TraceShot(HfMod* m, const float* p, const float* dir, float len, float* at, uint32_t* unit, uint32_t* actor)
{
    if (len == 1000 && at) { memcpy(at,reticle,12); return 100; }
    if (beam_end && len == 300) { for (int k = 0; k < 3; k++) at[k] = p[k] + dir[k] * 20; return 20; }
    if (ahead_block && fabsf(len - 15.0f) < 0.01f) return 5.0f;
    if (ceiling_hit && dir[2] > .8f) return 3;
    if (mid_arc_hit && p[1] >= 35.0f && p[1] <= 65.0f && p[2] >= 30.0f) return len * 0.5f;
    if (tail_arc_hit && p[1] + dir[1] * len > 97.0f) return 1.0f;
    return -1;
}
static int Fall(HfMod* m, uint32_t t, const float p[3], const float d[3]) { memcpy(launch,p,12); memcpy(velocity_dir,d,12); falls++; return wait_for_round ? HF_ACT_WAITING : HF_ACT_REQUESTED; }
static int Status(HfMod* m, uint32_t e, uint32_t s, float b) { burns++; return HF_ACT_REQUESTED; }
static uint32_t enemy, pal;
static int pair_found;
static uint32_t Find(HfMod* m, const HfEntityQuery* q, HfFoundEntity* out, uint32_t room)
{
    const uint32_t who = q->sides == HF_FIND_FRIENDLY ? pal : enemy;
    if (who == 0) return 0;
    const float* p = poses[who] + 12;
    if (hypotf(p[0] - q->centre[0], p[1] - q->centre[1]) > q->radius) return 0;
    memset(out, 0, sizeof *out); out->entity = who; out->unit = 1000+who; out->health = out->max_health = 100; out->distance = hypotf(p[0] - q->centre[0], p[1] - q->centre[1]); memcpy(out->position, p, 12);
    if (pair_found && q->sides == HF_FIND_HOSTILE && room >= 2)
    {
        out[1] = out[0]; out[1].entity++; out[1].position[0] += 4;
        return 2;
    }
    return 1;
}
static uint8_t sent[128]; static uint32_t sent_n; static uint64_t sent_to; static int sends;
static int Send(HfMod* m, uint64_t to, const void* d, uint32_t n) { CHECK(role != HF_SESSION_SOLO && n <= 128); memcpy(sent, d, n); sent_n = n; sent_to = to; sends++; return 0; }
static void Deliver(void) { HfMessageEvent e = {.info = {sizeof e, HF_ON_MESSAGE}, .bytes = sent_n}; memcpy(e.data, sent, sent_n); listeners[HF_ON_MESSAGE](MOD, &e.info, NULL); }
static uint32_t booster_on; static int BoosterActive(HfMod* m, uint32_t b) { return b == booster_on && b != 0; }
static double sprint = 1.0, recoil = 1.0;
static int GetLive(HfMod* m, uint64_t e, const HfField* f, HfLiveValue* v) { memset(v, 0, sizeof *v); if (f->size != 4 && f->size != 1) return 0; /* as HellForge */ v->now = e == 0x1FA1F596769225C2ull || e == 0xE5F64DCC3BFE9DD1ull ? (HfValue)HF_U32(123) : (HfValue)HF_F32(1.0); return 1; }
static int SetLive(HfMod* m, uint64_t e, const HfField* f, const HfValue* v, uint32_t flags) { double n = v != NULL ? v->number : 1.0; if (e == HELLDIVER) sprint = n; else recoil = n; return 1; }

static HfScreen screen; static int shown;
static int AddScreen(HfMod* m, const HfScreen* s) { CHECK(s->size == sizeof *s); screen = *s; return 1; }
static void ScreenShow(HfMod* m, int id, int open) { CHECK(id == 1); shown = open; }
static char seen[2000];
static int check_panel;
static void Rect(float a, float b, float c, float d, HfColour f, HfColour o, float t) { CHECK(a <= c + 0.01f && b <= d); if (check_panel) CHECK(a >= 0 && c < 480 && d < 720); }
static float Wide(const char* t, float size, uint32_t face) { return (float)strlen(t) * size * 0.6f; }
static float Text(float x, float y, const char* t, float size, uint32_t face, uint32_t align, HfColour c) { CHECK(x > 0 && x < 1920 && y > 0 && y < 1080); if (check_panel) CHECK(x - Wide(t, size, face) / 2 >= 0 && x + Wide(t, size, face) / 2 < 480 && y < 720); strncat(seen, t, sizeof seen - strlen(seen) - 2); strcat(seen, "|"); return Wide(t, size, face); }
static HfDraw draw = {.size = sizeof draw, .width = 1920, .height = 1080, .pixels = 1, .rect = Rect, .text = Text, .text_width = Wide};
static int Sees(const char* t) { HfInput in = {.size = sizeof in}; seen[0] = 0; if (shown) screen.draw(MOD, &draw, &in, 0.016f); return strstr(seen, t) != NULL; }

static void Run(float seconds) { for (float t = 0; t < seconds; t += 1.0f / 60.0f) tick(MOD, 1.0f / 60.0f, NULL); }
static void Press(int key) { g_test_key = key; Run(0.05f); g_test_key = 0; Run(0.05f); }
static void State(uint32_t to) { HfStateEvent e = {{sizeof e, HF_ON_STATE}, state, to}; state = to; listeners[HF_ON_STATE](MOD, &e.info, NULL); }
static Item* Get(const char* key) { for (int i = 0; i < g_item_count; i++) if (!strcmp(g_items[i]->key, key)) return g_items[i]; printf("no item %s\n", key); bad++; return g_items[0]; }
static void Throw(const char* call, float x, float y) { HfStratagemEvent e = {{sizeof e, HF_ON_STRATAGEM}, .type = (uint32_t)Get(call)->id, .position = {x, y, 5}}; listeners[HF_ON_STRATAGEM](MOD, &e.info, NULL); }
static int Booms(const char* blast) { int n = 0; for (int i = 0; i < booms_n && i < 400; i++) n += booms[i].id == Get(blast)->id; return n; }
static int Hit(uint32_t target, int amount, uint32_t kind) { HfDamagePreEvent d = {.damage = {.info = {sizeof d, HF_ON_DAMAGE_PRE}, .target = target, .amount = amount, .kind = kind}}; listeners[HF_ON_DAMAGE_PRE](MOD, &d.damage.info, NULL); return d.damage.amount; }

static int Harms(uint32_t target, uint32_t dealer, uint32_t owner) { HfDamagePreEvent d = {.damage = {.info = {sizeof d, HF_ON_DAMAGE_PRE}, .target = target, .amount = 50, .dealer = dealer, .owner = owner}}; listeners[HF_ON_DAMAGE_PRE](MOD, &d.damage.info, NULL); return !d.cancel; }

static void Refused(const char* text, const char* part)
{
    static Gear g; char why[256] = ""; int before = g_item_count;
    memset(&g, 0, sizeof g); strcpy(g.mod, "t");
    int ok = GearParse(&g, text, why, sizeof why);
    CHECK(!ok && strstr(why, part) != NULL && g_item_count == before);
    if (ok || !strstr(why, part)) printf("   got: %s, from %s\n", why, text);
}

static void Mission(void) { State(HF_STATE_PREPARE_MISSION); State(HF_STATE_MISSION); Put(1, HELLDIVER, 0, 0, 5); }

#define H "heading \"X\" 1\n"
#define PART H "part a 5\n"
static void MovingParts(void)
{
    const char* invalid[][2] = {
        {"own_look extra", "no words"}, {"own_look\nmodel 6", "own_look and model"}, {"model 6\nown_look", "own_look and model"},
        {"jets plume", "need jump"}, {"steps j z 90 .1\nspins j x 1 1 1", "same thing"}, {"kicks j 0 0 1 1 1\nkicks j 1 0 0 1 1", "same thing"},
        {"counts j 2\njets j", "same thing"}, {"spins j +z 1 1 1", "bad axis"}, {"steps j - 1 1", "bad axis"},
        {"spins j x .01 1 1", "not a number"}, {"spins j x 61 1 1", "not a number"}, {"spins j z 1 -1 0", "not a number"},
        {"spins j z 1 0 11", "not a number"}, {"steps j z 0 1", "not a number"}, {"steps j z 361 1", "not a number"},
        {"steps j y 1 0", "not a number"}, {"steps j y 1 3", "not a number"}, {"kicks j 0 0 -3 1 1", "not a number"},
        {"kicks j 0 0 1 3 1", "not a number"}, {"kicks j 0 0 1 0 -1", "not a number"}, {"counts j 0", "not a number"},
        {"counts j 1001", "not a number"}, {"counts j 1.5", "whole"}, {"jets j extra", "wrong number"}, {"steps j", "wrong number"},
        {"turns j x 90", "need swap"}, {"turns j w 90", "bad axis"}, {"turns j x 0", "not a number"}, {"turns j x 90 1", "wrong number"}, {"turns j x 90\nsteps j x 9 1", "same thing"}
    };
    char text[512] = PART;
    for (size_t i = 0; i < sizeof invalid/sizeof invalid[0]; i++)
    {
        snprintf(text, sizeof text, PART "%s\n", invalid[i][0]); Refused(text, invalid[i][1]);
    }
    strcpy(text, PART);
    for (int i = 0; i <= MAX_MOTIONS; i++) snprintf(text+strlen(text), sizeof text-strlen(text), "counts shell%d 1\n", i);
    Refused(text, "too many motions");
    Refused(H "gun a 5\njets j\n", "does not belong");
    Refused(H "round a 5\nspins j x 1 1 1\n", "does not belong");
    Refused(H "gun a 5\nown_look\n", "does not belong");

    Gear gear = {.mod = "t"};
    char why[256] = "";
    int before = g_item_count;
    if (!GearParse(&gear, PART "own_look\nspins wheel -x 1 .25 .25\nsteps drum z 90 .2\nkicks drum 1 0 0 .1 .1\n"
        "counts shell 3\njets plume\njump 1 1 1 1\ncounts absent 1\nkicks absent 0 1 0 1 1\n", why, sizeof why))
    { CHECK(0); puts(why); return; }
    Item* it = g_items[before]; CHECK(it->own_look);
    it->id = it->entity = 123;
    ArmsHook(&api, MOD); CHECK(fire_hook && !type_hook); type_hook = OwnType;
    map_rows[50][0] = map_rows[50][1] = 50; map_rows[51][0] = 51;
    for (int h = 0; h < 2; h++) for (int n = 0; n < 4; n++)
    {
        float* p = nodes[h][n].pose;
        p[0] = p[4] = p[8] = 1; p[9] = 2+h; p[12] = p[13] = p[14] = 1;
        if (n == 1) p[0] = p[8] = -1; /* drum rests a half turn about y */
    }
    HfSpawnEvent spawn = {.resource = 123, .entity = 50};
    TracksSpawned(MOD, &spawn);
    Track* t = TrackOf(50); CHECK(t && !t->mine);
    if (!t) return;
    t->unit = 1050;
    TestNode *wheel = nodes[0], *drum = wheel+1, *shell = wheel+2, *plume = wheel+3;
    live[50][1] = 3; MotionsTick(MOD, 0);
    CHECK(shell->pose[12] == 1 && plume->pose[12] == .001f && drum->reads == 1 && missing_joints == 1);
    MotionsTick(MOD, .02f); CHECK(shell->writes == 1 && drum->writes == 2);
    Shoot(50); t->flying = 1; ArmsTick(MOD, .05f); MotionsTick(MOD, .05f);
    CHECK(shell->pose[12] == .001f && plume->pose[12] == 1 && drum->pose[9] == 2.5f);
    CHECK(fabsf(wheel->rotation[0] + sinf(.005f*3.14159265f)) < .00001f);
    float partway = drum->rotation[0]; CHECK(partway > 0 && partway < .7f);
    Shoot(50); MotionsTick(MOD, 0); CHECK(drum->rotation[0] == partway && drum->pose[9] == 2.5f);
    MotionsTick(MOD, .1f); CHECK(drum->pose[9] == 3 && drum->rotation[0] > partway);
    MotionsTick(MOD, .1f); CHECK(drum->pose[9] == 2 && fabsf(drum->rotation[0]-1) < .00001f);
    MotionsTick(MOD, .05f); CHECK(t->joints[0].speed == 1);
    MotionsTick(MOD, .125f); CHECK(fabsf(t->joints[0].speed-.5f) < .00001f);
    MotionsTick(MOD, .125f); CHECK(t->joints[0].speed == 0);
    magazines.live = NULL; MotionsTick(MOD, .01f); CHECK(shell->pose[12] == 1);
    for (int i = 0; i < ROOM; i++) supplies[i][0] = 2;
    deposits.amounts = supplies; MotionsTick(MOD, .01f); CHECK(shell->pose[12] < 0.01f); /* a supply pack with two left */
    for (int i = 0; i < ROOM; i++) supplies[i][0] = 3;
    MotionsTick(MOD, .01f); CHECK(shell->pose[12] == 1); deposits.amounts = NULL; magazines.live = live;
    int writes = drum->writes; MotionsTick(MOD, 1); CHECK(drum->writes == writes+2);
    Shoot(50); MotionsTick(MOD, .75f); CHECK(t->joints[0].speed == 1); /* long gap, one second of spin */
    MotionsTick(MOD, .5f); CHECK(t->joints[0].speed == 0);
    Shoot(50); MotionsTick(MOD, .375f); Shoot(50); MotionsTick(MOD, .75f);
    CHECK(t->joints[0].speed == 1); /* twice the last gap */
    MotionsTick(MOD, .125f); CHECK(t->joints[0].speed == .5f);
    writes = drum->writes;
    t->unit = 0; MotionsTick(MOD, .1f); t->unit = 1049; MotionsTick(MOD, .1f);
    t->unit = 1051; MotionsTick(MOD, .1f); Shoot(50); MotionsTick(MOD, .1f);
    CHECK(nodes[1][1].reads == 1 && nodes[1][1].pose[9] == 4 && drum->writes == writes && missing_joints == 1);
    TracksClear(MOD, 1); Remove(50); Remove(51); free(it); g_item_count = before;
    type_hook = NULL; fire_hook = NULL;
}

/* a drum of three weapons: each step brings the next one to the front, and the last is followed by the first */
static void Turns(void)
{
    Gear gear = {.mod = "t"};
    char why[256] = "";
    int before = g_item_count;
    if (!GearParse(&gear, PART "turns wheel -y 120\nswap A 5 1 1\nswap B 6 1 1\nswap C 7 1 1\nswap_key 1 1\n", why, sizeof why)) { CHECK(0); puts(why); return; }
    Item* it = g_items[before];
    it->id = it->entity = 123;
    map_rows[50][0] = map_rows[50][1] = 50;
    memset(all_nodes, 0, sizeof all_nodes);
    TestNode* wheel = nodes[0];
    wheel->pose[0] = wheel->pose[4] = wheel->pose[8] = 1;
    HfSpawnEvent spawn = {.resource = 123, .entity = 50};
    TracksSpawned(MOD, &spawn);
    Track* t = TrackOf(50); CHECK(t != NULL);
    if (!t) return;
    t->unit = 1050;
    #define TURNED(turns) CHECK(fabsf(fabsf(wheel->rotation[1]) - fabsf(sinf((turns)*3.14159265f))) < .0001f)
    MotionsTick(MOD, .1f); TURNED(0);
    t->picked = 1; MotionsTick(MOD, .5f); TURNED(1/6.f); MotionsTick(MOD, .6f); TURNED(1/3.f);
    t->picked = 2; MotionsTick(MOD, 2); TURNED(2/3.f);
    t->picked = 0; MotionsTick(MOD, .5f); TURNED(5/6.f); /* onward, not back */
    MotionsTick(MOD, 1); TURNED(0);
    #undef TURNED
    TracksClear(MOD, 1); Remove(50); free(it); g_item_count = before;
}

/* joints of our own that follow the base's, larger and mirrored */
static void Copies(void)
{
    static const char* const invalid[][2] = {
        {"copies a b none 1 0 0", "a copy is"}, {"copies a b w 1 0 0 0", "bad axis"}, {"copies a b xy 1 0 0 0", "bad axis"}, {"copies a b x 0 0 0 0", "not a number"},
        {"copies a b none 1 0 0 0\ncopies a c none 1 0 0 0", "two copies move"}, {"set Equipment.left_hand_node joint:", "missing"}, {"set ProjectileWeapon.fire_rate joint:a", "does not belong"}};
    char text[8000];
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) { snprintf(text, sizeof text, PART "%s\n", invalid[i][0]); Refused(text, invalid[i][1]); }
    strcpy(text, PART);
    for (int i = 0; i <= MAX_COPIES; i++) snprintf(text + strlen(text), sizeof text - strlen(text), "copies j%d a none 1 0 0 0\n", i);
    Refused(text, "too many copies");

    Gear gear = {.mod = "t"};
    char why[256] = "", named[200];
    int before = g_item_count, was = missing_joints, sets = set_n, parts = (int)n_part;
    snprintf(named, sizeof named, PART "copies wheel drum y 2 1 0 5\ncopies shell 0x%08x none 1 0 0 0\ncopies plume absent none 1 0 0 0\nset Equipment.left_hand_node joint:wheel\n", (uint32_t)(Hash("drum") >> 32));
    if (!GearParse(&gear, named, why, sizeof why)) { CHECK(0); puts(why); return; }
    Item* it = g_items[before];
    g_gear[0] = gear; g_gear_count = 1; ContentAdd(&api, MOD); g_gear_count = 0;
    CHECK(set_n == sets + 1 && set_to[sets].number == (double)(uint32_t)(Hash("wheel") >> 32));
    it->id = it->entity = 123;
    map_rows[50][0] = map_rows[50][1] = 50;
    memset(all_nodes, 0, sizeof all_nodes);
    const float drum[15] = {0, 1, 0, 0, 0, 1, 1, 0, 0, 3, 4, 5, 1, 1, 1}, twin[15] = {0, -1, 0, 0, 0, -1, 1, 0, 0, 7, -8, 15, 1, 1, 1};
    memcpy(nodes[0][1].pose, drum, sizeof drum);
    HfSpawnEvent spawn = {.resource = 123, .entity = 50};
    TracksSpawned(MOD, &spawn);
    Track* t = TrackOf(50); CHECK(t != NULL);
    if (!t) return;
    CopiesTick(MOD); CHECK(nodes[0][0].writes == 0); /* its model is not there yet */
    t->unit = 1050; CopiesTick(MOD); CopiesTick(MOD);
    for (int i = 0; i < 15; i++) CHECK(nodes[0][0].pose[i] == twin[i] && nodes[0][2].pose[i] == drum[i]);
    CHECK(nodes[0][3].writes == 0 && nodes[0][1].writes == 0 && missing_joints == was + 1);
    updates = 0; UnitsApply(MOD); UnitsApply(MOD); CHECK(updates == 1); /* once for all its joints, and only after a change */
    TracksClear(MOD, 1); Remove(50); free(it); g_item_count = before; set_n = sets; n_part = parts; n_head = 0;
}

static void View(void)
{
    Refused(PART "view 3 1\n", "a view is"); Refused(PART "view 3 1 4\n", "not a number"); Refused(H "gun a 5\nview 3 1 1\n", "does not belong");
    Refused(PART "own_look @a\n", "not another part");
    const float game[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 10, 20, 30, 1, 1, 1, 0}; float to[16];
    CHECK(ViewPose(game, 4, 1.5f, 0, to) && to[9] == 10 && to[10] == 16 && to[11] == 31.5f);
    const float far = (20 + 60 - to[10]) / to[4]; /* it looks at the same point 60 m out */
    CHECK(fabsf(to[9] + far * to[3] - 10) < 0.01f && fabsf(to[11] + far * to[5] - 30) < 0.01f && fabsf(to[0] - 1) < 1e-5f && fabsf(to[4] * to[7] + to[5] * to[8]) < 1e-5f);
    const float s = 0.70710678f, high[16] = {1, 0, 0, 0, s, s, 0, -s, s, 0, 0, 5, 1, 1, 1, 0};
    CHECK(ViewPose(high, 4, 0, 0, to) && to[11] == 5); /* looking up does not put it in the ground */
    { Gear gear = {.mod = "t"}; char why[256] = ""; const int was = g_item_count;
      CHECK(GearParse(&gear, PART "view 4 2 1.1 1.6\nwears a/b ground 0 0 0 0 1.4 package_deploy left_expand=1\n", why, sizeof why) && g_items[was]->view[3] == 1.6f && g_items[was]->looks[0].vars == 1 && !strcmp(g_items[was]->looks[0].var[0], "left_expand") && g_items[was]->looks[0].value[0] == 1);
      g_item_count = was; }
    Refused(PART "wears a/b ground 0 0 0 0 1 deploy left=\n", "NAME=NUMBER");
    Refused(PART "wears a/b - 0 0 0 0 1 deploy\n", "only a model on the ground");
    Refused(PART "sways muzzle z 18 20\n", "number");
    CHECK(ViewPose(game, 4, 1.5f, 2, to) && to[9] == 12 && to[10] == 16); /* to the right */
    { const float again = (80 - to[10]) / to[4]; CHECK(fabsf(to[9] + again * to[3] - 10) < 0.01f); } /* and still on the same point */
}

static void Mul(const float l[16], const float p[16], float w[16]) /* a local pose and its parent's place in the world */
{
    for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) w[4 * r + c] = l[3 * r] * p[c] + l[3 * r + 1] * p[4 + c] + l[3 * r + 2] * p[8 + c] + (r == 3) * p[12 + c];
    for (int r = 0; r < 4; r++) w[4 * r + 3] = r == 3;
}
static void Ends(void)
{
    const float c = 0.8f, s = 0.6f, parent[16] = {c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 100, -50, 7, 1}, goal[16] = {1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, 103, -40, 9, 1};
    float local[16] = {0, 1, 0, 0, 0, 1, 1, 0, 0, 1, 2, 3, 1, 1, 1, 0}, world[16];
    for (int i = 0; i < 20000; i++) { float next[16]; Mul(local, parent, world); if (!MuzzlePose(goal, world, local, next)) { CHECK(0); return; } memcpy(local, next, sizeof next); }
    Mul(local, parent, world);
    for (int i = 0; i < 16; i++) CHECK(fabsf(world[i] - goal[i]) < 1e-3f);
}

static void Watches(void)
{
    static const char* const invalid[][2] = {{"watch a b c 5 60 50", "a watch is"}, {"watch a b c 5 60 50 90 10 often", "ends in"}, {"watch a b c 5 0 50 90 10", "not a number"}, {"watch a b c @no 60 50 90 10", "nothing above"}};
    char text[600], why[256] = "";
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) { snprintf(text, sizeof text, PART "%s\n", invalid[i][0]); Refused(text, invalid[i][1]); }

    /* the turret on a turned hull comes round to a point behind it and above */
    const float c = 0.8f, s = 0.6f, hull[16] = {c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 10, 20, 3, 1}, at[3] = {-12, 4, 9};
    const float rest[2][16] = {{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 2, 1, 1, 1, 0}, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0.5f, 0.3f, 1, 1, 1, 0}};
    float angle[2] = {0, 0}, turned[16], yaw[16], pitch[16];
    for (int i = 0; i < 40; i++)
    {
        WatchTurn(rest[0], 2, angle[0], turned); Mul(turned, hull, yaw);
        WatchTurn(rest[1], 0, angle[1], turned); Mul(turned, yaw, pitch);
        angle[0] += 0.5f * WatchOff(yaw, 2, at); angle[1] += 0.5f * WatchOff(pitch, 0, at);
    }
    CHECK(fabsf(WatchOff(yaw, 2, at)) < 1e-3f && fabsf(WatchOff(pitch, 0, at)) < 1e-3f && fabsf(angle[0]) > 1.0f && angle[1] > 0.1f);
    float to[3], away = 0, ahead = 0;
    for (int k = 0; k < 3; k++) { to[k] = at[k] - pitch[12 + k]; away += to[k] * to[k]; ahead += to[k] * pitch[4 + k]; }
    CHECK(ahead > 0.999f * sqrtf(away));
    CHECK(WatchRisk((float[3]){0, 0, 1}, (float[3]){0, 1, 0}, 30, (float[3]){0.5f, 20, 0}) && !WatchRisk((float[3]){0, 0, 1}, (float[3]){0, 1, 0}, 30, (float[3]){3, 20, 0}) && !WatchRisk((float[3]){0, 0, 1}, (float[3]){0, 1, 0}, 30, (float[3]){0, -5, 0}));

    /* a worn gun with nothing to shoot keeps level: pitched and rolled with its wearer, both come back out */
    {
        const float straight[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0}, ground[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        float lean[16], tipped[16], flat[16], out[16], seen[16], up, over;
        WatchTurn(straight, 0, -0.7f, lean); WatchTurn(lean, 1, 0.4f, tipped); Mul(tipped, ground, seen);
        WatchLevel(seen, (const float[3]){0, 0, 1}, &up, &over);
        WatchTurn(tipped, 0, up, flat); WatchTurn(flat, 1, over, out); Mul(out, ground, seen);
        CHECK(fabsf(seen[6]) < 1e-4f && fabsf(seen[2]) < 1e-4f && seen[10] > 0.99f);
    }

    /* a jointed gun arm holds the gun where it was, upright, however its wearer leans: two links, shoulder and elbow */
    {
        const float u[2] = {0.03f, 0.22f}, v[2] = {-0.21f, 0.11f}, none[2] = {0, 0}, lift[2] = {0.06f, 0.04f};
        for (int i = 0; i < 4; i++)
        {
            const float lean = i == 0 ? 0.0f : i == 1 ? -0.6f : i == 2 ? 0.5f : -0.2f;
            const float* more = i == 3 ? lift : none;
            float a[2];
            WatchArm(u, v, lean, more, a);
            /* where the gun ends up, upright: the upper link turned by the shoulder, the lower by both, all by the lean */
            const float one = lean + a[0], two = lean + a[0] + a[1];
            const float y = cosf(one) * u[0] - sinf(one) * u[1] + cosf(two) * v[0] - sinf(two) * v[1];
            const float z = sinf(one) * u[0] + cosf(one) * u[1] + sinf(two) * v[0] + cosf(two) * v[1];
            CHECK(fabsf(y - (u[0] + v[0] + more[0])) < 1e-3f && fabsf(z - (u[1] + v[1] + more[1])) < 1e-3f);
            if (i == 0) CHECK(fabsf(a[0]) < 1e-3f && fabsf(a[1]) < 1e-3f);
        }
    }

    /* a walker: two legs of 2 m with a cabin on them. It aims at the cabin, over where the legs stand */
    {
        float at[3];
        map_rows[49][0] = map_rows[49][1] = 49; bones_of = 1049; memset(bones, 0, sizeof bones);
        for (int b = 0; b < 21; b++) { bones[b][0] = bones[b][5] = bones[b][10] = bones[b][15] = 1; bones[b][12] = 5; }
        for (int b = 1; b < 13; b++) { bones[b][12] = 5 + (b & 1 ? 0.7f : -0.7f); bones[b][14] = 0.17f * (float)b; }
        for (int b = 13; b < 21; b++) bones[b][14] = 2.1f + 0.15f * (float)(b - 13);
        CHECK(WatchBody(MOD, 1049, at) && fabsf(at[0] - 5) < 0.01f && at[2] > 2.2f && at[2] < 3.1f);
        bones_of = 0; CHECK(!WatchBody(MOD, 1049, at)); map_rows[49][0] = 0xFFFFFFFE;
    }
    /* it fires at what is ahead of it, not past a teammate, and runs dry */
    Gear gear = {.mod = "t"};
    int before = g_item_count, was = falls;
    if (!GearParse(&gear, PART "watch wheel drum shell 5 600 60 180 9\n", why, sizeof why)) { CHECK(0); puts(why); return; }
    Item* it = g_items[before]; it->id = it->entity = 123;
    memset(all_nodes, 0, sizeof all_nodes);
    map_rows[50][0] = map_rows[50][1] = 50; map_rows[51][0] = map_rows[51][1] = 51; map_rows[52][0] = map_rows[52][1] = 52;
    for (int n = 0; n < 4; n++) memcpy(TestJoint(1050, n)->pose, (float[15]){1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1}, 60);
    for (int e = 50; e < 53; e++) { memset(poses[e], 0, 64); poses[e][0] = poses[e][5] = poses[e][10] = poses[e][15] = 1; }
    poses[51][13] = 30; poses[52][13] = 15;
    Track* t = &g_tracks[0]; *t = (Track){.entity = 50, .unit = 1050, .item = it, .mine = 1};
    enemy = 51; pal = 52;
    for (int i = 0; i < 40; i++) WatchTick(MOD, 0.05f);
    CHECK(falls == was && t->aim.target == 51);
    pal = 0;
    for (int i = 0; i < 200; i++) WatchTick(MOD, 0.05f);
    CHECK(falls == was + 9 && t->aim.spent == 9 && t->aim.target == 0 && it->watch_logged == 1);
    t->aim.spent = 0; t->aim.wait = 0; wait_for_round = 1;
    for (int i = 0; i < 450; i++) WatchTick(MOD, .05f);
    CHECK(falls == was + 39 && t->aim.spent == 0);
    wait_for_round = 0;
    it->watch.driver = 1; t->aim.loading = 0; t->aim.target = 51; t->aim.crewed = 1; t->aim.look = 1;
    WatchTick(MOD, .05f); CHECK(!t->aim.target && falls == was + 39);
    enemy = 0; memset(g_tracks, 0, sizeof g_tracks); map_rows[50][0] = map_rows[51][0] = map_rows[52][0] = 0xFFFFFFFE;
    g_item_count = before; falls = was;
}

static int flames_on, flames_seen;
static uint32_t PlayEffect(HfMod* m, const HfEffect* e) { CHECK(e->entity != 50 || (e->particles == 0xABC && !strcmp(e->node, "plume"))); flames_on++; return (uint32_t)++flames_seen; }
static int StopEffect(HfMod* m, uint32_t h, uint32_t how) { CHECK(h != 0); flames_on--; return 1; }
#define STRIKE H "blast b 6\nstrike s\n  spares\n  stage 0 point 0 0 1 0 blast @b\npart a 5\n"
static void Driving(void)
{
    static const char* const invalid[][2] = {
        {"stance [ \"DIG\" 1", "a key is"}, {"stance G \"DIG\"", "a stance is"}, {"digs wheel 0 0 -1", "need stance"}, {"view_dug 1 1 1", "needs stance"},
        {"slam @s 8", "needs jump"}, {"slam @b 8", "not a strike"}, {"burns 0xABC plume jets", "needs jump"}, {"burns 0xABC plume hot", "needs heat"}, {"burns 0xABC plume often", "burns with"},
        {"barrage G \"V\" 40 1 5 spot 3", "not a number"}, {"barrage G \"V\" 4 1 5 spot 3 often", "ends in"}, {"barrage G \"V\" 4 1 5 circle 3", "goes to"}, {"barrage G \"V\" 4 1 5 spot", "barrage is"}, {"barrage G \"V\" 4 1 5 spot 3", "flash and sound"}, {"heat 20 4 \"HOT\" @s", "heat is"}, {"stance G BRACE 1 worn 4", "not a number"}, {"burns 0xABC plume vent", "sound"},
        {"burns 0xABC plume jets picked 1", "burns"}, {"burns flash - volley 5", "needs the joint"}, {"burns flash muzzle hot", "is for a burst"}, {"suit 2", "a suit is"}, {"suit_piece chest 0 chest", "after a suit line"}, {"suit_clamp 1", "after a suit line"}, {"reloads 75 1", "after a worn watch"}, {"suit 2 1\nsuit_clamp 3", "shorter than the suit's on"}, {"suit 2 1\nsuit_piece chest 0 tail", "not a bone"}, {"watch a b c 5 420 35 100 240 worn burst", "a watch ends in"}, {"burns 0xABC plume fires picked 2\nswap A 9 1 1\nswap_key 1 1", "above the number"},
        {"swap A 9 1 1 sounds 1 2 as 5", "swap"}, {"reload_key j 0 1 0 0 0 0 1 0 0 0 0 1 0", "after a reloads"}, {"reload_hide j 1 2", "after a reloads"}};
    char text[600], why[256] = "";
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) { snprintf(text, sizeof text, STRIKE "  %s\n", invalid[i][0]); Refused(text, invalid[i][1]); }
    { /* a reload's moving parts, as a worn gun takes them */
#define RELOADING STRIKE "  watch a b c 5 420 35 100 240 worn\n  folds b 90\n  reloads 75 2.5\n  reload_key lift 0 1 0 0 0 0 1 0 0 0 0 1 0\n"
        Gear g = {.mod = "t"};
        const int had = g_item_count;
        CHECK(GearParse(&g, RELOADING "  reload_key mag 0 0 0 0 0 0 0 0 0 0 0 0 0\n  reload_key lift 1.5 1 0 0 0 0 1 0 0 0 0 1 -0.2\n  reload_hide gunmag 1 3\n", why, sizeof why));
        if (g_item_count > had)
        {
            const Item* a = g_items[g_item_count - 1];
            CHECK(a->reload_joints_n == 2 && !strcmp(a->reload_joints[0], "lift") && !strcmp(a->reload_joints[1], "mag") && a->reload_keys_n == 3);
            CHECK(a->reload_keys[2].joint == 0 && a->reload_keys[2].at == 1.5f && a->reload_keys[2].m[11] == -0.2f && !strcmp(a->reload_hidden, "gunmag") && a->reload_hide_to == 3.0f);
        }
        { /* room for eight joints sampled thirty times a second */
            static char big[40000];
            int n = snprintf(big, sizeof big, "%s", RELOADING);
            for (int i = 1; i < 500; i++) n += snprintf(big + n, sizeof big - n, "  reload_key lift %d.%03d 1 0 0 0 0 1 0 0 0 0 1 0\n", i / 1000, i % 1000);
            CHECK(GearParse(&g, big, why, sizeof why) && g_items[g_item_count - 1]->reload_keys_n == 500);
        }
        Refused(RELOADING "  reload_key lift 0 1 0 0 0 0 1 0 0 0 0 1 0\n", "in the order of their times");
        Refused(RELOADING "  reload_key lift 1 1 0 0\n", "reload_key JOINT SECONDS");
        while (g_item_count > had) free(g_items[--g_item_count]);
    }

    Gear gear = {.mod = "t"};
    const int before = g_item_count;
    if (!GearParse(&gear, STRIKE "  stance G \"DIG IN\" 1\n  digs drum 0 0 -2\n  view 3 1 1\n  view_dug 6 3 1.2\n  jump 9 9 3 10\n  slam @s 8 6\n  burns 0xABC plume jets\n"
                                 "part arm 5\n  heat 10 2 \"HOT\" @s 1.5 @r 0.5\n", why, sizeof why)) CHECK(strstr(why, "@r") != NULL);
    if (!GearParse(&gear, STRIKE "  stance G \"DIG IN\" 1\n  digs drum 0 0 -2\n  view 3 1 1\n  view_dug 6 3 1.2\n  jump 9 9 3 10\n  slam @s 8 6\n  burns 0xABC plume jets\n"
                                 "part arm 5\n  heat 10 2 \"HOT\" @s 1.5\n  barrage H \"RAIN\" 5 0.5 2 marks 20\n  burns 0xABC - volley 5\n", why, sizeof why)) { CHECK(0); puts(why); return; }
    Item *vehicle = g_items[g_item_count - 2], *arm = g_items[g_item_count - 1], *blast = g_items[g_item_count - 4];
    blast->id = 77; g_items[g_item_count - 3]->id = 1; vehicle->id = vehicle->entity = 200; arm->id = arm->entity = 201;
    memset(all_nodes, 0, sizeof all_nodes); memset(g_tracks, 0, sizeof g_tracks);
    for (int e = 50; e < 53; e++) { map_rows[e][0] = map_rows[e][1] = (uint32_t)e; memset(poses[e], 0, 64); poses[e][0] = poses[e][5] = poses[e][10] = poses[e][15] = 1; }
    for (int n = 0; n < 4; n++) memcpy(TestJoint(1050, n)->pose, (float[15]){1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1}, 60);
    Track *t = &g_tracks[0], *g = &g_tracks[1];
    *t = (Track){.entity = 50, .unit = 1050, .item = vehicle, .mine = 0, .digs = 1};
    for (int i = 0; i < 11; i++) DriveTick(MOD, 0.1f);
    MotionsTick(MOD, 0.1f);
    CHECK(t->dug && fabsf(TestJoint(1050, 1)->pose[11] + 2) < 1e-3f);
    t->digs = 0; DriveTick(MOD, 0.5f); CHECK(!t->dug && t->dig == 0.5f);
    t->mine = 1; t->digs = 1; DriveTick(MOD, 0.1f); CHECK(t->digs == 0); /* its driver is gone */

    t->flying = 1; FlamesTick(MOD, 0.1f); FlamesTick(MOD, 0.1f); CHECK(flames_on == 1);
    t->flying = 0; FlamesTick(MOD, 0.1f); CHECK(flames_on == 0 && flames_seen == 1);
    t->flying = 1; FlamesTick(MOD, 0.1f); FlamesTick(MOD, 0.1f); CHECK(flames_on == 1 && flames_seen == 2); /* same direction: the same flame */
    t->flame_dir[0][0] = 0; t->flame_dir[0][1] = 0.9f; t->flame_dir[0][2] = 0.436f; /* its joint has turned 26 degrees since */
    t->flame_age[0] = 0; FlamesTick(MOD, 0.05f); CHECK(flames_seen == 2); FlamesTick(MOD, 0.05f); CHECK(flames_on == 1 && flames_seen == 3);
    FlamesTick(MOD, 0.1f); CHECK(flames_on == 1 && flames_seen == 3);
    FlamesOff(MOD, t); CHECK(flames_on == 0); t->flying = 0;

    CHECK(!Landed(t, 0, 0, -20) && !Landed(t, 1, 1, 9) && !Landed(t, 1, 5, 0) && !Landed(t, 0, 0, -3)); /* a hop */
    CHECK(!Landed(t, 1, 7, 0) && Landed(t, 0, 0, 0) && !Landed(t, 0, 0, 0));                           /* high */
    CHECK(!Landed(t, 1, 1, -9) && Landed(t, 0, 0.5f, 0));                                              /* fast */

    /* ten shots, and it bursts and waits */
    mounted[50][0] = 51;
    memcpy(descriptor[51], &arm->entity, 8);
    memcpy(descriptor[51] + 8, (uint32_t[]){51, 1051}, 8);
    *g = (Track){.entity = 51, .unit = 1051, .item = arm, .mine = 1, .carrier = 50, .rounds = -1};
    booms_n = 0;
    g->heat_shots = 9; ArmsTick(MOD, 0.1f); CHECK(fabsf(g->heat - 0.9f) < 1e-3f && g->heat_lock == 0);
    ArmsTick(MOD, 0.7f); CHECK(g->heat < 0.6f && g->heat > 0.4f);
    g->heat_shots = 6; ArmsTick(MOD, 0.1f); CHECK(g->heat_lock == 1.5f);
    const uint32_t me_was = map_rows[1][0]; map_rows[1][0] = 1;
    StrikesTick(MOD, 0.1f); CHECK(booms_n == 1); map_rows[1][0] = me_was;
    HfDamagePreEvent hit = {.damage = {.kind = 4, .target = 50, .amount = 40}};
    GuardDamage(MOD, &hit); CHECK(hit.cancel == 1);
    for (int i = 0; i < 16; i++) ArmsTick(MOD, 0.1f);
    CHECK(g->heat_lock <= 0 && g->heat < 0.1f);

    /* a flamethrower's stream is no projectile: its heat comes from what leaves the tank, and hot it hurts more */
    static Item hurt; hurt = (Item){.kind = K_HURT, .id = 700, .key = "flame"};
    static Item spray; spray = *arm; spray.sprays = 1; spray.heat.hot.item = NULL; spray.heat.shots = 10; spray.heat.from = 0.5f; spray.heat.harder = 2;
    spray.edits_n = 1; spray.edits[0] = (Edit){.name = "SprayWeapon.damage", .ref = {&hurt, 0}};
    if (n_hurt == 0) n_hurt = 1;
    HfDamageInfo* flame = (HfDamageInfo*)HurtRow(700); flame->standard_damage = 40; flame->durable_damage = 15;
    Item* first = g_items[0]; g_items[0] = &spray;
    *g = (Track){.entity = 51, .unit = 1051, .item = &spray, .mine = 1, .carrier = 50, .rounds = -1};
    live[51][1] = 100; ArmsTick(MOD, 0.1f); CHECK(g->heat == 0);
    live[51][1] = 96; ArmsTick(MOD, 0.1f); CHECK(fabsf(g->heat - 0.4f) < 1e-3f && flame->standard_damage == 40);
    live[51][1] = 94; ArmsTick(MOD, 0.1f); ArmsTick(MOD, 0.1f); CHECK(flame->standard_damage == 80 && flame->durable_damage == 30);
    live[51][1] = 90; ArmsTick(MOD, 0.1f); CHECK(g->heat_lock > 0 && live[51][1] == 0);
    for (int i = 0; i < 20; i++) ArmsTick(MOD, 0.1f);
    CHECK(g->heat_lock <= 0 && live[51][1] == 90 && flame->standard_damage == 40 && flame->durable_damage == 15);
    live[51][1] = 500; ArmsTick(MOD, 0.1f); CHECK(g->heat < 0.1f); /* refilled */
    mounted[50][0] = 0xFFFFFFFF;
    memset(descriptor[51], 0, 16);
    g_items[0] = first; StrikesClear(); booms_n = 0;
    GuardTick(MOD, 60); hit.cancel = 0; GuardDamage(MOD, &hit); CHECK(hit.cancel == 0);

    float xy[2]; const float camera[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1};
    CHECK(ViewPlace(camera, 1.5707963f, (float[3]){10, 10, 5}, xy) && fabsf(xy[0] - 540) < 0.1f && fabsf(xy[1] + 270) < 0.1f && !ViewPlace(camera, 1.57f, (float[3]){0, -10, 0}, xy));
    memset(g_tracks, 0, sizeof g_tracks); StrikesClear(); booms_n = 0;
    for (int e = 50; e < 53; e++) map_rows[e][0] = 0xFFFFFFFE;
    g_item_count = before;
}

static void Bursts(void)
{
    Gear gear = {.mod = "t"}; char why[256] = "";
    const int first = g_item_count, played = sounds_played, seen_before = flames_seen;
    CHECK(GearParse(&gear, PART "burns 0xABC plume jump 0x1FA1F596769225C2\n", why, sizeof why));
    if (g_item_count == first) return;
    Track* t = &g_tracks[0];
    *t = (Track){.entity = 50, .unit = 1050, .network = 5050, .item = g_items[first]};
    role = HF_SESSION_HOST;
    FlameCue(MOD, t, WHEN_JUMP); CHECK(sent_n == sizeof(PickMsg) && sent_to == HF_TO_ALL);
    FlamesTick(MOD, .1f); FlamesTick(MOD, .4f);
    CHECK(sounds_played == played + 1 && flames_seen == seen_before + 1 && !t->flames[0]);
    role = HF_SESSION_JOINER; sound_near = 1; map_rows[50][0] = 50;
    HfMessageEvent message = {.bytes = sent_n}; memcpy(message.data, sent, sent_n);
    StrikesMessage(MOD, &message); FlamesTick(MOD, .1f); FlamesTick(MOD, .4f);
    CHECK(sounds_played == played + 2 && flames_seen == seen_before + 2 && !t->flames[0]);
    role = HF_SESSION_SOLO; sound_near = 0; map_rows[50][0] = 0xFFFFFFFE; memset(t, 0, sizeof *t); g_item_count = first;
}

static void Breech(void)
{
    Refused(H "beam a 5\nbare\n", "does not belong");
    Refused(H "gun a 5\nbare muzzle muzzle\n", "repeated");
    Refused(H "gun a 5\nbare stock\n", "unknown");
    Refused(PART "opens drum x 10 0 1\n", "does not belong");
    Refused(H "gun a 5\nopens drum x 10 1 0\n", "TO must follow");
    Refused(H "gun a 5\nopens drum x 10 0 1\nsteps drum z 10 1\n", "same thing");

    Gear gear = {.mod = "t"}; char why[256] = ""; int before = g_item_count;
    if (!GearParse(&gear, H "gun a 5\ntitle A\nbare magazine optic\nopens wheel y -90 .25 1\nswap plain 9 .5 1\nswap_key V 1\n"
        "gun b 5\ntitle B\nbare\n", why, sizeof why)) { CHECK(0); puts(why); return; }
    Item *gun = g_items[before], *all = g_items[before+1];
    gun->id = gun->entity = 123; all->entity = all->id = 124;
    HfWeaponCustomization original = {.defaults = {5,11,3,12,2,13,4,14,1,15}, .slots = {1,2,3,4,5}, .optics_unit = 1,
        .magazine_unit = 2, .magazine_secondary_unit = 3, .muzzle_unit = 4, .underbarrel_entity = 5};
    HfWeaponCustomization *a = hf_record(MOD, 123, HfWeaponCustomization), *b = hf_record(MOD, 124, HfWeaponCustomization);
    *a = *b = original; ContentEntities(MOD);
    CHECK(!memcmp(a->defaults, (uint32_t[20]){3,12,4,14,1,15}, sizeof a->defaults));
    CHECK(!memcmp(a->slots, (uint32_t[10]){1,0,3,4,0}, sizeof a->slots));
    CHECK(!a->magazine_unit && !a->magazine_secondary_unit && !a->optics_unit && a->muzzle_unit == 4 && a->underbarrel_entity == 5);
    CHECK(!memcmp(b->defaults, (uint32_t[20]){3,12}, sizeof b->defaults) && !b->muzzle_unit && !b->underbarrel_entity);

    map_rows[50][0] = map_rows[50][1] = 50;
    TracksSpawned(MOD, &(HfSpawnEvent){.entity = 50, .resource = 123});
    Track* t = TrackOf(50); CHECK(t && !t->mine);
    if (t)
    {
        t->unit = 1050;
        TestNode* j = &nodes[0][0]; j->pose[0] = 2; j->pose[12] = 3;
        int reads = j->reads;
        pose_late = 1; MotionsTick(MOD, 0); CHECK(j->reads == reads+1);
        pose_late = 0; MotionsTick(MOD, .5f); CHECK(j->reads == reads+1);
        MotionsTick(MOD, .5f); CHECK(j->reads == reads+2 && j->rotation[3] == 1 && j->pose[12] == 6);
        reloading = 1; MotionsTick(MOD, .25f); CHECK(j->rotation[3] == 1);
        MotionsTick(MOD, .075f); CHECK(fabsf(j->rotation[1]+.3826834f) < .0001f);
        MotionsTick(MOD, .2f); CHECK(fabsf(j->rotation[1]+.7071068f) < .0001f);
        MotionsTick(MOD, .5f); CHECK(j->rotation[3] == 1);
        reloading = 0; MotionsTick(MOD, .05f); reloading = 1; MotionsTick(MOD, .5f);
        CHECK(j->rotation[1] < -.7f); reloading = 0; MotionsTick(MOD, .01f); CHECK(j->rotation[3] == 1);
        ArmsHook(&api, MOD); t->mine = 1; t->changing = 1; left_n = 0;
        Shoot(50); Shoot(50); CHECK(left_n == 2 && left_type == 9 && t->shots == 2);
    }
    TracksClear(MOD, 1); Remove(50); free(gun); free(all); g_item_count = before;
}

static void BeamArm(void)
{
    Refused(PART "own_row\n", "does not belong");
    Refused(H "beam ray 5\nown_row yes\n", "no words follow");
    Refused(H "gun a 5\naims_as 7\n", "does not belong");
    Refused(PART "beam_from\n", "one joint");
    Refused(PART "burns 0xABC plume charging\n", "beam part");
    Gear gear = {.mod = "arm_test"};
    char why[256];
    int before = g_item_count, names_before = names_n, records_before = records_n;
    if (!GearParse(&gear, H "round ray_round 13\nbeam ray 5\nown_row\npart arm 5\nbare\naims_as 0x1FA1F596769225C2\n"
        "beam_from plume\nburns 0xABC plume charging\nsears plume 18 20 40 @ray_round\nbeams @ray\n", why, sizeof why)) { CHECK(0); puts(why); return; }
    Item *ray = g_items[before+1], *arm = g_items[before+2];
    CHECK(ray->own_row && arm->aims_as.value == 0x1FA1F596769225C2ull && arm->bare_slots == 54);
    CHECK(FireJoint(arm) && !strcmp(FireJoint(arm), "plume"));
    g_gear[0] = gear; g_gear_count = 1; api.add_entity = AddArm;
    ContentAdd(&api, MOD);
    api.add_entity = AddEntity; g_gear_count = 0;
    CHECK(saw_aim && arm->entity && ray->id == 31);
    beams[0].length = 123; beams[0].damage = 42;
    uint8_t* weapon = (uint8_t*)hf_record(MOD, arm->entity, HfWeaponData);
    uint8_t* beam = (uint8_t*)hf_record(MOD, arm->entity, HfBeamWeapon);
    HfWeaponCustomization* slots = hf_record(MOD, arm->entity, HfWeaponCustomization);
    slots->muzzle_unit = 1;
    ContentEntities(MOD); ContentRows(MOD);
    CHECK(!slots->muzzle_unit && *(uint32_t*)(weapon + 0xCC) == (uint32_t)(Hash("plume") >> 32));
    CHECK(*(float*)(weapon + 0xD0) == 10 && *(float*)(beam + 0x0C) == 0);
    CHECK(*(uint32_t*)beam == 31 && beams[0].length == 123 && beams[0].damage == 42);
    ray->own_row = 0; *(uint32_t*)beam = 7; ContentEntities(MOD);
    CHECK(*(uint32_t*)beam == 31 && beams[0].length == game_beam.length && beams[0].damage == game_beam.damage);
    /* the other arm sprays: its stream and its own weapon record both name its nozzle, not its base's */
    {
        char beam_from[sizeof arm->beam_from]; memcpy(beam_from, arm->beam_from, sizeof beam_from);
        const int edits = arm->edits_n, shots = (int)arm->heat.shots;
        arm->beam_from[0] = 0; arm->heat.shots = 10;
        arm->edits[arm->edits_n] = (Edit){.name = "ProjectileWeapon.fire_node"}; strcpy(arm->edits[arm->edits_n++].joint, "muzzle2");
        const uint32_t base_end = 0x12345678u; memcpy(weapon + 0xCC, &base_end, 4);
        uint8_t* spray = (uint8_t*)hf_record(MOD, arm->entity, HfSprayWeapon);
        ContentEntities(MOD);
        CHECK(arm->sprays && *(uint32_t*)(spray + 0x0C) == (uint32_t)(Hash("muzzle2") >> 32));
        CHECK(*(uint32_t*)(weapon + 0xCC) == (uint32_t)(Hash("muzzle2") >> 32));
        memcpy(arm->beam_from, beam_from, sizeof beam_from); arm->edits_n = edits; arm->heat.shots = (float)shots; arm->sprays = 0;
    }

    map_rows[50][0] = map_rows[50][1] = 50;
    Track* t = &g_tracks[0];
    *t = (Track){.entity = 50, .unit = 1050, .item = arm};
    g_held = 50; g_test_key = 1;
    FlamesTick(MOD, .1f); CHECK(t->flames[0]);
    heat_live[50].value = .25f; FlamesTick(MOD, .1f); CHECK(t->flames[0]); /* it glows for as long as the beam fires */
    heat_live[50].value = 0; heat_live[50].locked = 1; FlamesTick(MOD, .1f); CHECK(!t->flames[0]);
    heat_live[50].locked = 0; FlamesTick(MOD, .1f); CHECK(t->flames[0]);
    g_test_key = 0; FlamesTick(MOD, .1f); CHECK(!t->flames[0]);
    /* while a sprayer fires, enemies ahead of its nozzle are set on fire; behind it, not */
    {
        CHECK(arm->sear_reach == 18 && arm->sear_strength == 40);
        const float straight[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        memcpy(poses[50], straight, 64); memcpy(poses[51], straight, 64); poses[51][12] = 1; poses[51][13] = 8;
        enemy = 51; t->firing_window = 1; t->motion_age = 0; const int before_burns = burns, before_falls = falls;
        FlamesTick(MOD, .1f); CHECK(burns == before_burns + 1);
        /* and hit with the round of the line, from a little way short of them, toward them */
        CHECK(falls == before_falls + 1 && velocity_dir[1] > .9f && launch[1] > 4 && launch[1] < 6);
        FlamesTick(MOD, .1f); CHECK(burns == before_burns + 1); /* four times a second, not every tick */
        poses[51][13] = -8; FlamesTick(MOD, .2f); CHECK(burns == before_burns + 1);
        poses[51][12] = 0; poses[51][13] = -1.5f; FlamesTick(MOD, .3f); CHECK(burns == before_burns + 1); /* just behind */
        poses[51][12] = 1; poses[51][13] = 8; t->firing_window = 0; FlamesTick(MOD, .3f); CHECK(burns == before_burns + 1);
        enemy = 0;
        /* and fires are left on the ground where the stream meets it */
        ((Item*)arm)->scorch_every = 0.3f; ((Item*)arm)->scorch.item = (Item*)ray; /* nothing is hit here, so it is never started */
        ShotCast was = GunCast; GunCast = TraceShot; ceiling_hit = 0; beam_end = 0; ahead_block = 0; mid_arc_hit = tail_arc_hit = 0;
        t->scorch_n = 0; t->scorch_wait = 0; t->firing_window = 1; t->motion_age = 0; FlamesTick(MOD, .1f); CHECK(t->scorch_n == 1 && t->scorch_wait > 0);
        FlamesTick(MOD, .1f); CHECK(t->scorch_n == 1);
        t->firing_window = 0; FlamesTick(MOD, .5f); CHECK(t->scorch_n == 1);
        GunCast = was; ((Item*)arm)->scorch_every = 0;
    }
    /* the beam's joint turns to what the crosshair is on, and goes back when that is too far round */
    {
        const float level[15] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1};
        TestNode* j = &all_nodes[50][3];
        memcpy(j->pose, level, sizeof level); j->writes = 0;
        float view[16] = {1, 0, 0, 0, .1f, .995f, 0, 0, 0, 0, 1, 0, 0, -5, 1, 1};
        memcpy(world + 0x230920, view, sizeof view);
        BeamAim(MOD, t); CHECK(j->writes == 1 && j->pose[3] > .07f && j->pose[3] < .13f && j->pose[4] > .98f);
        view[4] = 1; view[5] = 0; memcpy(world + 0x230920, view, sizeof view);
        CHECK(t->moved == 0 && t->aim_on);
        BeamAim(MOD, t); CHECK(j->writes == 2 && fabsf(j->pose[3]) < 1e-4f && !t->aim_on);
        memset(world + 0x230920, 0, sizeof view);
    }
    g_held = 0; FlamesOff(MOD, t); *t = (Track){0}; Remove(50);
    beams[0] = (HfBeamSettings){0}; n_beam = n_part = n_head = 0;
    names_n = names_before; records_n = records_before;
    free(g_items[before]); free(ray); free(arm); g_item_count = before;
}

int main(int argc, char** argv)
{ setvbuf(stdout, NULL, _IOLBF, 0);
    if (getenv("VERBOSE")) quiet = 0;
    manager = calloc(1, 0xF32F18 + 24 * ROOM + 64);
    map.rows = (uint64_t)(uintptr_t)map_rows; map.capacity = ROOM; map.empty = 0xFFFFFFFF; map.multiplier = 1;
    for (int i = 0; i < ROOM; i++) { map_rows[i][0] = 0xFFFFFFFE; for (int k = 0; k < 6; k++) mounted[i][k] = 0xFFFFFFFF; memset(bags[i], 0xFF, 0x30); descriptors[i] = descriptor[i]; }
    memcpy(manager + 0xF1AEB0, &map, sizeof map); memcpy(mounts_blob + 0x20, &map, sizeof map); memcpy(bags_blob + 0x28, &map, sizeof map); memcpy((uint8_t*)&magazines + 0x20, &map, sizeof map); memcpy((uint8_t*)&deposits + 0x20, &map, sizeof map);
    void* p = mounted; memcpy(mounts_blob + 0x48, &p, 8); p = bags; memcpy(bags_blob + 0x50, &p, 8); magazines.live = live;
    heat_manager.m.count = ROOM; heat_manager.m.descriptors = descriptors; heat_manager.rows = heat_live;
    motion.count = ROOM; motion.descriptors = descriptors; motion.records = motions; motion.positions = places; motion.sources = starts;
    menu.depth = 1; /* as it is with no menu open: 1 to 5 */
    me.peer = 77; others = ROOM; game_beam.length = 200; game_beam.radius = 0.05f; game_beam.damage = 1;
    for (int i = 0; i < 128; i++) for (int k = 0; k < 64; k++) { ((float*)hurts[i])[k] = 10; ((float*)blasts[i])[k] = 10; ((float*)shots[i])[k] = 10; }

    game_dll = calloc(1, 0x37CB600 + 150 * 8);
    FillTableImage(game_dll); loader_at = (uintptr_t)game_dll + 0xfdb440;
    for (uint32_t i = 0; i < 150; i++) { void* row = game_rows[i]; memcpy(row, &i, 4); uint64_t icon = 9000 + i; memcpy(game_rows[i] + 0xB0, &icon, 8); memcpy(game_dll + 0x37CB600 + i * 8, &row, 8); }
    mod_object.hf = &api;
    api = (HfApi){.version = 23, .size = sizeof api};
    api.log = Log; api.last_log = LastLog; api.on = On; api.subscribe = Subscribe; api.on_game_thread = OnThread; api.game_state = GameState; api.session = Session; api.resource_hash = Hash; api.mods = Mods;
    api.add_damage = AddDamage; api.add_explosion = AddBlast; api.add_projectile = AddShot; api.add_beam = AddBeam; api.add_behaviour = AddPlan; api.add_booster = AddBooster; api.add_stratagem_category = AddHeading;
    api.add_stratagem = AddCall; api.add_entity = AddEntity; api.mount = Mount; api.add_weapon = AddWeapon; api.weapon_entity = WeaponEntity; api.set_field = SetField; api.copy_field = CopyField; api.set_tag = SetTag; api.module_base = Base; api.stratagem_row = CallRow; api.record = Record;
    api.damage_row = HurtRow; api.explosion_row = BlastRow; api.projectile_row = ShotRow; api.beam_row = BeamRow; api.read = Read; api.load_package = Load; api.is_authority = Authority; api.function = Function; api.global = Global;
    api.hook_function = Hook; api.code_matches = Matches; api.hook_ex = HookAt; api.unhook = UnhookAt; api.read_code = Read; api.spawn_explosion = Boom; api.spawn_projectile = Fall; api.apply_status = Status; api.find_entities = Find; api.send = Send; api.booster_active = BoosterActive; api.get_live = GetLive; api.set_live = SetLive;
    api.play_effect = PlayEffect; api.stop_effect = StopEffect; api.add_screen = AddScreen; api.screen_show = ScreenShow;

    sound_game.wwise_world = sound_world; sound_api.post = (void*)Post; sound_api.unit_source = (void*)UnitSource; sound_api.source_object = (void*)SourceObject;
    memcpy(sound_world + 0x4148, &(uint32_t){42}, 4);
    MovingParts(); Breech(); Turns(); Copies(); View(); Ends(); Watches(); Driving(); Bursts(); BeamArm();
    if (argc == 2 && !strcmp(argv[1], "--motions")) { puts(bad ? "motions failed" : "motions ok"); return bad != 0; }
    Refused("", "heading"); Refused(H "round a 13\n  hits @b\n", "line 3"); Refused(H "round a 13\nround a 13\n", "two called"); Refused(H "sett x\n", "nothing is open"); Refused(H "round a 13\n  set DamageInfo.stagger 5\n", "not in its table");
    Refused(H "round a 13\n  set ProjectileSettings.nothing 5\n", "no such field"); Refused(H "round a 13\n  cooldown 5\n", "does not belong"); Refused(H "round a 13\n  title \"x\n", "quote"); Refused(H "call a ORBITAL_LASER\n  title \"x\"\n  code UDL\n", "neither drops");
    Refused(H "call a ORBITAL_LASER\n  code UXD\n", "a code is"); Refused(H "blast a 63\nstrike s\n  after @a\n  stage 0 point 0 0 1 0 blast @a\n", "again and again"); Refused(H "part a 5\n  swap \"x\" 13 1 1\n", "swap_key"); Refused(H "hurt a 5 nan\n", "not a number");
    Refused(H "round a 13\n  set ProjectileSettings.lifetime.9999999999999999999 1\n", "no such field"); Refused(H "strike s\n  stage 0 point 0 0 1 0 blast\n", "a stage is"); Refused(H "round A 13\n", "small letters");
    Refused(H "part a 5\npart b 6\n  seat 2 @a attach 0 0 1\n", "a seat is"); Refused(H "part b 6\n  seat 2 7 attach 0 0 1 90\n", "a part of the file"); Refused(H "part a 5\npart b 6\n  seat 5 @a attach 0 0 1 90\n", "not a number");
    Refused(H "part a 5\npart b 6\n  seat 2 @a attach 0 0 1 90\n  seat 3 @a attach 0 0 1 90\n", "a part of its own"); Refused(H "part a 5\npart b 6\n  mount 2 7\n  seat 2 @a attach 0 0 1 90\n", "two things on one slot");

    Refused(H "round a 13\n  set ProjectileSettings.lifetime nan\n", "no name");
    /* an id goes into a row whole: all 8 bytes, and not by way of a double */
    {
        static Gear g; char why[256] = ""; int before = g_item_count; strcpy(g.mod, "t");
        CHECK(GearParse(&g, H "round a 13\n  set ProjectileSettings.spawn_effect 0xA970CBA66FBEAA11\n", why, sizeof why) && g_item_count == before + 1);
        Item* it = g_items[before]; it->id = 360; n_shot++; ContentRows(MOD); n_shot--;
        CHECK(((HfProjectileSettings*)shots[0])->spawn_effect == 0xA970CBA66FBEAA11ull);
        for (int k = 0; k < 64; k++) ((float*)shots[0])[k] = 10;
        g_item_count = before;
    }

    /* names of joints the game has can be long */
    {
        static Gear g; char why[256] = ""; int before = g_item_count; strcpy(g.mod, "t");
        CHECK(GearParse(&g, H "part a 5\n  copies wheel attach_fx_r_forward_down_thrusters_2 none 1 0 0 0\n", why, sizeof why));
        g_item_count = before;
    }

    mods[0] = (HfModInfo){.id = "tg.super-heavy-gear", .folder = argv[1]};
    mods[1] = (HfModInfo){.id = "tg.siegeworks", .folder = "."};
    mods[2] = (HfModInfo){.id = "tg.siege-burner", .folder = argv[2]};
    mods_n = 3;
    {
        HfProjectileWeapon* donor = hf_record(MOD, 0x1FA1F596769225C2ull, HfProjectileWeapon);
        *donor = base_proj;
        donor->fire_loop_start_audio_event = 101; donor->fire_loop_stop_audio_event = 102; donor->fire_single_audio_event = 103;
        donor->muzzle_flash = 0xA1B2C3D4ull; donor->casing_effect = 0x55667788ull; donor->casing_audio_event = 104;
        donor->casing_impact_type = 105; donor->shockwave_type = 106; donor->use_faint_shockwave = 0;
    }
    CHECK(hellforge_mod_init(&api, MOD) == 0);
    CHECK(listeners[HF_ON_PLAYER_DOWN] != NULL && proj_rec != NULL);
    CHECK(g_gear_count == 2 && !strcmp(g_gear[0].mod, "tg.siege-burner") && n_head == 1);
    int not_added = 0;
    for (int i = 0; i < g_item_count; i++) if (g_items[i]->id == 0) not_added++;
    CHECK(not_added == 0);
    Item* beam = Get("heavy_beam"); /* a number of the file's own in a beam's row outlasts the copy of its base's beam */
    beam->edits[beam->edits_n++] = (Edit){.op = EDIT_SCALE, .field = HF_FIELD(BeamSettings, radius), .name = "BeamSettings.radius", .number = 2};
    CHECK(loader_hooks == 0); code_ready(MOD, HF_EVENT_GAME_LOADED, NULL); CHECK(loader_hooks == 1); /* the longer tank list waits for the game's code */
    for (int k = 0; k < 8; k++) memcpy((uint8_t*)&beams[k] + 0x28, &(uint64_t){0xEB2FDA73B05495F7ull}, 8); /* the Harvester's effect, as HellForge's copy of that row holds it */
    rows_ready(MOD, HF_EVENT_PROJECTILES_READY, NULL);
    entities_ready(MOD, HF_EVENT_ENTITIES_READY, NULL);
    CHECK(complaints == 0);
    /* HellForge can refuse a round late (the FLAM-40's fire, a log of 2027-01-01): every weapon's own record names its round all the same */
    {
        int named = 0;
        for (int i = 0; i < g_item_count; i++)
            for (int k = 0; k < g_items[i]->edits_n; k++)
            {
                const Edit* e = &g_items[i]->edits[k];
                if (strcmp(e->name, "ProjectileWeapon.projectile") || e->ref.item == NULL) continue;
                CHECK(hf_record(MOD, g_items[i]->entity, HfProjectileWeapon)->projectile == e->ref.item->id); named++;
            }
        CHECK(named > 15);
    }
    CHECK(fabsf(beams[Get("heavy_beam")->id - 31].radius - 2 * beam->radius[0]) < 0.001f);
    CHECK(fabsf(beams[Get("heavy_beam")->id - 31].length - 300) < 0.1f && beams[Get("heavy_beam")->id - 31].damage == Get("heavy_beam_hurt")->id && *(uint32_t*)Record(MOD, Get("heavy_laser")->entity, HfBeamWeapon_INFO, 4) == Get("heavy_beam")->id);
    { /* a beam whose effect dies early draws our longer copy, and its arm then fires without a restart */
        const Item* ray = Get("plasma_beam"); const Item* arm = Get("plasma_arm"); uint64_t now;
        memcpy(&now, (uint8_t*)&beams[ray->id - 31] + 0x28, 8);
        CHECK(ray->lengthened == 1 && now == Hash(ray->effect_to) && arm->beam_lasts == 0);
        CHECK(Get("flame_arm")->scorch_every > 0 && Get("flame_arm")->scorch.item == Get("flame_patch"));
    }
    /* the game loads its data again: nothing is scaled twice */
    {
        const Item* it = Get("howitzer_mech"); const Edit* e = &it->edits[0]; float* v = (float*)((uint8_t*)Record(MOD, it->entity, e->field.component, e->field.layout, 4) + e->field.offset);
        double once = e->field.type == HF_TYPE_F32 ? *v : *(int32_t*)v; entities_ready(MOD, HF_EVENT_ENTITIES_READY, NULL);
        CHECK((e->field.type == HF_TYPE_F32 ? *v : *(int32_t*)v) == once && e->written);
    }

    Run(1); calls_loaded = 1; Run(0.1f);
    CHECK(*(uint64_t*)(our_rows[Get("spinal_call")->id - 150] + 0xB0) == 9000 + HF_STRATAGEM_ORBITAL_LASER && *(uint64_t*)(our_rows[Get("tank_cannon_call")->id - 150] + 0xB0) == 0);

    /* What the game really does (TG's log, 2026-12-27): the record of who rides what stays empty in a mech and in a tank. Only the body at the
     * seat tells. So a mech and a tank are driven here with an empty record, and every ability has to work. */
    Mission();
    {
        Item *mech = Get("howitzer_mech"), *arm = Get("howitzer_gun"), *tank = Get("fortress"), *guns = Get("fortress_guns");
        HfWeaponEvent wrong = {{sizeof wrong, HF_ON_WEAPON}, .entity = 14, .avatar = 13, .resource = 7};
        Put(13, mech->entity, 20, 0, 5); Put(14, arm->entity, 20, 0, 6); mounted[13][0] = 14; live[14][1] = 18; Run(1);
        listeners[HF_ON_WEAPON](MOD, &wrong.info, NULL); /* the event names the mech as who holds the gun */
        g_test_key = 1; CHECK(!BeamCharging(MOD, TrackOf(14))); g_test_key = 0;
        CHECK(!Aboard(MOD, 13)); Press('T'); Run(2); CHECK(!TrackOf(13)->dug);
        poses[1][12] = 20.2f; poses[1][14] = 5.6f; Run(0.1f); /* in the seat, a metre above the unit */
        CHECK(*(uint32_t*)(motions[1] + 0x3C) == 0xFFFFFFFF && Aboard(MOD, 13));
        g_test_key = 1; CHECK(BeamCharging(MOD, TrackOf(14))); g_test_key = 0;
        { /* it glows for as long as the beam is fired, and by the arm's own button: left for the left arm, right for the right */
            g_test_key = 1; heat_live[14].value = 0.4f; CHECK(BeamCharging(MOD, TrackOf(14))); heat_live[14].value = 0;
            mech->mounts[0].slot = 1; CHECK(!BeamCharging(MOD, TrackOf(14))); g_test_key = 2; CHECK(BeamCharging(MOD, TrackOf(14)));
            mech->mounts[0].slot = 0; CHECK(!BeamCharging(MOD, TrackOf(14))); g_test_key = 0; }
        { /* a beam arm that overheats is never locked by the game's own heat, which would ask for a reload */
            static Item hot; hot = *arm; hot.build_time = 1; hot.build.lock = 1; hot.build.strike.item = NULL; hot.build.burn.item = NULL;
            Track* t = (Track*)TrackOf(14); const Track before = *t; t->item = &hot; t->heat = t->heat_lock = t->beam_last = t->beam_rose = 0;
            heat_record.firing_charge = 0.5f; heat_live[14].value = 0; heat_live[14].locked = 0; g_test_key = 1;
            CHECK(can_reload(NULL, 14, 0, 0) == 0 && can_reload(NULL, 13, 0, 0) == 1);
            for (int i = 0; i < 90 && t->heat_lock <= 0; i++) { heat_live[14].value += 0.001f; BeamTick(MOD, t, 1.0f / 60); }
            CHECK(t->heat_lock > 0 && heat_record.firing_charge > 1e8f && !heat_live[14].locked);
            for (int i = 0; i < 80; i++) BeamTick(MOD, t, 1.0f / 60); /* the shut wind-up stopped it */
            CHECK(t->heat_lock == 0 && heat_record.firing_charge == 0.5f && !heat_live[14].locked);
            t->heat = 0;
            for (int i = 0; i < 90 && t->heat_lock <= 0; i++) { heat_live[14].value += 0.001f; BeamTick(MOD, t, 1.0f / 60); }
            for (int i = 0; i < 40; i++) { heat_live[14].value += 0.001f; BeamTick(MOD, t, 1.0f / 60); } /* a game that fires on */
            CHECK(heat_live[14].locked);
            for (int i = 0; i < 80; i++) BeamTick(MOD, t, 1.0f / 60);
            CHECK(!heat_live[14].locked && heat_record.firing_charge == 0.5f);
            { /* two mechs, each arm with its own record: each is shut and opened by itself */
                t->heat = 0;
                for (int i = 0; i < 90 && t->heat_lock <= 0; i++) { heat_live[14].value += 0.001f; BeamTick(MOD, t, 1.0f / 60); }
                int free_slot = 0; while (free_slot < MAX_TRACKS - 1 && g_tracks[free_slot].entity != 0) free_slot++;
                Put(15, arm->entity, 20, 0, 9);
                g_tracks[free_slot] = *t; g_tracks[free_slot].entity = 15; g_tracks[free_slot].heat_lock = 30;
                t->heat = t->heat_lock = 0; copy_of = 14; heat_copy.firing_charge = 0.5f;
                for (int i = 0; i < 90 && t->heat_lock <= 0; i++) { heat_live[14].value += 0.001f; BeamTick(MOD, t, 1.0f / 60); }
                CHECK(heat_copy.firing_charge > 1e8f && heat_record.firing_charge > 1e8f);
                for (int i = 0; i < 80; i++) BeamTick(MOD, t, 1.0f / 60);
                CHECK(heat_copy.firing_charge == 0.5f && heat_record.firing_charge > 1e8f);
                copy_of = 0; g_tracks[free_slot].arm_off = 1;
                BeamTick(MOD, t, 1.0f / 60); /* shot off while shut: it holds nobody back */
                CHECK(heat_record.firing_charge == 0.5f);
                memset(&g_tracks[free_slot], 0, sizeof(Track)); Remove(15); heat_record.firing_charge = 1e9f;
                BeamTick(MOD, t, 1.0f / 60); /* the other arm is gone: the shared record opens again */
                CHECK(heat_record.firing_charge == 0.5f); }
            { /* a beam whose effect dies before the arm overheats is ended for a moment and starts again, without cooling */
                hot.beam_lasts = 0.5f; hot.build_time = 3; t->heat = t->heat_lock = 0; t->beam_run = t->blink = 0;
                int blinks = 0, shut = 0, longest = 0;
                for (int i = 0; i < 90; i++)
                {
                    heat_live[14].value += 0.001f; BeamTick(MOD, t, 1.0f / 60);
                    const int now = heat_record.firing_charge > 1e8f;
                    if (now && !shut) blinks++;
                    shut = now ? shut + 1 : 0; if (shut > longest) longest = shut;
                }
                CHECK(blinks == 2 && longest > 2 && longest < 10 && t->heat_lock == 0 && t->heat > 0.4f && !heat_live[14].locked);
                for (int i = 0; i < 40; i++) BeamTick(MOD, t, 1.0f / 60); /* let go */
                CHECK(t->beam_run == 0 && heat_record.firing_charge == 0.5f); }
            *t = before; heat_live[14].value = 0; g_test_key = 0; }
        Press('T'); Run(2); CHECK(TrackOf(13)->dug);
        ShotCast real_cast = GunCast; GunCast = TraceShot;
        int native = left_n, fired = falls;
        { /* dug in, neither the walk nor the turning of the game gets through; a mech that is not dug in, and every other thing, goes on */
            const float x = ((float*)places[13])[0], other = ((float*)places[20])[0]; ((float*)places[13])[2] = 3;
            walk_speed = 2; Speed(13)[0] = 5; Walk(13, .1f); Walk(20, .1f);
            CHECK(((float*)places[13])[0] == x && Speed(13)[0] == 0 && ((float*)starts[13])[0] == x && ((float*)places[13])[2] == 2.9f && ((float*)places[20])[0] != other);
            CHECK(((HfRotation*)turn_hook(descriptor[13]))->rotation_turn_speed < .1f && turn_hook(descriptor[20]) == &own_turn && turn_hook(NULL) == NULL);
            const int writes = nodes_of(1013)->writes; poses[13][0] = cosf(.3f); poses[13][1] = sinf(.3f); Run(.05f);
            CHECK(nodes_of(1013)->writes > writes && fabsf(nodes_of(1013)->rotation[2]) < .001f && nodes_of(1013)->rotation[0] == .1f); poses[13][0] = 1; poses[13][1] = 0;
            { /* whatever way the game writes its facing, it stays; its tilt is the game's; another unit's facing goes through */
                const float q[4] = {0, 0, sinf(.6f), cosf(.6f)}, p[16] = {cosf(1.2f), sinf(1.2f), 0, -sinf(1.2f), cosf(1.2f), 0, 0, 0, 1, 4, 5, 6, 1, 1, 1, 0};
                root_turn(1013, 0, q); CHECK(fabsf(nodes_of(1013)->rotation[2]) < .001f && fabsf(nodes_of(1013)->rotation[3] - 1) < .001f);
                root_yaw = 9; root_jump(1013, 0, q); CHECK(fabsf(root_yaw) < .001f); root_yaw = 9; root_pose(1013, 0, p); CHECK(fabsf(root_yaw) < .001f);
                root_yaw = 9; root_jump_pose(Unit(1013), 0, p); CHECK(fabsf(root_yaw) < .001f);
                root_jump(1020, 0, q); CHECK(fabsf(root_yaw - 1.2f) < .001f); root_jump(1013, 1, q); CHECK(fabsf(root_yaw - 1.2f) < .001f);
                float wants = 0; CHECK(RootWrites(1013, &wants) == 15 && fabsf(wants - 1.2f) < .001f && RootWrites(1020, NULL) == 0);
                /* let go, it turns to where the game has it, without a jump */
                RootClear(); RootHold(MOD, 1013, 0); root_jump(1013, 0, q); RootTick(MOD, .1f); RootTick(MOD, .1f); root_jump(1013, 0, q); CHECK(root_yaw > .1f && root_yaw < .2f);
                for (int k = 0; k < 20; k++) RootTick(MOD, .1f);
                CHECK(RootWrites(1013, NULL) == 0); root_jump(1013, 0, q); CHECK(fabsf(root_yaw - 1.2f) < .001f);
            }
            motions[13][0x0D] = 1; Walk(13, .1f); CHECK(((float*)places[13])[0] != x); motions[13][0x0D] = 0; /* falling */
            ((float*)places[13])[0] = x; walk_speed = 0; Run(.05f);
        }
        { /* rounds the game has no row for are never handed to it: the gun's own shot leaves */
            Get("blank")->has_row = Get("siege155")->has_row = 0; Track* gun = (Track*)TrackOf(14); const Track before = *gun; const int32_t left = live[14][1]; Shoot(14); live[14][1] = left; *gun = before;
            CHECK(left_n == native+1 && left_type != Get("blank")->id && left_type != Get("siege155")->id);
            Get("blank")->has_row = Get("siege155")->has_row = 1; native = left_n;
        }
        g_test_key = 2; Shoot(14); Run(.08f); CHECK(left_n == native+1 && left_type == Get("blank")->id && falls == fired+1 && live[14][1] == 17 && velocity_dir[2] > .9f); /* remembers right click too, and fires immediately */
        Run(1.6f); CHECK(falls == fired+2 && live[14][1] == 16); /* keeps firing at arc_every while button 2 stays down */
        g_test_key = 0; Run(.1f);
        HfProjectileSettings* shell = (HfProjectileSettings*)ShotRow((uint32_t)Get("siege155")->id);
        double point[3], vel[3], error = 1e6;
        for (int k=0;k<3;k++) { point[k]=launch[k]; vel[k]=velocity_dir[k]*shell->velocity; }
        for (double time=0;time<shell->lifetime;time+=.001)
        {
            for (int k=0;k<3;k++) point[k]+=vel[k]*.001;
            point[2]-=.5*9.81*shell->gravity*.001*.001; vel[2]-=9.81*shell->gravity*.001;
            error=fmin(error,hypot(hypot(point[0]-reticle[0],point[1]-reticle[1]),point[2]-reticle[2]));
        }
        CHECK(error < .04);
        int before_menu=complaints; menu.presenter=1; g_test_key=1; Shoot(14); Run(1.6f); CHECK(complaints==before_menu+1); complaints--; CHECK(falls==fired+2 && TrackOf(14)->rounds==16); menu.presenter=0;
        /* overhead check: blocks mid-flight beyond 12m, but lets the last 8% (target itself) pass */
        mid_arc_hit=1; Run(.05f); CHECK(falls==fired+3 && velocity_dir[2]<.5f && live[14][1]==15);
        mid_arc_hit=0; tail_arc_hit=1; g_test_key=0; Run(.05f); g_test_key=1; Shoot(14); Run(1.6f); CHECK(falls==fired+4 && velocity_dir[2]>.9f && live[14][1]==14);
        tail_arc_hit=0; ceiling_hit=1; Run(1.6f); CHECK(falls==fired+5 && velocity_dir[2]<.5f && live[14][1]==13);
        g_test_key=0; ceiling_hit=0; Run(1.3f); /* let arc_every cool before testing joiner */
        /* joiner sends MSG_ARC to host, host validates and replies ACK; without host answer, own shots pass */
        role = HF_SESSION_JOINER; sends = 0; fired = falls;
        g_test_key = 2; Shoot(14); Run(.08f);
        CHECK(falls == fired && sent_to == HF_TO_HOST && sent_n == sizeof(ArcMsg) && live[14][1] == 13);
        role = HF_SESSION_HOST;
        { uint8_t keep[128]; memcpy(keep, sent, sent_n); uint32_t kn = sent_n;
          ArcMsg bad_m; memcpy(&bad_m, keep, sizeof bad_m);
          bad_m.start[0] = NAN; memcpy(sent, &bad_m, sizeof bad_m); Deliver(); CHECK(falls == fired);
          memcpy(&bad_m, keep, sizeof bad_m); bad_m.dir[0] = 2; bad_m.dir[1] = 0; bad_m.dir[2] = 0; memcpy(sent, &bad_m, sizeof bad_m); Deliver(); CHECK(falls == fired);
          memcpy(&bad_m, keep, sizeof bad_m); bad_m.type = 9; memcpy(sent, &bad_m, sizeof bad_m); Deliver(); CHECK(falls == fired);
          memcpy(&bad_m, keep, sizeof bad_m); poses[13][12] = 200; memcpy(places[13], poses[13] + 12, 12); memcpy(sent, &bad_m, sizeof bad_m); Deliver(); CHECK(falls == fired);
          poses[13][12] = 20; memcpy(places[13], poses[13] + 12, 12); memcpy(sent, keep, kn); sent_n = kn; Deliver(); CHECK(falls == fired+1 && sent_n == sizeof(ArcMsg));
        }
        role = HF_SESSION_JOINER; Deliver(); CHECK(live[14][1] == 12);
        Run(1.6f); CHECK(!TrackOf(14)->arc_no_host && sent_to == HF_TO_HOST && sent_n == sizeof(ArcMsg)); /* repeat request sent */
        { int before_nh = complaints; Run(0.8f); CHECK(TrackOf(14)->arc_no_host == 1 && complaints == before_nh + 1); complaints--; } /* host never answered: fall back */
        native = left_n; Shoot(14); CHECK(left_n == native + 1); /* own shot not held back */
        g_test_key = 0; role = HF_SESSION_SOLO; Run(0.1f);
        /* H: four shells out of the muzzle, one after the other, high up, each paid from the magazine and with a flash and a sound */
        fired = falls; int noise = sounds_played, box = live[14][1];
        CHECK(Sees("[H]"));
        dead_weapon = 14; Run(.01f);
        CHECK(!Sees("[H]") && Aboard(MOD, 13));
        g_test_key = 1; CHECK(!BeamCharging(MOD, TrackOf(14))); g_test_key = 0;
        Press('H'); CHECK(!TrackOf(14)->barrage_left && live[14][1] == box && falls == fired);
        dead_weapon = 0; Run(.05f); CHECK(Sees("[H]"));
        Press('H'); Run(.5f); CHECK(falls == fired + 1 && live[14][1] == box - 1 && sounds_played == noise + 1);
        Run(3); CHECK(falls == fired + 4 && live[14][1] == box - 4 && TrackOf(14)->barrage_left == 0 && sounds_played == noise + 4 && velocity_dir[2] > .7f);
        { float at[3], way[3]; CHECK(GunMuzzle(MOD, TrackOf(14), at, way) && hypotf(hypotf(launch[0] - at[0], launch[1] - at[1]), launch[2] - at[2]) < 1); }
        Press('H'); Run(4); CHECK(falls == fired + 4); /* not again so soon */
        Run(25); live[14][1] = 2; Run(.1f); Press('H'); Run(4); CHECK(falls == fired + 6 && live[14][1] == 0); /* it stops when they are gone */
        Run(25); live[14][1] = 10; ceiling_hit = 1; Run(.1f); Press('H'); Run(4); CHECK(falls == fired + 6 && live[14][1] == 10); ceiling_hit = 0; /* no way there: nothing leaves, nothing is paid */
        Run(25); role = HF_SESSION_JOINER; sends = 0; Press('H'); Run(.1f);
        for (int k = 0; k < 5; k++) { uint8_t keep[128]; uint32_t kn = sent_n; memcpy(keep, sent, sent_n); uint32_t magic; memcpy(&magic, keep, 4); if (magic == MSG_ARC) break; (void)kn; }
        Run(3); CHECK(falls == fired + 6 && live[14][1] == 6 && sends >= 8);
        { const Track* g = TrackOf(14); ArcMsg m = {MSG_ARC, g->network, (uint32_t)Get("siege155")->id, 7 | ARC_BARRAGE, {20, 0, 7}, {0, 0.6f, 0.8f}, 0}; role = HF_SESSION_HOST;
          memcpy(sent, &m, sizeof m); sent_n = sizeof m; Deliver(); CHECK(falls == fired + 7);
          m.type = 9999; memcpy(sent, &m, sizeof m); sent_n = sizeof m; Deliver(); CHECK(falls == fired + 7); complaints -= 0; }
        role = HF_SESSION_SOLO; Run(.1f);
        GunCast=real_cast;
        poses[1][12] = 23.5f; Run(0.1f); CHECK(!Aboard(MOD, 13)); Press('T'); Run(2); CHECK(!TrackOf(13)->dug); /* got out: it stands up, and T does nothing */
        Remove(13); Remove(14); Run(0.5f);
        guns->edits[guns->edits_n].name = "ProjectileWeapon.fire_node"; strcpy(guns->edits[guns->edits_n++].joint, "muzzle2"); /* as look.txt has it, once packed */
        Put(20, tank->entity, 40, 0, 0); Put(21, guns->entity, 40, 0, 2); mounted[20][0] = 21; Run(1);
        poses[1][12] = 40; poses[1][14] = 1; Run(0.1f); CHECK(Aboard(MOD, 20));
        /* the broadside: the fortress's own shells, in turn from both barrels, side by side */
        live[21][0] = 20; live[21][1] = 10; Run(.1f);
        { HfProjectileSettings* row = (HfProjectileSettings*)ShotRow((uint32_t)Get("salvo_shell")->id); CHECK(row->drag == 0); row->velocity = 200; row->gravity = 1; row->lifetime = 10; row->lifetime_variance = 0; }
        { const int before = falls; const int was = TrackOf(21)->side; Press('H'); Run(.1f); const float first = velocity_dir[0]; Run(.3f); CHECK(TrackOf(21)->side != was);
          Run(3); CHECK(falls == before + 6 && live[21][1] == 4 && velocity_dir[0] > first + .1f && TrackOf(21)->barrage_left == 0); }
        /* its two barrels: the game's shell from one side, ours from the other, and then the other way round */
        TrackOf(21)->side = 0; const int shells = falls; TestJoint(1021, 1)->pose[0] = 1; Run(0.05f); const float side = LocalPose(1021, 1)[9];
        Shoot(21); Run(0.05f); CHECK(falls == shells + 1); Run(0.6f); CHECK(fabsf(fabsf(LocalPose(1021, 1)[9] - side) - 2 * guns->twin) < 0.01f && TrackOf(21)->side == 1);
        guns->edits_n--;
        Remove(20); Remove(21); poses[1][12] = 0; poses[1][14] = 5; Run(0.5f);
    }
    {
        HfWeaponEvent mine = {{sizeof mine, HF_ON_WEAPON}, .entity = 0, .avatar = 1, .resource = 0};
        listeners[HF_ON_WEAPON](MOD, &mine.info, NULL);
    }

    /* the jump mech: its arms find it, 1 and 2 swap them, Space jumps, and only for who sits in it */
    Mission();
    Item *jump = Get("jump_mech"), *left = Get("jump_left"), *right = Get("jump_right");
    Put(10, jump->entity, 3, 0, 5); Put(11, left->entity, 3, 0, 7); Put(12, right->entity, 3, 0, 7);
    mounted[10][0] = 11; mounted[10][1] = 12; live[11][1] = live[12][1] = 900;
    Run(0.6f);
    CHECK(TrackOf(11)->carrier == 10 && TrackOf(12)->carrier == 10);
    Press('1'); Press(0x20); CHECK(TrackOf(11)->picked == 0 && Speed(10)[2] == 0 && !Sees("AUTOCANNON"));
    poses[1][12] = 3; poses[1][14] = 6; /* seated: the body is at the seat, and the record stays empty */
    Run(0.1f); CHECK(Sees("[1] AUTOCANNON") && Sees("[2] ROTARY CANNON") && Sees("JUMP JETS"));
    check_panel = 1;
    CHECK(Sees("[1]") && Sees("[2]") && Sees("JUMP JETS"));
    check_panel = 0;
    dead_weapon = 11; Run(.01f); /* still in the mount, with a valid unit */
    CHECK(!Sees("[1]") && Sees("[2]") && Sees("JUMP JETS"));
    Press('1'); CHECK(TrackOf(11)->picked == 0);
    dead_weapon = 0; mounted[10][1] = 0xFFFFFFFF; Run(.01f);
    CHECK(Sees("[1]") && !Sees("[2]"));
    Press('2'); CHECK(TrackOf(12)->picked == 0);
    mounted[10][1] = 12; Run(.05f);
    CHECK(Sees("[2]"));
    memset(descriptor[12] + 12, 0, 4); Run(.01f); /* mount and entity remain, unit gone */
    CHECK(Sees("[1]") && !Sees("[2]"));
    memcpy(descriptor[12] + 12, &(uint32_t){1012}, 4); Run(.3f);
    CHECK(Sees("[1]") && Sees("[2]"));
    CHECK(proj_rec(descriptor[11]) == &base_proj && proj_rec(descriptor[12]) == &base_proj && proj_rec(NULL) == NULL);
    int effects = flames_seen;
    Shoot(11); Run(0.1f); CHECK(flames_seen == effects && flames_on == 0 && live[11][1] == 0 && TrackOf(11)->parked == 890); /* picked 2 effects stay off on swap 1; paced parks rounds for 0.4 s */
    Press('1'); CHECK(TrackOf(11)->picked == 1 && TrackOf(12)->picked == 0 && Sees("FLAMETHROWER") && flames_seen == effects && flames_on == 0);
    {
        HfProjectileWeapon* r = proj_rec(descriptor[11]);
        CHECK(r != NULL && r != &base_proj && r->fire_loop_start_audio_event == 1881104745u && r->fire_loop_stop_audio_event == 548193405u);
        CHECK(r->fire_single_audio_event == 0 && r->muzzle_flash == 0 && r->casing_effect == 0 && r->casing_audio_event == 0 && r->casing_impact_type == 0 && r->shockwave_type == 0 && r->use_faint_shockwave == 0);
        CHECK(base_proj.fire_single_audio_event == 11 && base_proj.muzzle_flash == 0x1111 && base_proj.use_faint_shockwave == 1);
        null_proj_desc = descriptor[11]; Run(0.05f);
        r = proj_rec(descriptor[11]);
        CHECK(r == NULL); /* where the game has no record, none is made up */
        null_proj_desc = NULL;
    }
    ShotCast real_cast = GunCast; GunCast = TraceShot;
    Run(1.3f); CHECK(live[11][1] == 890); /* paced autocannon interval ends and restores 890 */
    left_n = 0; Shoot(11); Run(0.05f);
    CHECK(left_n == 1 && left_type == Get("flame")->id && live[11][1] == 0 && TrackOf(11)->parked == 887 && flames_seen == effects + 2 && flames_on == 2); /* paced 0.17 s parks 887 until interval ends */
    ahead_block = 1; Run(0.05f); CHECK(flames_on == 1); /* ahead 15 blocked stops the far flame only */
    Run(0.15f); CHECK(live[11][1] == 887); /* paced flamethrower interval ends and restores 887 */
    ahead_block = 0; GunCast = real_cast;
    menu.presenter = 3; Press('1'); CHECK(TrackOf(11)->picked == 1); menu.presenter = 0;
    TestJoint(1012, 1)->pose[4] = 1;
    Press('2'); Run(.05f); CHECK(TrackOf(12)->picked == 1 && fabsf(LocalPose(1012, 1)[10] - TrackOf(12)->fire_rest[1] - 0.5f) < .001f);
    {
        HfProjectileWeapon* rr = proj_rec(descriptor[12]);
        CHECK(rr != NULL && rr != &base_proj && rr->projectile == 9 && rr->fire_loop_start_audio_event == 101 && rr->fire_loop_stop_audio_event == 102 && rr->fire_single_audio_event == 103 && rr->muzzle_flash == 0xA1B2C3D4ull && rr->casing_effect == 0x55667788ull && rr->casing_audio_event == 104 && rr->casing_impact_type == 105 && rr->shockwave_type == 106 && rr->use_faint_shockwave == 0);
        CHECK(base_proj.fire_single_audio_event == 11 && base_proj.use_faint_shockwave == 1);
    }
    Shoot(11); Run(0.05f); CHECK(flames_on == 2);
    Press(0x31); CHECK(TrackOf(11)->picked == 2 && flames_on == 0 && proj_rec(descriptor[11]) == &base_proj); Press(0x31); CHECK(TrackOf(11)->picked == 2); /* one change at a time */
    int jump_sound = sounds_played;
    g_test_key = 0x20; Run(1.0f); CHECK(sounds_played == jump_sound + 1); CHECK(Speed(10)[2] > 5.4f && Speed(10)[2] < 7.1f && motions[10][0x0D] == 1); Run(3.0f); CHECK(TrackOf(10)->fuel < 0.1f && !TrackOf(10)->flying);
    g_test_key = 0; Speed(10)[2] = -10; Run(2.0f); CHECK(TrackOf(10)->fuel < 0.1f); motions[10][0x0D] = 0; Run(17.0f); CHECK(sounds_played == jump_sound + 2); CHECK(TrackOf(10)->fuel == 2.0f); /* the jets fill on the ground only */
    Shoot(20); CHECK(left_type == own_type); /* a gun of the game's */

    /* the howitzer holds its mech still */
    Put(13, Get("howitzer_mech")->entity, 20, 0, 5); Put(14, Get("howitzer_gun")->entity, 20, 0, 6); mounted[13][0] = 14; live[14][1] = 18; Run(1.0f);
    Shoot(14); Speed(13)[0] = 2; Run(0.1f); CHECK(Speed(13)[0] == 0 && live[14][1] == 17); Speed(13)[0] = 2; Run(1.0f); CHECK(Speed(13)[0] == 0); Run(1.0f); Speed(13)[0] = 2; Run(0.1f); CHECK(Speed(13)[0] == 2);

    /* the fortress: three seats set in the data, looked at in the world, moved when the game has them elsewhere, and safe from their own tank */
    {
        Item *tank = Get("fortress"), *gun[3] = {Get("fortress_left"), Get("fortress_right"), Get("fortress_rear")}, *cannon = Get("fortress_guns");
        const double node = (double)(uint32_t)(Hash("attach") >> 32);
        CHECK(SetTo(tank->entity, (HfField)HF_FIELD(Mount, slot2_attach_node)) == node && SetTo(tank->entity, (HfField)HF_FIELD(Mount, slot4_attach_node)) == node && SetTo(tank->entity, (HfField)HF_FIELD(Mount, slot0_attach_node)) == -12345);
        Put(20, tank->entity, 40, 0, 0); Put(21, cannon->entity, 40, 0, 2);
        const float turned[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 40, 0, 0, 1}; memcpy(poses[20], turned, 64); /* the tank looks along -x */
        for (uint32_t i = 0; i < 3; i++) { Put(22 + i, gun[i]->entity, 40, 0, 1); mounted[20][2 + i] = 22 + i; rides_on[22 + i] = 20; }
        mounted[20][0] = 21; placed = 0; Run(3);
        CHECK(placed >= 3 && TrackOf(21)->seated == -1);
        for (uint32_t i = 0; i < 3; i++) CHECK(TrackOf(22 + i)->carrier == 20 && TrackOf(22 + i)->seated == 1);
        CHECK(fabsf(poses[22][12] - 41.46f) < 0.01f && fabsf(poses[22][13] + 1.76f) < 0.01f && fabsf(poses[22][14] - 2.36f) < 0.01f && poses[22][5] < -0.99f); /* left of the tank, facing left */
        CHECK(poses[24][4] > 0.99f && fabsf(poses[24][12] - 45.25f) < 0.01f); /* behind, facing back */
        CHECK(!Harms(22, 5020, 0x7FFF) && !Harms(22, 5021, 0x7FFF) && !Harms(20, 0x7FFF, 5023) && Harms(22, 5030, 0x7FFF) && Harms(22, 0x7FFF, 0x7FFF) && Harms(1, 5020, 0x7FFF) && Hit(22, -1, 0) == -1);
        /* crewed seat uses +0x3C only (never proximity), and Aboard works even though carrier != 0 */
        poses[1][12] = poses[22][12]; poses[1][13] = poses[22][13]; poses[1][14] = poses[22][14]; Run(0.1f); CHECK(!Aboard(MOD, 22));
        *(uint32_t*)(motions[1] + 0x3C) = 22; Run(0.1f); CHECK(Aboard(MOD, 22) && !Aboard(MOD, 20));
        *(uint32_t*)(motions[1] + 0x3C) = 0xFFFFFFFF; Run(0.1f); CHECK(!Aboard(MOD, 22));
        /* a seat is corrected each frame even if the game keeps moving it; a missing joint is reported once */
        int was = complaints, shush = quiet; quiet = 1;
        Remove(24); Run(0.5f); stuck = 1; placed = 0; Put(24, gun[2]->entity, 40, 0, 1); Run(6); CHECK(placed > 4 && TrackOf(24)->seated == 1 && complaints == was);
        Remove(24); Run(0.5f); stuck = 0; no_node = 1; placed = 0; Put(24, gun[2]->entity, 40, 0, 1); Run(6); CHECK(TrackOf(24)->seated == -1 && complaints == was + 3); /* one line for each of the three guns */
        complaints = was; quiet = shush; no_node = 0;
        for (uint32_t e = 20; e < 25; e++) Remove(e);
        Run(0.5f); CHECK(TrackOf(20) == NULL && TrackOf(22) == NULL);
    }

    *(uint32_t*)(motions[1] + 0x3C) = 13; Run(.2f);
    int dig_sound = sounds_played;
    Press('T'); Run(2); CHECK(TrackOf(13)->dug && sounds_played == dig_sound + 1);
    Press('T'); Run(2); CHECK(!TrackOf(13)->dug && sounds_played == dig_sound + 1);
    /* A seat chooses the shell even when another machine simulates the gun. */
    Put(26, Get("siege_gun")->entity, 0, 0, 5); live[26][1] = 15; Run(.4f);
    Press('T'); CHECK(TrackOf(26)->picked == 0);
    *(uint32_t*)(motions[1] + 0x3C) = 26; Run(.2f); Press('T');
    CHECK(Sees("[T] ARMOR PIERCING")); Shoot(26); Run(.1f);
    CHECK(left_type == Get("ap155")->id && live[26][1] == 13);
    others = 26; Run(1.2f); Press('T'); CHECK(TrackOf(26)->picked == 0); others = ROOM;
    Remove(26); Run(.4f);

    Put(26, Get("ac_nest")->entity, 0, 0, 5); live[26][1] = 240; Run(.4f);
    for (int k = 0; k < 16; k++) Shoot(26);
    Run(.1f); Shoot(26); CHECK(left_type == Get("hot_ac30")->id);
    int sounded = sounds_played;
    for (int k = 0; k < 15; k++) Shoot(26);
    Run(.1f); CHECK(TrackOf(26)->heat_lock > 0 && live[26][1] == 0 && sounds_played == sounded + 1);
    Run(5.2f); CHECK(live[26][1] == 208 && sounds_played == sounded + 1);
    Remove(26); Run(.4f);

    Put(26, Get("mortar380")->entity, 0, 0, 5); live[26][1] = 12; enemy = 27; Put(27, 0x1234, 0, 40, 5);
    int shells = falls, mortar_sound = sounds_played;
    Run(.6f); CHECK(falls == shells);
    pair_found = 1; Run(2); CHECK(falls == shells + 3 && velocity_dir[2] > .7f); Run(3); CHECK(falls == shells + 6 && TrackOf(26)->barrage_left == 0 && sounds_played == mortar_sound + 6 && live[26][1] == 6);
    Run(30); CHECK(falls == shells + 6);
    role = HF_SESSION_JOINER; Run(12); CHECK(falls == shells + 6);
    role = HF_SESSION_HOST; Run(12); CHECK(falls == shells + 12 && live[26][1] == 0); Run(50); CHECK(falls == shells + 12);
    role = HF_SESSION_SOLO; enemy = 0; pair_found = 0; Remove(26); Remove(27); Run(.4f);

    Put(26, Get("ammo_hauler")->entity, 0, 0, 5); Run(.4f);
    Press('T'); CHECK(!TrackOf(26)->digs);
    memcpy(bags[1] + 0x0C, &(uint32_t){26}, 4); Run(.4f);
    CHECK(Hit(1, 100, 1) == 100 && fabs(sprint - .78) < .01);
    Press('T'); Run(1.8f); CHECK(Hit(1, 100, 1) == 75 && sprint == .5);
    memset(bags[1], 0xFF, 0x30); Run(.1f); CHECK(TrackOf(26)->dig == 0 && !TrackOf(26)->digs); Run(.3f); CHECK(Hit(1, 100, 1) == 100 && sprint == 1);
    Remove(26); Run(.4f);

    /* guns in hand: V, the price of a special round, and small magazines */
    *(uint32_t*)(motions[1] + 0x3C) = 0xFFFFFFFF;
    Item *belt = Get("belt_rifle"), *cannon = Get("hand_cannon");
    Put(15, belt->entity, 0, 0, 6); live[15][1] = 150; Put(16, cannon->entity, 0, 0, 6); live[16][0] = 9; live[16][1] = 15;
    Run(0.5f); CHECK(live[16][0] == 6 && live[16][1] == 4);
    Press('T'); CHECK(TrackOf(15)->picked == 0); Hold(15, belt->entity); Run(0.1f); Press('T'); CHECK(TrackOf(15)->picked == 1 && Sees("[T] ARMOR PIERCING"));
    Run(1.6f); Shoot(15); Run(0.05f); CHECK(left_type == Get("belt_ap")->id && live[15][1] == 147);
    live[15][1] = 2; Run(0.2f); Shoot(15); Run(0.05f); CHECK(live[15][1] == 0);

    /* the laser sets fire where it rests, once it is half built up */
    Put(26, Get("heavy_laser")->entity, 0, 0, 6); enemy = 27; Put(27, 0x1234, 0, 40, 6); booms_n = 0; Run(0.5f);
    Hold(26, Get("heavy_laser")->entity); Run(0.1f);
    g_test_key = 1; heat_live[26].value = 0.25f; Run(1.5f);
    HfDamagePreEvent beam_hit = {.damage = {.dealer=5026,.target=27,.amount=100,.kind=3}};
    GuardDamage(MOD,&beam_hit); CHECK(beam_hit.damage.amount >= 124 && beam_hit.damage.amount <= 127);
    /* only beam kind==3 and dealer==gun->network count: not blast, not DoT, not another gun or body */
    beam_hit = (HfDamagePreEvent){.damage = {.dealer=5026,.target=27,.amount=100,.kind=4}}; GuardDamage(MOD,&beam_hit); CHECK(beam_hit.damage.amount == 100);
    beam_hit = (HfDamagePreEvent){.damage = {.dealer=5026,.target=27,.amount=100,.kind=2}}; GuardDamage(MOD,&beam_hit); CHECK(beam_hit.damage.amount == 100);
    beam_hit = (HfDamagePreEvent){.damage = {.dealer=5001,.target=27,.amount=100,.kind=3}}; GuardDamage(MOD,&beam_hit); CHECK(beam_hit.damage.amount == 100);
    /* joiner beam state syncs to host (even while host holds another weapon) and uphill burst normalizes horizontal dir */
    role = HF_SESSION_JOINER; sends = 0;
    poses[26][4] = 0.0f; poses[26][5] = 0.05f; poses[26][6] = 0.9987f;
    Run(0.2f); CHECK(sends >= 1 && sent_to == HF_TO_ALL && sent_n == sizeof(BeamMsg));
    { uint8_t keep[128]; uint32_t kn = sent_n; memcpy(keep, sent, kn);
      role = HF_SESSION_HOST; others = 26; Hold(15, belt->entity); g_test_key = 0; Run(0.3f); CHECK(TrackOf(26)->mine == 0);
      memcpy(sent, keep, kn); sent_n = kn; Deliver();
    }
    beam_hit = (HfDamagePreEvent){.damage = {.dealer=5026,.target=27,.amount=100,.kind=3}};
    GuardDamage(MOD,&beam_hit); CHECK(beam_hit.damage.amount >= 126 && beam_hit.damage.amount <= 133);
    role = HF_SESSION_JOINER; others = ROOM; Hold(26, Get("heavy_laser")->entity); g_test_key = 0; Run(0.05f);
    role = HF_SESSION_HOST; others = 26; Run(0.05f); Hold(15, belt->entity); Deliver();
    beam_hit = (HfDamagePreEvent){.damage = {.dealer=5026,.target=27,.amount=100,.kind=3}};
    GuardDamage(MOD,&beam_hit); CHECK(beam_hit.damage.amount == 100);
    /* at the top it only locks; before that the ground burns where the beam ends, by way of the host for who joined */
    ShotCast rays = GunCast; GunCast = TraceShot; ahead_block = 0; beam_end = 1;
    others = ROOM; Hold(26, Get("heavy_laser")->entity); role = HF_SESSION_JOINER; g_test_key = 1;
    { uint8_t pkt[128] = {0}; uint32_t pn = 0;
      for (int s = 0; s < 120 && !heat_live[26].locked; s++)
      { Run(1.0f/60.0f); if (sent_to == HF_TO_HOST && sent_n == sizeof(StrikeMsg)) { memcpy(pkt, sent, sent_n); pn = sent_n; } }
      CHECK(heat_live[26].locked && pn == sizeof(StrikeMsg));
      role = HF_SESSION_HOST; memcpy(sent, pkt, pn); sent_n = pn; Deliver(); Run(0.2f); CHECK(booms_n == 1);
    }
    GunCast = rays; beam_end = 0;
    role = HF_SESSION_SOLO;
    {
        HfPlayerEvent down = {{sizeof down, HF_ON_PLAYER_DOWN}, .local = 1, .entity = 1};
        listeners[HF_ON_PLAYER_DOWN](MOD, &down.info, NULL);
        CHECK(g_body == 0 && g_held == 0 && g_held_type == 0);
        Put(1, HELLDIVER, 0, 0, 5); Hold(26, Get("heavy_laser")->entity);
    }
    g_test_key = 0; Run(3.1f); CHECK(!heat_live[26].locked);
    Hold(15, belt->entity); enemy = 0; Remove(26); Remove(27); Run(0.4f);

    Item* gat = Get("gatling_ac");
    Put(26,gat->entity,0,0,5); Hold(26,gat->entity); Run(.4f); Press('T'); Run(.4f); Speed(1)[0] = 2; Run(.05f);
    CHECK(TrackOf(26)->dug && Speed(1)[0] == 0 && ((HfWeaponData*)held_row(descriptor[26]))->horizontal_spread == .2f);
    motions[1][0x0D] = 1; Run(.05f); CHECK(!TrackOf(26)->dug && held_row(descriptor[26]) == &base_hand);
    motions[1][0x0D] = 0; Press('T'); Run(.4f); Hold(15,belt->entity); Run(.1f); CHECK(!TrackOf(26)->dug);
    Remove(26); Run(.4f); Put(26,Get("tank_cannon")->entity,0,0,5); Hold(26,Get("tank_cannon")->entity); Run(.4f);
    CHECK(((HfWeaponData*)held_row(descriptor[26]))->recoil_multiplier_vertical == .4f); Hold(15,belt->entity); Run(.1f);
    CHECK(held_row(descriptor[26]) == &base_hand); Remove(26); Run(.4f);

    /* the shield wall: the game's own cover stands the game's cover and two ammo boxes around a relay (no boxes of ours), hands out ammo, all gone with it */
    boxes = gone = refills = 0; packages = HF_PACKAGE_LOADING;
    Put(17, Get("shield_wall")->entity, 0, 2, 5); Run(3); CHECK(boxes == 0); packages = HF_PACKAGE_RESIDENT;
    for (int i = 0; i < 30; i++) { ((float*)poses[17])[14] -= 0.1f; Run(0.1f); } CHECK(boxes == 0); ((float*)poses[17])[14] += 3.0f; /* still coming down: nothing goes up */
    Run(1.5f); CHECK(boxes == 3 && TrackOf(17)->looks_up == 3);
    Run(30); CHECK(refills == 1); memcpy(places[1], (float[3]){50, 0, 5}, 12); Run(30); CHECK(refills == 1); memcpy(places[1], (float[3]){0, 0, 5}, 12); Run(200); CHECK(refills == 6);
    TrackOf(17)->fed = 0; Hold(700, 0x700); heatsinks = 3; Run(30); CHECK(refills > 6 && TrackOf(17)->fed == 0); heatsinks = 2; Run(30); CHECK(heatsinks == 3 && TrackOf(17)->fed == 1); Hold(15, belt->entity); /* full costs nothing, also without magazines */
    Remove(17); Run(0.5f); CHECK(gone == 3 && TrackOf(17) == NULL);

    /* strikes: the lance's line lies straight ahead of the throw, and the final protocol warns first */
    booms_n = 0; Throw("spinal_call", 0, 40); Run(0.1f); CHECK(Sees("SPINAL LANCE")); Run(10);
    CHECK(Booms("spinal_blast") == 50 && booms_n == 70);
    float low = 1e9f, high = -1e9f; for (int i = 0; i < booms_n; i++) { low = fminf(low, booms[i].at[1]); high = fmaxf(high, booms[i].at[1]); CHECK(fabsf(booms[i].at[0]) < 3.0f); }
    CHECK(high - low > 149 && high - low < 151);
    booms_n = 0; waits = 30; Throw("final_call", 0, 90); Run(19.5f); CHECK(booms_n == 0); Run(8); CHECK(Booms("final_blast") == 1 && booms_n == 24);
    /* the host dies in the middle of it: the rest comes once they are back, all of it; without them it ends */
    booms_n = 0; Throw("spinal_call", 0, 40); Run(4.5f); { int then = booms_n; CHECK(then > 0 && then < 70); Remove(1); Run(20); CHECK(booms_n == then); Put(1, HELLDIVER, 0, 0, 5); Hold(15, belt->entity); Run(10); CHECK(booms_n == 70 && Booms("spinal_blast") == 50); }
    booms_n = burns = 0; enemy = 30; Put(30, 0x1234, 0, 120, 5); Throw("siege_burner_call", 0, 90); Run(40); CHECK(Booms("burner_blast") == 1 && Booms("burner_fire") == 36 && burns == 20);

    /* a bomb that sticks rides on what it hit; bomblets scatter and start nothing new */
    booms_n = 0; HfExplosionEvent tap = {{sizeof tap, HF_ON_EXPLOSION}, .type = (uint32_t)Get("sticky_tap")->id, .creditor = 77, .position = {0, 119, 5}};
    listeners[HF_ON_EXPLOSION](MOD, &tap.info, NULL); Run(3); poses[30][12] = 25; Run(4); CHECK(booms_n == 1 && fabsf(booms[0].at[0] - 25) < 0.01f && fabsf(booms[0].at[1] - 119) < 0.01f);
    booms_n = 0; tap.creditor = 78; listeners[HF_ON_EXPLOSION](MOD, &tap.info, NULL); Run(7); CHECK(booms_n == 0); /* a friend's: their machine does it */
    tap.creditor = 77; tap.type = (uint32_t)Get("crack_blast")->id; listeners[HF_ON_EXPLOSION](MOD, &tap.info, NULL); Run(3); CHECK(booms_n == 12 && Booms("bomblet_blast") == 12);

    /* the plates: less damage, slower; a hit that kills still does, and the others get theirs whole */
    CHECK(Hit(1, 100, 1) == 100);
    Put(18, Get("siege_plates")->entity, 0, 0, 6); { uint32_t e = 18; memcpy(bags[1] + 0x0C, &e, 4); } Run(0.5f);
    { Item* plates = (Item*)Get("siege_plates"); const int pieces = plates->pieces_n; CHECK(pieces == 46 && Hit(1, 100, 1) == 100); plates->pieces_n = 0; /* folded it protects nothing. As a plain pack: */
    Run(0.5f); CHECK(Hit(1, 100, 1) == 67 && Hit(1, -1, 1) == -1 && Hit(2, 100, 1) == 100 && fabs(sprint - 0.88) < 0.01);
    booster_on = (uint32_t)Get("heavy_crew")->id; Run(0.5f); CHECK(Hit(1, 100, 4) >= 33 && Hit(1, 100, 4) <= 34 && fabs(recoil - 0.65) < 0.01); plates->pieces_n = pieces; }
    memset(bags[1], 0xFF, 0x30); booster_on = 0; Run(0.5f); CHECK(Hit(1, 100, 4) == 100 && sprint == 1.0);

    /* a model that is worn: a turn, a place and a size on its node, put on again when the game changes the unit */
    {
        Item* it = Get("shield_wall"); const Item kept = *it; Gear* gear = &g_gear[1]; char package[96]; strcpy(package, gear->package); strcpy(gear->package, "p");
        it->solids_n = 0; it->looks_n = 1; it->looks[0] = (Look){.unit = "m", .node = "-", .at = {1, 0, 3}, .yaw = 90, .scale = 2};
        boxes = gone = 0; Put(40, it->entity, 90, 0, 0); Run(1);
        CHECK(boxes == 1 && TrackOf(40)->dressed == 1);
        CHECK(fabsf(worn_pose[1] - 1) < 0.001f && fabsf(worn_pose[3] + 1) < 0.001f && worn_pose[8] == 1 && worn_pose[9] == 1 && worn_pose[10] == 0 && worn_pose[11] == 3 && worn_pose[12] == 2 && worn_pose[14] == 2);
        TrackOf(40)->wears_unit = 7; Run(0.1f); CHECK(boxes == 2 && gone == 1 && TrackOf(40)->looks_up == 1);
        /* the game gives its number to other gear before the next look */
        const Item* belt = Get("belt_rifle");
        Remove(40); Put(40, belt->entity, 90, 0, 0); CHECK(gone == 2 && TrackOf(40)->item == belt && TrackOf(40)->units_n == 0);
        Remove(40); Run(0.5f);
        /* a joint sunk underground, for an effect that hangs on it */
        strcpy(it->sinks, "drum"); Put(40, it->entity, 90, 0, 0); Run(1);
        CHECK(TestJoint(1040, 1)->pose[11] == -1000);
        Remove(40); Run(0.5f); *it = kept; strcpy(gear->package, package);
    }
    /* a friend's jump mech: its jets burn while it rises */
    others = 45; Put(46, Get("jump_mech")->entity, 90, 0, 5); Run(1); CHECK(!TrackOf(46)->mine && !TrackOf(46)->flying);
    for (int i = 0; i < 10; i++) { poses[46][14] += 0.8f; Run(0.1f); } CHECK(TrackOf(46)->flying);
    for (int i = 0; i < 10; i++) { poses[46][14] += 0.1f; Run(0.1f); } CHECK(!TrackOf(46)->flying);
    Remove(46); Run(0.5f); others = ROOM;
    State(HF_STATE_SHIP); CHECK(recoil == 1.0 && TrackOf(10) == NULL);

    /* a friend who joined: the strike is asked of the host, and another's arm shows what they picked */
    role = HF_SESSION_JOINER; others = 40; Mission(); booms_n = 0;
    Throw("spinal_call", 0, 40); Run(8); CHECK(booms_n == 0 && sent_to == HF_TO_HOST && sent_n == sizeof(StrikeMsg));
    role = HF_SESSION_HOST; Deliver(); Run(8); CHECK(booms_n == 70 && sent_to == HF_TO_ALL && sent_n == sizeof(WarnMsg));
    sent[4] ^= 1; sent_n = sizeof(StrikeMsg); { StrikeMsg s = {MSG_STRIKE, 12345, 0, {0, 0, 0}, 1, 0}; memcpy(sent, &s, sizeof s); } booms_n = 0; Deliver(); Run(8); CHECK(booms_n == 0);
    { StrikeMsg s = {MSG_STRIKE, KeyHash("tg.super-heavy-gear/spinal_run"), 0, {NAN, 0, 0}, 1, 0}; memcpy(sent, &s, sizeof s); } Deliver(); Run(8); CHECK(booms_n == 0);
    Put(41, left->entity, 0, 0, 5); Run(0.5f); { PickMsg k = {MSG_PICK, 5041, 2}; memcpy(sent, &k, sizeof k); sent_n = sizeof k; } Deliver(); CHECK(TrackOf(41)->picked == 2); cannot_tell = 1; Run(0.5f); CHECK(TrackOf(41)->mine == 0); cannot_tell = 0; left_n = 0; Shoot(41); Shoot(41); CHECK(left_n == 2 && left_type == Get("jump_bolt")->id);
    { PickMsg k = {MSG_PICK, 5041, 99}; memcpy(sent, &k, sizeof k); } Deliver(); CHECK(TrackOf(41)->picked == 2);
    sends = 0; Put(11, left->entity, 0, 0, 5); Put(10, jump->entity, 0, 0, 5); *(uint32_t*)(motions[1] + 0x3C) = 10; Run(0.5f); Press('1'); CHECK(sends >= 1 && sends <= 2 && sent_n == sizeof(PickMsg)); sends = 0; Run(21); CHECK(sends == 2 || sends == 3); /* told again every 10 s for who comes later */
    State(HF_STATE_SHIP); Run(1);

    CHECK(complaints <= 1); /* the message that made no sense may be one */
    /* suits hold their wearer's arms forward right after the game has animated them */
    CHECK(animate_hook != NULL);
    if (animate_hook != NULL) { const int before = animated; animate_hook(NULL, 0.016f); CHECK(animated == before + 1); }
    printf("%s: %d items, %u calls, %u rounds, %u blasts, %u kinds of damage, %d fields\n", bad ? "FAILED" : "works ok", g_item_count, n_call, n_shot, n_blast, n_hurt, fields);
    return bad != 0;
}
