#!/bin/sh
# Menu frames 300/500: normal vs --hires-bigbuf must match (picture blit pitch).
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
cd "$ROOT"

DIR=build/hires_cmp/menu_frames
mkdir -p "$DIR"
SCRIPT="$DIR/tutorial_menu.txt"
python3 - "$DIR" <<'PY'
import re, sys
out_dir = sys.argv[1]
steps = []
for ln in open("tests/smoke/tutorial.txt"):
    if re.search(r"\bdump\b", ln) or re.search(r"\bquit\b", ln):
        continue
    m = re.match(r"(\d+)\s", ln)
    if m and int(m.group(1)) > 500:
        continue
    steps.append((int(m.group(1)), ln.rstrip()))
steps.append((300, f"300 dump {out_dir}/norm_f300.bmp"))
steps.append((500, f"500 dump {out_dir}/norm_f500.bmp"))
steps.append((510, "510 quit"))
steps.sort(key=lambda t: (t[0], t[1]))
open(f"{out_dir}/tutorial_menu.txt", "w").writelines(s[1] + "\n" for s in steps)
PY

cp "$SCRIPT" "$DIR/tutorial_bigbuf.txt"
sed -i '' "s|$DIR/norm_|$DIR/big_|g" "$DIR/tutorial_bigbuf.txt" 2>/dev/null \
    || sed -i "s|$DIR/norm_|$DIR/big_|g" "$DIR/tutorial_bigbuf.txt"

run_side() {
    side=$1
    script=$2
    shift 2
    log="build/hires_cmp/menu_${side}.log"
    tests/boot/run_bounded.sh 150 "$log" -- \
        build/cmake/tanktics --game original/game --cd original/cd \
        --headless --no-audio "$@" --script "$script"
}

run_side norm "$SCRIPT"
run_side bigbuf "$DIR/tutorial_bigbuf.txt" ${HIRES_SIDE_ARGS:---hires-bigbuf}

CROP=""
case "${HIRES_SIDE_ARGS:-}" in *--wide=*) CROP="--crop-center 640" ;; esac
for f in f300 f500; do
    if ! out=$(python3 tools/hires/cmpframes.py $CROP "$DIR/norm_${f}.bmp" "$DIR/big_${f}.bmp" 2>&1); then
        echo "menu $f: $out"
        echo "FAIL: menu $f not identical (expected 0 mismatches)" >&2
        exit 1
    fi
    echo "menu $f: 0 mismatches"
done
echo PASS: menu frames 300/500 identical norm vs bigbuf