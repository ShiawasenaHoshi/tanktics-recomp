# Widescreen: reconnaissance of battle-time size dependencies (2026-12-01)

Goal: the battle world window (464x464 at screen (168, 8), cut from a 736x552 world buffer at (216, 44)) becomes `view_w` wide (up to 944) while the 160-px panel stays. This document lists every place in the original code that knows the window width 464, the buffer size 736x552 or the screen width 640, and answers the open questions of the spec (`docs/superpowers/specs/2026-12-01-widescreen-design.md`).

All addresses are guest addresses in the original exe. `view` means the struct at `MEM32(0x66ae88)`.

## Method

- Static: grep over all 2905 decompiled functions for the constants (464/0x1d0, 232/0xe8, 736/0x2e0, 552/0x228/0x63300, 640/0x280, 639/0x27f, 632/0x278, 168/0xa8, 216/0xd8/0x67b0, 710561/0xad7a1/0x49021b8c) and for every access to the view struct (132 functions through `0x66ae88`, 6 more through the accessor `0x447be0`). Hits were filtered by call graph: only functions reachable from the battle frame (`0x446ed0` main loop -> `0x447080` logic, `0x447070` -> `0x4473f0` render) were kept.
- Runtime (diagnostic build with write watch, scratch worktree, tutorial script, 2310 frames, headless): view fields read at the end of the run; every write into the 640x480 screen surface inside x 168..631, y 8..471 was attributed to the writing function, split by "battle loop active" (see section Е); the peak of the dirty-tile list was logged. Nothing from the diagnostic build is committed.
- Coverage limit: the tutorial exercises normal play, the radar drag and the track drag. It does not toggle the panel, pause, or play multiplayer. Anything depending on those is marked.

Key facts established first (they shape everything below):

- Frame order in battle (`0x4473f0`): everything is drawn into the world buffer (`0x4471d0`: terrain `0x40df50`, 3D `0x425ca0`, text and records), then the window is copied to the screen (`0x4be860`: `0x42abf0` when the panel layout flag `DAT_0066aeb8` is 1, else `0x42ac50`), then `0x447380` only erases/marks rectangles in the buffer for the next frame, then `0x447460` scrolls the camera.
- The camera (`view+4/+6`) is the world position of screen pixel (0, 0), not of the window corner. Tile culling (`0x40dfd0`) maps world to buffer by adding the margins 48/36.
- The window is already parametric in the original: the game has a second layout without the panel (toggled by `0x447f20`) where `+0x14` is 624 and the window sits at x = 8. Most window code reads `+0x14/+0x16/+8/+0xa` and works for any width.
- Runtime values of the view struct in battle (panel layout): +8=168, +0xa=8, +0x10=479, +0x12=639, +0x14=464, +0x16=464, +0x18=640, +0x1a=480, +0x1c=736, +0x1e=552, +0x20=160, +0x2a=216, +0x2c=44, +0x3b=3, +0x41=8, `DAT_0066aeb8`=1.

## A. Table

Legend for "Change":
- **field** = reads a view field; correct if the field holds the wide value (`view_w` for +0x14, `W-1` for +0x12, `ext_w` for +0x1c);
- **override** = hard-coded or derives the window from the screen width 640; needs a host override or a post-fix;
- **leave** = screen-only (the 640x480 surface is not widened under method 2);
- **unknown** = needs a runtime check.

"Part A" = already in `src/hires/overrides.txt`.

### A1. View setup and layout switching

| # | Address | What it does | Constant / field | Change | Part A |
|---|---|---|---|---|---|
| 1 | `0x447bf0` (from `0x448860` <- `0x4488f0`/`0x448930` <- `0x41f070`, `0x430da0`) | Builds the view struct. | Writes +0x1c/+0x1e as the literals 0x2e0/0x228; +0x2a/+0x2c as +8+0x30 and +0xa+0x24; +0x14 = screen_w - panel - 2*border (464), +0x16 = screen_h - 2*border; +0x10/+0x12 = 479/639. Values confirmed at runtime. | **override** (post-fix after the call: +0x1c=ext_w, +0x14=view_w, +0x12=W-1; +0x2a/+0x2c keep 216/44) | no |
| 2 | `0x447f20` (from `0x416e40`, `0x42dc10`: panel hide/show) | Switches panel layout; sets `DAT_0066aeb8`; recomputes +0x14/+0x16/+8/+0xa/+0x22/+0x24/+0x2a/+0x2c; in the no-panel layout clamps camera x to at least -border (`+0x41`). | Derives the window from +0x18 (640), +0x20 (160), +0x41 (8). Would reset +0x14 to 464 / 624 after any toggle. Not exercised by the tutorial. | **override** (use `view_w`; no-panel window = W-16) | no |
| 3 | `0x448970` / `0x448980` | Get/set `DAT_0066aeb8` (1 = panel layout, 0 = no panel). | Read by 0x4be860, 0x41ad00, 0x416660, 0x4471b0, 0x46a000, 0x428150, 0x447700, 0x447f20. | leave (host reads the byte) | no |

### A2. Point conversion and 3D visibility (depend on the screen width)

| # | Address | What it does | Constant / field | Change | Part A |
|---|---|---|---|---|---|
| 4 | `0x448340` | Converts a world point to a window or screen point and answers "inside region?". 7 modes chosen by the caller. | Modes 3, 4, 6, 7 test x against +0x18 - border (632) and +0x20 (panel); mode 2 against +0x18/+0x1a; mode 1 against +0x1c/+0x1e. Callers pass the mode: `0x46a500` (object visible, mode 3/4 from `DAT_0052fd66` low byte, set by 0x46a000), `0x4744b0` (3D candidate cull, mode 6/7, half-tile margin), `0x428150` and `0x427fb0` (screen-anchored records, mode = panel flag + 3), `0x40b650` (3D bounds). | **override** (replace +0x18 by the real window right edge; keep +0x18 = 640 for the screen-sized readers in row 13) | no |
| 5 | `0x4059a0` | 3D projection: builds the world->pixel matrix. | Reads +0x1c/+0x1e as the destination range; world half-window literals: X +-710561 (`0xad7a1` and its negative `0xfff5285f`), Y/Z half-window 532921 given as float bits `0x49021b8c`; the 2x-mode twins are `0x15af42` and `0x49821b8c`. | **override** (half-window X scaled by `ext_w/736` so a pixel per world unit stays constant) | no (spec stage 3) |
| 6 | `0x46a000` (thunk `0x41ad90`) | Sets the 3D viewport and the rasterizer clip rectangle (`0x405b90`) and the region modes (panel layout: 4/6, else 3/7). | Reads +0x2a/+0x2c/+0x14/+0x16/+0x1e. | **field** | no |
| 7 | `0x46a500`, `0x40b650`, `0x40a820`, `0x4744b0`, `0x46ae70` | Per-object visibility and bounding tests for the 3D list. | Compare against `DAT_0052fd5c..66` (copied from +0x2a/+0x2c/+0x14/+0x16 by 0x46a000) and call 0x448340. | **field** (follow rows 4 and 6) | no |

### A3. Extent users (+0x1c/+0x1e as logical size)

| # | Address | What it does | Constant / field | Change | Part A |
|---|---|---|---|---|---|
| 8 | `0x40dfd0` | Tile culling for the dirty-tile redraw. | Accepts a tile if buffer x is in [1, +0x1c - 0x30) and y in [1, +0x1e - 0x24). | **field** | no |
| 9 | `0x448710` | World position of the view centre. | camera + (+0x1c - 0x60)/2, camera + (+0x1e - 0x48)/2. Callers are audio and an ambient spawn (section В). | **field** | no |
| 10 | `0x46a120` | Puts the 3D camera target at the same centre and rebuilds the projection (calls 0x4059a0). | Same formula as row 9. | **field** | no |
| 11 | `0x405b30` | Writes the 3D row table (`0x509c58`) from the buffer base. | +0x1e rows, +0x1c step. | **field** (height stays 552) | yes |
| 12 | `0x4bd500` (from `0x40df50`, `0x4ab5c0`) | Draws one terrain tile. | Anchor `buf+0x67b0` (36 rows * 736 + 48); rows from static tables `0x692000`/`DAT_00626398` (i-36)*736. | **field** (replacement is a shape-map copier using P; spill past the logical edge is up to +24 px, fits in P=1472 for ext_w <= 1216) | yes |

### A4. Pitch users that are not yet replaced

| # | Address | What it does | Constant / field | Change | Part A |
|---|---|---|---|---|---|
| 13a | `0x46c380` | Shadow/sprite writer into the buffer. | +0x1c used as the row pitch, +0x1e as height. | **override** (pitch must be P, not ext_w; same delegate trick as `0x43a440`) | no |
| 13b | `0x46bf60` | Same family. | same | **override** | no |
| 13c | `0x46bb10` | Same family. | same | **override** | no |
| 13d | `0x46b920` | Same family. | same | **override** | no |
| 13e | `0x46b750` | Same family. | same | **override** | no |

These five did not write into the buffer in the tutorial (part A noted the same), so their behaviour under wide mode is **unknown — needs runtime check**, but the static reading says pitch = +0x1c, which is ext_w in wide mode and P in the buffer.

### A5. Screen-clip users (+0x10/+0x12 = 479/639)

| # | Address | What it does | Constant / field | Change | Part A |
|---|---|---|---|---|---|
| 14 | `0x415be0`, `0x417a10`, `0x417cf0`, `0x41b790`, `0x427840`, `0x427fb0`, `0x428150`, `0x447240`, `0x4472e0` | Text and record drawers into the buffer; pass +0x12/+0x10 as the clip of the text surface or compare sprite right/bottom edges against them. | +0x12 = 639 would clip anything drawn right of screen x 638 (world labels and records near the right edge of a wide window). | **field** (set +0x12 = W-1) | `0x417cf0`: yes (anchor remap only) |
| 15 | `0x40f5b0` | Sets the text surface and clip. | Takes the clip from its caller (row 14). | **field** | yes |

### A6. Window-size users (+0x14/+0x16, +8/+0xa)

| # | Address | What it does | Constant / field | Change | Part A |
|---|---|---|---|---|---|
| 16 | `0x425900` | Camera target: focus point minus half the window. | target = projected focus - (+8 + (+0x14)/2), likewise for y. | **field** | no |
| 17 | `0x447460` | Scroll step: applies the velocity and caps it. | |v| <= +0x14 - +0x40 (x) and +0x16 - +0x3e (y). | **field** | no |
| 18 | `0x43e8b0` (from `0x447460`) | Scrolls the buffer by copy, clears the exposed strip to colour 0, redraws it. | Copy widths from +0x14/+0x16; pitch +0x1c; calls 0x42a760/0x42a820, 0x4bd180, 0x4ab5c0. | **field** (replacement already takes P and LOG_W) | yes |
| 19 | `0x4ab5c0` (callers `0x41b200`, `0x425cb0`, `0x43e8b0`) | Draws all terrain tiles in a screen rectangle. | Rectangle comes from the caller (+8, +0xa, +0x14, +0x16). Tile list is the 128x128 map table (`DAT_005c9000`, tile positions in world pixels). | **field** | no |
| 20 | `0x41b200`, `0x425cb0` | Full window redraw (clear buffer + `0x4ab5c0` over the window); at battle start and after layout change. | +8/+0xa/+0x14/+0x16. | **field** | no |
| 21 | `0x417c60`, `0x41b830` (thunks `0x4473d0`, `0x4473e0`), `0x41b660` | Erase and mark a window-sized or strip rectangle (via `0x41b360` -> `0x4bd180` and `0x40dc10`) when overlays are active. | +8/+0xa/+0x14/+0x16. | **field** | no |
| 22 | `0x417a10`, `0x417cf0`, `0x41b790`, `0x447240`, `0x4472e0` | Centre messages in the window. | x = +0x14/2 - text/2; y = +0x16/2 - line/2. | **field** | `0x417cf0`: yes |
| 23 | `0x4bd180` | Clears or fills a rectangle in screen coordinates (dirty rects, scroll strips, overlay erase). | Clamps x to 0x27f and y to 0x1df; y*0x2e0; buffer limit 0x63300. | **override** (edit the part A replacement: x clamp = W-1; the 0x1df clamp stays) | yes |
| 24 | `0x40dc10` | Marks the tiles under a rectangle dirty (writes to the dirty list at `0x62ca08`..`0x62dcc7`, 1200 entries, no write-side bound check). | Count grows with window area. Measured peak in battle at the 464 window: 599 of 1200. | **override** (relocate or enlarge the list; only `0x40dbd0` init, `0x40dc10`, `0x40df50` touch it; see section Г) | no |

### A7. Buffer, copies, screen — leave

| # | Address | What it does | Constant / field | Change | Part A |
|---|---|---|---|---|---|
| 25 | `0x4be8c0`, `0x4bd160`, `0x42a7b0`, `0x4bd290`, `0x42a760`, `0x42a820`, `0x42a8f0`, `0x42a980`, `0x41b470`, `0x41b610`, `0x4175c0`, `0x42aa10`, `0x42aaa0` | Allocation, clear, fill, scroll, text and tile helpers on the buffer. | 0x2e0/0x228/0x63300/0x67b0 pitch literals. | already P-based; `scroll.c` already uses `ext_w` as the logical width, `blit.c` reads the logical width from +0x1c | yes |
| 26 | `0x42abf0` / `0x42ac50` (from `0x4be860`, thunk `0x41b1f0`) | Copy the window to the screen: 464x464 from buffer (216,44) to screen (168,8), or 624x464 from (56,44) to (8,8) in the no-panel layout. | Row counts 0x1d0, dword counts 0x74 / 0x9c, strides. | **leave** for the game surface; this is the hook point where the host reads the window from the buffer (`win_x`, `win_y`, width `view_w` or `W-16`) | yes |
| 27 | `0x42a8c0` (from `0x4be420`, thunk `0x41ae00`) | Copies the full 640x480 from the buffer anchor to the screen (full refresh). Seen once in battle in the run. | 640x480. | leave (same pixels as the buffer) | yes |
| 28 | `0x42ad20` (from `0x4bf000` <- `0x41ad00`) | Copies the 144x144 radar diamond from buffer (127, 44) to the screen; the diamond (apex at x 79..80) fills panel x 8..151, y 8..151. | Fixed shape. | leave (panel; panel layout only) | yes |
| 29 | `0x41f9f0`, `0x41fa60`, `0x4beab0`, `0x4be6c0`, `0x447700` | Level-start screen refresh, panel background, screenshot, clear screen, battle setup. | +0x18/+0x1a = 640/480 as the real screen size. | leave; these readers need +0x18 to stay 640 (reason to override row 4 instead of changing +0x18) | `0x4be9a0` path: yes |
| 30 | `0x42ab20`, `0x42ab80`, `0x42aca0` and the `0x4be4xx`..`0x4be6xx` wrappers | 640-pitch blits to the screen (panel text, buttons, menu cursor). | 640 pitch. | leave | yes |

### A8. Host files outside the guest (for the Д and Ж lists)

| Place | What | Change |
|---|---|---|
| `platform/sdl.c` lines ~28, 52, 326-327, 419-438 | 640x480 ARGB buffer, window icon, `SDL_RenderSetLogicalSize(640,480)`, texture 640x480, present converters. | frame becomes W x 480 |
| `platform/android.c` ~384-414 | 640x480 RGBX staging. | same |
| `platform/android_fb.c` 8-67 | Letter/pillar-box geometry; touch clamps to 639/479. | geometry per W; clamp to W-1 inside the window area |
| `platform/touch.c` 18-19, 151-179 | Touch overlay assumes 640x480 plus offsets. | per W |
| `win32/user32.c` 76 | `GetSystemMetrics` returns 640x480. | keep (game screen is still 640x480) |

## Б. Drawing over the world window

Question: what does the game draw into the 640x480 screen surface inside x 168-631, y 8-471 after the window copy, in battle?

**Count: 0. Verdict: method 2 (host composition) holds for this question.**

Evidence at runtime (watched every 8/16/32-bit guest write into the locked 640x480 8-bit back surface, filtered to the window rectangle, tutorial run, split by "battle loop active" = byte `0x66ae90`):

- In battle the only writers were `0x42abf0` (the window copy, every frame, 85.5 million watched stores over the run) and `0x42a8c0` (one full refresh, 53,824 stores = one 464x464 region, source is the same buffer).
- Outside battle (front end, level loading) the writers were `0x42ab20` (menu/loading blits), `0x42ab80` (sprite at x 168..353, y 133..274), `0x4182b0` (screen clear) and `0x42a8c0`. None of them runs in the battle loop.

Static candidates examined and excluded:

| Candidate | Address | Why it does not draw over the window in battle |
|---|---|---|
| Software mouse cursor and save-under | `0x410950`, `0x410cb0`, `0x411990`, `0x4111a0`, `0x4122c0`, `0x4be570` | Called from the menu loop `0x410f20` and its helpers; only the menu run showed them. The port stubs `SetCursor`/`ShowCursor` (`win32/user32.c` 263-265). No guest code draws a cursor into the screen in battle (runtime), so the cursor is not part of the composed frame; how the host shows one is a stage 6 question. |
| Panel update from a saved region | `0x41b000` (via `0x41ae30`, `0x416e70` case 1) -> `0x4be5e0` -> `0x42ab80` | Panel x < 160; no writes in the window rectangle at runtime. |
| Radar diamond | `0x4bf000` -> `0x42ad20` | Panel only (screen x 8..151). |
| Screenshot | `0x4beab0` | Reads the surface. |
| Overlay erase | `0x447380` -> `0x417c60`, `0x41b830`, `0x427b30`, `0x416560`, `0x427f80`, `0x4179d0`, `0x46a8a0` | Despite the name, these clear rectangles in the **buffer** (`0x41b360` -> `0x4bd180`, colour 0) and mark tiles dirty; they do not touch the screen. |

Things that look like overlays but are already in the buffer, screen-anchored (not map-anchored), so the host sees them for free: the clock (`0x427840`, erase `0x427b30`), the counter next to it (x 400), the tooltip box (`0x416560`), messages (`0x417a10`, `0x417cf0`, `0x41b790`, `0x447240`, `0x4472e0`), and the unit/record sprites (`0x427ee0`/`0x427fb0`/`0x428150`, map-anchored through tile positions). Under wide mode the fixed-x items (clock at x 180, counter at x 400, tooltip at x 180) stay where they are; only the centred messages move with the window centre (row 22). That is a cosmetic choice for stage 5.

Caveats: pause (`DAT_0066adfc` = 1), panel toggle and multiplayer were not run. The no-panel layout copies through `0x42ac50` instead (row 26) and was not run either.

Not a game draw but needed by the host composition: the screen surface has the stone frame in x 0..167 (panel) plus an 8 px frame on the top, bottom and right of the window. A wider window needs the top and bottom bars extended; the host must synthesise them (tile the existing top/bottom bar columns).

## В. Visibility and fairness

**Verdict: window size does not affect game rules.**

Search basis: all 132 functions touching the view struct. The ~45 game-logic functions among them (`0x49d690`, `0x49da00`, `0x49e2c0`, `0x49eac0`, `0x4a2030`..`0x4a4f10`, `0x4a8140`, `0x4a8620`, `0x4ae000`, `0x4ae290`, `0x4af030`, `0x4af190`, `0x4aefa0`, `0x4408c0`, `0x444c40`..`0x445440`, `0x4450b0` and the 0x43xxxx map code) read only the map size (+0/+2, 128x128 tiles). None reads +0x14/+0x16, the camera (+4/+6) or the window rectangle. The per-object visibility lookup (appears to be fog of war: `0x4aefa0`, `0x40bb30`, `0x4a8560`) is keyed by map tile, not by screen position. Orders and targeting are not tied to the window (no "x < 632" test found; see Д).

Effects that do depend on the view geometry, none of which is a rule:

| What | Address | Dependence | Verdict |
|---|---|---|---|
| Sound attenuation and pan from the distance to the view centre | `0x4069a0` (callers `0x4061a0`, `0x4088b0`, `0x408900`, `0x408980`, `0x408a30`, `0x408ab0`) and the ambient mixer `0x407070` (via `0x407050`, `0x406320`) | `0x448710` = camera + (ext - 0x60)/2. With `ext_w` kept consistent the centre stays 80 px left of the window centre exactly as today (320 vs 400). If `ext_w` is not updated, the audio centre would sit off-centre. | audio only; needs ext_w updated (row 1) |
| Ambient object spawned around the view centre | `0x49a0e0` (from `0x499f80`, per frame in `0x425bb0`) | Random offset around the same centre. Gated by `DAT_00689000`, which has no writer in the decompilation. | cosmetic or dead; unknown which |
| Object drawn or not drawn | `0x46a600` -> `0x46a500` | Off-window objects have their drawn flag cleared and their visual slot queued for release (`0x4799a0` -> `0x4799d0`); on-window objects advance their sprite frame (`0x47c190`, `0x46ac30`). No game state is read from this. The tile-keyed visibility lookup (`0x4aefa0`) is checked separately. | rendering bookkeeping |
| AI reacting to the camera | none found | `0x4a0580`/`0x4a05d0` (the human player's followed object) are read by the camera code, not by AI decisions about visibility. | no effect found |

Result: wider windows show more of the same map; nothing the player can see, order or hear is gated by the window rectangle beyond what the camera already allowed by scrolling.

## Г. Map edge and camera clamp

- **No window-based camera clamp exists.** The camera target (`0x425900`) is the projection of the followed object minus (+8 + `+0x14`/2); `0x447410` turns the difference into a per-frame velocity (a quarter of it); `0x447460` caps the step at `+0x14 - +0x40` / `+0x16 - +0x3e` and `0x43e8b0` applies it by copying the buffer. The only explicit camera clamp is in the no-panel branch of `0x447f20` (camera x at least -border).
- **The map limit is applied to game objects, not to the camera.** Logic code compares positions with the map size (+0/+2 = 128 tiles, 16.16 fixed point; e.g. `0x49da00`, `0x4408c0`), so the camera follows something that stays on the map; the window then reaches up to half a window past the edge.
- **Off-map today is black (colour 0).** Runtime frames of the tutorial show black on the far side of the island in a 464 window. Mechanism: scroll strips are cleared to 0 (`0x4bd180` in `0x43e8b0`), overlay rectangles that cross the map diamond (`0x4487a0` is the test) are cleared to 0 before tiles are redrawn (`0x41b360`), and tiles exist only for map cells (`0x4ab0c0`).
- Units: map positions in 16.16 tile units; screen/world pixel positions in `DAT_005c9000` (x = (col - row - 1)*24 + half world width, y = (col + row)*12 + height term).
- **Recommendation for `HIRES_WIDE`: change nothing in the clamp.** Wide mode will show more black beside the map edge, as the original shows black today at 232 px. Moving the clamp would change how the camera follows the commander. If the black area looks bad, keep it for now and treat any painting of the off-map area as a later cosmetic task.
- **Hidden capacity limit (row 24).** `0x40dc10` appends to the dirty-tile list (1200 entries at `0x62ca08`..`0x62dcc7`) with no bound check, and the list counter and pointer (`0x62dcc8`, `0x62dccc`) sit directly after it, so an overflow corrupts them. Measured peak at the start of `0x40df50` in the tutorial (464 window): **599 tiles**. Tile count scales with (width + 72) x (height + 72) px; for a 944 window that is about 599 x 1016/536 = ~1135 of 1200, a 5% margin. Treat it as an overflow risk in busier scenes: relocate the list to a larger host array (the same mechanism as `src/hires/relocs.txt`; only `0x40dbd0`, `0x40dc10` and `0x40df50` use it).

## Д. Input

- **No mouse clamp to 639/632 in the guest battle code.** The in-game cursor state is the struct returned by `0x41f350` (position at +0/+2, deltas at +0x10/+0x12), filled by `0x43b340` and copied to `view+0x32/+0x34` by `0x41f3b0`. The only consumer of the absolute x in the view is `0x425b70`, which compares `+0x32` with the panel width `+0x20` to flag "mouse over panel".
- **Screen point to world point.** There is no battle-time "click at screen x,y to world" conversion in the guest that is bounded by 640. The pointer in battle is driven by DirectInput relative deltas (`0x4254c0`: delta * sensitivity -> movement command) and, in absolute mode, by `GetCursorPos`. The window-membership tests are the ones in row 4 (`0x448340`), used for drawing and 3D culling, not for the cursor.
- **Host side is where 640 is enforced:** `platform/sdl.c` feeds positions in the 640x480 logical space; `platform/android_fb.c` 55-67 clamps touch to 0..639 / 0..479; `win32/user32.c` 115-121 passes `plat_mouse` through `GetCursorPos`. With a W-wide frame the host must (a) map output x up to W-1 and (b) feed the game positions in the same system.
- **Unknown — needs runtime check:** whether the game clamps the integrated pointer in DirectInput relative mode (`DAT_0066b594` path of `0x43b340`) to 640x480. I found no clamp in the decompiled code; the clamp may live in `dx/dinput.c` or `platform/input.c`. A wide window needs the pointer free to reach x >= 640.
- **Minimap.** `0x42ad20` and its caller `0x4bf000` (from `0x41ad00`) copy a fixed 144x144 diamond into the panel (screen x 8..151). The diamond is rendered by the 3D code (`0x46d0b0`, `0x46cfd0`, `0x43d520`) with its own viewport; it does not read the window size, and the runtime frames show no camera rectangle on it. **No change is needed for the minimap;** if a view marker exists it is not drawn from view fields (not verified in a hover state).

## Е. Battle-mode flag

- **Field: byte at guest address `0x66ae90` (`DAT_0066ae90`).** It is set to 1 on entry of the battle loop `0x446ed0` and cleared on exit (`0x446ed0`, also `0x446970`).
- Runtime confirmation: with the flag at 1 the window copy `0x42abf0` ran 85.5 million watched stores; with the flag at 0 it never ran, and the front-end writers (`0x42ab20`, `0x42ab80`, `0x4182b0`) wrote only with the flag at 0. At the end of the tutorial run the flag read 1.
- **Do not use** the view pointer `0x66ae88` or the buffer pointer `+0x2e` as the flag: both exist in the front end too (the menu globe uses the buffer; the front-end `0x42a8c0` copies it).
- Sub-states the host needs in battle: `DAT_0066aeb8` (1: panel layout, window at x 168; 0: no-panel layout, window at x 8, 624 wide, copy `0x42ac50`) and `DAT_0066adfc` (1: waiting state where the window shows only a centred message via `0x41b790`).

## Ж. Verdict

- **Places needing change in the guest: 12** (rows 1, 2, 4, 5, 13a-13e, 23, 24, and the copy hook in row 26). If the five writers in row 13 are fixed by one shared wrapper the real work is 8 pieces. Several more rows are verified only by reading (rows 6-12, 14-22 work if the three fields hold the wide values). Not a blocker (limit is 15).
- **Method: host composition (method 2) confirmed.** Reasons: zero post-copy screen writers in the window rectangle in battle (section Б); the panel and frame come from the unchanged 640x480 screen; the window comes straight from the buffer. Condition: keep `+0x18/+0x1a` at 640/480 (rows 29, 30 read them as the true screen) and override the two window-geometry readers of `+0x18` (rows 2 and 4) instead of widening the screen.
- **Blockers for the user: none.** Window size does not enter game rules (section В). Caveats to carry into part 2: the two unverified layouts (panel toggle, pause), the dirty-list capacity (row 24, 5% margin at the widest window), the five unreplaced pitch writers (row 13), and whether the in-game pointer is clamped at 640 (section Д).
- **Proposed part 2 tasks** (stages 3-7 of the spec):
  1. **View fields (stage 2 follow-up).** Post-fix after `0x447bf0` and override `0x447f20`: `+0x1c = ext_w`, `+0x14 = view_w`, `+0x12 = W-1`; no-panel layout window `W-16`. Verify `--wide=640` is pixel-identical. Rows 1, 2.
  2. **Stage 3, 3D.** `0x4059a0` half-window scaling; `0x448340` modes 3-7 with the real window edge; wrapper for the five pitch writers (`0x46c380`, `0x46bf60`, `0x46bb10`, `0x46b920`, `0x46b750`); check `0x40dfd0`, `0x448710`, `0x46a120`, `0x46a000` follow the fields. Rows 4, 5, 6-10, 13a-13e.
  3. **Stage 4, terrain, scroll, map edge.** `0x4bd180` clamp to `W-1`; confirm `0x4ab5c0`, `0x43e8b0`, `0x447460`, `0x425900` against the wide window; relocate the dirty-tile list (`0x62ca08`, used by `0x40dbd0`, `0x40dc10`, `0x40df50`) to a larger array; confirm black off-map in the new strip. Rows 16-24.
  4. **Stage 5, host frame.** Hook the window copy (`0x42abf0`, `0x42ac50`) to read `view_w` (or `W-16`) columns from the buffer at (216, 44) / (56, 44); synthesise the top, bottom and right 8 px frame; gate on byte `0x66ae90` and read `0x66aeb8`; centre the 640x480 frame otherwise; `platform/sdl.c` frame size W x 480. Rows 26, 27, 30 and section Е.
  5. **Stage 6, input and minimap.** Host mouse and touch range to `W-1` (`platform/sdl.c`, `platform/android_fb.c` 55-67, `platform/touch.c`); runtime check of pointer clamping in DirectInput relative mode; no minimap change. Section Д.
  6. **Stage 7, Android.** `platform/android.c` 384-414 staging buffer W x 480; automatic width from the display; touch buttons over the map.
