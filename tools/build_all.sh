#!/usr/bin/env bash
# One-command build from scratch (macOS).
#
#   tools/build_all.sh [--android] [disc/IMAGE.mdf]
#
# --android: build the Android APK with your game data inside instead of the macOS binary
#            (build/android/tanktics-full.apk; needs the Android SDK/NDK, see README).
#
# Checks the prerequisites, then runs every step that is not done yet:
#   1. unpack the disc image into original/   (skipped if original/game/tankEngl.exe exists)
#   2. Ghidra export -> re/pcode               (skipped if re/pcode exists)
#   3. P-code -> C in build/gen
#   4. terrain tile shapes -> build/gen/terrain_shapes.h
#   5. CMake build -> build/cmake/tanktics   (or, with --android, the APK)
# Re-running is safe: finished one-time steps are skipped, the rest is rebuilt.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

GHIDRA="${GHIDRA_INSTALL_DIR:-$HOME/Tools/ghidra_12.2_PUBLIC}"
JDK="${JAVA_HOME:-/opt/homebrew/opt/openjdk/libexec/openjdk.jdk/Contents/Home}"
EXE="original/game/tankEngl.exe"
EXE_SHA="91420e7722daebd0adeb8d70aead274be577efc666f5c9a6d364848745679f87"

ANDROID=0
if [[ "${1:-}" == "--android" ]]; then ANDROID=1; shift; fi

step() { printf '\n==> %s\n' "$*"; }
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }

step "Checking prerequisites"
missing=()
for tool in python3 cmake unshield bsdtar; do
    command -v "$tool" >/dev/null 2>&1 || missing+=("$tool")
done
command -v cc >/dev/null 2>&1 || missing+=("cc (run: xcode-select --install)")
if ((ANDROID)); then
    # shellcheck source=android/env.sh
    source tools/android/env.sh
    [[ -d "$NDK" ]] || missing+=("Android NDK at $NDK (set NDK)")
    [[ -x "$BT/aapt2" ]] || missing+=("Android build-tools at $BT (set BT)")
    [[ -f "$SDK_PLATFORM/android.jar" ]] || missing+=("Android platform at $SDK_PLATFORM (set SDK_PLATFORM)")
    [[ -x "$JAVA_HOME/bin/keytool" ]] || missing+=("a JDK at $JAVA_HOME (set JAVA_HOME)")
fi
# The host build is needed in both modes (tools/hires/gen_shapes.sh runs the original routine on the Mac).
pkg-config --exists sdl2 2>/dev/null || [[ -d /opt/homebrew/include/SDL2 || -d /usr/local/include/SDL2 ]] \
    || missing+=("SDL2 (brew install sdl2-compat)")
((${#missing[@]} == 0)) || fail "missing: ${missing[*]}. See README, 'Build and run (macOS)', step 1."
python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))' || fail "Python 3.9 or newer is required"

if [[ ! -f "$EXE" ]]; then
    MDF="${1:-}"
    if [[ -z "$MDF" ]]; then
        MDF="$(ls disc/*.mdf 2>/dev/null | head -1 || true)"
    fi
    [[ -n "$MDF" && -f "$MDF" ]] || fail "no game files: put your disc image in disc/ (or pass it: tools/build_all.sh disc/TANKTICS.mdf)"
    step "Unpacking $MDF into original/"
    tools/prepare_game.sh "$MDF"
fi
[[ -f "$EXE" ]] || fail "$EXE not found after unpacking"
sha="$(shasum -a 256 "$EXE" | cut -d' ' -f1)"
if [[ "$sha" != "$EXE_SHA" ]]; then
    printf 'warning: %s is not the tested US 1.5 build (SHA-256 %s); continuing anyway\n' "$EXE" "$sha" >&2
fi

if [[ ! -d re/pcode ]]; then
    [[ -x "$GHIDRA/support/analyzeHeadless" ]] \
        || fail "Ghidra not found at $GHIDRA (set GHIDRA_INSTALL_DIR). See README step 2."
    [[ -x "$JDK/bin/java" ]] || fail "JDK not found at $JDK (brew install openjdk, or set JAVA_HOME)"
    if [[ "$(uname -m)" == "arm64" && ! -x "$GHIDRA/Ghidra/Features/Decompiler/os/mac_arm_64/decompile" ]]; then
        fail "Ghidra's native decompiler is not built for Apple Silicon. See README step 2."
    fi
    step "Ghidra export -> re/pcode (one time, about a minute)"
    JAVA_HOME="$JDK" tools/export.sh
fi

step "Generating C from P-code -> build/gen"
python3 -m tools.recomp gen re/pcode build/gen --overrides src/hires/overrides.txt --relocs src/hires/relocs.txt

step "Generating terrain tile shapes -> build/gen/terrain_shapes.h"
tools/hires/gen_shapes.sh

if ((ANDROID)); then
    step "Building the Android APK with your game data -> build/android/tanktics-full.apk"
    tools/android/build_apk.sh --with-data
    step "Done"
    echo "Install:  adb install -r build/android/tanktics-full.apk   (or copy the file to the phone)"
else
    step "Building -> build/cmake/tanktics"
    cmake -S . -B build/cmake >/dev/null
    cmake --build build/cmake -j"$(sysctl -n hw.ncpu 2>/dev/null || echo 8)"
    step "Done"
    echo "Run:  build/cmake/tanktics --game original/game --cd original/cd --wide=856"
fi
