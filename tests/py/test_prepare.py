import hashlib
import os

EXE_SHA = "91420e7722daebd0adeb8d70aead274be577efc666f5c9a6d364848745679f87"


def test_game_exe_hash(game_dir):
    data = open(os.path.join(game_dir, "tankEngl.exe"), "rb").read()
    assert hashlib.sha256(data).hexdigest() == EXE_SHA


def test_tankdata_present(game_dir):
    path = os.path.join(game_dir, "data", "tankdata.bin")
    assert os.path.getsize(path) == 26587019
    assert open(path, "rb").read(4) == b"KALI"


def test_cd_has_icon_and_install(cd_dir):
    assert os.path.isfile(os.path.join(cd_dir, "TANKTICS.ICO"))
    assert os.path.isfile(os.path.join(cd_dir, "install", "data1.cab"))


def test_tank_ini_from_user_cab(game_dir):
    path = os.path.join(game_dir, "Tank.ini")
    assert os.path.isfile(path)
    text = open(path, encoding="latin-1").read()
    assert "DLANG = 3" in text