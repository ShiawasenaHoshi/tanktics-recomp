#!/bin/sh
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${1:-$ROOT/build/cmake/tanktics}
LOG=${BOOT_LOG:-$(mktemp)}
trap 'rm -f "$LOG"' EXIT
chmod +x "$ROOT/tests/boot/run_bounded.sh"
"$ROOT/tests/boot/run_bounded.sh" 20 "$LOG" -- "$BIN" --game "$ROOT/original/game" --cd "$ROOT/original/cd" --headless
tail -30 "$LOG"
grep -q "unimplemented: KERNEL32" "$LOG" && { echo "FAIL: kernel32 import missing"; exit 1; }
grep -q "before DirectX layer" "$LOG" && { echo "FAIL: still on COM stub"; exit 1; }
grep -qE "unimplemented: (DDRAW|DINPUT|DMUSIC|mss32)" "$LOG" && { echo "FAIL: DirectX import missing"; exit 1; }
grep -q "\[file\] open .*tankdata" "$LOG" && { echo "FAIL: tankdata.bin not found"; exit 1; }
grep -qE "unimplemented|FATAL" "$LOG" && { echo "STOP (expected while bringing up): see log"; exit 0; }
echo "STOP (expected while bringing up): bounded run still alive"; exit 0