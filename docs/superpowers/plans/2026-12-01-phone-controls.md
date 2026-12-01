# Phone Controls Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In battle on Android: floating joystick on the right flies the crane, action buttons bottom-left, MENU top-right, YES/NO answer the quit prompt. Outside battle, touch works as today.

**Architecture:** Pure, host-testable logic in `platform/stick.c` (joystick math) and `platform/touch.c` (layouts, a pointer router `TouchCtl` that assigns each finger a role). `platform/android.c` feeds every pointer into the router, reads the battle flag from guest memory each frame, applies the router output and draws the overlay. Spec: `docs/superpowers/specs/2026-12-01-phone-controls-design.md` (Russian).

**Tech Stack:** C11, NDK NativeActivity (no Java), CMake, host unit tests in `tests/c` (macros `CHECK`, `CHECK_EQ`, `TEST_MAIN_BEGIN/END` from `tests/c/test.h`).

## Global Constraints

- All layout sizes are in frame-buffer pixels; the game frame is `geom.game_w` × 480 at (`geom.x_off`, `geom.y_off`) inside the buffer (`android_fb_geom`, `platform/android_fb.h`).
- Joystick: ring radius `R = 64`, knob radius 28, dead zone `0.12·R` with rescale, curve `m^1.6`, follow when the finger is beyond `1.5·R`, speed `VMAX = 18` game px per frame, fractional remainder accumulated.
- Joystick capture zone: x ≥ `x_off + 0.55·game_w`, y ≥ `y_off + 120`, excluding the MENU button.
- Big buttons 72×72: SELECT (left click), MAGNET (right click), ATTACK (hold Ctrl: VK 0x11, DIK 0x1d). Small 50×50: C (VK 'C', DIK 0x2e), V (VK 'V', DIK 0x2f), TAB (VK 0x09, DIK 0x0f). Action buttons stay inside the game panel: top ≥ `y_off + 250` (below the radar) and right edge ≤ `x_off + 168` (the world window starts at x=168).
- MENU 56×56 at the top-right corner of the game frame: Esc (VK 0x1b, DIK 0x01).
- YES (VK 'Y' 0x59, DIK 0x15) / NO (VK 'N' 0x4e, DIK 0x31): 120×72, centred in the frame, only while the quit prompt is pending. While it is pending only YES, NO and MENU react; the stick and the other battle buttons are off.
- In battle the crane speed reaches the game through `GetDeviceState`, which turns host cursor-position deltas into counts (`dx/dinput.c` `Dev_GetDeviceState`, gains 3.3/7.0 and ±127 cap in `platform/input.c`). The cursor position is clamped to the screen, so stick motion must NOT move the cursor: it is fed with `plat_mouse_note_relative(dx, dy)` only (new `TouchOut` fields `stick_dx/stick_dy`).
- Android CANCEL behaves exactly like UP for every finger (release keys/buttons, release the stick). Back-key auto-repeat (`AKeyEvent_getRepeatCount > 0`) is ignored.
- Battle = `MEM32(0x66ae88) != 0 && MEM8(0x66ae90) == 1`.
- Up to 4 fingers; a finger keeps its role until released, even across a battle/menu switch.
- Labels must fit inside their button (reduce font scale down to 1).
- Never commit `original/`, `disc/`, `re/`, `build/`, `.venv/`, `.superpowers/`. Run the game only bounded (`tests/boot/run_bounded.sh`).
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

Build and test: `make -C build/cmake -j8 && (cd build/cmake && ctest)`. If CMake files changed: `cmake build/cmake` first (it was configured from the repo root, `cmake -S . -B build/cmake`).

---

### Task 1: Joystick math

**Files:**
- Create: `platform/stick.h`, `platform/stick.c`
- Create: `tests/c/test_stick.c`
- Modify: `CMakeLists.txt` (add `platform/stick.c` to `plat_null`, `plat_sdl` and the Android source list next to `platform/touch.c`; add the `test_stick` executable + `add_test`)

**Interfaces:**
- Produces:
```c
typedef struct {
    int active;
    float cx, cy;     /* ring centre, buffer px */
    float px, py;     /* finger, buffer px */
    float accx, accy; /* fractional game-px remainder */
} Stick;
enum { STICK_R = 64, STICK_KNOB_R = 28, STICK_VMAX = 18 };
void stick_press(Stick *s, float bx, float by);
void stick_move(Stick *s, float bx, float by);
void stick_release(Stick *s);
float stick_mag(const Stick *s);            /* 0..1 after dead zone and curve */
void stick_knob(const Stick *s, float *kx, float *ky); /* knob centre, clamped to R */
void stick_step(Stick *s, int *dx, int *dy); /* this frame's crane delta, game px */
```

- [ ] **Step 1: Write the failing test** `tests/c/test_stick.c`:

```c
#include <math.h>
#include "stick.h"
#include "test.h"

int main(void) {
    Stick s = {0};
    int dx, dy;
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ(dy, 0);               /* inactive: nothing */

    stick_press(&s, 500, 300);
    stick_move(&s, 505, 300);                         /* 5 px < 0.12*64 = 7.68 */
    CHECK(stick_mag(&s) == 0.f);
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ(dy, 0);

    stick_move(&s, 500 + 64, 300);                    /* full right */
    CHECK(fabsf(stick_mag(&s) - 1.f) < 1e-4f);
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, STICK_VMAX); CHECK_EQ(dy, 0);

    stick_move(&s, 500, 300 - 64);                    /* full up */
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ((int)dy, -STICK_VMAX);

    float m1, m2;                                     /* monotonic */
    stick_move(&s, 500 + 20, 300); m1 = stick_mag(&s);
    stick_move(&s, 500 + 40, 300); m2 = stick_mag(&s);
    CHECK(m1 > 0.f && m2 > m1 && m2 < 1.f);

    stick_move(&s, 500 + 30, 300);                    /* small speed accumulates */
    int sum = 0;
    for (int i = 0; i < 100; i++) { stick_step(&s, &dx, &dy); sum += dx; }
    float m = stick_mag(&s);
    CHECK(abs(sum - (int)(100.f * m * STICK_VMAX)) <= 1);

    stick_move(&s, 500 + 200, 300);                   /* beyond 1.5R: centre follows */
    CHECK(s.cx > 500.f);
    CHECK(fabsf((s.px - s.cx) - 1.5f * STICK_R) < 1e-3f);
    float kx, ky; stick_knob(&s, &kx, &ky);
    CHECK(fabsf((kx - s.cx) - STICK_R) < 1e-3f);      /* knob clamped to R */

    stick_release(&s);
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ(dy, 0);
    CHECK(s.accx == 0.f && s.accy == 0.f);
    TEST_MAIN_END;
}
```

`tests/c/test.h` has no `TEST_MAIN_BEGIN`; it includes `<stdlib.h>` (for `abs`). CMake:

```cmake
add_executable(test_stick tests/c/test_stick.c platform/stick.c)
target_include_directories(test_stick PRIVATE tests/c platform)
target_link_libraries(test_stick m)
add_test(NAME stick COMMAND test_stick)
```

- [ ] **Step 2: Run it, expect a build failure** (`stick.h` missing): `cmake build/cmake && make -C build/cmake test_stick`.

- [ ] **Step 3: Implement** `platform/stick.h` (the interface above, `#pragma once`) and `platform/stick.c`:

```c
#include <math.h>
#include <string.h>
#include "stick.h"

#define DEAD (0.12f * STICK_R)
#define FOLLOW (1.5f * STICK_R)

void stick_press(Stick *s, float bx, float by) {
    memset(s, 0, sizeof *s);
    s->active = 1;
    s->cx = s->px = bx;
    s->cy = s->py = by;
}

void stick_move(Stick *s, float bx, float by) {
    if (!s->active) return;
    s->px = bx; s->py = by;
    float dx = bx - s->cx, dy = by - s->cy, d = sqrtf(dx * dx + dy * dy);
    if (d > FOLLOW) {
        float k = (d - FOLLOW) / d;
        s->cx += dx * k; s->cy += dy * k;
    }
}

void stick_release(Stick *s) { memset(s, 0, sizeof *s); }

float stick_mag(const Stick *s) {
    if (!s->active) return 0.f;
    float dx = s->px - s->cx, dy = s->py - s->cy, d = sqrtf(dx * dx + dy * dy);
    if (d <= DEAD) return 0.f;
    float m = (d - DEAD) / (STICK_R - DEAD);
    if (m > 1.f) m = 1.f;
    return powf(m, 1.6f);
}

void stick_knob(const Stick *s, float *kx, float *ky) {
    float dx = s->px - s->cx, dy = s->py - s->cy, d = sqrtf(dx * dx + dy * dy);
    if (d > STICK_R) { dx *= STICK_R / d; dy *= STICK_R / d; }
    *kx = s->cx + dx; *ky = s->cy + dy;
}

void stick_step(Stick *s, int *dx, int *dy) {
    *dx = *dy = 0;
    float m = stick_mag(s);
    if (m <= 0.f) { s->accx = s->accy = 0.f; return; }
    float ux = s->px - s->cx, uy = s->py - s->cy, d = sqrtf(ux * ux + uy * uy);
    s->accx += ux / d * m * STICK_VMAX;
    s->accy += uy / d * m * STICK_VMAX;
    *dx = (int)s->accx; *dy = (int)s->accy;   /* truncates toward zero */
    s->accx -= (float)*dx; s->accy -= (float)*dy;
}
```

Full axial deflection gives exactly `STICK_VMAX` (`d == R` → `m == 1`). Do not add an epsilon: the accumulator keeps the average speed exact. Inside the dead zone the remainder is dropped so no stray pixel appears when leaving it.

- [ ] **Step 4: Run** `make -C build/cmake -j8 && (cd build/cmake && ctest)`. Expect all pass, including `stick`.

- [ ] **Step 5: Commit** `touch: joystick math`.

---

### Task 2: Battle layout and labels

**Files:**
- Modify: `platform/touch.h`, `platform/touch.c`
- Test: `tests/c/test_touch.c`

**Interfaces:**
- Consumes: nothing from Task 1.
- Produces:
  - The enum gains ids (append only, keep the existing order):

    ```c
    TOUCH_UI_MAGNET = 0, TOUCH_UI_ATTACK, TOUCH_UI_C, TOUCH_UI_V, TOUCH_UI_TAB, TOUCH_UI_MENU,
    TOUCH_UI_SELECT, TOUCH_UI_YES, TOUCH_UI_NO, TOUCH_UI_COUNT
    ```
  - Functions:

    ```c
    void touch_layout_battle(const TouchView *v, int confirm, TouchBtnLayout out[TOUCH_UI_COUNT]);
    int touch_hit_battle(const TouchView *v, int confirm, float win_x, float win_y, TouchUiId *id);
    int touch_in_stick_zone(const TouchView *v, int confirm, float win_x, float win_y);
    int touch_label_scale(const char *label, int btn_w, int btn_h); /* 1..TOUCH_UI_FONT_SCALE */
    ```

  A zero-size entry (`bw == 0`) means the button is absent: YES/NO when `confirm == 0`, and every id not used in battle. The existing `touch_layout_buttons` / `touch_hit_button` stay for the old letterbox UI. Task 4 stops using them on Android, but tests keep them.

Battle positions, with `x0 = geom.x_off`, `y0 = geom.y_off`, `x1 = x0 + geom.game_w`, `cx = (x0 + x1) / 2`. Every rect is `{bx, by, bw, bh, side, overlay=1}`:

| id | bx | by | size |
|---|---|---|---|
| SELECT | x0+10 | y0+398 | 72×72 |
| MAGNET | x0+94 | y0+398 | 72×72 |
| ATTACK | x0+10 | y0+316 | 72×72 |
| C | x0+4 | y0+256 | 50×50 |
| V | x0+60 | y0+256 | 50×50 |
| TAB | x0+116 | y0+256 | 50×50 |
| MENU | x1−66 | y0+10 | 56×56 |
| YES (confirm) | cx−130 | y0+290 | 120×72 |
| NO (confirm) | cx+10 | y0+290 | 120×72 |

When `confirm` is set, `touch_layout_battle` returns only MENU, YES and NO (the action buttons get `bw = 0`), and `touch_in_stick_zone` returns 0 everywhere.

`touch_in_stick_zone` converts the window point to buffer coordinates with `android_fb_window_to_buffer`. It returns 1 when `bx ≥ x0 + 0.55·game_w`, `by ≥ y0 + 120` and the point is not inside MENU. When `confirm` is set it returns 0.

- [ ] **Step 1: Write failing tests** (append to `main` in `tests/c/test_touch.c`; helper `view_dims_w(ww, wh, game_w)` like the existing `view_dims` but with a width parameter):

```c
static int overlap(const TouchBtnLayout *a, const TouchBtnLayout *b) {
    return a->bx < b->bx + b->bw && b->bx < a->bx + a->bw && a->by < b->by + b->bh && b->by < a->by + a->bh;
}
/* inside main: */
const int sizes[][3] = {{1600, 1200, 640}, {1920, 1080, 856}, {2400, 1080, 1072}, {2520, 1080, 1120}, {2992, 1344, 640}};
for (unsigned k = 0; k < sizeof sizes / sizeof sizes[0]; k++) {
    TouchView tv = view_dims_w(sizes[k][0], sizes[k][1], sizes[k][2]);
    for (int confirm = 0; confirm < 2; confirm++) {
        TouchBtnLayout b[TOUCH_UI_COUNT];
        touch_layout_battle(&tv, confirm, b);
        int n = 0;
        for (int i = 0; i < TOUCH_UI_COUNT; i++) {
            if (b[i].bw <= 0) continue;
            n++;
            CHECK(b[i].bx >= tv.geom.x_off && b[i].bx + b[i].bw <= tv.geom.x_off + tv.geom.game_w);
            CHECK(b[i].by >= tv.geom.y_off && b[i].by + b[i].bh <= tv.geom.y_off + 480);
            if (i != TOUCH_UI_MENU && i != TOUCH_UI_YES && i != TOUCH_UI_NO) {
                CHECK(b[i].by >= tv.geom.y_off + 250);
                CHECK(b[i].bx + b[i].bw <= tv.geom.x_off + 168);
            }
            for (int j = 0; j < i; j++) if (b[j].bw > 0) CHECK(!overlap(&b[i], &b[j]));
        }
        CHECK_EQ(n, confirm ? 3 : 7);
    }
}
/* labels fit */
CHECK_EQ(touch_label_scale("C", 56, 56), TOUCH_UI_FONT_SCALE);
CHECK(touch_label_scale("MAGNET", 72, 72) * 6 * 6 <= 72 - 4);
CHECK(touch_label_scale("SELECT", 72, 72) >= 1);
/* stick zone */
TouchView z = view_dims_w(2400, 1080, 1072);
CHECK(touch_in_stick_zone(&z, 0, 2000.f, 800.f));
CHECK(!touch_in_stick_zone(&z, 0, 300.f, 800.f));                     /* left half */
CHECK(!touch_in_stick_zone(&z, 0, 2000.f, 50.f));                      /* top strip */
TouchUiId id; float mx, my;
btn_center_win(&z, 0, TOUCH_UI_MENU, &mx, &my);
CHECK(touch_hit_battle(&z, 0, mx, my, &id) && id == TOUCH_UI_MENU);
CHECK(!touch_in_stick_zone(&z, 0, mx, my));
CHECK(!touch_in_stick_zone(&z, 1, 2000.f, 800.f));             /* confirm: stick off */
```

`btn_center_win(view, confirm, id, &wx, &wy)` is a test helper (define it in this task; Task 3 reuses it): take the centre of the `touch_layout_battle` rect in buffer pixels and convert to window pixels as `wx = (bx * win_w + buf_w / 2) / buf_w` (same for y), like the existing TOUCH_UI_C check at the end of `tests/c/test_touch.c`. For 2400×1080 with `game_w = 1072` the geometry is pillarbox (buffer 1072×482, `y_off = 1`), so literal window points are unreliable.

- [ ] **Step 2: Run, expect compile errors** (`touch_layout_battle` undefined).

- [ ] **Step 3: Implement.**
  - **Layout and hits:** `touch_layout_battle` fills the table above. `touch_hit_battle` mirrors `touch_hit_button`, but over `touch_layout_battle(v, confirm, …)`.
  - **Labels:** `touch_label_scale` returns the largest `s` in `TOUCH_UI_FONT_SCALE..1` with `strlen(label)*6*s <= btn_w - 4 && 7*s <= btn_h - 4`, and 1 if none fits. `btn_label` gains `"SELECT", "YES", "NO"`.
  - **Drawing:** `touch_draw_ui_buffer` uses `touch_label_scale` instead of the fixed scale. The 5×7 font already covers A–Z.

- [ ] **Step 4: Run all tests, expect PASS.**

- [ ] **Step 5: Commit** `touch: battle layout, stick zone, labels that fit`.

---

### Task 3: Pointer router `TouchCtl`

**Files:**
- Modify: `platform/touch.h`, `platform/touch.c`
- Test: `tests/c/test_touch.c`

**Interfaces:**
- Consumes: Task 1 `Stick`, `stick_*`. Task 2 `touch_layout_battle`, `touch_hit_battle`, `touch_in_stick_zone`. Existing `TouchState`, `touch_motion`, `touch_second_finger_tap`, `touch_on_frame`, `TouchOut`.
- Produces:
```c
enum { TOUCH_MAX_PTR = 4 };
typedef enum { ROLE_NONE = 0, ROLE_STICK, ROLE_BUTTON, ROLE_MENU_PTR, ROLE_MENU_SECOND, ROLE_IGNORED } TouchRole;
typedef struct {
    int battle;            /* current mode, set each frame */
    int confirm;           /* quit prompt pending */
    struct { int id; TouchRole role; TouchUiId btn; } ptr[TOUCH_MAX_PTR]; /* id -1 = free */
    unsigned pressed;      /* bit per TouchUiId held */
    Stick stick;
    TouchState legacy;     /* menu-mode behaviour (today's code) */
} TouchCtl;

void touch_ctl_init(TouchCtl *t);
void touch_ctl_set_battle(TouchCtl *t, int battle);     /* leaving battle clears confirm */
void touch_ctl_escape(TouchCtl *t);                     /* Back key: toggles confirm if battle */
/* action: 0 down, 1 up, 2 cancel, 3 move — one pointer per call */
void touch_ctl_pointer(TouchCtl *t, const TouchView *v, int action, int ptr_id,
                       float win_x, float win_y, int32_t gx, int32_t gy,
                       uint32_t now_ms, uint32_t frame, TouchOut *o);
void touch_ctl_frame(TouchCtl *t, uint32_t frame, uint32_t now_ms, TouchOut *o);
```

Rules:

**Output.** Every `touch_ctl_pointer` and `touch_ctl_frame` call starts with `clear_out(o)`. `android.c` applies the output after each call, so leftovers would repeat presses.

**Pointer table.** `touch_ctl_init` sets every `ptr[i].id = -1`.
- **DOWN:** reserve a free slot first. If none is free, ignore the pointer and emit nothing, so no key can get stuck.
- **MOVE, UP, CANCEL:** for an unknown id, do nothing.
- **CANCEL (action 2) is exactly UP:** release the button or key, clear its bit, release the stick, then free the slot.

**Battle mode, on DOWN:**
- (While `confirm` is set the layout only has MENU, YES and NO and the stick zone is off — Task 2 — so the stick and action buttons are naturally frozen. Setting `confirm` also calls `stick_release` and releases any held action button.)
- If `touch_hit_battle(v, t->confirm, …)` hits a button: role BUTTON. Set `pressed |= bit` and emit the press:
  - SELECT → `left_down`;
  - MAGNET → `right_down`;
  - ATTACK, C, V, TAB → `vk_down`/`dik_down` (values in Global Constraints);
  - MENU → `vk_down = 0x1b, dik_down = 0x01`, and `confirm = !confirm`;
  - YES → `vk_down = 0x59, dik_down = 0x15`, and `confirm = 0`;
  - NO → `vk_down = 0x4e, dik_down = 0x31`, and `confirm = 0`.
- Else if `touch_in_stick_zone`: role STICK. Call `stick_press` with the buffer point from `android_fb_window_to_buffer`. If another pointer already owns the stick, the new one becomes IGNORED.
- Else: IGNORED.

**Battle mode, on UP of a BUTTON finger:** clear the bit and emit the matching release (`left_up`, `right_up`, `vk_up`/`dik_up`). On UP of a STICK finger: `stick_release`.

**Battle mode, on MOVE:** a STICK finger calls `stick_move`. Button fingers stay on their button; sliding off does not release it.

**Menu mode:**
- The first finger is MENU_PTR and is forwarded to `touch_motion(&t->legacy, …)` with the same args.
- A second finger is MENU_SECOND and forwarded to `touch_second_finger_tap(&t->legacy, …)`.
- More fingers are IGNORED.

**Roles persist.** A finger keeps its role until UP even if `battle` changes. `touch_ctl_set_battle(t, 0)` sets `confirm = 0`.

**`touch_ctl_frame`:**
- runs `touch_on_frame(&t->legacy, …)` for the menu-mode tap releases;
- if the stick is active, runs `stick_step` and puts the deltas into the new `TouchOut` fields `stick_dx/stick_dy`. They are separate from `rel_dx/rel_dy` because Android must not move the cursor for them (Global Constraints).

**`touch_ctl_escape`:** when `battle`, `confirm = !confirm` (with the same stick and button release as MENU). The caller still sends Esc itself.

`TouchOut` (in `touch.h`) gains `int stick_dx, stick_dy;`.

`TouchOut` carries one key per call. That is enough, because each call handles one pointer event.

- [ ] **Step 1: Write failing tests** (append to `tests/c/test_touch.c`). Use `TouchView z = view_dims_w(2400, 1080, 1072)` and a helper `btn_center_win(&z, confirm, id, &wx, &wy)` that takes the centre of the `touch_layout_battle` rect and converts it buffer → window.

```c
TouchCtl t; TouchOut o; float wx, wy;
touch_ctl_init(&t);
touch_ctl_set_battle(&t, 1);
/* joystick + magnet at the same time */
touch_ctl_pointer(&t, &z, 0, 7, 2000.f, 800.f, 0, 0, 0, 0, &o);       /* stick finger */
btn_center_win(&z, 0, TOUCH_UI_MAGNET, &wx, &wy);
touch_ctl_pointer(&t, &z, 0, 8, wx, wy, 0, 0, 0, 0, &o);
CHECK(o.right_down);
touch_ctl_pointer(&t, &z, 3, 7, 2000.f + 64.f * z.win_w / z.geom.buf_w, 800.f, 0, 0, 0, 0, &o);
CHECK(!o.right_down);                                                  /* output cleared per call */
touch_ctl_frame(&t, 1, 16, &o);
CHECK_EQ(o.stick_dx, STICK_VMAX); CHECK_EQ(o.stick_dy, 0);
CHECK(o.rel_dx == 0 && !o.cursor_warp);                                /* stick never moves the cursor */
touch_ctl_pointer(&t, &z, 1, 8, wx, wy, 0, 0, 0, 0, &o);              /* release magnet */
CHECK(o.right_up);
touch_ctl_frame(&t, 2, 32, &o);
CHECK_EQ(o.stick_dx, STICK_VMAX);                                      /* stick still flying */
touch_ctl_pointer(&t, &z, 2, 7, 0, 0, 0, 0, 0, 0, &o);                /* CANCEL releases the stick */
touch_ctl_frame(&t, 3, 48, &o);
CHECK_EQ(o.stick_dx, 0);
/* CANCEL on a held key releases it */
btn_center_win(&z, 0, TOUCH_UI_ATTACK, &wx, &wy);
touch_ctl_pointer(&t, &z, 0, 9, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0x11);
touch_ctl_pointer(&t, &z, 2, 9, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_up, 0x11);
/* slot exhaustion: a 5th finger on a button emits nothing */
for (int k = 20; k < 24; k++) touch_ctl_pointer(&t, &z, 0, k, 300.f, 300.f, 0, 0, 0, 0, &o);
btn_center_win(&z, 0, TOUCH_UI_C, &wx, &wy);
touch_ctl_pointer(&t, &z, 0, 30, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0);
for (int k = 20; k < 24; k++) touch_ctl_pointer(&t, &z, 1, k, 300.f, 300.f, 0, 0, 0, 0, &o);
/* select = left click */
btn_center_win(&z, 0, TOUCH_UI_SELECT, &wx, &wy);
touch_ctl_pointer(&t, &z, 0, 1, wx, wy, 0, 0, 0, 0, &o); CHECK(o.left_down);
touch_ctl_pointer(&t, &z, 1, 1, wx, wy, 0, 0, 0, 0, &o); CHECK(o.left_up);
/* tapping the map does nothing in battle */
touch_ctl_pointer(&t, &z, 0, 2, 300.f, 300.f, 150, 150, 0, 0, &o);
CHECK(!o.left_down && !o.cursor_warp);
touch_ctl_pointer(&t, &z, 1, 2, 300.f, 300.f, 150, 150, 0, 0, &o);
/* quit prompt: MENU -> YES/NO visible, NO sends N and closes */
btn_center_win(&z, 0, TOUCH_UI_MENU, &wx, &wy);
touch_ctl_pointer(&t, &z, 0, 3, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0x1b);
touch_ctl_pointer(&t, &z, 1, 3, wx, wy, 0, 0, 0, 0, &o);
CHECK(t.confirm);
touch_ctl_pointer(&t, &z, 0, 11, 2000.f, 800.f, 0, 0, 0, 0, &o);       /* stick zone is off while asking */
CHECK(!t.stick.active);
touch_ctl_pointer(&t, &z, 1, 11, 2000.f, 800.f, 0, 0, 0, 0, &o);
btn_center_win(&z, 1, TOUCH_UI_NO, &wx, &wy);
touch_ctl_pointer(&t, &z, 0, 4, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0x4e); CHECK_EQ(o.dik_down, 0x31);
CHECK(!t.confirm);
touch_ctl_pointer(&t, &z, 1, 4, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_up, 0x4e);
/* Back key toggles the prompt state; leaving battle clears it */
touch_ctl_escape(&t); CHECK(t.confirm);
touch_ctl_set_battle(&t, 0); CHECK(!t.confirm);
/* menu mode: neither the stick zone nor the SELECT spot act as battle controls */
touch_ctl_pointer(&t, &z, 0, 12, 2000.f, 800.f, 900, 400, 500, 5, &o);
CHECK(o.cursor_warp && !t.stick.active);
touch_ctl_pointer(&t, &z, 1, 12, 2000.f, 800.f, 900, 400, 900, 6, &o);
btn_center_win(&z, 0, TOUCH_UI_SELECT, &wx, &wy);
touch_ctl_pointer(&t, &z, 0, 13, wx, wy, 20, 440, 2000, 7, &o);
CHECK(o.cursor_warp && !o.left_down);
touch_ctl_pointer(&t, &z, 1, 13, wx, wy, 20, 440, 2400, 8, &o);        /* long press -> no tap click */
/* menu mode: tap = click via legacy path */
touch_ctl_pointer(&t, &z, 0, 5, 1200.f, 500.f, 320, 240, 1000, 10, &o);
CHECK(o.cursor_warp);
touch_ctl_pointer(&t, &z, 1, 5, 1200.f, 500.f, 320, 240, 1100, 11, &o);
CHECK(o.left_down);
/* role persists across a mode switch */
touch_ctl_set_battle(&t, 1);
touch_ctl_pointer(&t, &z, 0, 6, 2000.f, 800.f, 0, 0, 0, 0, &o);       /* stick */
touch_ctl_set_battle(&t, 0);
touch_ctl_pointer(&t, &z, 3, 6, 2100.f, 800.f, 0, 0, 0, 0, &o);
CHECK(!o.cursor_warp && o.rel_dx == 0);                                /* still a stick finger, no menu motion */
CHECK(t.stick.active);
touch_ctl_pointer(&t, &z, 1, 6, 2100.f, 800.f, 0, 0, 0, 0, &o);
CHECK(!t.stick.active);
```

- [ ] **Step 2: Run, expect compile errors.**

- [ ] **Step 3: Implement** in `platform/touch.c` following the rules above. Keep the per-button press/release mapping in one table, `static const struct { uint32_t vk; int dik; int mouse; } k_btn[TOUCH_UI_COUNT]`, where `mouse` is 1 for left and 2 for right. Use it for both press and release so the values exist in one place. The existing `touch_ui_pointer` may reuse the same table.

- [ ] **Step 4: Run all tests, expect PASS.**

- [ ] **Step 5: Commit** `touch: pointer router with roles, joystick and quit prompt`.

---

### Task 4: Android wiring and drawing

**Files:**
- Modify: `platform/android.c`, `platform/touch.c`, `platform/touch.h`

**Interfaces:**
- Consumes:
  - Task 3: `TouchCtl`, `touch_ctl_*`.
  - Task 2: `touch_layout_battle`.
  - Task 1: `stick_knob`, `STICK_R`, `STICK_KNOB_R`.
- Produces:

  ```c
  void touch_draw_ctl(uint8_t *rgbx_bits, int stride_px, const TouchView *v, const TouchCtl *t);
  ```

  When `t->battle` is set, it draws the battle buttons (pressed ones highlighted from `t->pressed`) and the stick: the active ring and knob, or a faint hint ring centred at (`x1 − 110`, `y0 + 370`). When `t->battle` is 0, it draws nothing.

Steps:

- [ ] **Step 1: Drawing.** Add `static void fill_circle(uint8_t *px, int stride, int lim_w, int lim_h, int cx, int cy, int r, uint8_t r8, uint8_t g8, uint8_t b8, uint8_t a)`, blended like `fill_round_rect` and clipped to the buffer. Add `ring(...)`, which is two filled circles: the outer at alpha 60 and the inner `r − 6` at alpha 0, drawn as an annulus by skipping inner pixels. The ring is radius `STICK_R`, white, alpha 70. The knob is radius `STICK_KNOB_R`, white, alpha 130. The hint ring is alpha 35. Buttons use the existing `fill_round_rect` and `draw_label` with `touch_label_scale`.

- [ ] **Step 2: Wire `android.c`.**
  - **Router state:** replace `static TouchState g_touch` with `static TouchCtl g_ctl` and `touch_ctl_init` it where `touch_state_init` was called.
  - **`handle_motion`:** compute `action` and `ptr_id` as now.
    - For `AMOTION_EVENT_ACTION_MOVE`, loop over every pointer index `i < AMotionEvent_getPointerCount(event)`. For each, compute `gx/gy` with `android_fb_touch_to_game` and call `touch_ctl_pointer(&g_ctl, &v, 3, pid_i, x_i, y_i, gx, gy, now, frame, &out)`, then `apply_touch_out(&out)`.
    - For DOWN, UP, CANCEL, POINTER_DOWN and POINTER_UP, call it once for the indexed pointer. CANCEL means every pointer: loop with action 2.
    - Delete the old button/second-finger branches; the router owns them now.
  - **Per frame** (where `touch_on_frame` runs today):

    ```c
    uint32_t view = MEM32(0x66ae88u);
    touch_ctl_set_battle(&g_ctl, view != 0 && MEM8(0x66ae90u) == 1);
    touch_ctl_frame(&g_ctl, frame, now, &out);
    apply_touch_out(&out);
    ```

    Include `mem.h` if needed.
  - **Stick output (`apply_touch_out`):** if `o->stick_dx || o->stick_dy`, call `plat_mouse_note_relative(o->stick_dx, o->stick_dy)` and nothing else. Do not change `mx/my`, do not post WM_MOUSEMOVE, and do not call `plat_mouse_feed_relative`. `Dev_GetDeviceState` takes the accumulated counts on its next call. This keeps the crane flying while the cursor sits at a screen edge.
  - **Back key (`handle_key`):** ignore events with `AKeyEvent_getRepeatCount(event) > 0`. On DOWN, also call `touch_ctl_escape(&g_ctl)`.
  - **Drawing:** replace the `touch_draw_ui_buffer(..., g_ui_pressed)` calls in `plat_present8` and `plat_present16` with `touch_draw_ctl(bits, stride, &tv, &g_ctl)`.
  - Delete `g_ui_pressed` if it becomes unused.

- [ ] **Step 3: Build** host tests (`make -C build/cmake -j8 && (cd build/cmake && ctest)`, all pass) and the APK (`tools/android/build_apk.sh`, exit 0). Do not install it; the controller tests on the emulator.

- [ ] **Step 4: Update `README.md`.** In the Android controls table (the row with «Боковые кнопки в letterbox»), describe the new battle layout: joystick on the right, SELECT/MAGNET/ATTACK/C/V/TAB on the left, MENU top-right, YES/NO for the quit prompt, and the old scheme outside battle. Remove the «Phone controls» flying and quit bullets from `docs/backlog.md` and keep anything not done (size/opacity settings, mirror layout).

- [ ] **Step 5: Commit** `android: joystick and battle buttons`.

---

### Task 5 (controller): emulator check and release

Not an implementer task. The controller:
1. Installs the APK on the Pixel_8_Pro emulator and pushes data (`tools/android/push_data.sh`).
2. Enters Training Level 1 by taps.
3. Holds `adb shell input swipe X Y X+60 Y 3000` in the stick zone and compares screenshots: the view moved. Repeats straight up (`X Y X Y-60 3000`) and checks that the view keeps moving for the whole 3 s, not only at the start: the edge-clamp regression.
4. Presses MENU, checks that "Quit Level? Y/N" and YES/NO show, then presses NO and checks that the prompt is gone.
5. Builds `tools/android/build_apk.sh --with-data`, replaces the MEGA release, and asks the user to try it.
