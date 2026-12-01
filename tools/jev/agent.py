#!/usr/bin/env python3
"""Closed-loop Tanktics tester using TypeSafe Jev vision decisions."""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import random
import select
import shlex
import shutil
import signal
import subprocess
import sys
import time
import urllib.error
import urllib.request
from collections import Counter, deque
from datetime import datetime
from typing import Any, Deque, Dict, List, Optional, Sequence, Tuple, Union

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    Image = None  # type: ignore[misc, assignment]

WIDTH, HEIGHT = 640, 480
MAGNET_PIXEL = (150, 300)
MAGNET_HELD_RGB = (52, 144, 16)
MAGNET_EMPTY_RGB = ((4, 68, 0), (152, 0, 0))
MAGNET_RGB_TOL = 12
PANEL_X_RANGE = range(35, 105)
PANEL_Y_RANGE = range(385, 460)
ZOOM_CROP_BOX = (165, 0, 640, 470)
ZOOM_CROP_W = ZOOM_CROP_BOX[2] - ZOOM_CROP_BOX[0]
ZOOM_CROP_H = ZOOM_CROP_BOX[3] - ZOOM_CROP_BOX[1]
ZOOM_OUT_SIZE = (950, 940)
HOVER_OFFSETS = (
    (10, 0),
    (-10, 0),
    (0, 8),
    (0, -8),
)
LAWNMOWER_XS = (-150, 0, 150, 300)
LAWNMOWER_YS = (-100, 0, 100)
GO_TO_MAX_DUMPS = 70
TUTORIAL_TEXT_FRAMES = 700
RELEASE_SEARCH_OFFSETS = ((0, 0), (0, 10), (0, -10), (12, 0), (-12, 0), (12, 10), (-12, 10), (0, 20))
HOVER_REJECT_RADIUS = 12.0
# A hover icon proves what lies at a spot; scan candidates of other kinds this close are ignored.
PROVEN_RADIUS = 30.0
SCAN_VIS_THRESHOLD = 0.5
PANEL_VERIFY_KINDS = frozenset({"engine", "tracks", "radar", "assembly"})
SHADOW_X, SHADOW_Y = 400, 348
STEER_X_SCALE = 1.1
STEER_Y_SCALE = 1.9
CONVERGE_TOL_X = 14
CONVERGE_TOL_Y = 10
MAX_MOUSE_CHUNK = 25
JEV_URL = "https://api.typesafe.ai/v1/systemone"
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

SCREEN_CRITERIA = {
    "main_menu": "Main menu with draggable crane hotspot.",
    "campaign_select": "Campaign / scenario selection after main menu drag.",
    "training_list": "List of training levels.",
    "level_intro": "In-level flyover with tutorial text before GO.",
    "level_play": "Active training level after GO with timer at bottom.",
    "loading_or_black": "Mostly black or loading splash.",
    "other": "Anything else.",
}
ACTION_CRITERIA = {
    "move_crane_to_target": "Move crane shadow toward the highlighted target.",
    "toggle_magnet": "Right-click toggle magnet grab/drop.",
    "left_click_target": "Left-click target to select or order.",
    "explore_random": "Small random mouse moves to explore.",
    "wait": "No input this cycle.",
}


def clamp(v: int, lo: int = 0, hi: int = WIDTH - 1) -> int:
    return max(lo, min(hi, v))


def clamp_y(v: int) -> int:
    return clamp(v, 0, HEIGHT - 1)


def _rgb_close(rgb: Tuple[int, int, int], target: Tuple[int, int, int], tol: int) -> bool:
    return all(abs(int(rgb[i]) - target[i]) <= tol for i in range(3))


def magnet_holding(png_path: str) -> bool:
    """True when magnet state pixel indicates an object is held."""
    if Image is None:
        raise RuntimeError("PIL required for magnet_holding")
    px = Image.open(png_path).convert("RGB").getpixel(MAGNET_PIXEL)
    if _rgb_close(px, MAGNET_HELD_RGB, MAGNET_RGB_TOL):
        return True
    for empty in MAGNET_EMPTY_RGB:
        if _rgb_close(px, empty, MAGNET_RGB_TOL):
            return False
    return False


def _panel_pixel_bucket(rgb: Tuple[int, int, int]) -> Optional[str]:
    r, g, b = int(rgb[0]), int(rgb[1]), int(rgb[2])
    if r + g + b < 90:
        return "dark"
    if min(r, g, b) > 170:
        return "white"
    if g > r + 10 and g > b + 10:
        return "camo"
    return None


NAME_TEXT_MIN_PIXELS = 100


def name_text_present(png_path: str) -> bool:
    """Orange object name above the timer (e.g. TIRES, SLOW ENGINE).

    It is drawn only while the crane hovers an object, unlike the panel icon, which keeps
    showing the last hovered object after the crane has moved away.
    """
    if Image is None:
        raise RuntimeError("PIL required for name_text_present")
    img = Image.open(png_path).convert("RGB")
    n = 0
    for y in range(418, 438):
        for x in range(175, 420):
            r, g, b = img.getpixel((x, y))
            if r > 200 and 90 < g < 210 and b < 80:
                n += 1
    return n >= NAME_TEXT_MIN_PIXELS


def live_icon(png_path: str) -> str:
    """Panel icon, trusted only while the hover name text is shown; else 'empty'."""
    return panel_icon(png_path) if name_text_present(png_path) else "empty"


def panel_icon(png_path: str) -> str:
    """Classify the crane panel icon from bottom-left parchment counts."""
    if Image is None:
        raise RuntimeError("PIL required for panel_icon")
    img = Image.open(png_path).convert("RGB")
    counts: Dict[str, int] = {"dark": 0, "white": 0, "camo": 0}
    for y in PANEL_Y_RANGE:
        for x in PANEL_X_RANGE:
            bucket = _panel_pixel_bucket(img.getpixel((x, y)))
            if bucket:
                counts[bucket] += 1
    if counts["white"] > 150:
        return "tank"
    if counts["camo"] > 60:
        return "assembly"
    if counts["camo"] > 15:
        return "tracks"
    if counts["white"] > 40:
        return "engine"
    if counts["dark"] > 80:
        return "radar"
    return "empty"


def zoomed_frame_path(png_path: str, out_path: str) -> str:
    if Image is None:
        raise RuntimeError("PIL required for zoomed_frame_path")
    img = Image.open(png_path).convert("RGB")
    crop = img.crop(ZOOM_CROP_BOX)
    crop.resize(ZOOM_OUT_SIZE, Image.Resampling.LANCZOS).save(out_path)
    return out_path


def map_zoom_box_to_screen(box: Dict[str, float]) -> Tuple[int, int]:
    cx = (float(box["left"]) + float(box["right"])) / 2.0
    cy = (float(box["top"]) + float(box["bottom"])) / 2.0
    sx = ZOOM_CROP_BOX[0] + cx * ZOOM_CROP_W
    sy = ZOOM_CROP_BOX[1] + cy * ZOOM_CROP_H
    return int(round(sx)), int(round(sy))


def screen_point_to_mouse(
    mx: float,
    my: float,
    tx: int,
    ty: int,
    shadow_x: int = SHADOW_X,
    shadow_y: int = SHADOW_Y,
) -> Tuple[float, float]:
    """Mouse position that places world point (tx, ty) under the crane shadow."""
    return (
        mx + (tx - shadow_x) / STEER_X_SCALE,
        my + (ty - shadow_y) / STEER_Y_SCALE,
    )


def icon_matches_target(icon: str, kind: str, accept: Optional[Sequence[str]] = None) -> bool:
    if accept is not None:
        return icon in accept
    return icon == kind


def lawnmower_offsets() -> List[Tuple[int, int]]:
    out: List[Tuple[int, int]] = []
    for i, y in enumerate(LAWNMOWER_YS):
        xs = list(LAWNMOWER_XS) if i % 2 == 0 else list(reversed(LAWNMOWER_XS))
        for x in xs:
            out.append((x, y))
    return out


def parse_reply(line: str) -> Optional[Dict[str, Any]]:
    line = line.strip()
    if not line:
        return None
    if line.startswith("ok "):
        parts = line.split(" ", 2)
        if len(parts) >= 3:
            return {"kind": "ok", "frame": int(parts[1]), "cmd": parts[2]}
        return {"kind": "ok", "frame": 0, "cmd": ""}
    if line.startswith("dumped "):
        parts = line.split(" ", 2)
        if len(parts) >= 3:
            return {"kind": "dumped", "frame": int(parts[1]), "path": parts[2]}
    if line.startswith("err "):
        return {"kind": "err", "reason": line[4:].strip()}
    if line.startswith("fatal "):
        return {"kind": "fatal", "message": line[6:].strip()}
    return {"kind": "unknown", "raw": line}


def shadow_point(crane: Dict[str, float]) -> Tuple[float, float]:
    cx = (crane["left"] + crane["right"]) / 2.0
    h = crane["bottom"] - crane["top"]
    sy = crane["bottom"] + 0.35 * h
    return cx, sy


def target_centre(target: Dict[str, float]) -> Tuple[float, float]:
    return (target["left"] + target["right"]) / 2.0, (target["top"] + target["bottom"]) / 2.0


def box_centre_px(box: Dict[str, float]) -> Tuple[int, int]:
    cx, cy = target_centre(box)
    return int(cx * WIDTH), int(cy * HEIGHT)


def steer_delta(
    tx: int,
    ty: int,
    shadow_x: int = SHADOW_X,
    shadow_y: int = SHADOW_Y,
) -> Tuple[float, float]:
    """Mouse deltas to scroll ground point (tx, ty) under the fixed crane shadow."""
    return (tx - shadow_x) / STEER_X_SCALE, (ty - shadow_y) / STEER_Y_SCALE


def seek_converged(
    tx: int,
    ty: int,
    shadow_x: int = SHADOW_X,
    shadow_y: int = SHADOW_Y,
    tol_x: int = CONVERGE_TOL_X,
    tol_y: int = CONVERGE_TOL_Y,
) -> bool:
    return abs(tx - shadow_x) <= tol_x and abs(ty - shadow_y) <= tol_y


def chunk_mouse_delta(
    dx: float,
    dy: float,
    max_chunk: int = MAX_MOUSE_CHUNK,
) -> List[Tuple[int, int]]:
    """Split a total mouse delta into moves of at most max_chunk pixels each."""
    chunks: List[Tuple[int, int]] = []
    rem_x, rem_y = float(dx), float(dy)
    while abs(rem_x) > 0.5 or abs(rem_y) > 0.5:
        dist = (rem_x * rem_x + rem_y * rem_y) ** 0.5
        if dist <= max_chunk:
            chunks.append((int(round(rem_x)), int(round(rem_y))))
            break
        scale = max_chunk / dist
        step_x = rem_x * scale
        step_y = rem_y * scale
        chunks.append((int(round(step_x)), int(round(step_y))))
        rem_x -= step_x
        rem_y -= step_y
    return chunks


class MissionReport:
    """Bookkeeping for mission steps (used in report.md and unit tests)."""

    def __init__(self) -> None:
        self.steps: List[Dict[str, Any]] = []

    def record_step(
        self,
        step: str,
        passed: bool,
        attempts: int,
        frame: int,
        verify_frame: Optional[str] = None,
    ) -> None:
        self.steps.append(
            {
                "step": step,
                "result": "pass" if passed else "fail",
                "attempts": attempts,
                "frame": frame,
                "verify_frame": verify_frame or "",
            }
        )

    def markdown_lines(self) -> List[str]:
        lines = ["", "## Mission"]
        for s in self.steps:
            vf = s.get("verify_frame") or ""
            lines.append(
                "- **%s**: %s (attempts=%d, frame=%d, verify=%s)"
                % (s["step"], s["result"], s["attempts"], s["frame"], vf or "-")
            )
        if not self.steps:
            lines.append("- (no steps recorded)")
        return lines


def compute_move_steps(
    mx: int,
    my: int,
    crane: Dict[str, float],
    target: Dict[str, float],
    step_px: int = 10,
    max_steps: int = 12,
) -> List[Tuple[int, int]]:
    sx, sy = shadow_point(crane)
    tx, ty = target_centre(target)
    sx_px, sy_px = int(sx * WIDTH), int(sy * HEIGHT)
    tx_px, ty_px = int(tx * WIDTH), int(ty * HEIGHT)
    dx, dy = tx_px - sx_px, ty_px - sy_px
    dist = (dx * dx + dy * dy) ** 0.5
    if dist < 1:
        return []
    steps_n = min(max_steps, max(1, int(dist / step_px)))
    out: List[Tuple[int, int]] = []
    for i in range(1, steps_n + 1):
        t = i / steps_n
        nx = int(mx + dx * t)
        ny = int(my + dy * t)
        out.append((clamp(nx), clamp_y(ny)))
    if out and out[-1] != (clamp(tx_px), clamp_y(ty_px)):
        out.append((clamp(tx_px), clamp_y(ty_px)))
    return out


def glitch_is_bug(p_yes: float, threshold: float = 0.95) -> bool:
    return p_yes > threshold


def frozen_is_bug(identical_streak: int, screen: str, threshold: int = 10) -> bool:
    return identical_streak >= threshold and screen == "level_play"


def load_macro_lines(root: str = ROOT) -> List[str]:
    path = os.path.join(root, "tests", "smoke", "level.txt")
    lines: List[str] = []
    prev_frame = 0
    with open(path, encoding="utf-8") as f:
        for raw in f:
            raw = raw.strip()
            if not raw or raw.startswith("#"):
                continue
            parts = raw.split()
            if len(parts) < 2:
                continue
            cmd = " ".join(parts[1:])
            if cmd.startswith("dump") or cmd == "quit":
                continue
            frame = int(parts[0])
            if frame > prev_frame:
                lines.append("wait %d" % (frame - prev_frame))
                prev_frame = frame
            lines.append(cmd)
    return lines


class JevClient:
    def __init__(self, api_key: str):
        self.api_key = api_key

    def ask(self, png_path: str, questions: Dict[str, Any]) -> Tuple[Dict[str, Any], float]:
        with open(png_path, "rb") as f:
            b64 = base64.b64encode(f.read()).decode("ascii")
        body = {
            "model": "jev-latest",
            "state": {"screen": {"asset": "frame"}},
            "questions": questions,
            "assets": {"frame": {"format": "png", "data_base64": b64}},
        }
        data = json.dumps(body).encode("utf-8")
        req = urllib.request.Request(
            JEV_URL,
            data=data,
            headers={
                "Authorization": "Bearer " + self.api_key,
                "Content-Type": "application/json",
                "TypeSafe-Danger-Zone-Images": "true",
            },
            method="POST",
        )
        t0 = time.monotonic()
        with urllib.request.urlopen(req, timeout=120) as resp:
            payload = json.loads(resp.read().decode("utf-8"))
        latency = time.monotonic() - t0
        answers = payload.get("answers") or payload.get("state", {}).get("answers") or {}
        return answers, latency

    def locate(self, png_path: str, description: str) -> Optional[Tuple[int, int]]:
        hit = self.locate_zoomed(png_path, description)
        return (hit[0], hit[1]) if hit is not None else None

    def locate_zoomed(
        self, png_path: str, description: str, zoomed_path: Optional[str] = None
    ) -> Optional[Tuple[int, int, float]]:
        zpath = zoomed_path or (png_path + ".zoom.png")
        zoomed_frame_path(png_path, zpath)
        answers, _ = self.ask(
            zpath,
            {"obj": {"type": "box", "instructions": description}},
        )
        raw = answers.get("obj") or {}
        box = raw.get("box") if isinstance(raw, dict) else None
        if not isinstance(box, dict):
            return None
        tx, ty = map_zoom_box_to_screen(box)
        conf = 0.0
        if isinstance(raw.get("noul"), (int, float)):
            conf = float(raw["noul"])
        return tx, ty, conf

    def scan(
        self,
        png_path: str,
        zoomed_path: Optional[str] = None,
    ) -> Dict[str, Dict[str, Any]]:
        """Detect engine/tracks/radar/switch on zoomed crop with visibility scores."""
        zpath = zoomed_path or (png_path + ".zoom.png")
        zoomed_frame_path(png_path, zpath)
        questions: Dict[str, Any] = {}
        specs = (
            ("engine", SCAN_ENGINE_DESC),
            ("tracks", SCAN_TRACKS_DESC),
            ("radar", SCAN_RADAR_DESC),
            ("switch", SCAN_SWITCH_DESC),
        )
        for key, desc in specs:
            questions[key + "_box"] = {
                "type": "box",
                "instructions": desc,
            }
            questions[key + "_vis"] = {
                "type": "noul",
                "instructions": (
                    "Is the %s object clearly visible and identifiable in this image?" % key
                ),
            }
        answers, _ = self.ask(zpath, questions)
        out: Dict[str, Dict[str, Any]] = {}
        for key, _desc in specs:
            box_raw = answers.get(key + "_box") or {}
            vis_raw = answers.get(key + "_vis") or {}
            entry: Dict[str, Any] = {"vis": 0.0, "screen": None, "mouse": None}
            if isinstance(vis_raw, dict) and vis_raw.get("noul") is not None:
                entry["vis"] = float(vis_raw["noul"])
            box = box_raw.get("box") if isinstance(box_raw, dict) else None
            if isinstance(box, dict):
                entry["screen"] = map_zoom_box_to_screen(box)
            out[key] = entry
        return out

    def yes_no(self, png_path: str, question: str) -> float:
        answers, _ = self.ask(png_path, {"q": {"type": "noul", "instructions": question}})
        raw = answers.get("q") or {}
        if isinstance(raw, dict) and raw.get("noul") is not None:
            return float(raw["noul"])
        return 0.0

    def decide(self, png_path: str) -> Tuple[Dict[str, Any], float]:
        return self.ask(
            png_path,
            {
                "screen": {
                    "type": "choice",
                    "instructions": "Classify the game screen.",
                    "criteria": SCREEN_CRITERIA,
                },
                "glitch": {
                    "type": "noul",
                    "instructions": (
                        "Does this frame show rendering corruption: garbage pixels, "
                        "smeared or duplicated sprites, wrong colours, torn image?"
                    ),
                },
                "crane": {
                    "type": "box",
                    "instructions": "Bounding box of the blue flying crane with red magnet.",
                },
                "target": {
                    "type": "box",
                    "instructions": (
                        "The object the white tutorial arrow points at, or else the "
                        "nearest tank part / object on the ground."
                    ),
                },
                "action": {
                    "type": "choice",
                    "instructions": "Best next input for this frame.",
                    "criteria": ACTION_CRITERIA,
                },
            },
        )


def summarise_answers(answers: Dict[str, Any]) -> Dict[str, Any]:
    out: Dict[str, Any] = {}
    sc = answers.get("screen") or {}
    out["screen"] = sc.get("choice") if isinstance(sc, dict) else None
    gl = answers.get("glitch") or {}
    out["glitch_p"] = gl.get("noul") if isinstance(gl, dict) else None
    for key in ("crane", "target"):
        box = answers.get(key) or {}
        out[key] = box.get("box") if isinstance(box, dict) else None
    act = answers.get("action") or {}
    out["action"] = act.get("choice") if isinstance(act, dict) else None
    return out


class GameSession:
    def __init__(self, root: str, reply_path: str, game_args: Sequence[str] = ()):
        self.root = root
        self.game_args = list(game_args)
        self.bin = os.path.join(root, "build", "cmake", "tanktics")
        self.reply_path = reply_path
        self.proc: Optional[subprocess.Popen] = None
        self.mx, self.my = 320, 240
        self.log: Deque[str] = deque(maxlen=200)
        self.reply_pos = 0
        self._reply_carry = b""

    def start(self) -> None:
        if not os.path.isfile(self.bin):
            raise FileNotFoundError("game binary missing: " + self.bin)
        open(self.reply_path, "w").close()
        game = os.path.join(self.root, "original", "game")
        cd = os.path.join(self.root, "original", "cd")
        cmd = self.build_cmd(game, cd)
        self.proc = subprocess.Popen(
            ["sh", "-c", cmd],
            stdin=subprocess.PIPE,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            cwd=self.root,
        )
        self._note("started game pid=%s" % (self.proc.pid,))

    def build_cmd(self, game: str, cd: str) -> str:
        extra = "".join(" " + shlex.quote(a) for a in self.game_args)
        return (
            f'exec 3>>"{self.reply_path}"; exec "{self.bin}" '
            f'--game "{game}" --cd "{cd}" --headless{extra} --control -'
        )

    def _note(self, msg: str) -> None:
        line = "[%s] %s" % (time.strftime("%H:%M:%S"), msg)
        self.log.append(line)

    def kill(self) -> None:
        if self.proc and self.proc.poll() is None:
            try:
                if self.proc.stdin:
                    self.proc.stdin.write(b"quit\n")
                    self.proc.stdin.flush()
            except (BrokenPipeError, OSError):
                pass
            try:
                self.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        self.proc = None

    def send_line(self, line: str) -> None:
        if not self.proc or not self.proc.stdin:
            raise RuntimeError("game not running")
        self.proc.stdin.write((line.strip() + "\n").encode("utf-8"))
        self.proc.stdin.flush()
        self._note(">> " + line.strip())

    def poll_replies(self, timeout: float = 0.05) -> List[Dict[str, Any]]:
        del timeout  # reserved for future non-blocking wait
        out: List[Dict[str, Any]] = []
        if not os.path.isfile(self.reply_path):
            return out
        with open(self.reply_path, "rb") as f:
            f.seek(self.reply_pos)
            data = f.read()
        if not data and not self._reply_carry:
            return out
        self.reply_pos += len(data)
        buf = self._reply_carry + data
        if b"\n" not in buf:
            self._reply_carry = buf
            return out
        if buf.endswith(b"\n"):
            lines_blob, self._reply_carry = buf, b""
        else:
            cut = buf.rfind(b"\n") + 1
            lines_blob, self._reply_carry = buf[:cut], buf[cut:]
        for raw in lines_blob.split(b"\n"):
            if not raw:
                continue
            line = raw.decode("utf-8", errors="replace")
            parsed = parse_reply(line)
            if parsed:
                self._note("<< " + line.strip())
                out.append(parsed)
        return out

    def drain_until(self, predicate, timeout: float = 30.0) -> Tuple[List[Dict[str, Any]], bool]:
        deadline = time.monotonic() + timeout
        collected: List[Dict[str, Any]] = []
        while time.monotonic() < deadline:
            collected.extend(self.poll_replies())
            if any(predicate(r) for r in collected):
                return collected, True
            if self.proc and self.proc.poll() is not None:
                break
            time.sleep(0.02)
        return collected, False

    def run_macro(self, lines: Sequence[str], timeout: float = 120.0) -> bool:
        last = ""
        for line in lines:
            self.send_line(line)
            last = line
        _, ok = self.drain_until(lambda r: r.get("kind") == "ok" and last in r.get("cmd", ""), timeout)
        return ok

    def wait_frames(self, n: int, timeout: float = 60.0) -> int:
        self.send_line("wait %d" % n)
        reps, _ = self.drain_until(lambda r: r.get("kind") == "ok" and r.get("cmd", "").startswith("wait "), timeout)
        for r in reversed(reps):
            if r.get("kind") == "ok" and r.get("cmd", "").startswith("wait "):
                return int(r.get("frame", 0))
        return 0

    def dump_bmp(self, bmp_path: str, timeout: float = 120.0) -> int:
        os.makedirs(os.path.dirname(bmp_path), exist_ok=True)
        self.send_line("dump " + bmp_path)
        frame = 0
        reps, _ = self.drain_until(
            lambda r: r.get("kind") == "dumped" and r.get("path") == bmp_path,
            timeout,
        )
        for r in reps:
            if r.get("kind") == "dumped" and r.get("path") == bmp_path:
                frame = int(r.get("frame", 0))
        if not os.path.isfile(bmp_path):
            raise RuntimeError("dump missing: " + bmp_path)
        return frame

    def bmp_to_png(self, bmp: str, png: str) -> None:
        subprocess.run(
            ["sips", "-s", "format", "png", bmp, "--out", png],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )

    def steer_relative(self, dx: float, dy: float) -> None:
        for cdx, cdy in chunk_mouse_delta(dx, dy):
            self.mx += cdx
            self.my += cdy
            self.send_line("wait 2")
            self.send_line("move %d %d" % (self.mx, self.my))
        self.send_line("wait 30")
        self.drain_until(lambda _r: False, 0.05)

    def toggle_magnet(self) -> None:
        self.send_line("rdown")
        self.send_line("wait 3")
        self.send_line("rup")
        self.drain_until(lambda _r: False, 0.1)

    def left_click(self) -> None:
        self.send_line("down")
        self.send_line("wait 3")
        self.send_line("up")
        self.drain_until(lambda _r: False, 0.1)

    def apply_action(self, action: str, answers: Dict[str, Any]) -> None:
        crane = None
        target = None
        c = answers.get("crane")
        if isinstance(c, dict) and "box" in c:
            crane = c["box"]
        t = answers.get("target")
        if isinstance(t, dict) and "box" in t:
            target = t["box"]

        if action == "wait" or not action:
            return
        if action == "explore_random":
            for _ in range(3):
                self.mx = clamp(self.mx + random.randint(-25, 25))
                self.my = clamp_y(self.my + random.randint(-15, 15))
                self.send_line("wait 2"); self.send_line("move %d %d" % (self.mx, self.my))
            self.drain_until(lambda _r: False, 0.15)
            return
        if action == "toggle_magnet":
            self.send_line("rdown")
            self.send_line("wait 3")
            self.send_line("rup")
            self.drain_until(lambda _r: False, 0.1)
            return
        if action in ("move_crane_to_target", "left_click_target") and crane and target:
            for nx, ny in compute_move_steps(self.mx, self.my, crane, target):
                self.mx, self.my = nx, ny
                self.send_line("wait 2"); self.send_line("move %d %d" % (nx, ny))
            self.drain_until(lambda _r: False, 0.2)
            if action == "left_click_target":
                self.send_line("down")
                self.send_line("wait 3")
                self.send_line("up")
            return
        if crane and target:
            for nx, ny in compute_move_steps(self.mx, self.my, crane, target)[:3]:
                self.mx, self.my = nx, ny
                self.send_line("wait 2"); self.send_line("move %d %d" % (nx, ny))


SEEK_SPIRAL = (
    (20, 0),
    (0, 18),
    (-20, 0),
    (0, -18),
    (28, 14),
    (-28, 14),
    (-28, -14),
    (28, -14),
)


def dump_decision_frame(
    game: GameSession,
    frames_dir: str,
    stem: str,
) -> Tuple[str, str, int]:
    bmp = os.path.join(frames_dir, stem + ".bmp")
    png = os.path.join(frames_dir, stem + ".png")
    frame = game.dump_bmp(bmp)
    game.bmp_to_png(bmp, png)
    return bmp, png, frame


def seek(
    game: GameSession,
    jev: JevClient,
    frames_dir: str,
    description: str,
    logf,
    tag: str,
    snap_n: List[int],
) -> bool:
    """Move the world so the described object sits under the crane shadow."""
    for i in range(8):
        stem = "%s_seek_%03d" % (tag, i)
        _, png, frame = dump_decision_frame(game, frames_dir, stem)
        snap_n[0] += 1
        pos = jev.locate(png, description)
        if pos is None:
            sx, sy = SEEK_SPIRAL[i % len(SEEK_SPIRAL)]
            game.steer_relative(float(sx), float(sy))
            logf.write(
                json.dumps(
                    {
                        "seek": tag,
                        "step": i,
                        "frame": frame,
                        "found": False,
                        "spiral": [sx, sy],
                    }
                )
                + "\n"
            )
            logf.flush()
            continue
        tx, ty = pos
        err_x, err_y = tx - SHADOW_X, ty - SHADOW_Y
        mdx, mdy = steer_delta(tx, ty)
        record = {
            "seek": tag,
            "step": i,
            "frame": frame,
            "target_px": [tx, ty],
            "error_px": [err_x, err_y],
            "mouse_delta": [round(mdx, 2), round(mdy, 2)],
            "virtual_mouse": [game.mx, game.my],
        }
        logf.write(json.dumps(record) + "\n")
        logf.flush()
        if seek_converged(tx, ty):
            return True
        game.steer_relative(mdx, mdy)
    return False


def wait_for_go(
    game: GameSession,
    jev: JevClient,
    frames_dir: str,
    snap_n: List[int],
    max_frames: int = 2600,
) -> Tuple[bool, int]:
    go_q = (
        "Is the word GO! shown at the top of the screen, or is the timer at the "
        "bottom showing above 00:00:00?"
    )
    waited = 0
    last_frame = 0
    while waited < max_frames:
        last_frame = game.wait_frames(100)
        waited += 100
        stem = "go_poll_%04d" % waited
        _, png, frame = dump_decision_frame(game, frames_dir, stem)
        snap_n[0] += 1
        if jev.yes_no(png, go_q) > 0.5:
            return True, max(last_frame, frame)
    return False, last_frame


SCAN_ENGINE_DESC = (
    "The grey or white ENGINE tank part on the ground: a block with a dark exhaust "
    "pipe, not tracks or radar."
)
SCAN_TRACKS_DESC = (
    "The brown TRACKS tank part on the ground: a tracked wheelbase, not the engine."
)
SCAN_RADAR_DESC = (
    "The small dark round RADAR dish on a base, not the engine or tracks."
)
SCAN_SWITCH_DESC = "The red switch pad on the ground."
ENGINE_DESC = SCAN_ENGINE_DESC
TRACKS_DESC = SCAN_TRACKS_DESC
RADAR_DESC = SCAN_RADAR_DESC
SWITCH_DESC = SCAN_SWITCH_DESC
ASSEMBLY_DESC = (
    "The partly built tank lying on the ground: a grey-white engine block sitting on top of a "
    "brown caterpillar-track wheelbase."
)
KIND_DESC = {
    "engine": ENGINE_DESC,
    "tracks": TRACKS_DESC,
    "radar": RADAR_DESC,
    "switch": SWITCH_DESC,
    "assembly": ASSEMBLY_DESC,
}


class Candidate:
    __slots__ = ("mx", "my", "vis", "rejected")

    def __init__(self, mx: float, my: float, vis: float) -> None:
        self.mx = mx
        self.my = my
        self.vis = vis
        self.rejected = False


class WorldMemory:
    def __init__(self) -> None:
        self.go_mx: float = 320.0
        self.go_my: float = 240.0
        self.assembly_mouse: Optional[Tuple[float, float]] = None
        self.proven: List[Tuple[str, float, float]] = []
        self.explore_idx = 0
        self.by_kind: Dict[str, List[Candidate]] = {
            "engine": [],
            "tracks": [],
            "radar": [],
            "switch": [],
            "assembly": [],
        }

    def sync_mouse(self, mx: int, my: int) -> None:
        del mx, my  # world memory uses scan-time anchor via game session

    def ingest_scan(
        self,
        scan: Dict[str, Dict[str, Any]],
        anchor_mx: float,
        anchor_my: float,
    ) -> None:
        for kind, entry in scan.items():
            if kind not in self.by_kind:
                continue
            vis = float(entry.get("vis") or 0.0)
            screen = entry.get("screen")
            if vis < SCAN_VIS_THRESHOLD or screen is None:
                continue
            tx, ty = screen
            mx, my = screen_point_to_mouse(anchor_mx, anchor_my, tx, ty)
            if self.is_disproved(kind, mx, my):
                continue
            self.by_kind[kind].append(Candidate(mx, my, vis))

    def is_disproved(self, kind: str, mx: float, my: float) -> bool:
        for pk, px, py in self.proven:
            if pk != kind and ((px - mx) ** 2 + (py - my) ** 2) ** 0.5 <= PROVEN_RADIUS:
                return True
        for c in self.by_kind.get(kind, []):
            if c.rejected and ((c.mx - mx) ** 2 + (c.my - my) ** 2) ** 0.5 <= PROVEN_RADIUS:
                return True
        return False

    def prove(self, kind: str, mx: float, my: float) -> None:
        """Record that the hover icon showed `kind` here; drop other kinds' candidates nearby."""
        if kind == "empty":
            return
        self.proven.append((kind, mx, my))
        for k, cands in self.by_kind.items():
            if k == kind:
                continue
            for c in cands:
                if ((c.mx - mx) ** 2 + (c.my - my) ** 2) ** 0.5 <= PROVEN_RADIUS:
                    c.rejected = True

    def best_candidate(
        self,
        kind: str,
        from_mx: float,
        from_my: float,
    ) -> Optional[Candidate]:
        live = [c for c in self.by_kind.get(kind, []) if not c.rejected]
        if not live:
            return None

        def key(c: Candidate) -> Tuple[float, float]:
            dist = ((c.mx - from_mx) ** 2 + (c.my - from_my) ** 2) ** 0.5
            return (-c.vis, dist)

        return min(live, key=key)

    def reject_candidate(self, cand: Candidate) -> None:
        cand.rejected = True

    def reject_conflicting(
        self,
        mx: float,
        my: float,
        proven_kind: str,
    ) -> None:
        for kind, cands in self.by_kind.items():
            if kind == proven_kind:
                continue
            for c in cands:
                if c.rejected:
                    continue
                if ((c.mx - mx) ** 2 + (c.my - my) ** 2) ** 0.5 <= HOVER_REJECT_RADIUS:
                    c.rejected = True


def steer_mouse_to(game: GameSession, target_mx: float, target_my: float) -> None:
    dx = target_mx - game.mx
    dy = target_my - game.my
    for cdx, cdy in chunk_mouse_delta(dx, dy):
        game.mx += cdx
        game.my += cdy
        game.send_line("wait 2")
        game.send_line("move %d %d" % (game.mx, game.my))
    game.send_line("wait 30")
    game.drain_until(lambda _r: False, 0.05)


def memory_scan_at_mouse(
    game: GameSession,
    jev: JevClient,
    memory: WorldMemory,
    frames_dir: str,
    stem: str,
    snap_n: List[int],
) -> Tuple[str, int]:
    _, png, frame = dump_decision_frame(game, frames_dir, stem)
    snap_n[0] += 1
    scan = jev.scan(png)
    memory.ingest_scan(scan, float(game.mx), float(game.my))
    return png, frame


def hover_icon_at(
    game: GameSession,
    frames_dir: str,
    stem: str,
    snap_n: List[int],
    mx: float,
    my: float,
    wait_n: int,
) -> Tuple[str, str, int]:
    """Hover at mouse (mx,my); return the live icon (needs the name text, which can take a while)."""
    steer_mouse_to(game, mx, my)
    game.wait_frames(wait_n)
    png, frame = "", 0
    for k in range(3):
        _, png, frame = dump_decision_frame(game, frames_dir, "%s_%d" % (stem, k), )
        snap_n[0] += 1
        if name_text_present(png):
            return panel_icon(png), png, frame
        game.wait_frames(20)
    # Unfinished/finished tanks show no hover name; their icons only appear after a hover and,
    # in the mission order, another part is always hovered in between, so they are not stale.
    icon = panel_icon(png) if png else "empty"
    return (icon if icon in ("assembly", "tank") else "empty"), png, frame


def go_to(
    game: GameSession,
    jev: JevClient,
    memory: WorldMemory,
    frames_dir: str,
    logf,
    snap_n: List[int],
    kind: str,
    tag: str,
    accept_icons: Optional[Sequence[str]] = None,
    prefer_mouse: Optional[Tuple[float, float]] = None,
) -> Tuple[bool, str, int, int]:
    """Navigate to kind; verify with panel_icon only. Returns ok, verify_png, frame, attempts."""
    dumps = 0
    attempts = 0
    accepted = accept_icons if accept_icons is not None else (kind,)

    while dumps < GO_TO_MAX_DUMPS:
        cand = None
        if prefer_mouse is not None and kind == "assembly":
            cand = Candidate(prefer_mouse[0], prefer_mouse[1], 1.0)
        else:
            cand = memory.best_candidate(kind, float(game.mx), float(game.my))

        if cand is None:
            offsets = lawnmower_offsets()
            while memory.explore_idx < len(offsets):
                ox, oy = offsets[memory.explore_idx]
                memory.explore_idx += 1
                if dumps >= GO_TO_MAX_DUMPS:
                    break
                steer_mouse_to(game, memory.go_mx + ox, memory.go_my + oy)
                dumps += 1
                stem = "%s_explore_%03d" % (tag, dumps)
                epng, eframe = memory_scan_at_mouse(game, jev, memory, frames_dir, stem, snap_n)
                eicon = live_icon(epng)
                if kind in PANEL_VERIFY_KINDS and icon_matches_target(eicon, kind, accepted):
                    # The shadow happens to be on the target right now: that is proof enough.
                    memory.reject_conflicting(float(game.mx), float(game.my), kind)
                    return True, epng, eframe, attempts
                memory.prove(eicon, float(game.mx), float(game.my))
                cand = memory.best_candidate(kind, float(game.mx), float(game.my))
                if cand is not None:
                    break
            if cand is None:
                if memory.explore_idx >= len(lawnmower_offsets()):
                    memory.explore_idx = 0  # wrap: candidates may have been missed
                continue

        attempts += 1
        steer_mouse_to(game, cand.mx, cand.my)
        dumps += 1
        icon, png, frame = hover_icon_at(
            game, frames_dir, "%s_hover_%d" % (tag, attempts), snap_n, cand.mx, cand.my, 25
        )
        dumps += 1
        if kind not in PANEL_VERIFY_KINDS:
            return True, png, frame, attempts
        if not icon_matches_target(icon, kind, accepted):
            memory.prove(icon, cand.mx, cand.my)
        if icon_matches_target(icon, kind, accepted):
            memory.reject_conflicting(cand.mx, cand.my, kind if kind in accepted else icon)
            return True, png, frame, attempts

        # Mouse-space memory drifts over long trips (eased, clamped crane motion), so re-find the
        # object on the current frame and centre it before falling back to the blind local grid.
        desc = KIND_DESC.get(kind)
        for r in range(2 if desc else 0):
            pos = jev.locate_zoomed(png, desc)
            if pos is None:
                break
            tx, ty, _conf = pos
            mdx, mdy = steer_delta(int(tx), int(ty))
            steer_mouse_to(game, game.mx + mdx, game.my + mdy)
            icon, png, frame = hover_icon_at(
                game, frames_dir, "%s_refind_%d_%d" % (tag, attempts, r), snap_n,
                float(game.mx), float(game.my), 25,
            )
            dumps += 1
            if icon_matches_target(icon, kind, accepted):
                memory.reject_conflicting(float(game.mx), float(game.my), kind)
                return True, png, frame, attempts
            memory.prove(icon, float(game.mx), float(game.my))

        matched = False
        for i, (ox, oy) in enumerate(HOVER_OFFSETS):
            if dumps >= GO_TO_MAX_DUMPS:
                break
            mx, my = cand.mx + ox, cand.my + oy
            icon, png, frame = hover_icon_at(
                game,
                frames_dir,
                "%s_local_%d_%d" % (tag, attempts, i),
                snap_n,
                mx,
                my,
                20,
            )
            dumps += 1
            if icon_matches_target(icon, kind, accepted):
                memory.reject_conflicting(mx, my, kind if kind in accepted else icon)
                matched = True
                break
            memory.prove(icon, mx, my)

        if matched:
            return True, png, frame, attempts

        memory.reject_candidate(cand)
        stem = "%s_rescan_%d" % (tag, attempts)
        rpng, rframe = memory_scan_at_mouse(game, jev, memory, frames_dir, stem, snap_n)
        if icon_matches_target(live_icon(rpng), kind, accepted):
            return True, rpng, rframe, attempts
        dumps += 1
        prefer_mouse = None

    return False, "", 0, attempts


def verify_grab_kind(
    game: GameSession,
    frames_dir: str,
    stem: str,
    snap_n: List[int],
    expected_icon: str,
    wait_after_toggle: int,
) -> Tuple[bool, str, int]:
    game.wait_frames(wait_after_toggle)
    _, png, frame = dump_decision_frame(game, frames_dir, stem)
    snap_n[0] += 1
    # The panel icon shows what lies under the shadow, not what hangs on the magnet, so after a
    # grab only the magnet indicator is checked; identity was proven by the hover icon before.
    del expected_icon
    ok = magnet_holding(png)
    return ok, png, frame


def verify_released_icon(
    game: GameSession,
    frames_dir: str,
    stem: str,
    snap_n: List[int],
    expected_icon: str,
    wait_after_toggle: int,
) -> Tuple[bool, str, int]:
    game.wait_frames(wait_after_toggle)
    _, png, frame = dump_decision_frame(game, frames_dir, stem)
    snap_n[0] += 1
    if magnet_holding(png):
        return False, png, frame
    # 'assembly'/'tank' icons cannot be stale (those objects did not exist before the drop), and
    # an unfinished tank shows no hover name, so the plain panel icon is the check here.
    if panel_icon(png) == expected_icon:
        return True, png, frame
    # The panel icon appears only after hovering a moment and only with the shadow right on the
    # object; the dropped part may also settle a little off the drop point. Search nearby.
    base_mx, base_my = float(game.mx), float(game.my)
    for i, (ox, oy) in enumerate(RELEASE_SEARCH_OFFSETS):
        steer_mouse_to(game, base_mx + ox, base_my + oy)
        game.wait_frames(25)
        _, png, frame = dump_decision_frame(game, frames_dir, "%s_find_%d" % (stem, i))
        snap_n[0] += 1
        if panel_icon(png) == expected_icon:
            return True, png, frame
    return False, png, frame


def grab_with_pixel_verify(
    game: GameSession,
    jev: JevClient,
    memory: WorldMemory,
    frames_dir: str,
    logf,
    snap_n: List[int],
    mission: MissionReport,
    step_name: str,
    goto_kind: str,
    expected_icon: str,
) -> bool:
    max_attempts = 3
    frame = 0
    verify_png = ""
    for attempt in range(1, max_attempts + 1):
        ok, png, frame, nav_attempts = go_to(
            game, jev, memory, frames_dir, logf, snap_n, goto_kind, step_name + "_nav"
        )
        if not ok:
            continue
        game.toggle_magnet()
        grab_ok, verify_png, frame = verify_grab_kind(
            game, frames_dir, "%s_verify_%d" % (step_name, attempt), snap_n, expected_icon, 15
        )
        if grab_ok:
            mission.record_step(step_name, True, attempt, frame, verify_png)
            return True
        if magnet_holding(verify_png):
            game.toggle_magnet()
            game.wait_frames(15)
    mission.record_step(step_name, False, max_attempts, frame, verify_png)
    return False


def run_training1_mission(
    game: GameSession,
    jev: JevClient,
    frames_dir: str,
    logf,
    snap_n: List[int],
) -> MissionReport:
    mission = MissionReport()
    memory = WorldMemory()
    go_ok, go_frame = wait_for_go(game, jev, frames_dir, snap_n, max_frames=2600)
    mission.record_step(
        "wait_go",
        go_ok,
        1 if go_ok else 0,
        go_frame,
        "",
    )
    if not go_ok:
        return mission

    memory.go_mx = float(game.mx)
    memory.go_my = float(game.my)
    memory_scan_at_mouse(game, jev, memory, frames_dir, "scan_at_go", snap_n)

    ok_eng, png_eng, fr_eng, att_eng = go_to(
        game, jev, memory, frames_dir, logf, snap_n, "engine", "goto_engine"
    )
    mission.record_step("goto_engine", ok_eng, att_eng, fr_eng, png_eng)
    if not ok_eng:
        return mission

    grab_ok = False
    verify_png = ""
    frame = fr_eng
    for attempt in range(1, 4):
        game.toggle_magnet()
        grab_ok, verify_png, frame = verify_grab_kind(
            game, frames_dir, "grab_engine_%d" % attempt, snap_n, "engine", 15
        )
        if grab_ok:
            mission.record_step("grab_engine", True, attempt, frame, verify_png)
            break
        held = magnet_holding(verify_png)
        if held and panel_icon(verify_png) != "engine":
            game.toggle_magnet()
            game.wait_frames(15)
        elif not held:
            game.wait_frames(5)
    if not grab_ok:
        mission.record_step("grab_engine", False, 3, frame, verify_png)
        return mission

    ok_tr, png_tr, fr_tr, att_tr = go_to(
        game,
        jev,
        memory,
        frames_dir,
        logf,
        snap_n,
        "tracks",
        "goto_tracks",
        accept_icons=("tracks",),
    )
    mission.record_step("goto_tracks", ok_tr, att_tr, fr_tr, png_tr)
    if not ok_tr:
        return mission

    game.toggle_magnet()
    drop_ok, verify_png, frame = verify_released_icon(
        game, frames_dir, "drop_on_tracks", snap_n, "assembly", 30
    )
    if drop_ok:
        memory.assembly_mouse = (float(game.mx), float(game.my))
    mission.record_step("drop_engine_on_tracks", drop_ok, 1, frame, verify_png)
    if not drop_ok:
        return mission

    if not grab_with_pixel_verify(
        game, jev, memory, frames_dir, logf, snap_n, mission, "grab_radar", "radar", "radar"
    ):
        return mission

    ok_asm, png_asm, fr_asm, att_asm = go_to(
        game,
        jev,
        memory,
        frames_dir,
        logf,
        snap_n,
        "assembly",
        "goto_assembly",
        accept_icons=("assembly",),
        prefer_mouse=memory.assembly_mouse,
    )
    mission.record_step("goto_assembly", ok_asm, att_asm, fr_asm, png_asm)
    if not ok_asm:
        return mission

    game.toggle_magnet()
    tank_ok, verify_png, frame = verify_released_icon(
        game, frames_dir, "drop_radar_on_tank", snap_n, "tank", 60
    )
    mission.record_step("drop_radar_on_tank", tank_ok, 1, frame, verify_png)
    if not tank_ok:
        return mission

    # After "Well done." the game shows several tutorial texts; orders given meanwhile are ignored.
    for _ in range(TUTORIAL_TEXT_FRAMES // 100):
        game.wait_frames(100)
    icon_sel, png_sel, fr_sel = hover_icon_at(
        game, frames_dir, "select_tank_hover", snap_n, float(game.mx), float(game.my), 10
    )
    select_ok = icon_sel == "tank"
    if select_ok:
        game.left_click()
        game.wait_frames(10)
    mission.record_step("select_tank", select_ok, 1, fr_sel, png_sel)
    if not select_ok:
        return mission

    # Centre the red switch under the shadow by looking at the current frame (no panel icon for it).
    centred = False
    png_sw, fr_sw = "", 0
    for i in range(4):
        _, png_sw, fr_sw = dump_decision_frame(game, frames_dir, "seek_switch_%d" % i)
        snap_n[0] += 1
        pos = jev.locate_zoomed(png_sw, SWITCH_DESC)
        if pos is None:
            break
        tx, ty, _c = pos
        if seek_converged(int(tx), int(ty)):
            centred = True
            break
        mdx, mdy = steer_delta(int(tx), int(ty))
        steer_mouse_to(game, game.mx + mdx, game.my + mdy)
    mission.record_step("goto_switch", centred, i + 1, fr_sw, png_sw)
    if not centred:
        return mission
    game.left_click()
    game.wait_frames(10)

    # Proof of the order: the tank itself ends up under the shadow (live hover name TANK (YOURS)).
    for _ in range(4):
        game.wait_frames(100)
    icon_end, png_end, frame = hover_icon_at(
        game, frames_dir, "tank_on_switch", snap_n, float(game.mx), float(game.my), 10
    )
    on_switch = icon_end == "tank" and name_text_present(png_end)
    mission.record_step("tank_drove_onto_switch", on_switch, 1, frame, png_end)
    return mission


class BugRecorder:
    def __init__(self, bugs_dir: str):
        self.bugs_dir = bugs_dir
        self.next_id = 1
        os.makedirs(bugs_dir, exist_ok=True)

    def save(
        self,
        kind: str,
        detail: str,
        frame_path: Optional[str],
        log_lines: Sequence[str],
    ) -> str:
        folder = os.path.join(self.bugs_dir, "%03d" % self.next_id)
        self.next_id += 1
        os.makedirs(folder, exist_ok=True)
        meta = {"kind": kind, "detail": detail}
        with open(os.path.join(folder, "bug.json"), "w", encoding="utf-8") as f:
            json.dump(meta, f, indent=2)
        with open(os.path.join(folder, "log_tail.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(log_lines))
        if frame_path and os.path.isfile(frame_path):
            shutil.copy2(frame_path, os.path.join(folder, os.path.basename(frame_path)))
        return folder


def run_agent(
    minutes: float,
    out_dir: str,
    every: int,
    mission: str = "explore",
    game_args: Sequence[str] = (),
) -> int:
    api_key = os.environ.get("TYPESAFE_API_KEY")
    if not api_key:
        print("TYPESAFE_API_KEY is not set; export it to call Jev.", file=sys.stderr)
        return 2

    os.makedirs(out_dir, exist_ok=True)
    frames_dir = os.path.join(out_dir, "frames")
    os.makedirs(frames_dir, exist_ok=True)
    reply_path = os.path.join(out_dir, "replies.txt")
    log_path = os.path.join(out_dir, "log.jsonl")
    report_path = os.path.join(out_dir, "report.md")
    bugs = BugRecorder(os.path.join(out_dir, "bugs"))

    jev = JevClient(api_key)
    game = GameSession(ROOT, reply_path, game_args)
    macro_done = False
    deadline = time.monotonic() + minutes * 60.0
    screen_counts: Counter = Counter()
    bug_entries: List[Dict[str, str]] = []
    identical_streak = 0
    last_hash: Optional[str] = None
    decision_n = 0
    snap_n = [0]
    mission_report: Optional[MissionReport] = None

    def record_bug(kind: str, detail: str, frame_png: Optional[str]) -> None:
        folder = bugs.save(kind, detail, frame_png, list(game.log)[-50:])
        bug_entries.append({"kind": kind, "detail": detail, "path": folder})

    def cleanup(*_args):
        game.kill()

    signal.signal(signal.SIGINT, cleanup)
    signal.signal(signal.SIGTERM, cleanup)

    try:
        game.start()
        for line in load_macro_lines():
            game.send_line(line)
        _, macro_ok = game.drain_until(
            lambda r: r.get("kind") == "ok" and "move 96 182" in r.get("cmd", ""),
            90.0,
        )
        if macro_ok:
            macro_done = True
        else:
            record_bug("macro_timeout", "no ok for move 96 182 within 90s", None)

        with open(log_path, "w", encoding="utf-8") as logf:
            if mission == "training1" and macro_done:
                try:
                    mission_report = run_training1_mission(
                        game, jev, frames_dir, logf, snap_n
                    )
                except Exception as exc:  # noqa: BLE001 — continue to explore after mission error
                    mission_report = MissionReport()
                    mission_report.record_step("mission_error", False, 1, 0)
                    record_bug("mission", type(exc).__name__ + ": " + str(exc), None)
                    logf.write(
                        json.dumps({"mission_error": type(exc).__name__, "detail": str(exc)})
                        + "\n"
                    )
                    logf.flush()
            last_frame = 0
            while time.monotonic() < deadline:
                if game.proc and game.proc.poll() is not None:
                    record_bug("crash", "game process exited code=%s" % game.proc.returncode, None)
                    break

                for rep in game.poll_replies():
                    if rep.get("kind") == "fatal":
                        record_bug("fatal", rep.get("message", ""), None)
                    elif rep.get("kind") == "err":
                        record_bug("err", rep.get("reason", ""), None)

                last_frame = game.wait_frames(every, timeout=every * 0.05 + 30)
                decision_n += 1
                stem = "f%06d" % decision_n
                bmp = os.path.join(frames_dir, stem + ".bmp")
                png = os.path.join(frames_dir, stem + ".png")
                try:
                    game.dump_bmp(bmp)
                    game.bmp_to_png(bmp, png)
                except RuntimeError as exc:
                    record_bug("dump", str(exc), None)
                    break

                try:
                    answers, latency = jev.decide(png)
                except urllib.error.HTTPError as exc:
                    record_bug("jev", "HTTP %s" % exc.code, png)
                    continue
                except Exception as exc:  # noqa: BLE001 — agent must stay alive
                    record_bug("jev", type(exc).__name__ + ": " + str(exc), png)
                    continue

                summary = summarise_answers(answers)
                screen = summary.get("screen") or "other"
                screen_counts[screen] += 1
                action = summary.get("action") or "wait"

                with open(png, "rb") as fh:
                    fh_hash = hashlib.sha256(fh.read()).hexdigest()
                if screen == "level_play" and fh_hash == last_hash:
                    identical_streak += 1
                else:
                    identical_streak = 0
                last_hash = fh_hash

                glitch_p = summary.get("glitch_p")
                if glitch_p is not None and glitch_is_bug(float(glitch_p)):
                    record_bug("visual", "glitch p=%.3f" % float(glitch_p), png)
                if frozen_is_bug(identical_streak, screen):
                    record_bug("frozen", "identical frames streak=%d" % identical_streak, png)
                    identical_streak = 0

                game.apply_action(action, answers)

                record = {
                    "decision": decision_n,
                    "frame": last_frame,
                    "summary": summary,
                    "action_taken": action,
                    "latency_s": round(latency, 3),
                    "macro_done": macro_done,
                }
                logf.write(json.dumps(record) + "\n")
                logf.flush()

        game.send_line("quit")
        game.drain_until(lambda r: r.get("kind") == "ok" and r.get("cmd") == "quit", 5.0)
    finally:
        game.kill()

    lines = [
        "# Jev agent report",
        "",
        "Run directory: `%s`" % out_dir,
        "Duration limit: %.1f min, macro complete: %s" % (minutes, macro_done),
        "Decisions: %d" % decision_n,
        "",
        "## Screen counts",
    ]
    for name, count in screen_counts.most_common():
        lines.append("- %s: %d" % (name, count))
    lines.append("")
    lines.append("## Bugs (%d)" % len(bug_entries))
    for b in bug_entries:
        lines.append("- **%s**: %s (`%s`)" % (b["kind"], b["detail"], b["path"]))
    if not bug_entries:
        lines.append("- none")
    if mission_report is not None:
        lines.extend(mission_report.markdown_lines())
    with open(report_path, "w", encoding="utf-8") as rf:
        rf.write("\n".join(lines) + "\n")

    print(
        "decisions=%d bugs=%d report=%s"
        % (decision_n, len(bug_entries), report_path)
    )
    return 0 if not bug_entries else 1


def main(argv: Optional[Sequence[str]] = None) -> int:
    p = argparse.ArgumentParser(description="Jev-driven Tanktics test agent")
    p.add_argument("--minutes", type=float, default=5.0)
    p.add_argument("--every", type=int, default=20, help="frames between decisions")
    p.add_argument(
        "--out",
        default="",
        help="output directory (default build/jev/<timestamp>)",
    )
    p.add_argument(
        "--mission",
        default="explore",
        choices=("explore", "training1"),
        help="goal-driven mission before explore loop (default: explore only)",
    )
    p.add_argument(
        "--game-arg",
        action="append",
        default=[],
        dest="game_args",
        help="extra argument passed to the game (repeatable), e.g. --game-arg=--hires-bigbuf",
    )
    args = p.parse_args(argv)
    if not args.out:
        args.out = os.path.join(
            ROOT,
            "build",
            "jev",
            datetime.now().strftime("%Y%m%d-%H%M%S"),
        )
    return run_agent(args.minutes, os.path.abspath(args.out), args.every, args.mission, args.game_args)


if __name__ == "__main__":
    sys.exit(main())