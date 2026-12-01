#!/bin/sh
set -eu
mkdir -p build/smoke
tests/boot/run_bounded.sh 90 build/smoke/run.log -- build/cmake/tanktics --game original/game --cd original/cd --headless --script tests/smoke/menu.txt
grep -q '\[script\] quit' build/smoke/run.log || { echo "FAIL: did not reach quit"; tail -30 build/smoke/run.log; exit 1; }
for f in frame200 hover after_click sub_late; do
  test -f "build/smoke/$f.bmp" || { echo "FAIL: no $f.bmp"; tail -30 build/smoke/run.log; exit 1; }
  if [ -f "re/reference/$f.bmp" ]; then
    cmp -s "build/smoke/$f.bmp" "re/reference/$f.bmp" || { echo "FAIL: $f differs from reference"; exit 1; }
  fi
done
cmp -s build/smoke/frame200.bmp build/smoke/after_click.bmp && { echo "FAIL: still on main menu (after_click == frame200)"; exit 1; }
cmp -s build/smoke/hover.bmp build/smoke/after_click.bmp && { echo "FAIL: after_click same as hover"; exit 1; }
cmp -s build/smoke/frame200.bmp build/smoke/sub_late.bmp && cmp -s build/smoke/after_click.bmp build/smoke/sub_late.bmp && {
  echo "FAIL: frozen main menu (after_click == sub_late == frame200)";
  exit 1;
}
echo PASS