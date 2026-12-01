from tools.recomp.emit import FunctionEmitter
from tools.recomp.regs import RegFile

REGS = [
    {"name": "EAX", "offset": 0, "size": 4, "base": "EAX"},
    {"name": "ESP", "offset": 0x10, "size": 4, "base": "ESP"},
    {"name": "EIP", "offset": 0x284, "size": 4, "base": "EIP"},
    {"name": "ZF", "offset": 0x206, "size": 1, "base": "ZF"},
]


class FakeModel:
    def __init__(self, entries, userops=("LOCK",)):
        self.entries = set(entries)
        self.userops = list(userops)


def emit(insns, entries=(0x401000, 0x402000), overrides=()):
    func = {"entry": 0x401000, "name": "t", "block": ".text", "ranges": [[0x401000, 0x401100]]}
    return FunctionEmitter(FakeModel(entries), RegFile(REGS), func, insns, set(overrides)).emit()


RET = {"a": 0x401005, "n": 1, "m": "RET", "f": 0x401000,
       "ops": [["COPY", ["register", 0x284, 4], [["register", 0x10, 4]]],
               ["RETURN", None, [["register", 0x284, 4]]]]}


def test_prologue_and_return():
    src = emit([RET])
    assert "void f_00401000(CPU *c) {" in src
    assert "uint32_t ra = MEM32(c->ESP);" in src
    assert "L_00401005:" in src
    assert "RET_CHECK(c, c->EIP, ra); FN_LEAVE(); return;" in src


def test_direct_call_and_tail_jump():
    call = {"a": 0x401000, "n": 5, "m": "CALL", "f": 0x401000, "ops": [["CALL", None, [["ram", 0x402000, 4]]]]}
    jmp = {"a": 0x401005, "n": 5, "m": "JMP", "f": 0x401000, "ops": [["BRANCH", None, [["ram", 0x402000, 4]]]]}
    src = emit([call, jmp])
    assert "f_00402000(c);" in src
    assert "{ FN_LEAVE(); f_00402000(c); return; }" in src


def test_override_call_goes_through_dispatch():
    call = {"a": 0x401000, "n": 5, "m": "CALL", "f": 0x401000, "ops": [["CALL", None, [["ram", 0x402000, 4]]]]}
    assert "dispatch(c, 0x402000u);" in emit([call, RET], overrides=[0x402000])


def test_gap_inserts_fallthrough_jump():
    nop = {"a": 0x401000, "n": 1, "m": "NOP", "f": 0x401000, "ops": []}
    src = emit([nop, RET])                       # 0x401001 нет → переход наружу
    assert "dispatch(c, 0x401001u)" in src


def test_branchind_switch():
    bi = {"a": 0x401000, "n": 5, "m": "JMP", "f": 0x401000,
          "ops": [["BRANCHIND", None, [["register", 0, 4]]]], "flows": [0x401005, 0x403000]}
    src = emit([bi, RET])
    assert "switch (t_)" in src
    assert "case 0x401005u: goto L_00401005;" in src
    assert "case 0x403000u: { FN_LEAVE(); dispatch(c, 0x403000u); return; }" in src


def test_generation_error_becomes_fatal_stub():
    bad = {"a": 0x401000, "n": 1, "m": "BAD", "f": 0x401000, "ops": [["NOT_AN_OP", None, []]]}
    src = emit([bad])
    assert 'fatal(c, "not generated: 0x00401000' in src


def emit_r(insns, relocs):
    func = {"entry": 0x401000, "name": "t", "block": ".text", "ranges": [[0x401000, 0x401100]]}
    return FunctionEmitter(FakeModel((0x401000,)), RegFile(REGS), func, insns, set(), set(relocs)).emit()


def test_reloc_const_becomes_variable():
    ins = {"a": 0x401000, "n": 5, "m": "MOV", "f": 0x401000,
           "ops": [["COPY", ["register", 0, 4], [["const", 0x509c58, 4]]]]}
    src = emit_r([ins, RET], [0x509c58])
    assert "g_reloc_00509c58" in src
    assert "0x509c58u" not in src


def test_reloc_ram_address_becomes_variable():
    ins = {"a": 0x401000, "n": 5, "m": "MOV", "f": 0x401000,
           "ops": [["COPY", ["register", 0, 4], [["ram", 0x50a4f0, 4]]]]}
    src = emit_r([ins, RET], [0x50a4f0])
    assert "MEM32((uint32_t)g_reloc_0050a4f0)" in src


def test_non_reloc_const_unchanged():
    ins = {"a": 0x401000, "n": 5, "m": "MOV", "f": 0x401000,
           "ops": [["COPY", ["register", 0, 4], [["const", 0x509c5c, 4]]]]}
    assert "0x509c5cu" in emit_r([ins, RET], [0x509c58])


def test_generate_writes_relocs_c(tmp_path):
    from tools.recomp.emit import write_relocs
    write_relocs(str(tmp_path), {0x509c58, 0x50a4f0})
    text = (tmp_path / "relocs.c").read_text()
    assert "uint32_t g_reloc_00509c58 = 0x509c58u;" in text
    assert "uint32_t g_reloc_0050a4f0 = 0x50a4f0u;" in text