# Higher resolution: reconnaissance (2026-11-30)

Goal: draw the game world at a higher resolution, not just scale the 640×480 picture.

## How the picture is built

- **Screen.** It is 640×480, 8-bit, with a palette. The left panel is 160 px wide. The world view is a 464×464 square at x=168, y=8.
- **World buffer.** The world is drawn into a separate 8-bit buffer of 736×552 (0x2e0×0x228, 0x63300 bytes). The buffer has margins: 48 px on the left and right, 36 px on the top and bottom. Every frame, `0x42abf0` copies 464×464 from it onto the screen. The copy sizes are hard-coded.
- **View struct.** It lives at `DAT_0066ae88`. It holds the world-buffer size (fields +0x1c and +0x1e), the buffer pointer (+0x2e) and the mode flags (+0x3b). The view is set up by `0x447bf0`.
- **3D.** Units, buildings and the crane are real 3D models: there are modules c3dinit, c3dlite, c3dshad, c3dchrom, c3dwater and chromani. They are rendered in software into the world buffer. The projection (`0x4059a0`) is built from the buffer size in the view struct, with a float scale constant.

## Two screen modes in the engine

`0x41f070` reads TANK.INI and selects a mode through bit 1 of `view+0x3b`:

- `0x4488f0`: 640×480. Tile 36×24, panel 160 px.
- `0x448930`: 320×240. All world parameters are exactly half.
- Correction (from the instructions, stage 1): 640 mode uses the *smaller* world half-window `0x49021b8c` / `±0xad7a1`; 320 mode uses the doubled `0x49821b8c` / `±0x15af42`. See "Stage 1 tables" below.

There are 17 functions that branch on this bit: lighting, shadows, water, the world view and the asset loader. The asset paths exist only in hires variants (`data\3d\{models,textures,water}\hires\`), so the low-res mode looks like a leftover.

## Experiment: forcing 320×240

We added a temporary patch to the generated code, after `0x41f070`, that clears the bit and calls `0x448930`. In the tutorial level the 3D objects were drawn at exactly half size and in correct proportions. The terrain was not drawn, the panel stayed in 640×480, and the text overlapped itself.

Conclusion: the 3D projection really is parametric. A 2× larger scale gives 3D models twice as detailed "for free". The rest is tied to the 640×480 mode: terrain, the 2D layer and the copies with hard-coded sizes.

## What a 1280×960 mode needs (estimate)

1. **A third mode, ×2 of 640×480.** World buffer 1472×1104, projection scale ×2, and doubled parameters in the view setup. These come from `0x448860`/`0x447bf0` and the 17 branches on the mode bit.
2. **Functions with hard-coded hi-res sizes:**
   - eight functions with 0x2e0: `0x41b470`, `0x42a760`, `0x42a7b0`, `0x42a820`, `0x42a8f0`, `0x42a980`, `0x447bf0`, `0x4bd180`;
   - the screen copy `0x42abf0`;
   - the 640-pitch blits `0x42ab20`, `0x42ab80`, `0x42aca0` and `0x42ad20`;
   - the mouse clamps in `0x4bd180`.

   Each of them needs a hand-written replacement on the host side.
3. **Terrain** — pre-drawn 2D tiles (see the section below). They need ×2 versions, and the tile blitters need replacing.
4. **2D layer.** The panel, fonts, cursor, sprites and texts are drawn at 640×480 coordinates. The simplest option is to keep that layer at 640×480 and composite it on the host over the large world image, scaled ×2.
5. **Clicks.** Mouse coordinates have to be converted into world coordinates.
6. **2D assets in ×2.** For a public repository this has to be a script that the user runs on their own disc: for example, an AI upscale of the 2D sprites. The ready-made images must never go into git.

## Terrain (follow-up check, 2026-11-30)

- **Who draws what.** We stubbed out one function at a time in the frame render (`0x4471d0`).
  - `0x425ca0` draws every 3D object and the water.
  - With it stubbed, the ground is still on screen.
  - So the ground is drawn by something else.
- **The ground is a background built from pre-drawn isometric tiles.**
  - Every frame, `0x40df50` → `0x4bd500` restores the "dirty" rectangles under moving objects.
  - The tile shapes come from the slope type, 0x3f (47 cases).
  - They are copied by about 50 unrolled blitters, `0x42ae80`…`0x42bd70`, with hard-coded offsets for a 736 row pitch.
  - At 320×240 the code simply returns, so terrain only exists at 640×480. This is the black ground seen in the experiment.
- **The tile images are stored in the data as-is.** The tileset is the IFF `TILE`/`BODY` chunks, one set per era: `STON`, `MEDI`, `MODN`, `FUTU` (`0x41b920` → `0x41c5b0` → `0x41db40`).
  - `BODY` is copied into the view struct as-is (pointers at +0x44…+0x74, 13 slots × 4 variants).
  - One variant is 72×72 bytes (0x1440); at 320×240 it is 36×36 (0x510).
  - Across all eras there are roughly 150–200 images of 72×72. They are not generated from the 256×256 textures.

What this means for 1280×960:
- **The ×2 tiles (144×144) have to be made from the original 72×72 ones.** There are two ways:
  - (a) at load time, with an in-engine filter (xBRZ, bicubic), with no extra files at all;
  - (b) with an optional script that the user runs on their own disc (for example, an AI upscaler).

  In both cases the result is converted back to the game palette and cached locally, and nothing goes into git.
- **The ~50 unrolled blitters get a single generic function with a shape mask.** The masks can be taken automatically: run the original 72×72 blitter on a test buffer, record which bytes it writes, and scale ×2.
- Terrain is not a blocker. With variant (a) it looks no worse than today's picture scaled up, while the 3D objects stay sharp.

## Stage 1 tables (hires part A, task 3; 2026-11-30)

These tables come from two Grok passes over the decompilation, `build/gen` and `re/pcode`, reviewed by the controller. P is the physical pitch of the world buffer (736 → 1472). The fields `+0x1c`/`+0x1e` keep the logical extent (736×552) in BIGBUF mode.

### A. View fields written by `0x447bf0`

`0x4488f0` → `0x448860` → `0x447bf0(S=DAT_0066ae0b, 1, args)`. S = 128 at startup.

The arguments: screen 640×480, panel 160, tile 36×24, field 48, border 8.

| Offset | 640 mode | Formula | Group |
|---|---|---|---|
| +0x00/+0x02 | 128 | S | map |
| +0x04/+0x06 | 2820 / 1389 | (+0x0c+8)/2−232, (+0x0e+8)/2−232 | world (camera) |
| +0x08/+0x0a | 168 / 8 | panel+border, border | screen |
| +0x0c/+0x0e | 6096 / 3234 | 48·(S−1), 24·(S−1)+186 | world |
| +0x10/+0x12 | 479 / 639 | | screen |
| +0x14/+0x16 | 464 / 464 | 480−16 | screen |
| +0x18/+0x1a | 640 / 480 | | screen |
| +0x1c/+0x1e | 736 / 552 | hard-coded 0x2e0/0x228 | buffer (extent; also used as pitch, see B) |
| +0x20/+0x22/+0x24 | 160 / −168 / −8 | | screen |
| +0x26/+0x28 | 5640 / 2778 | | world |
| +0x2a/+0x2c | 216 / 44 | 168+0x30, 8+0x24 (0x30/0x24 hard-coded) | world (window source) |
| +0x2e | — | buffer pointer, set by `0x4be8c0` | buffer |
| +0x3a | 0 | | scroll flag |
| +0x3c/+0x3d | 6 / 186 | (36−24)/2, 6·31 | world |
| +0x3e/+0x3f/+0x40 | 36 / 24 / 48 | tile w, tile h, field | world |
| +0x41 | 8 | border | screen |

`DAT_0066aeb8` (set by `0x448980`) selects the window copy: `0x42abf0` when it is ≠0, `0x42ac50` when it is 0.

### B. Readers of `+0x1c`/`+0x1e`: pitch or extent

- **Pitch** (needs P in BIGBUF):
  - `0x405b30` (+0x1c);
  - `0x43e8b0` (+0x1c);
  - `0x43a440` (+0x1c);
  - the shadow/sprite writers `0x46c380`, `0x46bf60`, `0x46bb10`, `0x46b920`, `0x46b750` (+0x1c as `w*row`, `+= w`).
- **Pitch passed to helpers:**
  - `0x40f1c0`, `0x4137d0`, `0x4138a0`, `0x411380` and `0x415430` → `0x4bd310` → `0x42aa10`/`0x42aaa0` (glyphs);
  - `0x4137d0`, `0x4138a0`, `0x411380`, `0x415430` and `0x41f9f0` → `0x4be570`/`0x4be490`/`0x4be500` → `0x42ab20`/`0x42ab80`;
  - `0x41fa60` → `0x4be9a0` (param_11).
- **Extent** (stays 736×552):
  - `0x405b30` (+0x1e, row count);
  - `0x4059a0` (projection destination);
  - `0x40dfd0` (tile culling: w−0x30, h−0x24);
  - `0x448340`, `0x448710`, `0x46a120` (centre);
  - `0x46a000`, `0x41ad90`, `0x46ae70`, `0x402000`, `0x40a820` (h−y);
  - `0x40f5b0` text clip w/h (from `0x411380`, `0x415430`);
  - the +0x1e uses in the shadow writers.

**Decision for part A.** Rather than replace every caller, the helpers that receive a pitch argument (`0x4bd310`, `0x4be570`, `0x4be490`, `0x4be500`, `0x4be5e0`, `0x4be650`, `0x4be9a0`, and the low-level `0x42aa10`/`0x42aaa0`/`0x42ab20`/`0x42ab80` when a pointer lies inside the world buffer) get host overrides. If the surface pointer lies inside the world buffer and the passed pitch equals the logical width, they use P. The direct pitch users listed above are replaced individually.

### C. Hard-coded world pitch

Rule: a byte offset built as y·736+x becomes y·P+x. A pointer step 736+d becomes P+d. Offsets inside 72×72 tile images are not touched.

| Function | Constants | With pitch P |
|---|---|---|
| `0x4be8c0` | alloc 0x63300 | P·1104 |
| `0x4bd160` | clear 0x63300 | P·1104 |
| `0x4bd180(x,y,w,h,c)` | y·0x2e0, limit buf+0x63300, clamps 0x27f/0x1df (dirty rect from anchor) | y·P; limit P·1104; keep the clamps |
| `0x42a7b0(addr,w,h,c)` | +0x67b0, step 0x2e0−w | +36P+48, step P−w |
| `0x42a760` | 0x2e0−w on src/dst (scroll) | P−w |
| `0x42a820` | 0x2e0−w, `DAT_00626398[row+0x23]` | P−w, table recomputed |
| `0x42a8f0`, `0x42a980` (from `0x4bd290`) | index y+0x24 into `DAT_00626398`, 0x2e0−w | same |
| `0x4bd290` | buf+0x67b0 | buf+36P+48 |
| `0x42a8c0` (from `0x4be420`, `0x41ae00`) | +0x67b0; 640×480 copy; row gap 0x18 dword (=736−640) | anchor; gap (P−640)/4 |
| `0x42abf0(world,screen)` | src 0x7f58=(216,44); 464×464; src gap 0x44 dword; dst 0x14a8, gap 0x2c (screen) | src 44P+216, gap (P−464)/4; screen unchanged |
| `0x42ac50` | src 0x7eb8=(56,44); 624×464; gap 0x1c dword; dst 0x1408 | src 44P+56, gap (P−624)/4 |
| `0x42ad20` (from `0x4bf000`) | src 0x7eff=(127,44), steps 0x2df/0x2e1; dst 0x144f, steps 0x27f/0x281 | src 44P+127, steps P∓1; dst unchanged |
| `0x41b610` | buf+0x67b0 | anchor |
| `0x417cf0` | buf+0x67b0 (text clip 639/479 = extent) | anchor only |
| `0x4175c0` | +0x67b0 | anchor |
| `0x41b470` | buf+y·0x2e0+x | y·P+x |
| `0x4be9a0` | dst pitch = +0x1c, point (48,36); src pitch 0x280 | dst pitch P |
| `0x42ab20`, `0x42ab80` | src pitch = arg; dst pitch 0x280 (screen) | arg → P when src is the world buffer |
| `0x42aa10`, `0x42aaa0` | pitch = arg | arg → P when the surface is the world buffer |
| `0x42aca0` | src pitch 0x8f/0x91 (144±1), not the world buffer | keep |
| 35 tile blitters `0x42ae80`…`0x42c2d0` | `ADD EDI, 736+d` sequences; only called from `0x4bd500` | replaced as a whole by the shape-map copier |
| `0x4bd500` | anchor 0x67b0, table index tile_y−view+6+0x24, early return without mode bit | host copier |

**Static tables.**
- `DAT_00626398` and `DAT_00692000` are exe `.data` and are never written.
- Readers expect byte row offsets, presumably (i−0x24)·736 for `DAT_00626398`. `DAT_00692000`/`+0x18`/`+0x30` are one array at index offsets 0/6/12.
- The exact length and values are not yet verified. The tests in tasks 7–8 must read them from the loaded exe and check the formula.

### D. 3D row table `0x509c58`

- All 38 uses in `build/gen` have the form `reg*4 + 0x509c58`: one write in `0x405b30` and 37 loads in `text_05.c` (span rasterizers `0x45fadb`…`0x46310e`).
- The spans take the next row through the table, with no added constant pitch. There is no 0x2e0 and no view pointer in that module.
- `0x50a4f0`/`0x50a4f8` are a separate 8-byte record array (`0x404fe0`) and are not related.

### E. Overlays and pixel paths

- **Frame:** `0x4471d0` (world) → `0x4be860` (window copy) → `0x447380` (screen overlays: rectangles via `0x40dc10`, records from `DAT_0065e208`, markers in `0x46a8a0`, which subtracts 48/36) → `0x447460` (camera, scroll for the next frame).
- **Arrows** (`0x43a440`) are drawn into the world buffer before the copy.
- **Screen → world pixel:** world = screen + (48, 36); byte = y·P + x. `0x448340` compares against the extent.

### Mode branches and projection (for part B)

- The bit `view+0x3b & 2` is read by 16 branching functions; `0x46c8a0` was found in addition. `0x4bf100` sets bit 0 only.
- **Projection `0x4059a0`.**
  - It builds a diagonal world→pixel matrix through `0x405830`: scale = (dst_max−dst_min)/(src_max−src_min)·65536.
  - The source is the world half-window: X ±710561, Y/Z ±532921 in 640 mode.
  - The destination is [0,(+0x1c−1)<<16] × [0,(+0x1e−1)<<16] and Z [0,1000].
  - **For 2×:** keep the world half-window and set the extent fields to 1472×1104. The scale then doubles by itself.
- **Branch constants for 2×:**
  - Double:
    - the bracket margins in `0x416ec0` (20/5 → 40/10);
    - the icon stack step in `0x4170e0` (18/5 → 36/10);
    - the wave amplitude multiplier `0x531a9c` (0x10000 → 0x20000);
    - the wave fallback offset Y `DAT_00676700` (37 → 74, uncertain);
    - the tile size 36/24/48 → 72/48/96;
    - `+0x3c` 6 → 12;
    - the culling margins in `0x40dfd0` (0x30/0x24 → 0x60/0x48);
    - the anchor (72·1472+96);
    - the sprite constants in `0x43a440` (112, 88, 400, 376);
    - the tile variant step 0x1440 → 0x5100.
  - Keep:
    - the shadow step `0x8000` (`0x46b4f0`, `0x46c290`);
    - the UV denominator `0x531a98`;
    - the atlas windows (`0x4740a0`, `0x474740`, `0x46e060` slot counts);
    - the water texture copy;
    - the camera deltas in `0x46c8a0`.
  - Unknown: the shadow rectangle 93/271 in `0x46b4f0`.

## Stage 2 result (hires part A, 2026-12-01)

- With `--hires-bigbuf` the world buffer is 1472×1104 (physical pitch P = 1472); the view fields `+0x1c/+0x1e` stay 736×552. Every pitch user from tables B and C is a host override (`src/hires/buf.c`, `blit.c`, `scroll.c`, `terrain.c`), each with a differential test (original on 736 vs replacement on 1472) in `tests/c/test_hires_diff.c`.
- Last two writers found with the `MEM_WATCH` diagnostic: `0x43a440` (arrows, pitch from `+0x1c`; a delegate that sets `+0x1c` to P for the call) and the 3D row table `0x405b30`, whose target is not always the world buffer (menu globe): P is used only when the base lies inside the world buffer.
- Result: tutorial frames 800/1100/1250/1550/2300 and menu frames 300/500 are byte-identical to normal mode (0 px). Without the flag nothing changes.
- The shadow/sprite writers `0x46c380`, `0x46bf60`, `0x46bb10`, `0x46b920`, `0x46b750` and the extent users `0x40dfd0`, `0x448710`, `0x46a120` did not touch the world buffer in these scenes and are not replaced yet; they come with part B (doubling the world values).
