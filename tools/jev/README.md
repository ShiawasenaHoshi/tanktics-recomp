# Jev test agent

Closed-loop harness for the recompiled **Tanktics** binary: drives the game through
`--headless --control`, captures frames, asks [TypeSafe Jev](https://typesafe.ai) what is on
screen, and records suspected bugs (visual glitches, frozen frames, `err` / `fatal` replies,
process crashes).

## Prerequisites

- Built game: `build/cmake/tanktics`
- Game data under `original/game` and `original/cd` (not committed)
- macOS `sips` (BMP → PNG for Jev)
- `TYPESAFE_API_KEY` in the environment (never log or commit)

## Run

```bash
TYPESAFE_API_KEY=... .venv/bin/python tools/jev/agent.py --minutes 5
```

Options:

| Flag | Default | Meaning |
|------|---------|---------|
| `--minutes` | 5 | Wall-clock cap after the menu macro |
| `--every` | 20 | `wait` frames between vision decisions |
| `--out` | `build/jev/<timestamp>/` | Logs, frames, `report.md`, `bugs/` |

Outputs:

- `log.jsonl` — one JSON line per decision (screen, glitch score, action, latency)
- `report.md` — timeline summary, screen counts, bug list
- `bugs/NNN/` — frame copy + last 50 log lines per bug

## Flow

1. Replays the drag macro from `tests/smoke/level.txt` (through Training Level 1 start).
2. Loop: wait → `dump` BMP → PNG → Jev (`screen`, `glitch`, `crane`, `target`, `action`).
3. Maps Jev’s `action` to control commands (`move`, `down`/`up`, `rdown`/`rup`, or small random moves).

The game process is always terminated on exit (including Ctrl-C).

## Mission mode: Training Level 1

```bash
.venv/bin/python tools/jev/agent.py --mission training1 --minutes 25
```

The agent plays the first tutorial by itself: it finds the engine, drops it on the tracks, puts the
radar on top, selects the finished tank and orders it onto the red switch (about 10,000 game frames).
Jev is used only as "eyes" to find objects on a zoomed crop of the game view. Every step is
checked from pixels, because Jev's yes/no answers proved unreliable:

- **Magnet indicator** (pixel 150,300): bright green while something hangs on the magnet.
- **Panel icon** at the bottom of the left panel: what lies under the crane shadow
  (tracks, engine, radar, unfinished tank, tank). It *sticks* to the last hovered object.
- **Hover name** in orange above the timer (`TIRES`, `SLOW ENGINE`, `TANK (YOURS)`): drawn only
  while the crane hovers an object, so it is the proof that the icon is current.
  Unfinished tanks have no name.

Controls the agent relies on: the crane's pickup point is fixed at frame (400,348) and the world
scrolls under it, so 1 mouse px moves the picture about 1.1 px horizontally and 1.9 px vertically.
Positions remembered in mouse coordinates drift on long trips, so the agent re-finds the object on
the current frame before trusting a remembered spot. The `wait N` control command delays the *next*
command (its own ack is immediate), which is why dumps after long waits use a 120 s timeout.

## Cost

Roughly **~1.2k input tokens per decision** (one PNG + question text). At default
`--every 20` and 5 minutes, expect on the order of tens of calls depending on Jev latency
(~0.3 s per call observed).

## Tests

Pure helpers (reply parsing, move planning, bug rules) live in `agent.py` and are covered by:

```bash
.venv/bin/python -m pytest tests/py/test_jev_agent.py -q
```