import json
import os


def load(pcode_dir, name):
    return json.load(open(os.path.join(pcode_dir, name)))


def test_functions_include_code_pointer_targets(pcode_dir):
    entries = {f["entry"] for f in load(pcode_dir, "functions.json")}
    assert 0x44ac70 in entries          # точка входа CRT
    assert 0x45a030 in entries          # WndProc, только через immediate
    assert 0x45c270 in entries          # колбэк EnumDisplayModes
    assert len(entries) > 2900


def test_registers_layout(pcode_dir):
    regs = {r["name"]: r for r in load(pcode_dir, "registers.json")}
    assert regs["FS_OFFSET"]["offset"] == 0x110 and regs["FS_OFFSET"]["size"] == 4
    assert regs["AH"]["offset"] == 1 and regs["AH"]["base"] == "EAX"
    assert regs["ST0"]["offset"] == 0x1100 and regs["ST0"]["size"] == 10


def test_insn_records_have_pcode(pcode_dir):
    with open(os.path.join(pcode_dir, "insns.jsonl")) as f:
        first = json.loads(f.readline())
    assert set(first) >= {"a", "n", "m", "f", "ops"}
    assert all(len(op) == 3 for op in first["ops"])


def test_userops_named(pcode_dir):
    names = load(pcode_dir, "userops.json")
    assert "LOCK" in names and "segment" in names


def test_pcode_code_pointer_thunk(pcode_dir):
    entries = {f["entry"] for f in load(pcode_dir, "functions.json")}
    assert 0x477680 in entries  # RET-thunk referenced only via p-code immediate at 0x49232b


def test_c3dinit_switch_jump_table(pcode_dir):
    by_addr = {}
    with open(os.path.join(pcode_dir, "insns.jsonl")) as f:
        for line in f:
            j = json.loads(line)
            by_addr[j["a"]] = j
    assert by_addr[0x46E8C9]["f"] == 0x46E860
    flows = by_addr[0x46E8C2].get("flows") or []
    assert 0x46E8C9 in flows
    assert len(flows) > 1


def test_no_function_starts_inside_known_bodies(pcode_dir):
    funcs = load(pcode_dir, "functions.json")
    starts = sorted(f["entry"] for f in funcs)
    for f in funcs:
        for s, e in f["ranges"]:
            inner = [x for x in starts if s < x < e]
            assert not inner, "0x%x contains entries %s" % (f["entry"], [hex(x) for x in inner[:5]])