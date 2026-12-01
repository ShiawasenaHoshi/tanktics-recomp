#!/bin/sh
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=${1:-$ROOT/build/cmake/tanktics}
LOG=${BOOT_LOG:-$ROOT/build/smoke/ctl_run.log}
REPLY=${CTL_REPLY:-$ROOT/build/smoke/ctl_reply.txt}
CMD=$(mktemp)
trap 'rm -f "$CMD"' EXIT
mkdir -p "$ROOT/build/smoke"
chmod +x "$ROOT/tests/boot/run_bounded.sh"
cat >"$CMD" <<EOF
wait 200
dump $ROOT/build/smoke/ctl200.bmp
frame
quit
EOF
: >"$REPLY"
: >"$LOG"
"$ROOT/tests/boot/run_bounded.sh" 90 "$LOG" -- sh -c 'exec 3>"$0"; exec "$@"' "$REPLY" \
  "$BIN" --game "$ROOT/original/game" --cd "$ROOT/original/cd" --headless --control - <"$CMD"
grep -q '^ok [0-9]* wait 200$' "$REPLY" || { echo "FAIL: missing wait ack"; cat "$REPLY"; exit 1; }
grep -q '^dumped [0-9]* '"$ROOT/build/smoke/ctl200.bmp"'$' "$REPLY" || { echo "FAIL: missing dump ack"; cat "$REPLY"; exit 1; }
grep -q '^ok [0-9]* frame$' "$REPLY" || { echo "FAIL: missing frame ack"; cat "$REPLY"; exit 1; }
grep -q '^ok [0-9]* quit$' "$REPLY" || { echo "FAIL: missing quit ack"; cat "$REPLY"; exit 1; }
test -f "$ROOT/build/smoke/ctl200.bmp" || { echo "FAIL: no ctl200.bmp"; exit 1; }
echo PASS