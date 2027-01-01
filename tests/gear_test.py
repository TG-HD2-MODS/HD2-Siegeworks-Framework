"""tools/gear.py has to notice each of these mistakes. Usage: gear_test.py <HellForge> <folder of the gear>."""
import json, shutil, sys, tempfile
from pathlib import Path
root = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(root / "tools"))
import gear

game, mods = gear.Game(sys.argv[1]), Path(sys.argv[2])
MISTAKES = [("part minigun_mech EXO45_PATRIOT_EXOSUIT", "part minigun_mech EXO51_LUMBERER_EXOSUIT", "premium"),
            ("gun hand_cannon P2_PEACEMAKER", "gun hand_cannon P4_SENATOR", "premium"),
            ("call mortar380_call AM12_MORTAR_SENTRY", "call mortar380_call AFLAM40_FLAME_SENTRY", "premium"),
            ("round belt_ap 241", "round belt_ap 314", "premium"),
            ("  mount 0 @minigun_left", "  mount 0 @siege_gun", "does not fit slot 0"),
            ("  seat 2 @fortress_left", "  seat 1 @fortress_left", "leaves empty"),
            ("part fortress_rear 0xA970CBA66FBEAA11", "part fortress_rear 0x439F9E65C18567DA", "no seat of its own"),
            ("# The FLAM-40, for its fire and its sound.", "round spare 312", "not held"),
            ("round belt_ball 241", "round belt_ball 241\nround lonely 241", "nothing uses it"),
            ("as 0x1FA1F596769225C2", "as EXO51_LUMBERER_EXOSUIT", "premium")]
bad = 0
unlisted = gear.Gear(mods / "siege-burner")
unlisted.data = {"patches": []}
if not any("package of the mod's own" in b for b in gear.check(game, unlisted)):
    bad += 1
    print("NOT NOTICED: a mod without a package")
wrong = gear.Gear(mods / "super-heavy")
wrong.data = json.loads(json.dumps(wrong.data).replace("0x6E68194B95D60145", "0x4C786785C79D44E7"))
if not any("belt_rifle: its model" in b for b in gear.check(game, wrong)):
    bad += 1
    print("NOT NOTICED: a gun's own id in place of its model's")
for old, new, says in MISTAKES:
    with tempfile.TemporaryDirectory() as d:
        copy = Path(d) / "gear"
        shutil.copytree(mods / "super-heavy", copy)
        text = (copy / "gear.txt").read_text()
        assert text.count(old) >= 1, old
        (copy / "gear.txt").write_text(text.replace(old, new, 1))
        if not any(says in b for b in gear.check(game, gear.Gear(copy))):
            bad += 1
            print(f"NOT NOTICED: {new}")
print(f"gear check: {len(MISTAKES) + 2 - bad} of {len(MISTAKES) + 2} mistakes noticed")
sys.exit(bad > 0)
