#!/bin/sh
set -eu
mkdir -p build/smoke
WAV=build/audio_menu.wav
rm -f "$WAV"
tests/boot/run_bounded.sh 90 build/smoke/run_audio.log -- build/cmake/tanktics --game original/game --cd original/cd \
  --headless --audio-dump "$WAV" --script tests/smoke/menu.txt
grep -q '\[script\] quit' build/smoke/run_audio.log || { echo "FAIL: did not reach quit"; tail -30 build/smoke/run_audio.log; exit 1; }
test -f "$WAV" || { echo "FAIL: no WAV"; exit 1; }
python3 - "$WAV" <<'PY'
import struct, sys, math
path = sys.argv[1]
with open(path, "rb") as f:
    data = f.read()
if len(data) < 44:
    raise SystemExit("FAIL: WAV too small")
if data[0:4] != b"RIFF" or data[8:12] != b"WAVE":
    raise SystemExit("FAIL: not WAVE")
data_size = struct.unpack_from("<I", data, 40)[0]
if data_size <= 0:
    raise SystemExit("FAIL: WAV data size 0")
pcm = data[44:]
if len(pcm) < data_size:
    raise SystemExit("FAIL: truncated PCM")
pcm = pcm[:data_size]
ns = len(pcm) // 2
samps = struct.unpack("<%dh" % ns, pcm[: ns * 2])
if not samps:
    raise SystemExit("FAIL: no samples")
mean_sq = sum(s * s for s in samps) / len(samps)
rms = math.sqrt(mean_sq)
print("RMS=%.2f" % rms)
PY
for f in frame200 hover after_click sub_late; do
  test -f "build/smoke/$f.bmp" || { echo "FAIL: no $f.bmp"; tail -30 build/smoke/run_audio.log; exit 1; }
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
if [ -f original/cd/audio/tracks.txt ]; then
  RMS=$(python3 - "$WAV" <<'PY'
import struct, sys, math
with open(sys.argv[1], "rb") as f:
    data = f.read()
data_size = struct.unpack_from("<I", data, 40)[0]
pcm = data[44:44+data_size]
ns = len(pcm) // 2
samps = struct.unpack("<%dh" % ns, pcm[: ns * 2])
rms = math.sqrt(sum(s * s for s in samps) / len(samps))
print("%.2f" % rms)
PY
  )
  awk -v r="$RMS" 'BEGIN { if (r+0 < 50) exit 1 }' || { echo "FAIL: RMS $RMS < 50 (expected music)"; exit 1; }
fi
echo PASS