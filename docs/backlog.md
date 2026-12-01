# Backlog

Work that is agreed but not scheduled yet. Order of current priorities:
1. Widescreen at 1× scale (phone full screen, Wii 16:9).
2. Wii port.
3. Items below, when wanted.

## Hires part B: 2× world rendering (phone only)

Goal: the world view drawn at twice the resolution, output 1280×960, for sharp
picture on phones. Not useful for Wii (its output is at most 640×480).

Built on part A (branch `hires-a`, merged): resizable world buffer, host
overrides, differential pixel tests. Design: `docs/superpowers/specs/2026-11-30-hires-design.md`
(stages 3–6); recon: `docs/upscale-recon.md`.

Approach: game logic stays in 1× world pixels; host overrides scale writes at
the points where pixels reach the buffer. 3D gets its extent fields
(view +0x1c/+0x1e) doubled to 1472×1104, so the projection 0x4059a0 doubles by itself.

Scope (≈10–12 tasks, 2–3 days of agent work):
- Recon: prove 3D objects and terrain align at 2× (fixed-point overflow risk).
- World 2×: projection extent, terrain at scale 2 (144×144 tiles), sprites,
  in-world text, dirty rects, scroll ×2.
- Shadows: 0x46c380, 0x46bf60, 0x46bb10, 0x46b920, 0x46b750.
- Extent users left from part A: 0x40dfd0, 0x448710, 0x46a120.
- Output composition 1280×960 (world 2× + panel scaled) on desktop and Android.
- Input and minimap on the bigger buffer; Jev must pass the tutorial.
- Terrain upscale: built-in filters (bicubic, Scale2x) plus an optional
  Real-ESRGAN script run on the user's own disc; no derived assets in the repo.
  The user picks the method after seeing it on real levels.
- Android: build flag, fps measurement on a real phone.

Leftovers from part A: commit the deterministic roaming test as a boot
script; make the Jev mission reliable in bigbuf mode (goto_engine flakes).

Risk: phone CPU — the 3D renderer is software and has 4× the pixels.

## Phone controls

Joystick, battle buttons and the quit prompt are done. Still open:
- Size/opacity settings for the touch buttons and the stick.
- Mirrored (left-handed) layout.

## Widescreen leftovers

Minor items from the final review of branch `widescreen` (none block use):
- Desktop: bare `--wide` (width from the window aspect); only `--wide=W` exists now.
- `tests/boot/test_wide_frames.sh` checks only W=1120; parametrise it for 856 (Wii 16:9).
- Desktop: switching between menu and battle moves the pointer origin, giving
  one relative mouse jump of up to 240 px.
- Android: W is read once at start from the window size; recompute on window change.
- `tools/android/smoke.sh` `map_game_xy` still assumes a 640-wide frame.

## Test flakes

- `tests/boot/test_menu_bigbuf_frames.sh`: frame 300 sometimes differs between the normal and the
  bigbuf run (bbox about (265,20)-(367,137), the animated globe), also on code without the hires
  changes. The menu animation likely depends on wall-clock time; make it frame-driven in headless
  script mode or compare a frame after the animation settles.
