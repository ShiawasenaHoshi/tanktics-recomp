#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
source "$ROOT/tools/android/env.sh"

PKG=com.tanktics.port
GAME_SRC="$ROOT/original/game"
CD_SRC="$ROOT/original/cd/TANKTICS.ICO"
AUDIO_SRC="$ROOT/original/cd/audio"
TMP=/data/local/tmp/tanktics_data_push

if [[ ! -d "$GAME_SRC" ]]; then
  echo "Missing game data: $GAME_SRC (run scripts/prepare_game.sh?)" >&2
  exit 1
fi
if [[ ! -f "$CD_SRC" ]]; then
  echo "Missing $CD_SRC" >&2
  exit 1
fi

"$ADB" wait-for-device

if ! "$ADB" shell run-as "$PKG" true 2>/dev/null; then
  echo "run-as $PKG failed (install debuggable APK first)" >&2
  exit 1
fi

# Game paths use internalDataPath/files/{game,cd} (see platform/android.c); run-as cannot seed externalDataPath.
"$ADB" shell rm -rf "$TMP" && "$ADB" shell mkdir -p "$TMP/game" "$TMP/cd"
if [[ -d "$AUDIO_SRC" ]]; then
  "$ADB" shell mkdir -p "$TMP/cd/audio"
fi
"$ADB" push "$GAME_SRC/." "$TMP/game/"
"$ADB" push "$CD_SRC" "$TMP/cd/"
if [[ -d "$AUDIO_SRC" ]]; then
  "$ADB" push "$AUDIO_SRC/." "$TMP/cd/audio/"
fi

"$ADB" shell run-as "$PKG" rm -rf files/game files/cd
"$ADB" shell run-as "$PKG" mkdir -p files/game files/cd
"$ADB" shell run-as "$PKG" cp -r "$TMP/game" files/
"$ADB" shell run-as "$PKG" cp "$TMP/cd/TANKTICS.ICO" files/cd/
if [[ -d "$AUDIO_SRC" ]]; then
  "$ADB" shell run-as "$PKG" mkdir -p files/cd/audio
  "$ADB" shell run-as "$PKG" cp -r "$TMP/cd/audio" files/cd/
fi
"$ADB" shell rm -rf "$TMP"

echo "Game data installed under app files/ via /data/local/tmp + run-as"