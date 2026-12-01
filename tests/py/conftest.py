import os
import sys

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, ROOT)


def _dir_or_skip(path, marker):
    if not os.path.exists(os.path.join(path, marker)):
        pytest.skip("нет данных игры: %s" % path)
    return path


@pytest.fixture
def game_dir():
    return _dir_or_skip(os.environ.get("TANKTICS_GAME_DIR", os.path.join(ROOT, "original", "game")), "tankEngl.exe")


@pytest.fixture
def cd_dir():
    return _dir_or_skip(os.environ.get("TANKTICS_CD_DIR", os.path.join(ROOT, "original", "cd")), "TANKTICS.ICO")


@pytest.fixture
def pcode_dir():
    return _dir_or_skip(os.path.join(ROOT, "re", "pcode"), "functions.json")