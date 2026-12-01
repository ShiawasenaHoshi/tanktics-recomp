#!/bin/sh
# --wide=1120: the battle view gets window 944, extent 1216, clip 1119; the tutorial still runs to the end.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
mkdir -p build/wide
sed 's|build/smoke/|build/wide/|g' tests/smoke/tutorial.txt > build/wide/tutorial.txt
tests/boot/run_bounded.sh 180 build/wide/fields.log -- \
    build/cmake/tanktics --game original/game --cd original/cd \
    --headless --no-audio --wide=1120 --script build/wide/tutorial.txt
grep -q '\[script\] quit' build/wide/fields.log || { echo "FAIL: no [script] quit"; exit 1; }
grep -q '\[wide\] view +0x14=944 +0x1c=1216 +0x12=1119' build/wide/fields.log \
    || { echo "FAIL: view fields"; grep '\[wide\]' build/wide/fields.log; exit 1; }
echo PASS
