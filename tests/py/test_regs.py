import pytest
from tools.recomp.regs import RegFile, RegError

REGS = [
    {"name": "EAX", "offset": 0, "size": 4, "base": "EAX"},
    {"name": "AX", "offset": 0, "size": 2, "base": "EAX"},
    {"name": "AL", "offset": 0, "size": 1, "base": "EAX"},
    {"name": "AH", "offset": 1, "size": 1, "base": "EAX"},
    {"name": "CF", "offset": 0x200, "size": 1, "base": "CF"},
    {"name": "eflags", "offset": 0x280, "size": 4, "base": "eflags"},
    {"name": "EIP", "offset": 0x284, "size": 4, "base": "EIP"},
    {"name": "ST0", "offset": 0x1100, "size": 10, "base": "ST0"},
    {"name": "MM0", "offset": 0x1100, "size": 8, "base": "ST0"},
]


def rf():
    return RegFile(REGS)


def test_full_register_read_write():
    assert rf().read(0, 4) == "c->EAX"
    assert rf().write(0, 4, "x") == "c->EAX = (uint32_t)(x);"


def test_subregister_ah_uses_shift_and_mask():
    assert rf().read(1, 1) == "((uint8_t)(c->EAX >> 8))"
    assert rf().write(1, 1, "v") == "c->EAX = (c->EAX & ~(uint32_t)0xff00u) | ((uint32_t)(uint8_t)(v) << 8);"


def test_low_word():
    assert rf().read(0, 2) == "((uint16_t)(c->EAX >> 0))"


def test_float_register_is_double():
    assert rf().read(0x1100, 10) == "c->ST0"
    with pytest.raises(RegError):
        rf().read(0x1100, 8)   # MMX поверх ST0 не поддерживается


def test_bases_exclude_subregisters():
    names = [b[0] for b in rf().bases]
    assert names == ["EAX", "CF", "eflags", "EIP", "ST0"]


def test_unknown_offset_raises():
    with pytest.raises(RegError):
        rf().read(0x5000, 4)