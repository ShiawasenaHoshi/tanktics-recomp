# Widescreen, part 2 (wide battle view end to end) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** With `--wide=W` the battle shows a world window `W − 176` px wide in a W×480 frame (panel unchanged, menus centred), on desktop and Android.

**Architecture:** Guest view fields carry the wide sizes (`+0x1c = ext_w`, `+0x14 = view_w`, `+0x12 = W − 1`); functions that derive the window from the 640 screen width (`+0x18`) run with `+0x18 = W` for the duration of the call; the 3D world window is scaled so pixels per world unit stay constant. The game screen surface stays 640×480; `ddraw` hands each 8-bit frame to a host compose hook that builds W×480 from the screen (panel, frame) and the world buffer (window). Facts and addresses come from `docs/widescreen-recon.md` (rows cited as "recon row N").

**Tech Stack:** C11, CMake/ctest, recompiled guest (`build/gen`), SDL2 (desktop), NativeActivity (Android), shell boot tests.

Spec: `docs/superpowers/specs/2026-12-01-widescreen-design.md`. Part 1 (done): `HIRES_WIDE`, `g_hires.out_w/win_w/ext_w`, `hires_wide_width()`, `--wide=W`.

## Global Constraints

- `HIRES_WIDE` geometry (from part 1, do not change): physical buffer 1472×1104, pitch `g_hires.buf_w` = 1472; `win_w = 464 + (W − 640)`; `ext_w = 736 + (W − 640)`; `out_w = W`; W multiple of 8 in [640, 1120].
- At `--wide=640` every frame must stay pixel-identical to the original: `HIRES_SIDE_ARGS=--wide=640 tests/boot/test_hires_bigbuf.sh` prints PASS after every task.
- `+0x18/+0x1a` stay 640/480 permanently (screen-sized readers need them, recon rows 29–30). Only the calls listed below see `+0x18 = W`, restored right after.
- Menus and every non-battle screen look exactly as in the original, centred in the W×480 frame with black bars. Battle = byte `MEM8(0x66ae90) == 1`.
- Never commit or push `original/`, `disc/`, `re/`, `build/`, `.venv/`, `.superpowers/`, game data, or decompiler output.
- Run the game only through `tests/boot/run_bounded.sh`; never kill processes you did not start; run boot tests one at a time (they share `build/hires_cmp`).
- Override convention (`runtime/dispatch.c`): `void ov_XXXXXXXX(CPU *c)`; guest arg i is `MEM32(c->ESP + 4 + 4*i)`; a delegating override calls `f_XXXXXXXX(c)` with ESP untouched; register with `override_add(addr, fn)` and list the address in `src/hires/overrides.txt`, then regenerate: `python3 -m tools.recomp gen re/pcode build/gen --overrides src/hires/overrides.txt --relocs src/hires/relocs.txt` ("2 errors" in its output are pre-existing).
- Build `cmake --build build/cmake -j8`; unit tests `ctest --test-dir build/cmake --output-on-failure`.
- Commit messages end with `Co-Authored-By: Claude Sonnet <noreply@anthropic.com>`; do not push.

---

### Task 1: View fields carry the wide sizes

Recon rows 1, 2, 4. New file for widescreen-only overrides.

**Files:**
- Create: `src/hires/wide.c`
- Modify: `src/hires/hires.h` (declare `hires_wide_install`), `src/hires/hires.c` (`hires_install` calls it when `g_hires.mode == HIRES_WIDE`), `src/hires/overrides.txt`
- Create: `tests/c/test_hires_wide.c`; Modify: `CMakeLists.txt` (target `test_hires_wide`, same libraries and arguments as `test_hires_diff`)
- Create: `tests/boot/test_wide_fields.sh`

**Interfaces:**
- Produces: `void hires_wide_install(void);` (idempotent), `static void with_screen_w(CPU *c, void (*fn)(CPU *))` inside `wide.c` (later tasks in `wide.c` reuse it).

- [ ] **Step 1: Failing unit test for `0x448340` (recon row 4)**

`0x448340` takes (x, y, ?, out_x*, out_y*) on the stack and the mode in EAX; modes 2–7 compare against `+0x18`. Test in `tests/c/test_hires_wide.c` (copy the harness setup of `tests/c/test_hires_diff.c`: `static CPU cpu;`, `hd_init(&cpu, argv[1])`):

```c
/* Same results as the original at W = 640, for every mode and a grid of points. */
static void test_448340_identity_640(void) {
    static const int xs[] = { -10, 0, 7, 8, 100, 167, 168, 400, 631, 632, 639, 640, 700, 1000 };
    static const int ys[] = { -10, 0, 8, 100, 471, 472, 479, 480, 600 };
    hires_set_wide(640);
    uint32_t v = hd_make_view(736, 552, 1);
    WMEM32(0x66ae88, v);
    WMEM16(v + 0x18, 640); WMEM16(v + 0x1a, 480); WMEM16(v + 0x20, 160);
    WMEM8(v + 0x41, 8);
    uint32_t outp = v + 0x200;                      /* scratch inside the view block */
    for (uint32_t mode = 1; mode <= 7; mode++)
        for (unsigned i = 0; i < sizeof xs / sizeof xs[0]; i++)
            for (unsigned j = 0; j < sizeof ys / sizeof ys[0]; j++) {
                uint32_t a[5] = { (uint32_t)xs[i], (uint32_t)ys[j], 0, outp, outp + 2 };
                cpu.EAX = mode; uint32_t r1 = hd_call_orig(&cpu, f_00448340, 5, a);
                uint32_t o1 = MEM32(outp);
                cpu.EAX = mode; uint32_t r2 = hd_call(&cpu, 0x448340, 5, a);
                CHECK_EQ(r1 & 0xff, r2 & 0xff);
                CHECK_EQ(o1, MEM32(outp));
            }
}

/* Mode 2 is "inside the screen": at W = 1120, x = 700 is inside; +0x18 stays 640 afterwards. */
static void test_448340_wide_mode2(void) {
    hires_set_wide(1120);
    hires_wide_install();
    uint32_t v = hd_make_view(1472, 1104, 2);
    WMEM32(0x66ae88, v);
    WMEM16(v + 0x18, 640); WMEM16(v + 0x1a, 480); WMEM16(v + 0x20, 160);
    WMEM8(v + 0x41, 8);
    uint32_t outp = v + 0x200;
    uint32_t a[5] = { 700, 100, 0, outp, outp + 2 };
    cpu.EAX = 2; uint32_t orig = hd_call_orig(&cpu, f_00448340, 5, a);
    cpu.EAX = 2; uint32_t wide = hd_call(&cpu, 0x448340, 5, a);
    CHECK_EQ(orig & 0xff, 0);
    CHECK(wide & 0xff);
    CHECK_EQ(MEM16(v + 0x18), 640);
}
```

If reading `re/decomp/functions/0x448340.c` shows that mode 2 does not test the raw x against `+0x18` (or the return convention differs), adapt the point and the expected bytes to what the function really does, keep the two properties (identity at 640, "x past 640 counts as inside at W = 1120"), and note it in the report.

- [ ] **Step 2: Run — expect a link error (`hires_wide_install` undefined).**

- [ ] **Step 3: Implement `src/hires/wide.c`**

```c
#include <stdint.h>
#include <stdio.h>
#include "hires/hires.h"
#include "dispatch.h"
#include "funcs.h"

static int wide_installed;
static int wide_logged;

/* Run fn with view+0x18 (screen width) = W: the callee derives the window from it. */
static void with_screen_w(CPU *c, void (*fn)(CPU *)) {
    uint32_t view = hires_view();
    uint16_t saved = MEM16(view + 0x18u);
    WMEM16(view + 0x18, (uint16_t)g_hires.out_w);
    fn(c);
    WMEM16(view + 0x18, saved);
}

/* Recon row 1: the view is built with literal 736/464/639; widen after the call. */
static void ov_00447bf0(CPU *c) {
    f_00447bf0(c);
    uint32_t view = hires_view();
    int extra = g_hires.out_w - 640;
    WMEM16(view + 0x1c, (uint16_t)g_hires.ext_w);
    WMEM16(view + 0x14, (uint16_t)((int16_t)MEM16(view + 0x14u) + extra));
    WMEM16(view + 0x12, (uint16_t)(g_hires.out_w - 1));
    if (!wide_logged) {
        wide_logged = 1;
        fprintf(stderr, "[wide] view +0x14=%d +0x1c=%d +0x12=%d\n",
                (int16_t)MEM16(view + 0x14u), (int16_t)MEM16(view + 0x1cu),
                (int16_t)MEM16(view + 0x12u));
    }
}

/* Recon row 2: panel show/hide recomputes the window from +0x18. */
static void ov_00447f20(CPU *c) {
    with_screen_w(c, f_00447f20);
    WMEM16(hires_view() + 0x12, (uint16_t)(g_hires.out_w - 1));
}

/* Recon row 4: region tests against +0x18 - border. */
static void ov_00448340(CPU *c) { with_screen_w(c, f_00448340); }

void hires_wide_install(void) {
    if (wide_installed)
        return;
    wide_installed = 1;
    override_add(0x447bf0u, ov_00447bf0);
    override_add(0x447f20u, ov_00447f20);
    override_add(0x448340u, ov_00448340);
}
```

Before relying on `ov_00447bf0`, read `re/decomp/functions/0x447bf0.c` and `0x447f20.c` and confirm: (a) `+0x14` written by `0x447bf0` is the window width in both layouts (so `+ extra` is right), (b) `0x447f20` does not reset `+0x1c` or `+0x12` other than shown. If either is wrong, fix the post-fix accordingly and say so in the report.

Add the three addresses to `src/hires/overrides.txt` under a comment `# widescreen (src/hires/wide.c)`; regenerate the guest; add `hires_wide_install` to `hires.h` and call it from `hires_install` when `g_hires.mode == HIRES_WIDE`.

- [ ] **Step 4: Run unit tests** — `ctest --test-dir build/cmake --output-on-failure`; expected all pass, including `hires_wide`.

- [ ] **Step 5: Boot check of the fields** — create `tests/boot/test_wide_fields.sh`:

```sh
#!/bin/sh
# --wide=1120: the battle view gets window 944, extent 1216, clip 1119; the tutorial still runs to the end.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
mkdir -p build/wide
sed 's|build/smoke/|build/wide/|g' tests/smoke/tutorial.txt > build/wide/tutorial.txt
tests/boot/run_bounded.sh 180 build/wide/fields.log -- \
    build/cmake/tanktics --game original/game --cd original/cd \
    --headless --no-audio --wide=1120 --script build/wide/tutorial.txt
grep -q '\[script\] quit' build/wide/fields.log || { echo "FAIL: no [script] quit"; exit 1; }
grep -q '\[wide\] view +0x14=944 +0x1c=1216 +0x12=1119' build/wide/fields.log \
    || { echo "FAIL: view fields"; grep '\[wide\]' build/wide/fields.log; exit 1; }
echo PASS
```

Run it, then `HIRES_SIDE_ARGS=--wide=640 tests/boot/test_hires_bigbuf.sh`. Expected: both PASS.

- [ ] **Step 6: Commit** — `git add src/hires/wide.c src/hires/hires.h src/hires/hires.c src/hires/overrides.txt tests/c/test_hires_wide.c CMakeLists.txt tests/boot/test_wide_fields.sh` and commit `hires: widescreen view fields`.

---

### Task 2: 3D in the wide window

Recon rows 5, 13a–13e. Keeps pixels per world unit constant and makes the five shadow/sprite writers use the physical pitch.

**Files:**
- Modify: `src/hires/wide.c`, `src/hires/overrides.txt`, `tests/c/test_hires_wide.c`
- Create: `src/hires/sprites.c` (pitch wrapper, installed for every mode except `HIRES_OFF`); Modify: `src/hires/hires.h`, `src/hires/hires.c`
- Modify: `tests/boot/test_menu_bigbuf_frames.sh` (mode parameter, as part 1 did for `test_hires_bigbuf.sh`)

**Interfaces:**
- Consumes: `hires_wide_install`, `with_screen_w` (Task 1).
- Produces: `void hires_sprites_install(void);`

`0x405830` (only caller: the projection `0x4059a0`) takes 14 stack args: x1, x2, y1, y2, z1, z2 (world window), px1, px2, py1, py2, pz1, pz2 (destination, 16.16), scale, out*. It writes `out[0] = (px2 − px1)/(x2 − x1)·scale` and `out[3] = (px2 − x1 − x2 + px1) >> 1`, and the same for y/z in `out[5]`, `out[7]`, `out[10]`, `out[11]`. The projection passes `px2 = (+0x1c − 1) << 16` and X ±710561. Scaling x1, x2 by `(ext_w − 1)/735` keeps `out[0]` and moves the centre to the middle of the wide extent.

- [ ] **Step 1: Failing test**

```c
static void call_405830(uint32_t fn_or_addr, int via_dispatch, int px2_pixels, uint32_t out) {
    uint32_t a[14] = { (uint32_t)-710561, 710561, (uint32_t)-532921, 532921,
                       (uint32_t)-532921, 532921,
                       0, (uint32_t)px2_pixels << 16, 0, 551u << 16, 0, 0x3e80000u,
                       0x10000u, out };
    if (via_dispatch) hd_call(&cpu, fn_or_addr, 14, a);
    else hd_call_orig(&cpu, f_00405830, 14, a);
}

static void test_405830_wide_keeps_scale(void) {
    uint32_t v = hd_make_view(1472, 1104, 3);
    uint32_t o1 = v + 0x200, o2 = v + 0x300;
    hires_set_wide(640);
    call_405830(0, 0, 735, o1);
    call_405830(0x405830, 1, 735, o2);
    for (int k = 0; k < 12; k++) CHECK_EQ(MEM32(o1 + 4u * k), MEM32(o2 + 4u * k));   /* identity at 640 */
    hires_set_wide(1120);
    hires_wide_install();
    call_405830(0x405830, 1, 1215, o2);
    int32_t s1 = (int32_t)MEM32(o1), s2 = (int32_t)MEM32(o2);
    CHECK(s2 - s1 <= 2 && s1 - s2 <= 2);                                            /* same px per unit */
    int32_t t1 = (int32_t)MEM32(o1 + 12), t2 = (int32_t)MEM32(o2 + 12);
    CHECK_EQ(t2 - t1, 240 << 16);                                                   /* centre moved by (1215-735)/2 px */
    for (int k = 4; k < 12; k++) CHECK_EQ(MEM32(o1 + 4u * k), MEM32(o2 + 4u * k));  /* y and z untouched */
}
```

- [ ] **Step 2: Run — fails (no override; `s2` is about 1.65× `s1`).**

- [ ] **Step 3: Implement** in `wide.c`:

```c
/* Recon row 5: 3D world window. Scale X so pixels per world unit match the 736 extent. */
static void ov_00405830(CPU *c) {
    uint32_t p0 = c->ESP + 4u, p1 = c->ESP + 8u;
    int64_t num = g_hires.ext_w - 1, den = 735;
    int32_t x1 = (int32_t)MEM32(p0), x2 = (int32_t)MEM32(p1);
    WMEM32(p0, (uint32_t)(int32_t)((int64_t)x1 * num / den));
    WMEM32(p1, (uint32_t)(int32_t)((int64_t)x2 * num / den));
    f_00405830(c);
}
```

Register it in `hires_wide_install` (WIDE only — `HIRES_X2` has its own constants) and in `overrides.txt`. Note: this override writes the caller's stack args; they are dead after the call in `0x4059a0` (check the decompilation and say so in the report).

Create `src/hires/sprites.c` with the same delegate shape as `ov_0043a440` in `scroll.c` (set `view+0x1c = g_hires.buf_w` for the call, restore after) for `0x46c380`, `0x46bf60`, `0x46bb10`, `0x46b920`, `0x46b750`; first read each decompilation and confirm `+0x1c` is used only as the row pitch there (if one also uses it as a width bound, list it in the report and leave it out). Install from `hires_install` for every mode except `HIRES_OFF`; add to `overrides.txt`; regenerate.

- [ ] **Step 4: Run unit tests** — all pass.

- [ ] **Step 5: Menu frames must not change in wide mode.** In `tests/boot/test_menu_bigbuf_frames.sh` replace the literal `--hires-bigbuf` on the bigbuf side with `${HIRES_SIDE_ARGS:---hires-bigbuf}`. Run `HIRES_SIDE_ARGS=--wide=1120 tests/boot/test_menu_bigbuf_frames.sh` (the frame is still 640 wide until Task 4). Expected PASS. If menu frames differ (for example the menu globe drawn through `0x4059a0` with the wide extent), stop and report DONE_WITH_CONCERNS with the diff PNG paths — do not invent a gating rule.

- [ ] **Step 6: Re-run** `tests/boot/test_wide_fields.sh` and `HIRES_SIDE_ARGS=--wide=640 tests/boot/test_hires_bigbuf.sh` — PASS.

- [ ] **Step 7: Commit** `hires: wide 3D projection and sprite pitch`.

---

### Task 3: Dirty rectangles, dirty-tile list

Recon rows 23, 24.

**Files:**
- Modify: `src/hires/buf.c` (`ov_004bd180` clamps), `src/hires/relocs.txt`, `src/hires/hires.c` or `buf.c` (allocate the relocated list), `tests/c/test_hires_wide.c`

- [ ] **Step 1: `0x4bd180` clamp.** In `ov_004bd180` (`src/hires/buf.c` lines ~82–89) the x clamps are the literals `0x27f`/`0x27e`. Replace them with `(uint32_t)(g_hires.out_w - 1)` and `(uint32_t)(g_hires.out_w - 2)` (identical at 640). Add a test: `HIRES_WIDE` 1120, fill rect x = 900, y = 100, w = 50, h = 10 with colour 7 through `hd_call(&cpu, 0x4bd180, …)` (argument order x, y, w, h, colour as in `test_bounds_fill_bigbuf` of `tests/c/test_hires_diff.c`), and check that buffer pixel at logical (948, 136) — screen (900,100) + anchor (48,36) — is 7, and logical (1000, 136) is untouched.

- [ ] **Step 2: Relocate the dirty-tile list.** First `grep -n '0062ca0\|0062dcc' build/gen/*.c` and list every function that references the list base `0x62ca08`, its counter `0x62dcc8` and its write pointer `0x62dccc`; recon says only `0x40dbd0`, `0x40dc10`, `0x40df50`. If any other constant inside `0x62ca08..0x62dcc7` is used, stop and report NEEDS_CONTEXT. Otherwise add `0x62ca08` to `src/hires/relocs.txt`, regenerate, and in `hires_buf_install` allocate `g_reloc_0062ca08 = heap_alloc(4800u * 4u, 1);` (4× the original 1200 entries; idempotent like the row table). Test: after `hires_buf_install`, call the init `0x40dbd0` through `hd_call` and check `MEM32(0x62dccc) == g_reloc_0062ca08` and `MEM32(0x62dcc8) == 0`.

- [ ] **Step 3: Run** unit tests, `tests/boot/test_wide_fields.sh`, `HIRES_SIDE_ARGS=--wide=640 tests/boot/test_hires_bigbuf.sh`, and the original `tests/boot/test_hires_bigbuf.sh` — all PASS.

- [ ] **Step 4: Commit** `hires: wide dirty rects and larger dirty-tile list`.

---

### Task 4: Host frame composition W×480

Recon section Б, Е, rows 26, 27. Pure compose function plus a present hook in `ddraw`; SDL presents any width up to 1120.

**Files:**
- Create: `src/hires/compose.c`, `tests/c/test_hires_compose.c` (+ CMake target `test_hires_compose`, no game data needed)
- Modify: `src/hires/hires.h`, `src/hires/hires.c` (install the hook when `out_w > 640`)
- Modify: `dx/ddraw.c` (hook), a header for it (`dx/ddraw.h` if it exists, else declare in `platform/platform.h` next to `plat_present8`)
- Modify: `platform/sdl.c` (frame width), `tools/hires/cmpframes.py` (`--crop-center 640`), `tests/boot/test_menu_bigbuf_frames.sh`
- Create: `tests/boot/test_wide_frames.sh`

**Interfaces:**
- Produces:

```c
typedef struct { int active; int x, y, w, h; int rf; } HiresWin;  /* active: battle; window on screen; rf: right frame width */
/* scr: 640x480 8-bit game screen. world: w x h window pixels, row pitch w. out: out_w x 480. */
void hires_compose(const uint8_t *scr, int scr_pitch, const HiresWin *win,
                   const uint8_t *world, int out_w, uint8_t *out);
/* ddraw hook: returns 1 if it presented the frame itself. */
typedef int (*Present8Hook)(const uint8_t *pix, int pitch, int w, int h, const uint8_t *pal);
void ddraw_set_present8_hook(Present8Hook hook);
```

Compose rules (`hires_compose`):
- `!win->active`: out is colour 0 except columns `[(out_w−640)/2, +640)`, which are the screen.
- `active`: for every row, columns `[0, x)` from the screen. Rows inside `[y, y+h)`: columns `[x, x+w)` from `world`. Rows outside it (top and bottom frame): columns `[x, out_w − rf)` tile the screen columns `x + ((cx − x) % (640 − rf − x))`. All rows: columns `[out_w − rf, out_w)` are screen columns `[640 − rf, 640)`.

- [ ] **Step 1: Unit tests** (`tests/c/test_hires_compose.c`, plain C, no guest): build a 640×480 screen where pixel = `(x * 7 + y) & 0xff`, a world window where pixel = `(x + 3 * y) & 0x7f | 0x80`; check for `out_w = 640` + active that `out` equals the screen with the window replaced (identity of composition when w = 464), for `out_w = 1120` + active (x = 168, y = 8, w = 944, h = 464, rf = 8): `out[100]` row 50 = screen; `out[1000]` row 50 = world (832, 42); `out[1115]` row 50 = screen (635, 50); `out[900]` row 3 = screen (168 + (900 − 168) % 464, 3); and for inactive at 1120: `out[239]` = 0, `out[240 + 5]` row 7 = screen (5, 7), `out[880]` = 0.

- [ ] **Step 2: Implement `hires_compose`** exactly per the rules above; run the test.

- [ ] **Step 3: Hook in `ddraw`.** In `dx/ddraw.c` add `static Present8Hook g_present8_hook;` and `ddraw_set_present8_hook()`. In `present()`, 8-bit branch: if the hook is set and returns 1, skip `plat_present8`. The hook lives in `src/hires/compose.c`:
  - `w != 640 || h != 480` → return 0;
  - read `view = MEM32(0x66ae88)`, battle `MEM8(0x66ae90)`; `win.active = view && battle`;
  - window from the view: `x = +8`, `y = +0xa`, `w = +0x14`, `h = +0x16`, buffer origin `(+0x2a, +0x2c)`, `rf = 8`; copy the window rows from the guest buffer (`MEM32(view + 0x2e)`, pitch `g_hires.buf_w`) into a static host array with `mem_read_block`;
  - compose into a static `uint8_t out[1120 * 480]` and call `plat_present8(out, g_hires.out_w, g_hires.out_w, 480, pal)`; return 1.
  `hires_install` installs the hook when `g_hires.out_w > 640`.

- [ ] **Step 4: SDL presents width W.** In `platform/sdl.c`: `rgba` becomes `[1120 * 480]`; keep `static int frame_w = 640`; `plat_present8/16` use `w` (capped at 1120) as the frame width; when it changes, recreate the texture and call `SDL_RenderSetLogicalSize(ren, frame_w, 480)` (and resize the window to keep the aspect, desktop only); `show()` and `dump_bmp()` use `frame_w`. Android is Task 6.

- [ ] **Step 5: Boot tests.**
  - `tools/hires/cmpframes.py`: add `--crop-center W0` — crop both images to the centred `W0`-wide strip before comparing (the 640-wide one is unchanged).
  - `tests/boot/test_menu_bigbuf_frames.sh`: when `HIRES_SIDE_ARGS` contains `--wide=`, pass `--crop-center 640`.
  - New `tests/boot/test_wide_frames.sh`: run the tutorial with `--wide=1120` (frames 0800 1100 1250 1550 2300 as in `test_hires_bigbuf.sh`), require `[script] quit` and all dumps; with a short Python check (inline `python3 - <<EOF`, PIL is already used by `cmpframes.py`): every dump is 1120×480; in frame 1550 the strip x 640..1111, y 8..471 has at least 16 distinct colours; the strip differs between frames 1100 and 1550; columns 0..167 equal the same columns of the normal-mode dump (`build/hires_cmp/off/tut_<f>.bmp` from `test_hires_bigbuf.sh`, run it first).
  - Run: `tests/boot/test_hires_bigbuf.sh`, `HIRES_SIDE_ARGS=--wide=640 tests/boot/test_hires_bigbuf.sh`, `HIRES_SIDE_ARGS=--wide=1120 tests/boot/test_menu_bigbuf_frames.sh`, `tests/boot/test_wide_frames.sh` — all PASS. Put the paths of the 1120 dumps in the report.

- [ ] **Step 6: Commit** `hires: compose W×480 frame for the wide battle view`.

---

### Task 5: Mouse reaches the wide window

Recon section Д.

**Files:**
- Modify: whatever clamps the pointer to 640×480 on the host: check `platform/sdl.c` (`mx`/`my` handling, `plat_warp_mouse`), `platform/input.c`, `dx/dinput.c`, `win32/user32.c` (`GetCursorPos`, `ClipCursor`, `SetCursorPos`)
- Test: extend `tests/c/test_mouse_gain.c` or add a case to the test that covers the clamp you change

- [ ] **Step 1: Find the clamps.** `grep -n '639\|640\|479\|480' platform/sdl.c platform/input.c dx/dinput.c win32/user32.c` and read the DirectInput relative path (`plat_mouse_feed_relative`, `plat_mouse_note_relative`). List every clamp of the pointer X in the report.
- [ ] **Step 2: Failing test** for each host clamp you change: with `hires_set_wide(1120)` (or the equivalent setter the code can see — do not make `platform/` depend on `src/hires/`; pass the width through a setter such as `plat_set_screen_w(int)` declared in `platform/platform.h`, called from `hires_install`), feeding relative motion past x = 640 yields x up to 1119 and not more.
- [ ] **Step 3: Implement** with `plat_set_screen_w`; default 640, so nothing changes without `--wide`. `GetSystemMetrics` stays 640×480 (recon A8).
- [ ] **Step 4: Runtime check.** Add a script step to a copy of the tutorial script (in `build/wide/`) that moves the mouse to (1000, 240) in battle and dumps a frame; confirm in the log or frame that the game cursor/hover reached it (the cursor is drawn by the host; check the guest's cursor struct value at `0x41f350`'s result if the script language allows a memory read, otherwise describe what you observed). Report honestly if the guest itself clamps.
- [ ] **Step 5: Run** unit tests and `tests/boot/test_wide_frames.sh` — PASS. **Commit** `platform: pointer range follows the wide frame`.

---

### Task 6: Android wide mode

**Files:**
- Modify: `platform/android.c`, `platform/android_fb.c`, `platform/android_fb.h`, `platform/touch.c` if it assumes 640, `tests/c/test_android_fb.c`, `tests/c/test_touch.c`

- [ ] **Step 1: Geometry takes the game width.** `android_fb_geometry(int win_w, int win_h, int game_w, android_fb_geom *g)`: the frame is `game_w`×480 letter/pillar-boxed exactly as today with 640 replaced by `game_w`; `android_fb_touch_to_game` clamps x to `game_w − 1`. Update callers and tests; add a test with `game_w = 1072` on a 2400×1080 window: no pillarbox bars (`x_off == 0`), touch at the right edge maps to x = 1071.
- [ ] **Step 2: Start in wide mode.** Before `tanktics_run`, compute `W = hires_wide_width(window_w, window_h)` from the native window size (landscape) and pass `--wide=W` as an extra argv entry (argv array at `platform/android.c` ~495). The staging buffer `rgbx` becomes `1120 * 480 * 4` and uses `w` as the row width.
- [ ] **Step 3: Touch buttons stay where they are** (they now overlay the map, the user's choice); only fix anything that assumed the game image is 640 wide (`platform/touch.c`, `touch_view()`); keep `tests/c/test_touch.c` green.
- [ ] **Step 4: Build** `tools/android/build_apk.sh` and report the APK path; do not install it (the controller tests on the emulator).
- [ ] **Step 5: Commit** `android: wide battle view fills the screen`.

---

## After the tasks

The controller runs the Jev tutorial mission with `--game-arg=--wide=1120`, looks at the wide dumps, tests the APK in the 20:9 emulator, and asks the user to try it on the phone.
