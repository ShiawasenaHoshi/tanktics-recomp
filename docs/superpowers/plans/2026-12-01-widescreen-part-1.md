# Widescreen, part 1 (geometry + recon gate) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add the `HIRES_WIDE` geometry and `--wide=W` flag (frames identical to the original at W = 640), and produce the recon document that decides how stages 3–7 of the widescreen spec are built.

**Architecture:** `HIRES_WIDE` reuses the physical world buffer of `HIRES_BIGBUF` (1472×1104, pitch 1472) and widens only the logical extent (`ext_w = 736 + (W − 640)`) and the view window (`win_w = 464 + (W − 640)`). Part A replacements that hard-code the logical width 736 read `g_hires.ext_w` instead. The recon task maps every place in the exe that knows 464/736/640 in battle; its result is the gate for part 2 of the plan.

**Tech Stack:** C11, CMake/ctest, the project's recompiled guest (`build/gen`), shell boot tests, decompiled functions in `re/decomp/functions/` (local only, never committed).

Spec: `docs/superpowers/specs/2026-12-01-widescreen-design.md`.

## Global Constraints

- Output width: `W = clamp(round_up_8(480 · aspect), 640, 1120)`; any `W` the code accepts is a multiple of 8 in [640, 1120].
- `HIRES_WIDE` physical buffer: 1472×1104, pitch 1472, `scale = 1`, anchor `36·1472 + 48`, `win_x = 216`, `win_y = 44`, `win_h = 464`, `ext_h = 552`.
- `HIRES_WIDE` logical sizes: `win_w = 464 + (W − 640)`, `ext_w = 736 + (W − 640)`, `out_w = W`. All other modes have `out_w = 640`.
- At `W = 640` every frame must be pixel-identical to the original (0 px difference).
- Never commit or push `original/`, `disc/`, `re/`, `build/`, `.venv/`, `.superpowers/`, game data or code/text copied from the exe's decompilation. Recon docs may cite addresses, field offsets and short paraphrases, not pasted decompiler output.
- Always run the game bounded: `tests/boot/run_bounded.sh` (never a bare `build/cmake/tanktics`); kill nothing you did not start.
- Code comments in `src/hires/` follow the existing style (Russian is fine, matching neighbours).
- Generation command if the guest must be regenerated: `python3 -m tools.recomp gen re/pcode build/gen --overrides src/hires/overrides.txt --relocs src/hires/relocs.txt` ("2 errors" in its output are pre-existing).
- Build: `cmake --build build/cmake -j8`; tests: `ctest --test-dir build/cmake --output-on-failure`.

---

### Task 1: `HIRES_WIDE` geometry, `--wide=W`, logical width in part A code

**Files:**
- Modify: `src/hires/hires.h`
- Modify: `src/hires/hires.c`
- Modify: `src/hires/scroll.c:14-28` and `src/hires/scroll.c:170-176`
- Modify: `tests/c/test_hires_geom.c`
- Modify: `tests/boot/test_hires_bigbuf.sh`

**Interfaces:**
- Consumes: `HiresGeom`, `hires_geom`, `hires_set_mode`, `hires_parse_arg`, `g_hires` (part A).
- Produces (used by part 2 of the plan):
  - `HIRES_WIDE = 3` in `HiresMode`;
  - `int out_w` field in `HiresGeom` (output frame width);
  - `int hires_wide_clamp(int w)` — round up to 8, clamp to [640, 1120];
  - `int hires_wide_width(int win_w, int win_h)` — W for a window;
  - `void hires_geom_wide(int out_w, HiresGeom *g)`;
  - `void hires_set_wide(int out_w)`;
  - `hires_parse_arg("--wide=W")` returns 1 and sets `HIRES_WIDE` with `hires_wide_clamp(W)`.

- [ ] **Step 1: Write the failing tests**

Add to `tests/c/test_hires_geom.c` before `main`, and call them from `main`:

```c
static void test_wide_clamp(void) {
    CHECK_EQ(hires_wide_clamp(640), 640);
    CHECK_EQ(hires_wide_clamp(600), 640);
    CHECK_EQ(hires_wide_clamp(854), 856);
    CHECK_EQ(hires_wide_clamp(1067), 1072);
    CHECK_EQ(hires_wide_clamp(1120), 1120);
    CHECK_EQ(hires_wide_clamp(1500), 1120);
}
static void test_wide_width(void) {
    CHECK_EQ(hires_wide_width(640, 480), 640);
    CHECK_EQ(hires_wide_width(1920, 1080), 856);   /* 16:9 */
    CHECK_EQ(hires_wide_width(2400, 1080), 1072);  /* 20:9 */
    CHECK_EQ(hires_wide_width(3440, 1440), 1120);  /* 21.5:9 → cap */
    CHECK_EQ(hires_wide_width(1024, 768), 640);    /* 4:3 */
    CHECK_EQ(hires_wide_width(1000, 0), 640);      /* bad window */
}
static void test_wide_geom(void) {
    HiresGeom g; hires_geom_wide(1120, &g);
    CHECK_EQ(g.mode, HIRES_WIDE); CHECK_EQ(g.scale, 1);
    CHECK_EQ(g.buf_w, 1472); CHECK_EQ(g.buf_h, 1104);
    CHECK_EQ(g.buf_bytes, 0x18cc00u); CHECK_EQ(g.anchor, 36u * 1472 + 48);
    CHECK_EQ(g.win_x, 216); CHECK_EQ(g.win_y, 44);
    CHECK_EQ(g.win_w, 944); CHECK_EQ(g.win_h, 464);
    CHECK_EQ(g.ext_w, 1216); CHECK_EQ(g.ext_h, 552);
    CHECK_EQ(g.out_w, 1120);
    hires_geom_wide(640, &g);
    CHECK_EQ(g.win_w, 464); CHECK_EQ(g.ext_w, 736); CHECK_EQ(g.out_w, 640);
    hires_geom_wide(700, &g);                       /* clamps to 704 */
    CHECK_EQ(g.out_w, 704); CHECK_EQ(g.win_w, 528); CHECK_EQ(g.ext_w, 800);
}
static void test_wide_parse(void) {
    hires_set_mode(HIRES_OFF);
    CHECK_EQ(g_hires.out_w, 640);
    CHECK_EQ(hires_parse_arg("--wide=856"), 1);
    CHECK_EQ(g_hires.mode, HIRES_WIDE); CHECK_EQ(g_hires.out_w, 856);
    CHECK_EQ(g_hires.ext_w, 952);
    CHECK_EQ(hires_parse_arg("--wide=abc"), 0);
    CHECK_EQ(hires_parse_arg("--wide="), 0);
    CHECK_EQ(g_hires.out_w, 856);                   /* unchanged by bad args */
    hires_set_mode(HIRES_BIGBUF);
    CHECK_EQ(g_hires.out_w, 640);
}
```

Also add `CHECK_EQ(g.out_w, 640);` to the existing `test_off`, `test_bigbuf` and `test_x2`.

`main` becomes:

```c
int main(void) {
    test_off(); test_bigbuf(); test_x2(); test_set_and_parse();
    test_wide_clamp(); test_wide_width(); test_wide_geom(); test_wide_parse();
    TEST_MAIN_END;
}
```

- [ ] **Step 2: Run the tests to verify they fail**

Run: `cmake --build build/cmake -j8 --target test_hires_geom`
Expected: compile error (`HIRES_WIDE`, `out_w`, `hires_wide_clamp` undeclared).

- [ ] **Step 3: Implement the geometry**

In `src/hires/hires.h`:

```c
typedef enum { HIRES_OFF = 0, HIRES_BIGBUF = 1, HIRES_X2 = 2, HIRES_WIDE = 3 } HiresMode;
```

Add the field at the end of `HiresGeom`:

```c
    int out_w;            /* ширина выходного кадра: 640, в HIRES_WIDE — W */
```

Add the declarations after `hires_set_mode`:

```c
int  hires_wide_clamp(int w);                 /* вверх до кратного 8, в [640, 1120] */
int  hires_wide_width(int win_w, int win_h);  /* W по пропорциям окна */
void hires_geom_wide(int out_w, HiresGeom *g);
void hires_set_wide(int out_w);
```

In `src/hires/hires.c`, at the end of `hires_geom` add `g->out_w = 640;`. Add after `hires_set_mode`:

```c
int hires_wide_clamp(int w) {
    w = (w + 7) & ~7;
    if (w < 640) w = 640;
    if (w > 1120) w = 1120;
    return w;
}

int hires_wide_width(int win_w, int win_h) {
    if (win_w <= 0 || win_h <= 0) return 640;
    return hires_wide_clamp((480 * win_w + win_h - 1) / win_h);
}

void hires_geom_wide(int out_w, HiresGeom *g) {
    int extra;
    hires_geom(HIRES_BIGBUF, g);
    g->mode = HIRES_WIDE;
    g->out_w = hires_wide_clamp(out_w);
    extra = g->out_w - 640;
    g->win_w = 464 + extra;
    g->ext_w = 736 + extra;
}

void hires_set_wide(int out_w) { hires_geom_wide(out_w, &g_hires); }
```

In `hires_parse_arg`, before `return 0;`:

```c
    if (!strncmp(arg, "--wide=", 7)) {
        char *end;
        long w = strtol(arg + 7, &end, 10);
        if (end == arg + 7 || *end != '\0') return 0;
        hires_set_wide((int)w);
        return 1;
    }
```

Add `#include <stdlib.h>` to `hires.c`.

- [ ] **Step 4: Run the geometry tests**

Run: `cmake --build build/cmake -j8 --target test_hires_geom && ctest --test-dir build/cmake -R hires_geom --output-on-failure`
Expected: PASS.

- [ ] **Step 5: Replace the hard-coded logical width in `scroll.c`**

`scroll.c` maps the game's logical offsets (stride 736) to the physical buffer. In `HIRES_WIDE` the logical stride is `g_hires.ext_w`. Replace lines 14–15:

```c
#define LOG_W           ((uint32_t)g_hires.ext_w)
#define LOG_ANCHOR      (36u * LOG_W + 48u)
```

In `hires_scroll_row_table_check` (around line 172) keep the rows `-36 … 551` but use `LOG_W` (now `g_hires.ext_w`) for the expected value. The loop bound 552 becomes `g_hires.ext_h`:

```c
    for (int row = -36; row < g_hires.ext_h; row++) {
```

Do not change any other file in this step. `blit.c` copies the 464-wide window to the 640 screen; it stays as is in part 1 (host composition is part 2).

- [ ] **Step 6: Run all unit tests**

Run: `cmake --build build/cmake -j8 && ctest --test-dir build/cmake --output-on-failure`
Expected: all tests pass (27 before this task plus none new, since `test_hires_geom` grew in place).

- [ ] **Step 7: Make the boot comparison test take the mode as a parameter**

In `tests/boot/test_hires_bigbuf.sh`, replace `run_side big --hires-bigbuf` with:

```sh
run_side big ${HIRES_SIDE_ARGS:---hires-bigbuf}
```

Then run both:

```bash
tests/boot/test_hires_bigbuf.sh
```

```bash
HIRES_SIDE_ARGS=--wide=640 tests/boot/test_hires_bigbuf.sh
```

Expected: both print `OK tut_0800` … `OK tut_2300` and `PASS`.

- [ ] **Step 8: Commit**

```bash
git add src/hires/hires.h src/hires/hires.c src/hires/scroll.c tests/c/test_hires_geom.c tests/boot/test_hires_bigbuf.sh
git commit -m "hires: widescreen geometry and --wide=W flag"
```

---

### Task 2: Recon — every battle-time dependency on 464 / 736 / 640

This task writes a document, not code. It is the gate in the spec: its answers decide part 2 of the plan.

**Files:**
- Create: `docs/widescreen-recon.md`

**Inputs:**
- Decompiled functions: `re/decomp/functions/` (one file per function, named by address).
- Existing knowledge: `docs/upscale-recon.md` (sections "Stage 1 tables" A–E and the mode-branch/projection notes), `src/hires/overrides.txt` (what part A already replaces).
- Diagnostic build with write watch, if a writer has to be confirmed at runtime: apply `.superpowers/sdd/2026-11-30-hires-part-a/mem_watch.patch` in a scratch worktree, `cmake -S . -B build/watch -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-DMEM_WATCH`, run under `tests/boot/run_bounded.sh`; it prints `[watch] fn=... writes=N` for writers into the world buffer. Never commit the patch.

**Interfaces:**
- Produces: `docs/widescreen-recon.md` with the sections below. Part 2 of the plan cites its table rows by address.

- [ ] **Step 1: Find constant users**

Search the decompiled functions for these values in all spellings (decimal, hex, negative, as part of an expression):
- 464 / 0x1d0 and 232 / 0xe8 (window and half-window);
- 736 / 0x2e0, 552 / 0x228, 0x63300;
- 640 / 0x280, 639 / 0x27f, 632 / 0x278 (screen width, right edge of the window);
- 168 / 0xa8, 216 / 0xd8, 0x67b0;
- the projection half-windows 710561 / 0xad7a1 and the float bits 0x49021b8c (532921);
- the view struct fields: reads of `+0x1c`, `+0x1e` through the pointer at `0x66ae88`.

Keep only functions that run during battle (reachable from the battle frame loop, or from the input handlers in battle). Note which of them part A already replaces (`src/hires/overrides.txt`).

- [ ] **Step 2: Write section "A. Table"**

One row per function: address, what it does in one line, which constant/field it uses, how it must change for `HIRES_WIDE` (one of: "reads `+0x1c` — works if the field holds `ext_w`", "hard-coded — needs override", "screen-only — leave", "unknown — needs runtime check"), and whether part A already overrides it.

- [ ] **Step 3: Write section "Б. Drawing over the world window"**

List every place that, in battle, draws into the 640×480 screen surface inside the rectangle x 168–631, y 8–471 after the world window was copied there (cursor, selection box, health bars, tooltips, messages). For each: address, what is drawn, and whether it is world-anchored (moves with the map) or screen-anchored. The spec switches to "widen the screen surface" if there are more than five such places, or if any cannot be told apart from panel drawing. State the count and the verdict explicitly.

- [ ] **Step 4: Write section "В. Visibility and fairness"**

Answer with addresses: does anything decide what the player sees, can target or is told about, based on the window rectangle? Examples to look for: fog of war updates, "unit on screen" checks used for orders, sound or alerts, AI reacting to the player's camera. Verdict: "window size does not affect game rules" or a list of effects.

- [ ] **Step 5: Write section "Г. Map edge and camera clamp"**

Where the camera position is clamped to the map; in which units; whether the clamp uses the window size. What the game draws outside the map today (if a 464 window can ever show beyond the edge). Recommendation for `HIRES_WIDE`: move the clamp, or draw the off-map area.

- [ ] **Step 6: Write section "Д. Input"**

Where mouse X is clamped to 640/639; where a screen point is converted to a world point; checks like "x inside the window". Same for the minimap view rectangle (`0x42ad20` and its caller).

- [ ] **Step 7: Write section "Е. Battle-mode flag"**

Which field (address or view struct offset) tells the host that the world view is active, so the host composes the wide frame only in battle and centres menus otherwise. Confirm with a runtime log if the static answer is not certain.

- [ ] **Step 8: Write section "Ж. Verdict"**

- Total number of places needing change (count from the table).
- Method: host composition (spec's method 2) confirmed, or switch to widening the screen surface (method 1), with the reason.
- Any blocker for the user: a fairness effect from section В, or more than 15 places.
- Proposed task list for part 2 (stages 3–7 of the spec), one line per task, with the addresses each task covers.

- [ ] **Step 9: Commit**

```bash
git add docs/widescreen-recon.md
git commit -m "docs: widescreen recon"
```

---

## Gate after Task 2

The controller reads `docs/widescreen-recon.md`.
- **Blocker in section Ж** (fairness effect or more than 15 places): report to the user in plain Russian and wait for a decision.
- **Otherwise:** write `docs/superpowers/plans/2026-12-01-widescreen-part-2.md` (stages 3–7 of the spec) from the section Ж task list, then execute it the same way.
