<img src="docs/media/icon.png" width="96" align="right" alt="Tanktics Recomp icon">

# Tanktics Recomp

A native port of **Tanktics** (DMA Design / Interplay, 1999) to macOS and Android, built by **static recompilation**. The game's x86 machine code is translated to C. Windows, DirectDraw, DirectInput and the Miles Sound System are replaced by a small host layer.

The repository contains **no game code and no game data**. You need your own copy of the game. The C translation is generated on your machine from your own `tankEngl.exe`.

<p align="center">
  <img src="docs/media/android-battle.png" width="49%" alt="Wide battle view on an Android phone, with the on-screen joystick and buttons">
  <img src="docs/media/android-flight.gif" width="49%" alt="Flying the crane with the touch joystick">
</p>

## Status

| | macOS (Apple Silicon) | Android (arm64) |
|---|---|---|
| Menus | ✅ | ✅ |
| Training, level 1 | ✅ | ✅ |
| Other training levels | not tested | not tested |
| Campaign, level 1 | ✅ | ✅ |
| Other campaign levels | not tested | not tested |
| Sound effects and CD music | ✅ | ✅ |
| Widescreen at 1× scale (more of the battlefield, no stretching) | ✅ `--wide=W` | ✅ automatic |
| Controls | mouse and keyboard | touch joystick and buttons |

Only the first level of the training and the first level of the campaign have been played through; the other levels are not tested. Tested on the US version 1.5: `tankEngl.exe`, SHA-256 `91420e7722daebd0adeb8d70aead274be577efc666f5c9a6d364848745679f87`. A Wii port is planned. Known gaps and ideas are in [docs/backlog.md](docs/backlog.md).

## How it works

```
your disc ──► tankEngl.exe ──► Ghidra (headless) ──► P-code ──► tools/recomp ──► C (build/gen, local only)
                                                                                     │
       runtime/ (CPU state, x87, memory)  ◄──────────────────────────────────────────┘
       win32/ dx/ audio/ (Win32, DirectX and Miles replacements)
       platform/ (SDL2 on desktop, NativeActivity on Android)
```

- **`tools/recomp`** turns Ghidra's P-code into C, one function per guest function. Guest memory is a flat 32-bit space, and every access goes through one set of macros. This is also the seam for big-endian hosts such as the Wii.
- **`runtime/`, `win32/`, `dx/`, `audio/`** are the "fake Windows": about 250 imported functions, re-implemented on top of the host.
- **`src/hires/`** holds host overrides of a few game functions, used for the widescreen mode. Each override is checked against the original function by differential tests (`tests/c/test_hires_*`).

See [docs/superpowers/specs/2026-11-29-recompiler-design.md](docs/superpowers/specs/2026-11-29-recompiler-design.md) for the design, and [docs/bringup-log.md](docs/bringup-log.md) for the bugs found along the way.

## Build and run (macOS)

The one-time Ghidra export is the slowest step (under a minute on an M-series Mac).

**1. Tools.** Install the Xcode Command Line Tools (`xcode-select --install`), Python 3.9 or newer, and [Homebrew](https://brew.sh). Then:

```bash
brew install cmake unshield sdl2-compat binutils node openjdk
```

**2. Ghidra 12.2.**
- Download `ghidra_12.2_PUBLIC` from the [official releases](https://github.com/NationalSecurityAgency/ghidra/releases) and unpack it to `~/Tools/ghidra_12.2_PUBLIC`.
- If you unpack it elsewhere, set `GHIDRA_INSTALL_DIR`.
- `tools/export.sh` uses Homebrew's OpenJDK; set `JAVA_HOME` to use another JDK.
- On Apple Silicon the release ships no native decompiler, so build it once:

```bash
cd ~/Tools/ghidra_12.2_PUBLIC/Ghidra/Features/Decompiler/src/decompile/cpp
mkdir -p ghi_opt sla_opt com_opt
make -j8 ghidra_opt sleigh_opt ARCH_TYPE="-arch arm64" CXX="g++ -std=c++11 -I/opt/homebrew/opt/binutils/include"
mkdir -p ../../../os/mac_arm_64 && cp ghidra_opt ../../../os/mac_arm_64/decompile && cp sleigh_opt ../../../os/mac_arm_64/sleigh
```

**3. Game files.** Put your disc image in `disc/` (create it; it is git-ignored, and a symlink to the image works too), then unpack it:

```bash
mkdir -p disc && cp /path/to/TANKTICS.mdf /path/to/TANKTICS.mds disc/
tools/prepare_game.sh disc/TANKTICS.mdf
```

This writes the disc contents to `original/cd/`, the installed game to `original/game/` (you should get `original/game/tankEngl.exe`), and the CD music to `original/cd/audio/` if the `.mds` is next to the `.mdf`. The script uses `unshield` (step 1) and `bsdtar` (part of macOS). For an `.iso` or `.bin/.cue`, copy the disc contents to `original/cd/` and run the `unshield` part of the script by hand.

**Quick path:** after steps 1–2, with the image in `disc/`, `tools/build_all.sh` does steps 3–4 for you (`--android` builds the phone APK instead, see Android below). It checks the prerequisites first, and skips one-time steps that are already done.

**4. Generate, build, run.** From the repository root:

```bash
tools/export.sh                      # Ghidra headless → re/pcode (a few minutes)
python3 -m tools.recomp gen re/pcode build/gen --overrides src/hires/overrides.txt --relocs src/hires/relocs.txt   # prints "2 errors": expected
tools/hires/gen_shapes.sh            # terrain tile shapes -> build/gen (runs the original routine)
cmake -S . -B build/cmake && cmake --build build/cmake -j8
build/cmake/tanktics --game original/game --cd original/cd --wide=856
```

<p align="center"><img src="docs/media/macos-wide.png" width="80%" alt="macOS with --wide=1120: the battle view fills a 21:9 window"></p>

Stop the game with Ctrl+C or by closing the window; `timeout 60 build/cmake/tanktics … --headless` also works for unattended runs. A healthy headless run prints lines such as `[guest] Unable to get IDirectDraw4 interface` and `[COM] FilterGraph -> E_FAIL (movies skipped)`: these are expected (the game probes DirectDraw versions; intro movies are not supported yet).

Useful flags:

| Flag | Effect |
|---|---|
| `--wide=W` | wide battle view, W from 640 to 1120 (856 is 16:9) |
| `--mouse-gain X[,Y]` | crane sensitivity, default `3.3,7.0` |
| `--headless`, `--no-audio` | no window, no audio device |
| `--script FILE` | scripted input and frame dumps (see `tests/smoke/`) |

## Android

Steps 1–3 of the macOS build are needed here too: the tools, Ghidra and the game files. The C code is generated on the Mac, then cross-compiled for the phone.

**Android tools.** Install [Android Studio](https://developer.android.com/studio). In its SDK Manager, add:
- SDK Platform **android-36**;
- Build-Tools **36.0.0**;
- NDK **r28**.

`tools/android/env.sh` expects them at these paths:
- `~/Library/Android/sdk/ndk/28.2.13676358`;
- `build-tools/36.0.0`, `platforms/android-36`;
- Android Studio's bundled JDK.

If yours differ, set `NDK`, `BT`, `SDK_PLATFORM` or `JAVA_HOME`; any JDK 17+ works for signing. No Gradle and no Java code: the app is a C `NativeActivity`.

**Build:**

```bash
tools/build_all.sh --android             # everything: disc → Ghidra → C → build/android/tanktics-full.apk
```

or, if the C code is already generated (macOS step 4, first three commands):

```bash
tools/android/build_apk.sh --with-data   # build/android/tanktics-full.apk (~580 MB, your game files inside)
tools/android/build_apk.sh               # build/android/tanktics.apk without data; push it with tools/android/push_data.sh
```

Install with `adb install -r build/android/tanktics-full.apk` or copy the file to the phone.

Notes on the APK:
- **Signing.** The APK is signed with the standard Android debug key, `~/.android/debug.keystore`; the script creates it if it is missing. The build also writes a `.idsig` file next to the APK, which you can ignore. `apksigner` may print JDK "restricted method" warnings; they are harmless.
- **Do not share** the `--with-data` APK: it contains your copy of the game.

**Touch controls in battle:**
- **Right side:** floating joystick. The crane speeds up gradually.
- **Left side:** SELECT (left click), MAGNET (right click), ATTACK (Ctrl), C, V and TAB.
- **Top right:** MENU. It opens the quit prompt, which you answer with YES or NO.

Outside battle, a tap is a click and a long press drags.

## Tests

```bash
python3 -m venv .venv && .venv/bin/pip install pytest unicorn
.venv/bin/pytest tests/py -q                 # recompiler vs the Unicorn emulator
(cd build/cmake && ctest --timeout 30)       # runtime, Win32/DirectX layer, overrides, touch
tests/boot/test_menu.sh                      # boots the game, clicks through the menu
tests/boot/test_wide_frames.sh               # wide battle frames
```

The boot tests need your game files.

## Legal

This is an unofficial fan project. It is not affiliated with, endorsed by, or connected to DMA Design, Rockstar North, Interplay, Take-Two Interactive, or any other rights holder. "Tanktics" is a trademark of its respective owner.

The repository contains original code and documentation. It does not contain the game's executable, data files, audio, or any code translated from the game. The only game imagery is a few screenshots in `docs/media/`, taken from the author's own copy to illustrate the port. Everything derived from the game is generated locally from a copy you own. Please use your own original copy.

The app icon is original artwork made for this project.

The code is released under the [MIT License](LICENSE).
