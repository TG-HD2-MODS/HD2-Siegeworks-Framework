/* Siegeworks Framework: heavy gear from text files. Every mod with a gear.txt gets its weapons, vehicles, stratagems and strikes added
 * through HellForge, and what HellForge has no call for (arms that swap rounds, jump jets, bracing, timed strikes, bombs that
 * stick, solid walls, worn armor, extra seats) runs here. MAKING-GEAR.md explains the file. */
#ifndef WORKS_H
#define WORKS_H
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hellforge_mod.h"
#include "hellforge_content.h"

#define WORKS_BUILD 27
#define MAX_ITEMS 1024
#define MAX_EDITS 28
#define MAX_MOUNTS 6
#define MAX_STAGES 10
#define MAX_SWAPS 5
#define MAX_MOTIONS 20
#define MAX_BURNS 8
#define MAX_LOCKS 8
#define MAX_COPIES 192
#define MAX_LOOKS 4
#define MAX_SOLIDS 8
#define MAX_PIECES 64
#define MAX_FOLDS 3
#define MUZZLES 7
#define KEY_SIZE 40

typedef struct FieldName { const char* name; HfField field; size_t record; int count; } FieldName; /* record: its record's bytes */
typedef struct ConstName { const char* name; uint64_t value; } ConstName;
extern const FieldName kFields[]; extern const int kFieldCount;
extern const ConstName kNames[]; extern const int kNameCount;

typedef enum Kind { K_NONE, K_HURT, K_BLAST, K_ROUND, K_BEAM, K_FLIGHT, K_PART, K_GUN, K_CALL, K_BOOSTER, K_STRIKE } Kind;

struct Item;
typedef struct Ref { struct Item* item; uint64_t value; } Ref; /* another item of the file, or one of the game's ids. Both empty: none */

typedef enum EditOp { EDIT_SET, EDIT_SCALE, EDIT_TAKE } EditOp;
typedef struct Edit { EditOp op; HfField field; size_t record; const char* name; double number; Ref ref; char joint[64]; int written, refused; double last; } Edit; /* joint: a joint's name instead of a number */

typedef enum Shape { SHAPE_POINT, SHAPE_SCATTER, SHAPE_LINE, SHAPE_ACROSS, SHAPE_RING, SHAPE_COUNT } Shape;
typedef enum What { WHAT_BLAST, WHAT_SHELL, WHAT_BURN, WHAT_COUNT } What;
typedef struct Stage { float at, a, b, every; int count; Shape shape; What what; Ref ref; } Stage; /* seconds, metres */

typedef struct Swap { char name[32]; Ref round, sound_from; uint32_t sound[2]; int has_sounds, cost; float every, reach; } Swap; /* every: seconds between shots, cost: rounds a shot */
typedef struct Look { char unit[96], node[64]; float at[3], yaw, scale; char event[48], var[2][24]; float value[2]; int vars; } Look; /* event: what unfolds it, once it is up, with these variables of its state machine */
typedef enum MotionKind { SPINS, STEPS, TURNS, SWAYS, OPENS, KICKS, DIGS, COUNTS, JETS } MotionKind;
typedef struct Motion { MotionKind kind; char joint[64]; int axis, warned, unavailable; float amount, offset[3], out, back; } Motion;
typedef struct Joint
{
    int node, scaled_axes; float rest[4], at[3], scale[3];
    float value, start, travel, elapsed, speed, written;
} Joint;
typedef struct Copy { char to[64], from[64]; int mirror, warned; float scale, at[3]; } Copy; /* mirror: the axis it is mirrored along, or -1 */
/* a gun on a vehicle that aims and fires by itself. arc: radians to each side */
typedef struct Watch { char yaw[64], pitch[64], muzzle[64]; Ref round; float rate, range, arc; int ammo, driver, dug, worn, burst; float pause; struct { char joint[32]; float angle; } folds[MAX_FOLDS]; int folds_n; int mag; float dock; } Watch; /* worn: on a suit, only while it is closed */
#define RELOAD_JOINTS 8
#define RELOAD_KEYS 768
typedef struct ReloadKey { int joint; float at, m[12]; } ReloadKey; /* m: rows of [R|t], p' = R p + t, all zeros: hidden */
typedef struct Piece { char name[32]; int order, bone, on; float at, lasts; } Piece; /* a suit's: when it unfolds, the bone it moves with, 1 + the piece it hangs on (0: none), and times of its own (lasts 0: by order) */
typedef struct Aim { uint32_t unit, target; int ok, node[3], crewed, spent, loading; float rest[2][16], fold_rest[MAX_FOLDS][16]; int fold_node[MAX_FOLDS]; float angle[2], roll, arm[2], reload, body[3]; int loaded; int reload_node[RELOAD_JOINTS + 1]; float reload_rest[RELOAD_JOINTS + 1][15]; float at[3], speed[3], root[3], age, look, wait, out, quiet, settle, hot; } Aim; /* out: a worn gun, 0 put away to 1 up */
/* Burst numbers from WHEN_JUMP through WHEN_VENT travel between players. */
typedef enum When { WHEN_JETS, WHEN_FIRES, WHEN_HOT, WHEN_DUG, WHEN_ALWAYS, WHEN_JUMP, WHEN_SLAM, WHEN_DIG, WHEN_VOLLEY, WHEN_VENT, WHEN_CHARGING, WHEN_COUNT } When;
static inline int IsBurst(int when) { return when >= WHEN_JUMP && when <= WHEN_VENT; }
typedef struct Flame { uint64_t effect, sound_from; char joint[64]; When when; float ahead; int picked, warned, flash; } Flame; /* flash: the muzzle flash of sound_from in place of an effect.
 *  ahead: metres in front of the joint, where nothing solid is in between */
/* a gun that fires several of its rounds by itself, each at a point of its own. size: metres, or radians for marks. round: what it fires
 * in place of the loaded one, for a path the game's own round would not keep */
typedef enum Pattern { AT_SPOT, AT_WALK, AT_ACROSS, AT_RING, AT_MARKS, PATTERNS } Pattern;
typedef struct Barrage { int key; char name[32]; int shots, dug, high; Pattern pattern; float every, wait, size; Ref round; } Barrage; /* key -1: by itself */
typedef struct Heat { float shots, cool, lock; char name[32]; Ref strike, hot, burn; float from, harder; } Heat; /* strike: none, it only locks. burn: where a beam rests. Above `from` it fires `hot`, or a spray hurts `harder` times as much */
typedef struct Solid { float at[3], half[3], yaw; } Solid;
/* seat: a manned gun on a slot the game leaves empty, at a place of the vehicle's node (metres; turn: degrees, 0 faces its front). */
typedef struct Mounted { uint32_t slot; Ref ref; int seat; char node[64]; float at[3], turn; } Mounted;

typedef struct Item
{
    Kind kind;
    char key[KEY_SIZE], name[144];      /* name: the mod's id and the key, what HellForge knows it by */
    int line;
    Ref base;
    int has_row;                        /* a round: the game has its row, so it can be fired */
    float scale;                        /* a hurt's */
    char title[64], about[320], named[24], code[12];
    Ref hurt, hits, ends, looks_like, fires, sounds, flies, needs, runs, drops[8];
    Ref model;                          /* whose model a part has in place of its base's */
    Ref beams;                          /* the beam it fires in place of its base's */
    int own_row;
    uint64_t effect_from; char effect_to[80]; int lengthened; /* a beam's: the game's effect its row draws, and our longer copy of it (1: put in, -1: not found) */
    Ref aims_as;
    char beam_from[64];
    int drops_n;
    float radius[3];                    /* a blast: full, outer, shockwave. A beam: width, length */
    float flight[6];                    /* hold, orbit radius, orbit height, face target, burst, aim height */
    uint32_t reserve;
    float cooldown;
    int uses;
    uint32_t traits, category, beacon;
    uint64_t icon;                      /* a booster's. A call's: the stratagem of the game whose icon it has */
    uint64_t untag;                     /* tags of its base a part loses */
    Edit edits[MAX_EDITS]; int edits_n;
    Mounted mounts[MAX_MOUNTS]; int mounts_n;
    int crewed;                         /* a part of a vehicle with seats of ours */
    /* what runs here */
    float build_time, build_most, beam_lasts; Heat build; float arc_every, arc_speed; Ref arc_blank; int has_reach; Swap swaps[MAX_SWAPS]; float twin; int twin_turns; /* half the distance between a pair of barrels; 1: they take turns instead of both */
    int swaps_n, paced; int swap_key; float swap_time;
    float jump[4];                      /* up and forward speed (m/s), seconds of fuel, seconds to fill it */
    int clip, spare;                    /* the most rounds in its magazine and the most spare ones. -1: as many as the game gives it */
    float brace;                        /* seconds a shot of this arm holds its vehicle still */
    Look looks[MAX_LOOKS]; int looks_n, hide_base; /* models of ours it wears */
    char sinks[24]; /* a joint of its base sent far underground, with the effect that hangs on it */
    Motion motions[MAX_MOTIONS]; int motions_n, own_look, bare_slots, bare_logged, opens, unit_warned, nodes_logged, fire_logged, is_hot, cool[2], sprays; /* sprays: a flamethrower, whose stream is no projectile; cool: what it hurts when it is not hot */
    Ref look;                           /* own_look: the part of the file whose model it wears, or none for its own */
    float view[4];                      /* the driver's view: metres further back and up, how much wider, metres to the right. All 0: the game's */
    Watch watch; int watch_logged;
    char reload_joints[RELOAD_JOINTS][32]; int reload_joints_n; ReloadKey* reload_keys; int reload_keys_n; /* room for RELOAD_KEYS from the first one */ char reload_hidden[32]; float reload_hide_from, reload_hide_to; /* watch.c: a reload's moving parts */
    Flame flames[MAX_BURNS]; int flames_n;
    Barrage barrage; Heat heat;
    Ref slam; float slam_speed, slam_height; /* the strike a jumping part lands with */
    int hand_stance; int stance_key; char stance[32]; float worn_sprint, stance_time, view_dug[4]; /* digging in */
    Ref dug_round; char dug_name[32];   /* an arm's round while its vehicle is dug in */
    int spares;                         /* a strike that does its own side no harm where it starts */
    Copy copies[MAX_COPIES]; int copies_n;
    Solid solids[MAX_SOLIDS]; int solids_n;
    float feeds[4]; int feeds_n;        /* metres, seconds, share of a resupply, how often */
    float armor, slow;                  /* a worn pack: what is left of the damage, and of the sprint */
    float scorch_every; Ref scorch;     /* a flame's: a fire left every so often where its stream meets the ground */
    char sear_joint[64]; float sear_reach, sear_cos, sear_strength; Ref sear_round; /* sears, flames.c */
    Piece pieces[MAX_PIECES]; int pieces_n, suit_hides, suit_wraps, suit_paths; float suit_on, suit_off, suit_reach, suit_clamp; uint64_t suit_sound; struct { char joint[32]; int piece; } drags[4]; int drags_n; /* suit.c */
    float steady[2];                    /* a booster: what is left of blast damage, and of recoil */
    float warn; char warning[64];
    Stage stages[MAX_STAGES]; int stages_n; int sticks; Ref after;
    /* what HellForge gave: a type, an item or an entity. 0: not added */
    uint64_t id;
    uint64_t entity;                    /* a gun's or part's entity resource */
    const char* owned[MAX_EDITS + 3];
    uint64_t payload[8];
    float gate_was; int gated;      /* beam.c: the wind-up of a mech arm, put out of reach while it cools */
} Item;

#define MAX_HOLDS 48
typedef struct Gear { char mod[96], heading[64], package[96]; int order, first, count; uint64_t holds[MAX_HOLDS]; int holds_n; } Gear; /* holds: game packages its rounds and arms need */
#define MAX_GEAR 16
extern Item* g_items[MAX_ITEMS]; extern int g_item_count;
extern Gear g_gear[MAX_GEAR]; extern int g_gear_count;

/* gearfile.c: adds a file's items to g_items. 0 and a reason: nothing of it was added */
int GearParse(Gear* gear, const char* text, char* why, size_t why_size);

/* content.c */
void ContentAdd(const HfApi* hf, HfMod* mod);
void ContentHot(HfMod* mod, Item* it, int hot);
void TablesAdd(const HfApi* hf, HfMod* mod);
void ContentRows(HfMod* mod);       /* rounds, blasts and damage are in their tables */
void ContentEntities(HfMod* mod);   /* entity records can be written */
void ContentIcons(HfMod* mod);      /* every update: the calls' icons, once the game has loaded its stratagems */
uint32_t RoundId(Ref ref);          /* as RefId, but 0 also for a round of ours without a row: firing that is not safe */
uint64_t RefId(Ref ref);            /* 0: none, or that item was not added */
int RefGood(Ref ref);               /* 0: it names an item that was not added */

/* platform.c */
char* ReadText(const char* folder, const char* file, size_t most); /* to free() */
char* ReadOff(void);                /* the player's list of keys to leave out, to free() */
int KeyDown(int key);               /* a virtual key, while the game has the keyboard */

/* world.c: entities as the game keeps them */
#define HELLDIVER 0x4D1C334D294DFA97ull
typedef struct Body { uint32_t index; float* velocity; const float* at; uint8_t* record; } Body;
extern uint32_t g_body;             /* this player's Helldiver */
extern uint32_t g_held; extern uint64_t g_held_type; /* what it holds */
int MapFind(HfMod* mod, uintptr_t header, uint32_t key, uint32_t* value);
int BodyOf(HfMod* mod, uint32_t entity, Body* out); /* 0: it is gone, or it does not move */
uint64_t TypeOf(HfMod* mod, uint32_t entity, uint32_t* unit);
int Carries(HfMod* mod, uint32_t carrier, uint32_t child); /* on one of its mounts */
int Seated(HfMod* mod, uint32_t human, uint32_t vehicle);
void AboardTick(HfMod* mod, float dt);
int Aboard(HfMod* mod, uint32_t vehicle);  /* this player drives or rides it */
uint32_t WornBy(HfMod* mod, uint32_t human);
uint32_t Worn(HfMod* mod);          /* this player's backpack */
int MenuOpen(HfMod* mod);
int IsJoiner(HfMod* mod);
int Facing(HfMod* mod, uint32_t unit, float at[3], float* yaw); /* radians */
int JointAt(HfMod* mod, uint32_t unit, uint32_t name, float at[3]);

/* tracks.c: our own things that are in the world now */
typedef struct Track
{
    uint32_t entity, network, unit;
    Item* item;
    int mine;                       /* this machine simulates it */
    int picked; float changing;     /* arms.c */
    float scorch_wait; int scorch_n;
    int hand_low; uint32_t pitch_unit; int pitch_node, pitch_warn; float pitch_rest[16]; int beam_firing, beam_synced, charge_warned; float beam_last, beam_rose, beam_age, beam_tell; float burn_wait, custom_wait, sear_wait; int sear_told, shot_told; uint32_t aim_unit; int aim_on; float aim_rest[16]; int custom_state, loading; volatile _Atomic int suppressed; int arc_key, arc_pending, arc_no_host, arc_high; float arc_wait; uint32_t arc_seq; float brace; volatile _Atomic int shots; int rounds; int gate_stuck; float gate_age; float beam_run, blink; /* beam.c */
    volatile _Atomic int motion_shots;
    Joint joints[MAX_MOTIONS]; uint32_t motion_unit;
    float motion_age, firing_window, refresh, reload_time, unit_retry; int retry;
    int16_t copy_to[MAX_COPIES], copy_from[MAX_COPIES]; uint32_t copy_unit; float copy_retry; /* copies.c */
    int16_t fire, ends[MUZZLES]; uint32_t fire_unit; /* muzzles.c */
    uint32_t carrier;
    int arm_off; /* mounted weapon missing or dead at this tick */
    int seated; /* seats.c: 1 placed, -1 missing joint or ordinary mount */
    float fuel; int flying, held_key; float high, high_clock;  /* moves.c */
    uint32_t wears_unit, units[MAX_LOOKS + MAX_SOLIDS]; int units_n, looks_up, dressed, walled; float hide_clock, unfold, still, last[3]; /* wears.c. dressed: 1 yes, -1 it stays as it is */
    Aim aim;                        /* watch.c */
    int digs, dug, stance_down, barrage_down; float dig; /* drive.c: digs is what is wanted, dig how far it is (0 to 1), dug: all the way */
    float barrage_wait, barrage_look, barrage_next, barrage_way[2]; int barrage_i, barrage_left, barrage_n, barrage_flip; /* barrage.c: n marks it fires at */ float locks[MAX_LOCKS][3]; int locks_n;
    volatile _Atomic int heat_shots; int spray_was; float heat, heat_rest, heat_lock, pace; int parked;
    unsigned cues;
    int aboard, seat_told; float seat_wait; /* world.c */
    int side; float side_wait; volatile _Atomic int side_shots; uint32_t twin_type; /* muzzles.c: the barrel of a pair the game fires from, the other one is ours */
    float fire_rest[3]; int twin_told;
    uint32_t flame_unit, flames[MAX_BURNS]; float flame_wait[MAX_BURNS], flame_age[MAX_BURNS], flame_dir[MAX_BURNS][3];
    int air; float air_top, air_down; /* moves.c: the fall before a landing */
    float feed_clock; int fed;
    int moved;                      /* a joint of its unit was set in this update */
    float age;
} Track;
#define MAX_TRACKS 512
extern Track g_tracks[MAX_TRACKS];
Track* TrackOf(uint32_t entity);
void TracksSpawned(HfMod* mod, const HfSpawnEvent* e);
void TracksTick(HfMod* mod, float dt);
void TracksClear(HfMod* mod, int world_gone);

/* arms.c, moves.c, wears.c, guard.c */
void HandHook(HfMod* mod);
void HandTick(HfMod* mod);
void HandClear(void);
void ArmsHook(const HfApi* hf, HfMod* mod);
int32_t* Magazine(HfMod* mod, uint32_t weapon);
int Supplies(HfMod* mod, uint32_t pack);
void MotionsTick(HfMod* mod, float dt);
uint32_t JointId(HfMod* mod, const char* name); /* a joint by its name, or by 0x and its number */
void CopiesTick(HfMod* mod);
void UnitsApply(HfMod* mod);         /* tracks.c: what motions.c, copies.c and seats.c set takes effect */
const char* FireJoint(const Item* it); /* muzzles.c: the joint of its own that it fires from, or NULL */
int GunMuzzle(HfMod* mod, const Track* t, float from[3], float dir[3]);
int ArmSide(const Track* t);
int BeamCharging(HfMod* mod, Track* t);
void BeamTick(HfMod* mod, Track* t, float dt);
void BeamAim(HfMod* mod, Track* t); /* turns the joint the beam leaves from to what the crosshair is on */
void BeamHeard(HfMod* mod, uint32_t network, int firing, float heat);
void ArmsEntities(HfMod* mod);
void ArmsClear(void);
uint32_t UnitSound(HfMod* mod, uint32_t unit, uint32_t event);
typedef float (*ShotCast)(HfMod*,const float*,const float*,float,float*,uint32_t*,uint32_t*);
extern ShotCast GunCast;
void CustomTick(HfMod* mod, Track* t, float dt);
int MuzzlePose(const float goal[16], const float world[16], const float local[16], float out[16]);
void MuzzlesTick(HfMod* mod, float dt);
int WatchBody(HfMod* mod, uint32_t unit, float at[3]);
void WatchTick(HfMod* mod, float dt);  /* watch.c: guns that aim by themselves */
void WatchTurn(const float rest[16], int axis, float angle, float out[16]);
/* The turns (about their right, nose up) for a gun arm's shoulder and elbow that put the gun where it was, upright, when what
 * carries it leans by `lean`, moved by `more`. u: shoulder to elbow, v: elbow to gun, both (forward, up) at rest. */
void WatchArm(const float u[2], const float v[2], float lean, const float more[2], float turn[2]);
void WatchLevel(const float world[16], const float top[3], float* up, float* roll); /* how far a joint is from level with top: turn it up, then about its forward */
float WatchOff(const float world[16], int axis, const float at[3]);
int WatchRisk(const float from[3], const float dir[3], float length, const float who[3]);
int SightBlocked(HfMod* mod, const float from[3], const float to[3]); /* sight.c */
float SightRay(HfMod* mod, const float from[3], const float dir[3], float length, float at[3]);
void FlamesTick(HfMod* mod, float dt); /* flames.c */
void FlameCue(HfMod* mod, Track* t, When when);
int FlashShot(HfMod* mod, const Track* t, int n, uint64_t weapon, const float pose[16]); /* flash.c */
void FlashAge(const Track* t, int n, float dt);
void FlashOff(HfMod* mod, const Track* t);
void FlameHeard(HfMod* mod, uint32_t network, int when);
void FlamesOff(HfMod* mod, Track* t);
void DriveTick(HfMod* mod, float dt);  /* drive.c: digging in */
int Pressed(HfMod* mod, int key, int* down); /* once for each time a key goes down */
void BarrageTick(HfMod* mod, float dt); /* barrage.c */
int BarrageFires(HfMod* mod, const Track* t, uint32_t type); /* whether a round is one of its barrage's */
uint32_t ShotType(uint32_t weapon); /* arms.c: the round it fires now */
int ArcSolve(const HfProjectileSettings* row, const float from[3], const float at[3], int high, float dir[3], float* flight); /* custom.c */
int ArcClear(HfMod* mod, const float from[3], const float dir[3], float v, double g, double flight);
int GunPitch(HfMod* mod, Track* t, const float* launch); /* turns its barrel up to that way, NULL: back */

int ViewLook(HfMod* mod, float from[3], float dir[3]);
void ViewMarks(int n, float (*at)[3]); /* view.c: things of the world to mark on the screen */
int ViewPlace(const float camera[16], float fov, const float at[3], float out[2]);
int Landed(Track* t, int airborne, float z, float vz); /* moves.c */
void ViewAdd(const HfApi* hf, HfMod* mod); /* view.c: the driver's camera */
void ViewTick(HfMod* mod, float dt);
void ViewClear(void);
int ViewPose(const float game[16], float back, float up, float side, float out[16]);
void ArmsTick(HfMod* mod, float dt);
void ArmsTell(HfMod* mod, const Track* t, int picked);
void ArmsPicked(HfMod* mod, uint32_t network, int picked); /* another machine's */
void MovesTick(HfMod* mod, float dt);
void PlantHook(HfMod* mod); /* plant.c */
void PlantTick(HfMod* mod, float dt);
void PlantClear(void);
void RootHook(HfMod* mod); /* root.c */
void RootHold(HfMod* mod, uint32_t unit, float yaw);
void RootPut(HfMod* mod, uint32_t unit, const float q[4]);
unsigned RootWrites(uint32_t unit, float* wants);
void RootTick(HfMod* mod, float dt);
void RootClear(void);
void WearsTick(HfMod* mod, float dt);
void WearsOff(HfMod* mod, Track* t, int world_gone);
void GuardTick(HfMod* mod, float dt);
void GuardDamage(HfMod* mod, HfDamagePreEvent* e);
void GuardClear(HfMod* mod);
void GuardSpare(const float at[3], float seconds); /* blasts there do our own side no harm */

/* seats.c: guns with a seat of their own on a vehicle */
void SeatsAdd(const HfApi* hf, HfMod* mod, const Item* vehicle);
const char* ArmLoss(HfMod* mod, const Track* t, uint32_t carrier);
void SeatsTick(HfMod* mod, float dt);
int SeatsSameVehicle(uint32_t target, uint32_t network); /* both are parts of one vehicle with seats of ours */

/* suit.c: a pack that closes around its wearer */
int SuitBone(const char* name);     /* -1: not one of the bones a piece can move with */
void SuitsTick(HfMod* mod, float dt);
void SuitsDraw(HfMod* mod);         /* in the step that draws */
void SuitsAnimated(HfMod* mod);     /* right after the game has posed its bodies, before it works out where everything is */
void SuitsAdd(const HfApi* hf, HfMod* mod);
void SuitsClear(void);
float SuitClosed(uint32_t pack);    /* 0 to 1 */
uint32_t SuitWearer(uint32_t pack, uint32_t* unit);
typedef struct SuitReach { float base[3], wrote[3]; int on; } SuitReach;
/* `to`: where to put a joint (its local place) so that it stands `d` further along `way`; 1 if our last write was still there. */
int SuitReachStep(SuitReach* r, const float local[15], const float world[16], const float way[3], float d, float to[3]);
/* 1 and `to`: where the joint was, if our last write is still there. Either way it is forgotten. */
int SuitReachBack(SuitReach* r, const float local[15], float to[3]);
#define SUIT_PIECES 20
/* The units of the armor and accessories a Helldiver wears, but the cape; 0 if they cannot be told. */
int SuitPieceUnits(HfMod* mod, uint32_t entity, uint32_t out[SUIT_PIECES]);
void SuitWrap(const float fold[12], const float place[12], const float joint[3], const float up[3], const float forward[3], int side, float s, float out[12]);
int SuitPath(const float fold[12], const float moved[12], const float worn[12], const float* vias, int n, float s, float was[4], const float* under, float* own, const float* loose, float clamp, float out[12]);
int SuitBlend(const float a[12], const float b[12], const float* past, float s, float was[4], float out[12]);

/* strikes.c */
int StrikesUsed(HfMod* mod, const HfStratagemEvent* e);
void StrikesBlast(HfMod* mod, const HfExplosionEvent* e);
void StrikeStart(HfMod* mod, Item* strike, const float at[3], float hx, float hy);
void StrikesTick(HfMod* mod, float dt);
void StrikesClear(void);
void StrikePlace(const Stage* s, int n, uint32_t seed, float hx, float hy, float out[2]); /* a stage's nth spot, from the middle */

/* messages between the machines of a game */
#define MSG_STRIKE 0x53574B31u
#define MSG_PICK 0x53574B32u
#define MSG_CUE 0x53574B35u /* PickMsg with the event in picked */
#define MSG_WARN 0x53574B33u
#define MSG_SPARE 0x53574B34u /* a StrikeMsg too */
#define MSG_ARC 0x53574B36u
#define MSG_ARC_ACK 0x53574B37u
#define MSG_BEAM 0x53574B38u
#define ARC_BARRAGE 0x80000000u /* in an ArcMsg's seq: a barrage's shot, which waits for no answer */
typedef struct StrikeMsg { uint32_t magic, which, seed; float at[3], hx, hy; } StrikeMsg;
typedef struct PickMsg { uint32_t magic, network; int32_t picked; } PickMsg;
typedef struct WarnMsg { uint32_t magic, which; } WarnMsg;
typedef struct ArcMsg { uint32_t magic, weapon, type, seq; float start[3], dir[3]; int32_t status; } ArcMsg;
typedef struct BeamMsg { uint32_t magic, network; int32_t firing; float heat; } BeamMsg;
void ArcReply(HfMod* mod, const ArcMsg* m);
void ArcReceive(HfMod* mod, const HfMessageEvent* e);
uint32_t KeyHash(const char* text);
Item* ItemByHash(uint32_t hash);
void StrikesMessage(HfMod* mod, const HfMessageEvent* e);

/* hud.c: the small panel over the game */
void HudAdd(const HfApi* hf, HfMod* mod);
void HudTick(HfMod* mod, float dt);
void HudArm(int side, const char* name, float changing); /* side 0 left, 1 right; for this update */
void HudHeat(int side, const char* name, float share, int locked);
void HudKey(int row, const char* text, float share, int ready); /* row 0 or 1, above the arms */
void HudMarks(int n, float (*at)[2]);
void HudClear(void);
void HudFuel(float share);
void HudWarn(const char* text, float seconds);
#endif
