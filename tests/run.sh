#!/bin/sh
# Runs every check there is outside the game, with the real gear. Usage: tests/run.sh <HellForge> <siegeworks>
# <siegeworks> is a clone of HD2-Siegeworks-Mod, where the gear is. ZIG: the zig command (HellForge pins 0.17.0).
set -e
forge=$(cd "$1" && pwd)
gear=$(cd "$2/gear" && pwd)
cd "$(dirname "$0")/.."
sdk="$forge/native/mod-sdk"
out=$(mktemp -d)
mkdir "$out/save"
python3 tools/gear.py "$forge" "$gear"/*
python3 tests/gear_test.py "$forge" "$gear"
python3 tests/pack_test.py
python3 tools/gear_tables.py "$forge" src/tables.inc
$ZIG cc -std=c11 -target x86_64-windows-gnu -shared -O2 -Wall -Werror -Wno-unused-parameter -s -I "$sdk" -o siegeworks.dll src/*.c -luser32
rm -f ./*.lib ./*.pdb
echo "dll ok"
dotnet run --project tests/hellforge_check -c Release -p:HellForge="$forge" -- . "$gear"/*
gcc -g -fsanitize=address,undefined -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Werror -Isrc -I"$sdk" '-D__declspec(x)=' tests/works_test.c src/*.c -lm -pthread -o "$out/works"
gcc -g -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Isrc -I"$sdk" '-D__declspec(x)=' tests/solid_test.c src/solid.c -lm -o "$out/solid"
"$out/solid"
gcc -g -fsanitize=address,undefined -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Werror -Isrc -I"$sdk" '-D__declspec(x)=' tests/suit_test.c src/suit.c src/watch.c -lm -o "$out/suit"
"$out/suit"
gcc -g -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-unused-parameter -pthread -I"$sdk" '-D__declspec(x)=' tests/tables_test.c -o "$out/tables"
"$out/tables"
LOCALAPPDATA="$out/save" ASAN_OPTIONS=detect_leaks=0 "$out/works" "$gear/super-heavy" "$gear/siege-burner"
rm -r "$out"
