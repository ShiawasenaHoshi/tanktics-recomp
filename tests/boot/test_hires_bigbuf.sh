#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
cd "$ROOT"

FRAMES="0800 1100 1250 1550 2300"

prepare_side() {
    side=$1
    dir="build/hires_cmp/$side"
    mkdir -p "$dir"
    for f in $FRAMES; do
        rm -f "$dir/tut_${f}.bmp"
    done
    rm -f "$dir"/diff_*.png "$dir"/*_diff.png
}

require_dumps() {
    side=$1
    log="build/hires_cmp/${side}.log"
    if ! grep -q '\[script\] quit' "$log"; then
        echo "FAIL: $side log has no [script] quit"
        exit 1
    fi
    for f in $FRAMES; do
        if ! grep -q "dumped to build/hires_cmp/${side}/tut_${f}.bmp" "$log"; then
            echo "FAIL: $side log has no dump of tut_${f}.bmp"
            exit 1
        fi
    done
}

run_side() {
    side=$1
    shift
    prepare_side "$side"
    tests/boot/run_bounded.sh 180 "build/hires_cmp/${side}.log" -- \
        build/cmake/tanktics --game original/game --cd original/cd \
        --headless --no-audio "$@" --script "build/hires_cmp/tutorial_${side}.txt"
    require_dumps "$side"
}

mkdir -p build/hires_cmp
sed 's|build/smoke/|build/hires_cmp/off/|g' tests/smoke/tutorial.txt > build/hires_cmp/tutorial_off.txt
sed 's|build/smoke/|build/hires_cmp/big/|g' tests/smoke/tutorial.txt > build/hires_cmp/tutorial_big.txt

run_side off
run_side big ${HIRES_SIDE_ARGS:---hires-bigbuf}

fail=0
for f in $FRAMES; do
    off="build/hires_cmp/off/tut_${f}.bmp"
    big="build/hires_cmp/big/tut_${f}.bmp"
    test -f "$off" || { echo "FAIL: missing $off"; fail=1; continue; }
    test -f "$big" || { echo "FAIL: missing $big"; fail=1; continue; }
    if python3 tools/hires/cmpframes.py "$off" "$big"; then
        echo "OK tut_${f}"
    else
        echo "FAIL tut_${f}"
        fail=1
    fi
done
if [ "$fail" -ne 0 ]; then
    echo FAIL
    exit 1
fi
echo PASS
