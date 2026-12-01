import os
import sys

import pytest

PIL = pytest.importorskip("PIL")
from PIL import Image  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "jev"))
import agent  # noqa: E402


def test_parse_reply_ok():
    r = agent.parse_reply("ok 42 move 100 200")
    assert r == {"kind": "ok", "frame": 42, "cmd": "move 100 200"}


def test_parse_reply_dumped():
    r = agent.parse_reply("dumped 99 /tmp/x.bmp")
    assert r["kind"] == "dumped" and r["frame"] == 99 and r["path"] == "/tmp/x.bmp"


def test_parse_reply_err_fatal():
    assert agent.parse_reply("err bad move") == {"kind": "err", "reason": "bad move"}
    assert agent.parse_reply("fatal segfault") == {"kind": "fatal", "message": "segfault"}


def test_shadow_and_move_steps():
    crane = {"left": 0.4, "right": 0.6, "top": 0.05, "bottom": 0.25}
    target = {"left": 0.7, "right": 0.8, "top": 0.6, "bottom": 0.7}
    sx, sy = agent.shadow_point(crane)
    assert abs(sx - 0.5) < 1e-6
    assert sy > crane["bottom"]
    steps = agent.compute_move_steps(320, 200, crane, target, step_px=50, max_steps=5)
    assert len(steps) >= 1
    last_x, last_y = steps[-1]
    tcx, tcy = agent.target_centre(target)
    assert abs(last_x - int(tcx * 640)) <= 2
    assert abs(last_y - int(tcy * 480)) <= 2


def test_glitch_and_frozen_rules():
    assert agent.glitch_is_bug(0.96) is True
    assert agent.glitch_is_bug(0.85) is False  # ordinary frames often score ~0.8
    assert agent.glitch_is_bug(0.5) is False
    assert agent.frozen_is_bug(10, "level_play") is True
    assert agent.frozen_is_bug(10, "main_menu") is False
    assert agent.frozen_is_bug(9, "level_play") is False


def test_load_macro_has_training_click():
    lines = agent.load_macro_lines(ROOT)
    assert any("96 182" in ln for ln in lines)
    assert not any(ln.startswith("dump") for ln in lines)


def test_poll_replies_partial_lines_across_reads(tmp_path):
    reply = tmp_path / "replies.txt"
    reply.write_bytes(b"ok 10 wai")
    session = agent.GameSession(ROOT, str(reply))
    first = session.poll_replies()
    assert first == []
    with open(reply, "ab") as f:
        f.write(b"t 5\nok 11 move 96 182\n")
    second = session.poll_replies()
    assert len(second) == 2
    assert second[0]["cmd"] == "wait 5"
    assert second[1]["cmd"] == "move 96 182"
    assert session.poll_replies() == []


def test_steer_delta_formula():
    dx, dy = agent.steer_delta(414, 358)
    assert abs(dx - 14 / 1.1) < 1e-6
    assert abs(dy - 10 / 1.9) < 1e-6
    dx0, dy0 = agent.steer_delta(400, 348)
    assert dx0 == 0.0 and dy0 == 0.0


def test_seek_converged_tolerances():
    assert agent.seek_converged(400, 348) is True
    assert agent.seek_converged(414, 358) is True
    assert agent.seek_converged(415, 358) is False
    assert agent.seek_converged(414, 359) is False


def test_chunk_mouse_delta_max_25():
    chunks = agent.chunk_mouse_delta(60.0, 0.0)
    assert chunks
    for cdx, cdy in chunks:
        dist = (cdx * cdx + cdy * cdy) ** 0.5
        assert dist <= 25.0 + 0.01
    total_x = sum(c[0] for c in chunks)
    total_y = sum(c[1] for c in chunks)
    assert abs(total_x - 60) <= 1
    assert total_y == 0


def test_chunk_mouse_delta_diagonal():
    chunks = agent.chunk_mouse_delta(30.0, 40.0)
    assert len(chunks) >= 2
    total_x = sum(c[0] for c in chunks)
    total_y = sum(c[1] for c in chunks)
    assert abs(total_x - 30) <= 2
    assert abs(total_y - 40) <= 2


def test_mission_report_bookkeeping():
    rep = agent.MissionReport()
    rep.record_step("wait_go", True, 1, 1700)
    rep.record_step("grab_engine", False, 3, 2100)
    md = rep.markdown_lines()
    assert md[0] == ""
    assert md[1] == "## Mission"
    assert "wait_go" in md[2] and "pass" in md[2]
    assert "grab_engine" in md[3] and "fail" in md[3] and "attempts=3" in md[3]


def test_box_centre_px():
    box = {"left": 0.5, "right": 0.75, "top": 0.25, "bottom": 0.5}
    assert agent.box_centre_px(box) == (400, 180)


def _blank_frame(path):
    img = Image.new("RGB", (agent.WIDTH, agent.HEIGHT), (120, 100, 80))
    img.save(path)


def test_magnet_holding_synthetic(tmp_path):
    path = tmp_path / "mag.png"
    img = Image.new("RGB", (agent.WIDTH, agent.HEIGHT), (0, 0, 0))
    img.putpixel(agent.MAGNET_PIXEL, agent.MAGNET_HELD_RGB)
    img.save(path)
    assert agent.magnet_holding(str(path)) is True
    img.putpixel(agent.MAGNET_PIXEL, agent.MAGNET_EMPTY_RGB[0])
    img.save(path)
    assert agent.magnet_holding(str(path)) is False
    img.putpixel(agent.MAGNET_PIXEL, agent.MAGNET_EMPTY_RGB[1])
    img.save(path)
    assert agent.magnet_holding(str(path)) is False


def _fill_panel_counts(img, dark_n, white_n, camo_n):
    colors = {
        "dark": (10, 10, 10),
        "white": (200, 200, 200),
        "camo": (40, 90, 30),
    }
    seq = [("dark", dark_n), ("white", white_n), ("camo", camo_n)]
    bi = 0
    left = seq[0][1]
    bucket = seq[0][0]
    for y in agent.PANEL_Y_RANGE:
        for x in agent.PANEL_X_RANGE:
            while left == 0 and bi + 1 < len(seq):
                bi += 1
                bucket, left = seq[bi]
            if left > 0:
                img.putpixel((x, y), colors[bucket])
                left -= 1


def test_panel_icon_synthetic(tmp_path):
    path = tmp_path / "panel.png"
    cases = (
        (0, 24, 0, "empty"),
        (171, 24, 26, "tracks"),
        (70, 54, 0, "engine"),
        (122, 25, 0, "radar"),
        (237, 53, 130, "assembly"),
        (359, 207, 28, "tank"),
    )
    for dark_n, white_n, camo_n, expected in cases:
        img = Image.new("RGB", (agent.WIDTH, agent.HEIGHT), (80, 70, 60))
        _fill_panel_counts(img, dark_n, white_n, camo_n)
        img.save(path)
        assert agent.panel_icon(str(path)) == expected


def test_map_zoom_box_to_screen():
    box = {"left": 0.5, "right": 0.5, "top": 0.5, "bottom": 0.5}
    tx, ty = agent.map_zoom_box_to_screen(box)
    assert tx == agent.ZOOM_CROP_BOX[0] + agent.ZOOM_CROP_W // 2
    assert ty == agent.ZOOM_CROP_BOX[1] + agent.ZOOM_CROP_H // 2


def test_screen_point_to_mouse_roundtrip():
    mx, my = 100.0, 200.0
    tx, ty = 400, 348
    assert agent.screen_point_to_mouse(mx, my, tx, ty) == (mx, my)
    tx2, ty2 = 414, 358
    mx2, my2 = agent.screen_point_to_mouse(mx, my, tx2, ty2)
    dx, dy = agent.steer_delta(tx2, ty2)
    assert abs(mx2 - (mx + dx)) < 1e-6
    assert abs(my2 - (my + dy)) < 1e-6


def test_lawnmower_snake_order():
    offs = agent.lawnmower_offsets()
    assert offs[0] == (-150, -100)
    assert offs[3] == (300, -100)
    assert offs[4] == (300, 0)
    assert len(offs) == 12


def test_world_memory_ingest_and_pick():
    mem = agent.WorldMemory()
    scan = {
        "engine": {"vis": 0.9, "screen": (500, 300)},
        "tracks": {"vis": 0.2, "screen": (100, 100)},
    }
    mem.ingest_scan(scan, 320.0, 240.0)
    c = mem.best_candidate("engine", 320.0, 240.0)
    assert c is not None and c.vis == 0.9
    assert mem.best_candidate("tracks", 320.0, 240.0) is None
    mem.reject_conflicting(c.mx, c.my, "engine")
    assert mem.by_kind["engine"][0].rejected is False


class _FakeJev:
    def locate_zoomed(self, png_path, description, zoomed_path=None):
        del png_path, description, zoomed_path
        return 400, 300, 0.7

    def scan(self, png_path, zoomed_path=None):
        del png_path, zoomed_path
        return {
            "engine": {"vis": 0.8, "screen": (420, 320)},
            "tracks": {"vis": 0.6, "screen": (380, 360)},
            "radar": {"vis": 0.0, "screen": None},
            "switch": {"vis": 0.55, "screen": (300, 400)},
        }


def test_jev_scan_shape(tmp_path):
    path = tmp_path / "f.png"
    _blank_frame(path)
    zoom = tmp_path / "z.png"
    agent.zoomed_frame_path(str(path), str(zoom))
    assert os.path.isfile(zoom)
    data = _FakeJev().scan(str(path), str(zoom))
    assert set(data.keys()) == {"engine", "tracks", "radar", "switch"}
    for v in data.values():
        assert "vis" in v and "screen" in v


def test_mission_report_includes_verify_frame():
    rep = agent.MissionReport()
    rep.record_step("grab_engine", True, 1, 99, "/tmp/x.png")
    md = rep.markdown_lines()
    assert "verify=/tmp/x.png" in md[2]

def test_game_args_in_command_line(tmp_path):
    s = agent.GameSession(ROOT, str(tmp_path / "r.txt"), ["--hires-bigbuf", "a b"])
    cmd = s.build_cmd("/g", "/cd")
    assert "--headless --hires-bigbuf 'a b' --control -" in cmd
    plain = agent.GameSession(ROOT, str(tmp_path / "r.txt")).build_cmd("/g", "/cd")
    assert "--headless --control -" in plain


def test_main_game_arg_repeatable(monkeypatch):
    seen = {}

    def fake_run(minutes, out_dir, every, mission, game_args):
        seen["args"] = list(game_args)
        return 0

    monkeypatch.setattr(agent, "run_agent", fake_run)
    agent.main(["--out", "/tmp/x", "--game-arg=--hires-bigbuf", "--game-arg=--foo"])
    assert seen["args"] == ["--hires-bigbuf", "--foo"]
