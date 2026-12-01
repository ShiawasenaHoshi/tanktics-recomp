#!/bin/sh
# Использование: tools/prepare_game.sh disc/TANKTICS.mdf
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
MDF=$1
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
python3 -I "$ROOT/tools/mdf2iso.py" "$MDF" "$TMP/disc.iso"
rm -rf "$ROOT/original/cd" && mkdir -p "$ROOT/original/cd"
(cd "$ROOT/original/cd" && bsdtar -xf "$TMP/disc.iso")
chmod -R u+rw "$ROOT/original/cd"
mkdir -p "$TMP/cab"
unshield -d "$TMP/cab" x "$ROOT/original/cd/install/data1.cab" >/dev/null
rm -rf "$ROOT/original/game" && mkdir -p "$ROOT/original/game"
cp -R "$TMP/cab/Program_Executable_Files/." "$ROOT/original/game/"
mkdir -p "$TMP/user"
unshield -d "$TMP/user" x "$ROOT/original/cd/install/_user1.cab" >/dev/null
cp "$TMP/user/USERSETUP_0009OSIND/Tank.ini" "$ROOT/original/game/"
cp "$TMP/user/USERSETUP_0009OSIND/HSTABLE" "$ROOT/original/game/"
MDS="${MDF%.mdf}.mds"
if [ -f "$MDS" ]; then
  python3 -I "$ROOT/tools/mds_tracks.py" "$MDS" "$MDF" "$ROOT/original/cd/audio"
else
  echo "skip cd/audio: no $MDS"
fi
echo "ok: original/cd and original/game"