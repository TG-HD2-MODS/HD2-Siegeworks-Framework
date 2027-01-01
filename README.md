# Siegeworks Framework

Pre-Release Build 14

Runs heavy gear for Helldivers 2 that is written in plain text files. HellForge can add weapons, vehicles and stratagems. Siegeworks Framework adds what it has no call for: arms that swap weapons, jump jets, legs that brace for a shot, bombs that stick, strikes on a timer, solid walls, worn plates, extra seats on vehicles, and weapons with a model and moving parts of their own.

**For HellForge 0.6.0-nightly.20261221.** It loads in the game. Models of your own and moving parts are new in this build and not seen in the game yet.

Siegeworks Framework does nothing by itself. Install at least one set of gear beside it, such as [Siegeworks](https://github.com/TG-HD2-MODS/HD2-Siegeworks-Mod/tree/main/gear/super-heavy) or [Siege Burner](https://github.com/TG-HD2-MODS/HD2-Siegeworks-Mod/tree/main/gear/siege-burner).

## Keys

| Key | What it does |
|---|---|
| 1 | the mech's left arm changes weapon |
| 2 | the mech's right arm changes weapon |
| Space | a mech with jump jets jumps. W and S steer it |
| T | the gun in your hands or the one you man changes ammo, a mech or tank digs in, a pack is braced |
| H | the special shot of what you drive: several shots one after the other |

The game itself doesn't use T and H. If you do, put another key in `off.txt` (see below), for example `key:T=Y`.

They only do something while you use gear that has the feature, and never while a menu is open. A small panel shows what is picked and what is left for the jets.

## Leaving something out

If one piece of gear gives trouble, it can be left out without touching the mod. Make the file `%LOCALAPPDATA%\HellForgeSiegeworks\off.txt` and write its name from `gear.txt` in it, one a line, such as `jump_mech`. What needs it is left out too. In co-op everyone needs the same list. Also there: a word for the whole of the gear, `word:view` (cameras), `word:watch` (guns that aim by themselves), `word:stance` (digging in), `word:barrage`, `word:heat`, `word:slam`, `word:suit` (armor that unfolds) or `word:burns` (fire, smoke and flashes). And another key for one of these: `key:T=Y` makes Y do what T does.

## When something is wrong

HellForge's log of this mod has a line for everything that was added. A piece that did not work is named there with the reason: look for `NOT` and `REFUSED`. A mistake in a `gear.txt` refuses that file with the line it is on, and other gear goes on.

## With friends

Everyone needs the same mods. Strikes run on the host's machine. Which weapon an arm has is sent to the others.

## Known limits

- An extra seat is always a manned gun on an empty mount. The Bastion, the FRV and the Pelican have empty mounts, the Maelstrom has none.
- The game has room for six more kinds of mech across all mods.
- The game's own list has room for three more tanks. Siegeworks Framework keeps the tanks of all gear in a list of its own, so there can be more.
- An arm that swaps weapons keeps the sound and muzzle flash of the gun it is made from.

## Adding gear

See [MAKING-GEAR.md](MAKING-GEAR.md). Gear needs no code.

## The source

Until Pre-Release Build 13 this framework was called just Siegeworks. That is now the name of the gear mod.

The gear and the models are in [Siegeworks](https://github.com/TG-HD2-MODS/HD2-Siegeworks-Mod), with [the plan](https://github.com/TG-HD2-MODS/HD2-Siegeworks-Mod/blob/main/docs/plan.md) and [the tests to do in game](https://github.com/TG-HD2-MODS/HD2-Siegeworks-Mod/blob/main/docs/in-game-tests.md). This repo is the framework.

`tests/run.sh <HellForge source folder> <clone of HD2-Siegeworks-Mod>` runs every check outside the game and builds `siegeworks.dll`, which is not in the repo. It also makes `src/tables.inc` from HellForge's lists. The source doesn't compile without that file, so run `python3 tools/gear_tables.py <HellForge source folder> src/tables.inc` first if you build it another way.

## Credits

- Made by TG.
- The solid walls come from the [Developer Section](https://github.com/riggs11/deck-crew-developer-section) by **Riggs**, its original author, and the **Deck Crew Modding Team**: one hidden box stretched to size. This is a modified version of that part, not the original. See LICENSE and NOTICE.
- How a mech is made to leave the ground was learned from [EXOLab](https://www.nexusmods.com/helldivers2/mods/18972).
- The suit follows **EXO-K Destrier**, and the guns that aim by themselves and their muzzle flashes follow **Backtalk**, both by **Cookie-oven** from [CookiesJar](https://cookie-oven.github.io/cookies-jar/index.html) (GPL-3.0).
- Runs on HellForge.
