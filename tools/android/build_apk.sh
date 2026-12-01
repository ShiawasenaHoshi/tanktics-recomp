#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
source "$ROOT/tools/android/env.sh"

WITH_DATA=0
for arg in "$@"; do
  case "$arg" in
    --with-data) WITH_DATA=1 ;;
    *)
      echo "Unknown option: $arg (use --with-data for embedded game data)" >&2
      exit 1
      ;;
  esac
done

OUT="$ROOT/build/android"
mkdir -p "$OUT"

cmake -S "$ROOT" -B "$OUT" -G "Unix Makefiles" \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-26 \
  -DTANKTICS_PLATFORM=android \
  -DCMAKE_BUILD_TYPE=Release

cmake --build "$OUT" -j8 --target tanktics

SO="$OUT/libtanktics.so"
test -f "$SO"

"$BT/aapt2" compile --dir "$ROOT/android/res" -o "$OUT/res.zip"
"$BT/aapt2" link -o "$OUT/base.apk" -I "$SDK_PLATFORM/android.jar" \
  --manifest "$ROOT/android/AndroidManifest.xml" -R "$OUT/res.zip"

if [[ "$WITH_DATA" -eq 1 ]]; then
  STAGING="$OUT/staging-full"
  ZIP_BASE="$OUT/base-with-lib-full.apk"
  ALIGNED="$OUT/aligned-full.apk"
  FINAL="$OUT/tanktics-full.apk"
  GAME_SRC="$ROOT/original/game"
  CD_ICO="$ROOT/original/cd/TANKTICS.ICO"
  AUDIO_SRC="$ROOT/original/cd/audio"
  if [[ ! -d "$GAME_SRC" ]]; then
    echo "Missing game data: $GAME_SRC (required for --with-data)" >&2
    exit 1
  fi
  if [[ ! -f "$CD_ICO" ]]; then
    echo "Missing $CD_ICO (required for --with-data)" >&2
    exit 1
  fi
else
  STAGING="$OUT/staging"
  ZIP_BASE="$OUT/base-with-lib.apk"
  ALIGNED="$OUT/aligned.apk"
  FINAL="$OUT/tanktics.apk"
fi

rm -rf "$STAGING"
mkdir -p "$STAGING/lib/arm64-v8a"
unzip -q -o "$OUT/base.apk" -d "$STAGING"
cp "$SO" "$STAGING/lib/arm64-v8a/libtanktics.so"

if [[ "$WITH_DATA" -eq 1 ]]; then
  ASSETS="$STAGING/assets"
  mkdir -p "$ASSETS/cd"
  cp -R "$GAME_SRC" "$ASSETS/game"
  cp "$CD_ICO" "$ASSETS/cd/TANKTICS.ICO"
  if [[ -d "$AUDIO_SRC" ]]; then
    cp -R "$AUDIO_SRC" "$ASSETS/cd/audio"
  fi

  MANIFEST="$ASSETS/manifest.txt"
  : > "$MANIFEST"
  while IFS= read -r -d '' f; do
    rel="${f#"$ASSETS"/}"
    rel="${rel//\\//}"
    case "$rel" in
      manifest.txt|data_version.txt) continue ;;
    esac
    base_name="${rel##*/}"
    [[ "$base_name" == .* ]] && continue
    size=$(stat -f%z "$f" 2>/dev/null || stat -c%s "$f")
    printf '%s %s\n' "$rel" "$size" >> "$MANIFEST"
  done < <(find "$ASSETS" -type f -print0)
  LC_ALL=C sort -t' ' -k1,1 -o "$MANIFEST" "$MANIFEST"

  HASH=$(shasum -a 256 "$MANIFEST" | awk '{print $1}')
  echo "$HASH" > "$ASSETS/data_version.txt"
fi

( cd "$STAGING" && zip -0 -q -r "$ZIP_BASE" . )

"$BT/zipalign" -P 16 -f 4 "$ZIP_BASE" "$ALIGNED"

KS="${HOME}/.android/debug.keystore"
if [[ ! -f "$KS" ]]; then
  keytool -genkeypair -v -keystore "$KS" -alias androiddebugkey \
    -keyalg RSA -keysize 2048 -validity 10000 \
    -storepass android -keypass android \
    -dname "CN=Android Debug,O=Android,C=US"
fi

"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android \
  --out "$FINAL" "$ALIGNED"

"$BT/apksigner" verify "$FINAL"
"$BT/zipalign" -c -P 16 4 "$FINAL"
echo "APK: $FINAL"