#!/bin/sh
set -eu
LOG=build/smoke/trace_skip.log
mkdir -p build/smoke
tests/boot/run_bounded.sh 8 "$LOG" -- build/cmake/tanktics --game original/game --cd original/cd --headless \
  --trace-imports --trace-skip KERNEL32.dll!GetTickCount,KERNEL32.dll!EnterCriticalSection,KERNEL32.dll!LeaveCriticalSection
grep -q '\[imp\]' "$LOG" || { echo "FAIL: no imports traced"; exit 1; }
if grep -q 'GetTickCount' "$LOG"; then echo "FAIL: skip list did not filter GetTickCount"; exit 1; fi
echo PASS