#!/usr/bin/env bash
# Generates build/gen/terrain_shapes.h by running the original terrain function (0x4bd500)
# under the host build and recording its output. Run after `python3 -m tools.recomp gen ...`
# and before building the game (host or Android). Needs original/game/tankEngl.exe.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build/cmake}"
EXE="${1:-$ROOT/original/game/tankEngl.exe}"
OUT="$ROOT/build/gen/terrain_shapes.h"

[[ -f "$ROOT/build/gen/funcs.h" ]] || { echo "build/gen is empty: run 'python3 -m tools.recomp gen re/pcode build/gen --overrides src/hires/overrides.txt --relocs src/hires/relocs.txt' first" >&2; exit 1; }
[[ -f "$EXE" ]] || { echo "missing $EXE" >&2; exit 1; }

cmake -S "$ROOT" -B "$BUILD" >/dev/null
cmake --build "$BUILD" -j8 --target capture_shapes
"$BUILD/capture_shapes" "$EXE" > "$OUT.tmp"
mv "$OUT.tmp" "$OUT"
echo "wrote $OUT"
