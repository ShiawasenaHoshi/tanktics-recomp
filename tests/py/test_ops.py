import pytest
from tools.recomp.regs import RegFile
from tools.recomp.ops import OpTranslator, GenError

REGS = [
    {"name": "EAX", "offset": 0, "size": 4, "base": "EAX"},
    {"name": "ECX", "offset": 4, "size": 4, "base": "ECX"},
    {"name": "ESP", "offset": 0x10, "size": 4, "base": "ESP"},
    {"name": "CF", "offset": 0x200, "size": 1, "base": "CF"},
    {"name": "EIP", "offset": 0x284, "size": 4, "base": "EIP"},
    {"name": "ST0", "offset": 0x1100, "size": 10, "base": "ST0"},
]


class Ctx:
    def __init__(self):
        self.uniques = set()
        self.insn = {"a": 0x401000, "n": 2, "m": "TEST"}

    def label(self, addr, idx=None):
        return "L_%08x" % addr if idx is None else "L_%08x_%d" % (addr, idx)

    def branch(self, target):
        return "goto L_%08x;" % target

    def call(self, target):
        return "f_%08x(c);" % target

    def uses_unique(self, off, size):
        self.uniques.add((off, size))


def tr(op, idx=0):
    return OpTranslator(RegFile(REGS), ["segment", "LOCK"], Ctx()).translate(op, idx)


R_EAX = ["register", 0, 4]
R_ECX = ["register", 4, 4]
R_CF = ["register", 0x200, 1]
U8 = ["unique", 0x100, 4]
C5 = ["const", 5, 4]


def test_int_add_to_register():
    assert tr(["INT_ADD", R_EAX, [R_EAX, C5]]) == ["c->EAX = (uint32_t)((uint32_t)((uint32_t)c->EAX + (uint32_t)(uint32_t)0x5u));"]


def test_mult16_avoids_int_promotion():
    out = tr(["INT_MULT", ["register", 0, 2], [["register", 0, 2], ["register", 4, 2]]])
    assert "(uint32_t)" in out[0] and "*" in out[0]


def test_int_carry():
    out = tr(["INT_CARRY", R_CF, [R_EAX, R_ECX]])
    assert out == ["c->CF = (uint8_t)((uint8_t)((uint32_t)((uint32_t)c->EAX + (uint32_t)c->ECX) < (uint32_t)c->EAX));"]


def test_load_store_use_mem_macros():
    assert tr(["LOAD", U8, [["const", 0x1b1, 8], R_ECX]]) == ["u100_4 = (uint32_t)(MEM32(c->ECX));"]
    assert tr(["STORE", None, [["const", 0x1b1, 8], R_ECX, R_EAX]]) == ["WMEM32(c->ECX, c->EAX);"]


def test_shift_out_of_range_is_zero():
    out = tr(["INT_LEFT", R_EAX, [R_EAX, ["const", 40, 1]]])
    assert "op_shl32" in out[0]


def test_relative_branch_in_insn():
    assert tr(["BRANCH", None, [["const", 2, 4]]], idx=1) == ["goto L_00401000_3;"]


def test_cbranch_absolute():
    assert tr(["CBRANCH", None, [["ram", 0x401010, 4], R_CF]]) == ["if (c->CF) { goto L_00401010; }"]


def test_call_direct_and_indirect():
    assert tr(["CALL", None, [["ram", 0x402000, 4]]]) == ["f_00402000(c);"]
    assert tr(["CALLIND", None, [R_EAX]]) == ["dispatch(c, c->EAX);"]


def test_return_checks_address():
    assert tr(["RETURN", None, [["register", 0x284, 4]]]) == ["RET_CHECK(c, c->EIP, ra); return;"]


def test_float_round_is_rc_aware():
    out = tr(["FLOAT_ROUND", ["unique", 0x200, 10], [["register", 0x1100, 10]]])
    assert out == ["u200_10 = (double)(x87_round(c, c->ST0));"]


def test_round_opcode_alias():
    out = tr(["ROUND", ["unique", 0x200, 10], [["register", 0x1100, 10]]])
    assert out == ["u200_10 = (double)(x87_round(c, c->ST0));"]


def test_float_add_on_32bit_bits():
    out = tr(["FLOAT_ADD", ["unique", 0x10, 4], [["unique", 0x20, 4], ["unique", 0x30, 4]]])
    assert out == ["u10_4 = (uint32_t)(b32f((float)((f32b(u20_4) + f32b(u30_4)))));"]


def test_unknown_userop_is_error():
    with pytest.raises(GenError):
        OpTranslator(RegFile(REGS), ["segment", "LOCK", "weirdop"], Ctx()).translate(
            ["CALLOTHER", None, [["const", 2, 4]]], 0)


def test_lock_userop_is_call():
    assert tr(["CALLOTHER", None, [["const", 1, 4]]]) == ["uo_LOCK(c);"]


def test_out_userop_emits_stub():
    uops = ["segment", "in", "out"]
    t = OpTranslator(RegFile(REGS), uops, Ctx())
    port = ["unique", 0x14800, 4]
    val = ["unique", 0x14880, 4]
    assert t.translate(["CALLOTHER", None, [["const", 2, 4], port, val]], 0) == [
        "uo_out(c, u14800_4, u14880_4);"
    ]


def test_swi_userop_with_output():
    uops = ["segment"] + ["x"] * 15 + ["swi"]
    t = OpTranslator(RegFile(REGS), uops, Ctx())
    out = ["unique", 0x78c00, 4]
    assert t.translate(["CALLOTHER", out, [["const", 16, 4], ["const", 3, 1]]], 0) == [
        "u78c00_4 = (uint32_t)(uo_swi(c, (uint8_t)0x3u));"
    ]