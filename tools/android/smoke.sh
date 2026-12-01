#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
source "$ROOT/tools/android/env.sh"

OUT="$ROOT/build/android"
mkdir -p "$OUT"
APK="$OUT/tanktics.apk"
PKG=com.tanktics.port
ACTIVITY="${PKG}/android.app.NativeActivity"

EMU_STARTED=0
cleanup() {
  if [[ "$EMU_STARTED" -eq 1 ]]; then
    "$ADB" emu kill 2>/dev/null || true
  fi
}
trap cleanup EXIT

wait_prop() {
  local key="$1" val="$2" max="$3"
  local i=0
  while [[ "$i" -lt "$max" ]]; do
    if [[ "$("$ADB" shell getprop "$key" 2>/dev/null | tr -d '\r')" == "$val" ]]; then
      return 0
    fi
    sleep 2
    i=$((i + 2))
  done
  echo "Timeout waiting for $key=$val" >&2
  return 1
}

screen_landscape_wh() {
  local line rw rh rot disp_w disp_h
  line="$("$ADB" shell wm size 2>/dev/null | tr -d '\r' | grep -E 'Physical size|Override size' | tail -1)"
  if [[ "$line" =~ ([0-9]+)x([0-9]+) ]]; then
    rw="${BASH_REMATCH[1]}"
    rh="${BASH_REMATCH[2]}"
  else
    rw=2992
    rh=1344
  fi
  rot="$("$ADB" shell dumpsys input 2>/dev/null | tr -d '\r' | grep -m1 'SurfaceOrientation' | grep -oE '[0-9]+' | head -1 || true)"
  if [[ -z "$rot" ]]; then
    rot="$("$ADB" shell dumpsys display 2>/dev/null | tr -d '\r' | grep -m1 'mRotation=' | sed -n 's/.*mRotation=ROTATION_\([0-9]\).*/\1/p')"
  fi
  if [[ "$rot" == "1" || "$rot" == "3" ]]; then
    disp_w="$rw"
    disp_h="$rh"
  else
    disp_w="$(( rw > rh ? rw : rh ))"
    disp_h="$(( rw < rh ? rw : rh ))"
  fi
  echo "$disp_w $disp_h"
}

letterbox_geom() {
  local sw="$1" sh="$2" buf_w buf_h x_off y_off
  if (( sw * 3 < sh * 4 )); then
    buf_w=640
    buf_h=$(( (640 * sh + sw / 2) / sw ))
    (( buf_h < 480 )) && buf_h=480
    x_off=0
    y_off=$(( (buf_h - 480) / 2 ))
  else
    buf_h=480
    buf_w=$(( (480 * sw + sh / 2) / sh ))
    (( buf_w < 640 )) && buf_w=640
    x_off=$(( (buf_w - 640) / 2 ))
    y_off=0
  fi
  echo "$buf_w $buf_h $x_off $y_off"
}

map_game_xy() {
  local gx="$1" gy="$2" sw="$3" sh="$4"
  local buf_w buf_h x_off y_off
  read -r buf_w buf_h x_off y_off <<<"$(letterbox_geom "$sw" "$sh")"
  if (( x_off > 0 )); then
    echo $(( (gx + x_off) * sw / buf_w )) $(( gy * sh / buf_h ))
  else
    echo $(( gx * sw / buf_w )) $(( (gy + y_off) * sh / buf_h ))
  fi
}

if ! "$ADB" devices 2>/dev/null | grep -qE '^[[:alnum:]_-]+[[:space:]]+device$'; then
  echo "Starting emulator Pixel_8_Pro …"
  "$EMU" -avd Pixel_8_Pro -no-window -no-audio -no-boot-anim -no-snapshot-save &
  EMU_STARTED=1
  "$ADB" wait-for-device
fi

wait_prop sys.boot_completed 1 180

test -f "$APK" || { echo "Missing $APK — run tools/android/build_apk.sh" >&2; exit 1; }

"$ADB" install -r "$APK"
"$ROOT/tools/android/push_data.sh"

"$ADB" shell am force-stop "$PKG" 2>/dev/null || true
"$ADB" logcat -c 2>/dev/null || true
"$ADB" shell am start -n "$ACTIVITY"
sleep 25

if "$ADB" logcat -d -s tanktics 2>/dev/null | grep -q 'Permission denied'; then
  echo "FAIL: cannot read tankEngl.exe (use push_data.sh run-as path)" >&2
  exit 1
fi

"$ADB" exec-out screencap -p > "$OUT/menu.png"
test -s "$OUT/menu.png" || { echo "menu.png empty" >&2; exit 1; }

read -r SW SH <<<"$(screen_landscape_wh)"
read -r X1 Y1 <<<"$(map_game_xy 320 218 "$SW" "$SH")"
read -r X2 Y2 <<<"$(map_game_xy 150 180 "$SW" "$SH")"
echo "Swipe ($X1,$Y1) -> ($X2,$Y2) on ${SW}x${SH} (game 320,218 -> 150,180)"

"$ADB" shell input swipe "$X1" "$Y1" "$X2" "$Y2" 1500

sleep 8

"$ADB" exec-out screencap -p > "$OUT/after.png"
test -s "$OUT/after.png" || { echo "after.png empty" >&2; exit 1; }

"$ADB" logcat -d -s tanktics > "$OUT/logcat.txt" || true

if cmp -s "$OUT/menu.png" "$OUT/after.png"; then
  echo "FAIL: menu.png and after.png are identical" >&2
  exit 1
fi

if grep -qE 'FATAL|AndroidRuntime.*FATAL' "$OUT/logcat.txt" 2>/dev/null; then
  echo "FAIL: FATAL in tanktics logcat" >&2
  grep -E 'FATAL|AndroidRuntime' "$OUT/logcat.txt" | head -20 >&2
  exit 1
fi

if grep -qi 'signal [0-9]' "$OUT/logcat.txt" 2>/dev/null; then
  echo "WARN: possible signal in logcat" >&2
fi

echo "Smoke OK: $OUT/menu.png $OUT/after.png $OUT/logcat.txt"
trap - EXIT