# Making gear for Siegeworks Framework

A set of gear is a HellForge mod of three files and no code:

| File | |
|---|---|
| `hellforge-mod.json` | the manifest, with `"requires": { "tg.siegeworks": {} }` |
| `gear.txt` | the gear, explained below |
| `hellforge-data.json` | a package of the mod's own, and a copy of the model of each gun it adds |

**The package is needed even if it holds nothing useful.** HellForge only shows a mod to other mods when it has code, stats or a package of its own. [Siege Burner](https://github.com/TG-HD2-MODS/HD2-Siegeworks-Mod/blob/main/gear/siege-burner/hellforge-data.json) is the smallest example.

Check it with `python3 tools/gear.py <HellForge source folder> <your folder>`. Siegeworks Framework checks the words again when the game starts and refuses the whole file if one is wrong, naming the line.

## How gear.txt reads

```
heading "MY GEAR" 50

hurt big_hurt 445 1.3
blast big_blast 176
  damage @big_hurt
  radius 5 11 16
round big_shell 13
  hits @big_blast
```

- A line opens an item: its kind, a name of your own (small letters, digits and `_`) and what it copies. The lines after it say what is different. Indenting is only for the eye.
- `@name` is another item **above** it in the file.
- Everything else is one of the game's: a number, `0x...`, or HellForge's name for it, such as `TD220_BASTION_MK_XVI`. The names are in HellForge's `hellforge_content.h`, without the `HF_ENTITY_` in front.
- `#` starts a comment. Text with spaces goes in `"..."`.
- Copy free gear only. HellForge shows what is built on a premium item only to its owners, and `gear.py` refuses it.

## At the top of the file

| Line | |
|---|---|
| `heading TEXT ORDER` | the heading on the stratagem screen. Sets with the same text share one |
| `models PACKAGE` | your package with the models `wears` uses |
| `holds PACKAGE...` | the game's packages your rounds, blasts and arms come from, kept loaded so they are seen and heard. `gear.py` says which are missing |

## The kinds of item

| Kind | Copies | Its own words |
|---|---|---|
| `hurt NAME DAMAGE SCALE` | a kind of damage, times a number | |
| `blast NAME EXPLOSION` | a blast | `damage`, `radius FULL OUTER SHOCKWAVE` |
| `round NAME PROJECTILE` | a round | `damage`, `hits BLAST`, `ends BLAST` (when it runs out), `looks ROUND`, `title` |
| `beam NAME BEAM` | a beam | `damage`, `size WIDTH LENGTH`, `own_row` |
| `flight_plan NAME BEHAVIOUR` | how an aircraft or its gun acts | `flight HOLD ORBIT_RADIUS ORBIT_HEIGHT FACE_TARGET BURST AIM_HEIGHT ROUNDS` |
| `part NAME ENTITY` | anything that is no hand weapon: vehicles, arms, sentries, backpacks, support weapons, hellpod racks | below |
| `gun NAME ITEM` | a primary, secondary or grenade for the armory | `fires ROUND`, `sounds ITEM`, and below |
| `call NAME STRATAGEM` | a stratagem | below |
| `booster NAME BOOSTER` | a booster | `title`, `about`, `icon`, `steady BLAST RECOIL` (what is left of blast damage and of recoil) |
| `strike NAME` | nothing: a strike on a timer | below |

`title`, `about` and `named` (the short name, such as `EXO-155`) go on guns and parts.

## Changing numbers

| Line | |
|---|---|
| `set FIELD VALUE` | the value itself, or an `@item` |
| `scale FIELD NUMBER` | the game's own value times the number |
| `take FIELD ENTITY` | the value another entity has |

A field is a record and its field, such as `WeaponMagazine.capacity`. The third of a row of values is `DamageInfo.armor_penetration.2`. All of them are in HellForge's `hellforge_components.h`. Use `scale` when you don't know the game's value.

## Words for guns and parts

| Line | |
|---|---|
| `mount SLOT PART` | puts an arm, turret or cannon on a vehicle |
| `seat SLOT PART NODE X Y Z TURN` | an extra seat: a manned gun on a slot the game leaves empty. See below |
| `beams BEAM` | the beam it fires |
| `aims_as ENTITY` | On a part, take the aiming behaviour (`BehaviorComponentData`) from ENTITY. The rest still comes from the part's base. |
| `beam_lasts SECONDS` | on a beam part with `builds`: its effect dies by itself, so the beam is started afresh this often (a short blink) |
| `beam_from JOINT` | On a beam part, start the beam at JOINT with zero offset. This is also the joint used for muzzle flashes. |
| `flies PLAN` | an aircraft's flight plan, or how its gun aims |
| `own_look` | use the part's own model, with the same mod id and key as the part. Choose either this or `model` |
| `own_look @PART` | wear the model of another part of the file, which must stand above it |
| `view BACK UP WIDER [RIGHT]` | move the camera for whoever drives this: metres back and up (0 to 30 each), a factor on the field of view (0.5 to 2) and, if you like, metres to the right (-10 to 10), such as `view 3 1 1.15` or `view 4 2 1.15 1.6`. It keeps looking at the same point ahead |
| `watch YAW PITCH MUZZLE ROUND A_MINUTE METRES DEGREES AMMO [driver] [dug] [worn] [burst SHOTS SECONDS]` | a gun that finds, follows and fires at enemies by itself, in bursts, and holds its fire for teammates. YAW, PITCH and MUZZLE are joints of yours, each on the one before. DEGREES is how far it turns to each side, 180 for all around. `driver`: only while someone sits in it. `dug`: only while it is dug in. Each gun aims at the upper part of the enemy's body, ahead of one that runs. `worn`: the shoulder gun of a `suit`, see there; it leaves out enemies that a light gun can't kill. With nothing to shoot for 3 seconds a `worn` gun looks about, side to side. `burst`: SHOTS in a row, then a pause of SECONDS (7 and 0.7 if you leave it out). For its flash and sound add `burns flash MUZZLE volley WEAPON`. Such as `watch gyaw gpitch gmuz @slug 420 60 180 600 driver` |
| `reloads SHOTS SECONDS` | after a `folds` line: every SHOTS shots the gun folds to the pack, just as when the suit is put on, holds SECONDS and comes back up, without firing meanwhile. `ammo` stays the total |
| `reload_key JOINT SECONDS` and 12 numbers | after `reloads`: where a joint of the pack is, that many seconds into a reload. The numbers are a move, rows of `[R|t]` with `p' = R p + t` in the joint's parent's own space, applied to the joint as built. Twelve zeros hide the joint until its next key. A joint's first key is where it is outside a reload. Between two keys a joint goes straight and turns the shortest way at a constant speed, so any easing is in the keys, and a joint that stands still needs a key at both ends of the wait. Up to 8 joints and 768 keys, each joint's in the order of their times |
| `reload_hide JOINT FROM TO` | after `reloads`: that joint (the magazine in the gun) is not seen between these seconds of a reload |
| `folds JOINT DEGREES` | after a `worn` watch, up to 3: a gun on a jointed arm is put away by turning each JOINT by DEGREES about its own right axis (positive raises what is ahead of it), in place of dipping into the pack. Raising it turns them back. After 12 seconds without a target, the gun folds away and rises fully before firing when it finds one. While it is out with nothing to shoot, it keeps level with its wearer's own torso (hips to chest, smoothed, never more than 0.2 radians behind), by its PITCH joint and a roll about its forward, so a jump or a dive takes the gun with the body. With two folds besides the gun's own (a shoulder and an elbow, both turning about their right), the arm also bends to keep the gun where it was when its wearer leans, and reaches a little toward its target |
| `model ENTITY` | the model of another entity, for aircraft. Ground vehicles ignore it |
| `clip N`, `spare N` | the most rounds in the magazine, and spare magazines. For guns whose magazine is a part the player picks, where no field sets it |
| `swap TEXT ROUND SECONDS COST [reach METRES] [as ENTITY \| sounds START STOP]` | a weapon this arm or gun changes to: the seconds between its shots and the rounds each one takes. SDK 23 uses the base firing pace for all rounds unless `paced` is set. `reach`: moves the firing joint forward (or back, -10 to 10 m) while selected. `as ENTITY` or `sounds START STOP`: swaps sound, flash, casings and shockwave via a private copy of `ProjectileWeaponRecord` (never touching the game's record); `sounds` sets two Wwise loop event IDs and clears single-shot sound, flash, casings and shockwave for spray bases that have none. Up to 5 |
| `twin METRES` | a gun with two barrels, each this far to the side of the joint it fires from: both fire at once, the game's shell from one and the same shell from the other. `twin METRES turns`: they take turns |
| `paced` | on an arm with `swap`: hold back its rounds for the SECONDS of the picked one after each shot, so a slow weapon fires slowly on a fast base |
| `swap_key KEY SECONDS` | the key, A to Z or 0 to 9, and how long changing takes |
| `brace SECONDS` | each shot of this arm holds its vehicle still that long |
| `jump UP FORWARD FUEL FILL` | jets: speeds in m/s, seconds of fuel, and seconds to fill up on the ground |
| `slam STRIKE SPEED [HEIGHT]` | for a part with `jump`: a strike where it lands, after a fall faster than SPEED m/s or longer than HEIGHT metres (3 if you leave it out). Such as `slam @landing 8 5` |
| `stance KEY TEXT SECONDS` | the driver digs the vehicle in with KEY and gets it up again with it. It can't walk or turn while it is down, its guns still aim |
| `view_dug BACK UP WIDER` | the driver's view while it is dug in. Needs `view` |
| `dug_swap TEXT ROUND` | on an arm or cannon: the round it fires while its vehicle is dug in |
| `dug_arc SECONDS SPEED @BLANK` | on an arm with `dug_swap`: while dug in, holding fire (left or right mouse button) makes the gun itself fire the round `BLANK`, one of the file that does nothing (no damage, no blast, no effect, gone in 0.02 s), for its flash, sound and kick, and spawns the `dug_swap` projectile at `SPEED` m/s toward the aim point in a high arc (or low if too near, overhead blocked within 92% of flight across 10 sight checks, or flight exceeds lifetime) every `SECONDS`. Works for a joined player through the host; releases the gun if no host answers |
| `builds SECONDS MOST NAME STRIKE\|- LOCK [FIRE]` | on a `beams` weapon: holding the beam fills the gauge `NAME` in `SECONDS` (it cools at the same rate) and raises its damage up to `MOST` times. Full, it locks for `LOCK` seconds, and runs `STRIKE` at the muzzle unless that is `-`. `FIRE`: a strike that goes off where the beam ends, every 0.4 seconds, from half the gauge on. Works in co-op through the host |
| `steady SPREAD RECOIL` | on a held `gun` or `part`: multiplies spread and recoil while crouched or prone (`head` height below 1.4 m) |
| `barrage KEY TEXT SHOTS EVERY WAIT PATTERN SIZE [dug] [high] [round ROUND]` | on an arm or a cannon of a vehicle: KEY has the gun fire SHOTS of its rounds by itself, EVERY seconds apart, and then not again for WAIT seconds. Each shot leaves the muzzle, comes out of the magazine and gets a path of its own. PATTERN: `spot` (within SIZE metres), `walk` (each SIZE metres further on), `across` (SIZE metres apart, side by side), `ring` (a circle of SIZE metres), or `marks` (one after the other at up to 8 enemies within SIZE degrees of where it points, each marked on the screen; with nobody there, in a loose group around where it points). `dug`: only dug in. `high`: in a steep arc, with the barrel turned up. `round`: what it fires instead of the loaded one. The path is worked out without drag, so give that round `set ProjectileSettings.drag 0`. It needs a `burns EFFECT JOINT volley WEAPON` line, the flash and sound of each shot |
| `heat SHOTS COOL TEXT STRIKE\|- LOCK [ROUND\|xTIMES FROM]` | each shot heats the gun, and it cools in COOL seconds. After SHOTS shots in a row its rounds are locked away for LOCK seconds, and the strike goes off around it unless it is `-`. From a share of FROM on (0.05 to 0.95) it fires ROUND instead. A flamethrower (a base that sprays) has no rounds: its SHOTS are the fuel that leaves the tank, ten a second, and with `x1.7` its stream hurts that many times as much. It needs a damage of its own for that (`set SprayWeapon.damage @hurt`). Beams of the game use `builds` instead of `heat` |
| `feeds METRES SECONDS SHARE TIMES` | fills up the gun of a player who stands close. A full gun costs nothing |
| `solid X Y Z WIDE DEEP HIGH TURN` | a solid box, in metres from its middle, put up once it stands still |
| `armor SHARE`, `slow SHARE` | for a backpack: what is left of the damage and of the sprint |
| `suit SECONDS_ON SECONDS_OFF [SOUND_WEAPON]` | a backpack that unfolds into armor over the whole body when it is put on, and folds back when it comes off. See "A suit" below. SOUND_WEAPON: the weapon whose draw and holster sounds it makes |
| `suit_reach METRES` | while the suit is closed, both of its wearer's shoulders stand this far (`0.01` to `0.15`) further forward, so a held gun clears a thick chest. Only this player's own. They are moved right after the game's animation has posed them. Not seen in the game: the log tells whether they were still there when the frame was drawn |
| `suit_clamp SECONDS` | with `suit_paths`: a piece whose model also has a `loose_NAME` joint (placed like a via) ends its way there and waits. In the last SECONDS of the suit's on, all of them are pulled home to `worn_NAME` together; taken off, that runs first. So plates can stand clear of the wearer's own armor until the end. Give such a piece a time that ends before the clamp starts |
| `suit_hides` | With `suit_piece`, hide the wearer, with the armor, helmet and accessories worn (not the cape, not the undergarment with the hands), only while the suit is fully closed. The wearer reappears as soon as the suit starts folding back. |
| `suit_paths` | each piece goes from its `suit_` joint (stowed) past its `via_` and `via2_` joints, if the model has them, to its `worn_` joint. The via joints are placed like the worn ones, in the bind pose. |
| `suit_wraps` | Optional on a part with `suit_piece`. Takes no arguments. All pieces slide out of the pack and wrap around the wearer in the usual ORDER. |
| `suit_paths` | Optional, not with `suit_wraps`. Each piece goes from its `suit_` joint (stowed) past its `via_` and `via2_` joints, if the model has them, to its `worn_` joint. Via joints are placed like worn ones, in the bind pose. |
| `suit_piece NAME ORDER BONE` | after `suit`, up to 64 of them: a piece of it. Pieces unfold by ORDER, 0 first. By default, each opens out from under the nearest piece of a lower ORDER (the first ones come out of the pack). BONE is what it moves with. After it, `at START SECONDS` gives the piece times of its own, counted from when the suit is put on (taken off, they run backwards), and `on PIECE` hangs it on an earlier piece, of any bone: its places are then given with that piece worn, and it goes along with it wherever it is, so a two-link arm keeps its elbow. With `suit_paths` a joint goes straight from place to place and turns the shortest way, so a joint on a hinge stays on it |
| `suit_drags PIECE JOINT` | up to 4, after that piece: a joint of the model that goes along with it, such as a jetpack's nozzle with the piece that is the pack itself |
| `wears MODEL NODE X Y Z TURN SIZE [EVENT [NAME=NUMBER ...]]` | a model that moves with a node of it (`-` for the whole). With `ground` as NODE it is put up where the part stands, once it has stood still for a second, and does not move with it: a unit of the game keeps its own collision there, as big as SIZE makes it. EVENT (a name or its 0x number) is sent to it once it is up, for a model that stands folded, after up to two variables of its state machine are set |
| `untag TAG` | takes a tag of its base off, such as `NO_KILL_CREDIT` |
| `bare [magazine muzzle optic underbarrel]` | On guns and parts, remove the named attachments from the base. `bare` alone removes all four. |
| `sinks JOINT` | send a joint of the base model far underground, to lose the particle effect that hangs on it. Not yet seen to work in game. |
| `hide_base` | hide the base model when a `wears` model is on. Older gear used `bare` for this. |

The game controls the firing interval, including during a swap. SDK 23 exposes the rate used at spawn but has no writable live interval. Add `as` or `sounds` to a swap to override its sound, flash, casings and shockwave.

### Emplacements, sentries and backpacks

The gunner of a stand-alone HMG emplacement can use `swap` and `swap_key` and see the selected shell. Its `heat` line uses the same hot round and magazine lock as a mech arm.

`barrage auto TEXT ...` lets a sentry fire its barrage by itself, at the middle of the nearest two living enemies that stand within 12 metres of each other. The host checks the nearest 32 within 110 metres. It stops when the magazine is empty.

`stance KEY TEXT SECONDS hands` on a held `gun` or `part` lets the carrier brace on their feet while standing or crouching: walk speed drops to zero, spread and recoil drop to a fifth (`0.2`), and going prone, jumping or putting the gun away ends it.

`stance KEY TEXT SECONDS worn SPRINT` lets the wearer brace a backpack. Its `armor` applies once fully braced, and SPRINT is the share of sprint speed left then. At other times the wearer has normal protection and the pack's usual `slow`. Removing the pack ends its protection.

`burns EFFECT JOINT EVENT SOUND_WEAPON` plays a short particle burst and the stock weapon's single-shot sound when a jump starts (`jump`), a hard landing triggers a strike (`slam`), digging in begins (`dig`), each shot of a barrage leaves (`volley`), or the gun vents (`vent`). Use `-` for the root. Hold the packages for the particles and sound. Each machine plays the sound once, from the gear. The log gives both playback handles, with zero for a refusal.

These forms use the existing `word:barrage`, `word:stance`, `word:burns` and `word:suit` switches. Turning off the backpack stance leaves the pack's normal sprint speed and protection.

`burns flash JOINT WHEN WEAPON`, with one of the bursts above (`volley` is also each shot of a `watch` gun), shows the WEAPON's own muzzle flash at the joint in place of an effect. `muzzle` stands for the joint the gun fires from. Several lines for the same burst make one sound, that of the first.

#### A suit

A `suit` is a backpack part with a model of its own (`own_look`). For each `suit_piece NAME` the model has two joints on `boss`:

- `suit_NAME`: where the piece rests, folded in the pack, at size 1. The piece's mesh rides on it, small enough to fit in the pack.
- `worn_NAME`: where the piece belongs on the body, as the body stands in its bind pose (feet on 0, facing +y, metres), with the size it has there. For a piece that is packed at 0.42 of its size that is 1/0.42.

The bones: `head`, `chest`, `spine1`, `spine2`, `boss` (the hips), and with `l_` or `r_` in front `shoulder`, `elbow`, `hand`, `thigh`, `knee`, `foot`, `ball`.

With `suit_wraps`, each piece grows to full size in the first 15% of its own movement. It slides along the back until 55%, when its centre is directly behind its bone. It then swings into place at the same height and distance from the bone. Front pieces swing around the outside of the limb. The head, chest, spines and hips share the body's upright line. Pieces already at the back barely turn. Folding follows the same path in reverse.

Without `suit_wraps`, pieces open from under earlier pieces: those for the front of the chest and the head swing over the head, the others around their side.

The wearer does not see a piece that is within 0.42 m of their own camera, so the sights stay free. `armor` counts for as much of the suit as is closed. A `watch ... worn` gun is up while the suit is closed and its wearer stands or crouches on the ground. It then holds its fire for the wearer's head and for teammates. With the Jump Pack as the base, the jump is the game's own and `scale Jumppack...` changes it.

A watch gun gives its round 30 loading attempts, half a second apart. If the package is still loading, that gun stops and logs the answer code.

A part with `beams @ray` normally takes the beam settings from the part's base weapon, then applies the changes under `beam ray BEAM`. Put `own_row` on a line under `beam ray BEAM` to keep the settings from BEAM and your changes instead. Every part using `@ray` still fires that beam. Where the beam's effect dies before the beam stops, `lasting EFFECT OUR_COPY` under `beam ray BEAM` makes the row draw OUR_COPY, a copy of EFFECT with longer particle lifetimes made in the gear's `hellforge-data.json`; a part's `beam_lasts` is then not needed.

Use `burns EFFECT JOINT charging` on a part with `beams` or `beam_from` for a glow while you hold the left mouse button before the beam fires. It stops when the gun starts heating up or you release the button. It stays off while the gun is locked or a menu is open.

SDK 23 exposes the beam's damage, radius and length, plus the weapon's heat settings. The projectile fire hook cannot time a continuous beam or locate its endpoint, so a beam weapon uses `builds` for a rising power bar instead of `heat`. Its last value names a strike for the place where the beam ends: the Heavy Laser of Siegeworks sets the ground on fire with it.

## Moving parts

On a gun or part, up to twenty lines can move named joints in its model. A joint can turn and slide at the same time. Use one word per joint for each of turning, sliding and showing.

| Word | What it does | Example |
| --- | --- | --- |
| `sways JOINT AXIS DEGREES TIMES` | Turn up to DEGREES to each side and back, TIMES a second (0.1 to 10), while firing: a flamethrower's stream covers a fan. Beams do not drive it. | `sways muzzle2 z 18 2.5` |
| `spins JOINT AXIS TURNS UP DOWN` | Turn at 0.1 to 60 turns a second while firing. UP and DOWN give the seconds to reach full speed or stop (0 to 10). | `spins barrel -y 12 0.4 1` |
| `steps JOINT AXIS DEGREES TIME` | Turn 0.1 to 360 degrees per shot over 0.01 to 2 seconds. Quick shots add up. | `steps drum x 60 0.2` |
| `turns JOINT AXIS DEGREES` | Turn by this much for each step through the `swap` list, in the time `swap_key` gives. For a drum that brings the picked weapon to the front. | `turns drum y 120` |
| `kicks JOINT X Y Z OUT BACK` | Slide up to 2 metres either way along each parent axis. OUT and BACK take 0 to 2 seconds each. A fresh shot starts wherever the joint has reached. | `kicks bolt 0 -0.12 0 0.04 0.1` |
| `counts JOINT N` | Show the joint while at least N rounds, or supplies of a worn pack, remain (1 to 1000). It also shows when the count is unknown. | `counts shell 3` |
| `opens JOINT AXIS DEGREES FROM TO` | Guns only. Ease open over 0.15 seconds starting at FROM, then ease shut over the last 0.15 seconds before TO. Both times are seconds into the reload. A negative angle swings the other way. | `opens breech x -45 0.2 1.4` |
| `digs JOINT X Y Z` | Slide up to 5 metres along each parent axis while the vehicle digs in, and back when it gets up. The part needs a `stance` line. | `digs stake 0 0 -0.8` |
| `sears JOINT METRES DEGREES STRENGTH [ROUND]` | for a flamethrower, best on a vehicle's arm, whose own stream may not burn anyone: while it fires, every enemy within METRES of the joint and DEGREES to either side of where it points is set on fire, four times a second. STRENGTH 100 is a full hit. Walls stop it. With ROUND, one shot of it is also fired into each of them from a little way short, so the round's damage is the flame's damage. Only for the host's own mech: a joiner's does not burn anyone yet | `sears muzzle2 18 20 40` |
| `scorches SECONDS STRIKE` | after a `sears` line: while the sprayer fires, every SECONDS STRIKE goes off where its stream meets the ground, at several distances and angles of the `sears` cone in turn |
| `burns EFFECT JOINT WHEN` | A particle effect of the game on the joint, by the number of its resource. WHEN is `jets`, `fires`, `charging` (beam warm-up), `hot` (from 60% heat), `dug` (while it goes down or up) or `always`. With `ahead METRES` behind it the effect plays that far in front of the joint, as long as nothing solid is in between: a stream that starts at the nozzle is carried on that way. `fires` also takes an optional trailing `picked N` (`N` from 1 to the item's swaps) so it burns only while that swap is selected. Up to eight. Its package must be loaded, with `holds` or the call's `needs`. Not a slide or a turn, so it does not count toward the twenty | `burns 0x1D5B667C928CAC38 jet jets` (jump pack fire, with `needs LIFT850_JUMP_PACK`) |
| `jets JOINT` | Show the joint while the part flies. The part needs a `jump` line. | `jets plume` |

A breech closes as soon as the reload stops. Each machine follows the reload state it can see for each gun. SDK 23 reports whether a reload is busy, so the clock starts when that machine first sees it.

Turn about the joint's own x, y or z axis. A minus sign reverses the turn. A barrel keeps spinning up for a quarter second after a shot, or twice the last gap between shots if longer, up to one second. Beam and flame weapons skip the projectile fire hook, so their shots cannot drive `spins`, `steps` or `kicks`.

## A weapon of your own, with its own model

`tools/pack.py` turns a 3D model and its textures into a Siegeworks Framework mod. It needs Python with NumPy and Pillow.

Put each weapon or part in `weapons/KEY/` inside your mod folder, where `KEY` is a `gun` or `part` item:

| File | |
|---|---|
| `model.glb` | embedded glTF 2.0 model (triangles with positions, normals and `TEXCOORD_0`) |
| `look.txt` | optional options for `pack.py`, and extra lines for `gear.txt` |
| `gear.txt` | optional item lines, appended to the mod's `gear.txt` (must include `KEY`) |

Pack the mod into a new or empty folder (outside `<mod folder>` and any `--weapons` folder):

```
python3 tools/pack.py <mod folder> <output folder> [--weapons FOLDER] [--forge <HellForge source folder>]
```

- `--weapons FOLDER` adds another folder of `KEY/` subfolders (repeat it for more than one).
- `--forge FOLDER` points to the HellForge source folder. `pack.py` needs it when `KEY`'s base is a HellForge name, or a gun given by its `ITEM` number.
- For a `part` with `model.glb`, `pack.py` adds `own_look` to `gear.txt` if it is not already there. If a `gun` has no `model.glb` and no entry in `hellforge-data.json` yet, `pack.py` writes a `unit` copy of its base.
- Model it in the base's own space, in metres, with the grip where the base has it: the hands and the clips stay the base's.

### Joints and mesh names

A mesh node's name sets which joint it rides on, its LOD level and whether it is a shadow mesh: `JOINT[_lod1.._lod7][_shadow]`. Blender's trailing `.001`, `.002` and so on are stripped first.

| Mesh name | Joint it rides on |
|---|---|
| `NAME` | that named joint of the base skeleton |
| `Bone_xxxxxxxx` or `0x...` | that nameless joint of the base skeleton (8 hex digits) |
| `+NAME` | a joint of your own made by an empty `+NAME@PARENT` |
| anything else, or unnamed | the parent node's joint, or the fallback joint (`boss`, else `skeleton`, else `root`, else the first joint) |

Meshes with no `_lodN` suffix are LOD 0. `_lod1` through `_lod7` give lower-detail LODs, and every LOD from `0` up to the highest used must be present. `_shadow` marks a shadow mesh.

### Empties

An empty (a node with no mesh) whose name starts with `=` or `+` changes the skeleton:

| Empty | What it does |
|---|---|
| `=JOINT` | puts a joint of the base in another place (its children move with it; its turn stays). Only a joint that animation clips do not move can be moved |
| `+NAME@PARENT` | makes a joint of your own under `PARENT` (a base joint, `Bone_xxxxxxxx`, `0x...` or another `NAME` of yours). `NAME` is 1 to 31 letters, digits or `_`. It can turn, not stretch or mirror. A mesh `+NAME` rides on it |

A gun with a longer barrel needs `=attach_muzzle` at its tip, or the flash stays at the base's. With `bare`, also put `+muzzle@attach_muzzle` there: the game's weapons fire from a joint called `muzzle`, which otherwise comes with the muzzle attachment.

### Words in look.txt

| Line | |
|---|---|
| `skeleton ID` | use another entity's skeleton from `tools/skeletons.json` (`0x...` or a number) instead of the item's base |
| `size N` | texture size in pixels (rounded down to a power of two, up to `2048`). Otherwise uses the base colour texture's size (up to `2048`), or `64` |
| `zones N` | number of paint zones per material, `1` to `8` (default `8`) |
| `still` | do not copy animations from the base |
| `sharp` | zone masks at full size, for a model seen close, such as a worn suit (a bigger file) |
| `lods A B …` | the share of the screen from which each LOD is drawn, such as `1 0.08 0.04 0.02`. Without it HellForge takes the weapons' own (`1 0.486 0.243 0.097`), made for small things held close: a worn suit then shows a reduced LOD |
| `textured` | keep the model's own colour, metal/roughness/occlusion and normal textures instead of eight paints (see below). For models with detail the paints would lose; bigger files and more video memory; the game's weapon patterns do not go on it |

Some of the game's models play another model's animations: the Slugger and the Liberator Penetrator are two. `tools/animations.json` says which, and `pack.py` fills it in. For a base that is not in that file, ask the game first: HellForge refuses a whole mod when one bones or state machine resource it names is missing, and says so in `session.log` as `Mod not loaded: ... not in the game data`. `HellForge.Cli build-data --mod FOLDER --game-data GAME/data --out TEMP` finds that out without starting the game.

Every other line in `look.txt` goes into `gear.txt` under `KEY`.

### Paint and lamps

- A glowing material (`emissiveFactor` above zero) becomes a lamp (`glow` material) with flat 64x64 textures in its emissive colour.
- Otherwise, `pack.py` reads the base colour, roughness, metal and normal textures (and ambient occlusion, if any). The game's weapon paint has no colour texture, only 8 paints and a mask for each. So `pack.py` groups what the model shows into up to `8` (or `zones`) paints (`paint`, `gloss` or `metal`, largest first) and writes a normal/AO/smoothness texture, half-size zone masks and a material LUT. Small accents in a colour of their own keep their paint. Shades within one paint are lost, so keep a design to about eight colours, or use two materials.
- With `textured`, each material instead becomes a copy of the material the game's buildings use, with three textures of its own at the base colour texture's size (up to `2048`): colour (`bc7`), metal, roughness and occlusion (`bc7`) and normal (`bc5`, with green turned over from glTF's up to the game's down). Wear, scratches and painted marks stay as drawn. Glowing materials stay lamps.

### Copying a base joint

A model may have a wheel, leg or barrel where the base has none, or a larger or mirrored one. The base's clips know nothing of a joint of yours, so `copies` drives it from a base joint `OLD` each frame:

```
copies NEW OLD none|x|y|z SCALE X Y Z
```

`NEW` takes `OLD`'s turn (mirrored across `x`, `y` or `z`, or unmirrored with `none`), `OLD`'s scale, and `OLD`'s local offset times `SCALE` (`0.01` to `100`, mirrored across that axis) from `X Y Z` (`-100` to `100`). An item has up to 192 of them.

In `look.txt`, leave `X Y Z` out (`copies NEW OLD none|x|y|z SCALE`). `pack.py` fills in `X Y Z` so that `NEW` keeps its rest place in `model.glb` when `OLD` is at rest, and writes the full line into `gear.txt`.

### Naming a joint in set

Fields that hold a 32-bit joint ID take `joint:NAME` (`NAME` up to 63 characters, or `0x...`). Siegeworks Framework hashes `NAME` to the joint ID:

```
set ProjectileWeapon.fire_node joint:muzzle2
```

A base with several barrels has a list of barrel ends. Siegeworks Framework puts your joint in their place, and keeps the ends of the base's barrels on it, so shots, flash and smoke all leave from the barrel you see.

## Extra seats

The number of seats a vehicle has is fixed in the game. A manned gun brings its own, so an extra seat is a manned gun that rides on the vehicle.

```
part left_gun 0xA970CBA66FBEAA11
part my_tank TD220_BASTION_MK_XVI
  seat 2 @left_gun attach -1.5 -1.7 2.05 90
```

- `0xA970CBA66FBEAA11` is the Heavy Machine Gun emplacement as it stands on maps, without a hellpod. Give each seat a part of its own, because its place is kept there.
- X is to the right, Y to the front and Z up, in metres from the node. TURN is in degrees to the left: 0 looks ahead, 90 left, -90 right, 180 back. Leave about 2 by 3 m for each gun.
- The node `attach` of the Bastion is in its middle, 1.16 m above the ground. Its roof is 2.05 m above that, from 1.2 to 4.5 m behind it and 2.1 m to each side.
- Empty slots: 2, 3 and 4 on the Bastion, the Patriot and the Emancipator, 1 to 4 on the FRV and the Pelicans. The Maelstrom has none.
- A vehicle with such seats and the guns on it can't hurt each other.
- The mount names the vehicle joint. Each frame the gun takes its offset and turn on that joint. A missing joint is reported in the log.

## Words for a call

| Line | |
|---|---|
| `code URDDL` | 3 to 9 arrows. `gear.py` refuses two codes that start the same way |
| `cooldown SECONDS`, `uses N` | |
| `drops THING CARRIER` | what comes down and what brings it. A vehicle: `@my_mech PELICAN_TRANSPORT`. A hellpod: `@my_sentry 0x73F8498BFFDCF415`. An aircraft with nothing under it: `- @my_dropship` |
| `needs ITEM` | the item whose files it loads, for support weapons and backpacks |
| `runs STRIKE` | a strike of the file instead. Copy `ORBITAL_SMOKE_STRIKE`: other strikes still bring their own shells |
| `icon STRATAGEM` | the icon of another of the game's stratagems |
| `category`, `beacon`, `traits` | as the stratagem screen shows it |

## Words for a strike

| Line | |
|---|---|
| `stage START SHAPE A B COUNT EVERY WHAT WHICH` | from START seconds, COUNT times, EVERY seconds apart |
| `warn SECONDS TEXT` | a countdown on everyone's screen |
| `after BLAST` | it starts by itself where that blast of the file goes off |
| `spares` | its blasts don't hurt Helldivers and vehicles of yours within 6 m of where it starts |
| `sticks` | it rides on the enemy it started on |

| Shape | A | B |
|---|---|---|
| `point` | | |
| `scatter` | within this many metres | |
| `line` | length, straight away from the thrower | width |
| `across` | length, from side to side | width |
| `ring` | radius | how far off it |

WHAT is `blast`, `shell` (a round that falls from above) or `burn`, which sets a status on everyone within A metres, B strong.

A bomb that sticks is a grenade with a tiny blast of its own, and a strike `after` that blast that `sticks`. `bunker_buster` in [Siegeworks](https://github.com/TG-HD2-MODS/HD2-Siegeworks-Mod/blob/main/gear/super-heavy/gear.txt) does this.
