#!/bin/sh
# Wide battle: --wide=1120 tutorial frames are 1120x480, the wide strip has real content,
# and the left frame matches the normal-mode dump. Run test_hires_bigbuf.sh first (off/ dumps).
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
cd "$ROOT"

FRAMES="0800 1100 1250 1550 2300"
dir=build/hires_cmp/wide
mkdir -p "$dir"
for f in $FRAMES; do rm -f "$dir/tut_${f}.bmp"; test -f "build/hires_cmp/off/tut_${f}.bmp" || { echo "FAIL: run test_hires_bigbuf.sh first"; exit 1; }; done
sed 's|build/smoke/|build/hires_cmp/wide/|g' tests/smoke/tutorial.txt > build/hires_cmp/tutorial_wide.txt
tests/boot/run_bounded.sh 180 build/hires_cmp/wide.log -- \
    build/cmake/tanktics --game original/game --cd original/cd \
    --headless --no-audio --wide=1120 --script build/hires_cmp/tutorial_wide.txt
grep -q '\[script\] quit' build/hires_cmp/wide.log || { echo "FAIL: no [script] quit"; exit 1; }
for f in $FRAMES; do
    grep -q "dumped to build/hires_cmp/wide/tut_${f}.bmp" build/hires_cmp/wide.log || { echo "FAIL: no dump tut_${f}"; exit 1; }
done

python3 - <<'PY'
import sys
import numpy as np
from PIL import Image
d = "build/hires_cmp"
frames = "0800 1100 1250 1550 2300".split()
im = {f: np.asarray(Image.open(f"{d}/wide/tut_{f}.bmp").convert("RGB")) for f in frames}
ok = True
for f, a in im.items():
    if a.shape != (480, 1120, 3):
        print(f"FAIL {f}: shape {a.shape}"); ok = False
if not ok: sys.exit(1)
strip = lambda f: im[f][8:472, 640:1112]
n = len({tuple(p) for p in strip("1550").reshape(-1, 3)})
if n < 16: print(f"FAIL: strip has {n} colours"); ok = False
if (strip("1100") == strip("1550")).all(): print("FAIL: strip equal in 1100 and 1550"); ok = False
for f in frames:
    off = np.asarray(Image.open(f"{d}/off/tut_{f}.bmp").convert("RGB"))
    df = (im[f][:, :168] != off[:, :168]).any(axis=2)
    # the radar (y < 160) draws the wider view rectangle, so a few pixels there may differ
    if df[160:].any() or df[:160].sum() > 200:
        print(f"FAIL {f}: left frame differs from normal ({int(df.sum())} px)"); ok = False
# Wide terrain/water check for frames taken after the camera scrolled (1250, 1550).
# 1) The lake must be drawn in the strip x 640..1111 (blue water pixels; ~44000 when correct, ~20 when the
#    water visibility cull (0x40a820, bounds from +0x18 = 640) is not widened: the lake stays black).
# 2) No vertical terrain edge in x 900..1104: per column, rows where a black pixel has a non-black pixel 2 px
#    to its left must stay below 8 (a diagonal map edge gives 1-3; a tile-column "sawtooth" gives dozens).
for f in ("1250", "1550"):
    a = im[f].astype(int)
    blk = a.sum(axis=2) == 0
    water = (a[..., 0] == 0) & (a[..., 1] >= 80) & (a[..., 2] >= 240)
    nw = int(water[8:472, 640:1112].sum())
    worst = max(int((blk[8:472, x] & ~blk[8:472, x - 2]).sum()) for x in range(900, 1105))
    print(f"frame {f}: water px {nw}, worst vertical edge {worst}")
    if nw < 3000: print(f"FAIL {f}: lake not drawn in the wide strip"); ok = False
    if worst >= 8: print(f"FAIL {f}: vertical sawtooth edge ({worst} rows)"); ok = False
sys.exit(0 if ok else 1)
PY
echo PASS
