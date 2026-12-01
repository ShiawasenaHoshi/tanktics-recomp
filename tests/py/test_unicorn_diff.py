import ctypes
import os
import random

import pytest

from diffharness import (GPR, ROOT, SCRATCH, build_lib, flags_defined, pick_insns, random_state, run_ours, run_unicorn, tune_div_regs, tune_mem_insns)


def _dir_or_skip(path, marker):
    if not os.path.exists(os.path.join(path, marker)):
        pytest.skip("нет данных игры: %s" % path)
    return path


@pytest.fixture(scope="module")
def setup():
    pcode = _dir_or_skip(os.path.join(ROOT, "re", "pcode"), "functions.json")
    game = _dir_or_skip(os.environ.get("TANKTICS_GAME_DIR", os.path.join(ROOT, "original", "game")), "tankEngl.exe")
    insns = pick_insns(pcode)
    so, image = build_lib(pcode, insns, os.path.join(game, "tankEngl.exe"))
    return insns, so, image, so.snip_mem_base()


def compare(ins, so, image, base, seed, pointers):
    rng = random.Random(seed)
    regs = random_state(rng, pointers)
    tune_div_regs(ins["m"], regs)
    tune_mem_insns(ins["m"], regs, pointers)
    scratch = rng.randbytes(0x100000) if seed % 4 == 0 else bytes(0x100000)
    ref = run_unicorn(ins, regs, image, scratch)
    ours = run_ours(so, ins, regs, image, scratch, base)
    diffs = []
    for r in GPR:
        if ref[r] != ours[r]:
            diffs.append("%s: ours=%08x ref=%08x" % (r, ours[r], ref[r]))
    for f in flags_defined(ins["m"]):
        if ref[f] != ours[f]:
            diffs.append("%s: ours=%d ref=%d" % (f, ours[f], ref[f]))
    if ref["mem"] != ours["mem"]:
        i = next(k for k in range(len(ref["mem"])) if ref["mem"][k] != ours["mem"][k])
        diffs.append("mem @%08x: ours=%02x ref=%02x" % (SCRATCH + i, ours["mem"][i], ref["mem"][i]))
    return diffs


def test_single_instructions_match_unicorn(setup):
    insns, so, image, base = setup
    failures = []
    for ins in insns:
        has_mem = any(op[0] in ("LOAD", "STORE") for op in ins["ops"])
        for seed in range(4):
            for pointers in ([True] if has_mem else [True, False]):
                d = compare(ins, so, image, base, seed * 7 + ins["a"], pointers)
                if d:
                    failures.append("0x%x %s seed=%d: %s" % (ins["a"], ins["m"], seed, "; ".join(d)))
                    break
    assert not failures, "\n".join(failures[:40]) + "\n(всего %d)" % len(failures)


FTOL = 0x448a80


def test_ftol_truncates(setup, pcode_dir):
    """__ftol ставит RC=chop и делает FISTP: результат — отсечение, а не округление."""
    import json
    insns = []
    for line in open(os.path.join(pcode_dir, "insns.jsonl")):
        i = json.loads(line)
        if i["f"] == FTOL:
            insns.append(i)
    assert insns, "__ftol не найдена в выгрузке"
    _, so, image, base = setup
    # Проверка на нашей стороне: собрать всю функцию как фрагмент до RET и выполнить с ST0 = 2.75 и -2.75.
    # Ожидание: EAX = 2 и 0xfffffffe (-2).
    last = max(i["a"] for i in insns)
    lst = os.path.join(os.path.dirname(__file__), "..", "..", "build", "snip", "ftol.txt")
    open(lst, "w").write("%x %x ftol\n" % (FTOL, last))
    import subprocess
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    csrc = os.path.join(root, "build", "snip", "ftol.c")
    subprocess.check_call(["python3", "-m", "tools.recomp", "snippet", pcode_dir, lst, csrc], cwd=root)
    lib = os.path.join(root, "build", "snip", "libftol.dylib")
    rt = [os.path.join(root, "runtime", n) for n in ("mem.c", "x87.c", "userops.c", "cpu_regs.c")]
    subprocess.check_call(["clang", "-std=c11", "-O0", "-w", "-shared", "-fPIC",
                           "-I", os.path.join(root, "runtime"), "-I", os.path.join(root, "win32"),
                           "-o", lib, csrc, os.path.join(root, "tests", "c", "snippet_shim.c")] + rt)
    f = ctypes.CDLL(lib)
    f.snip_mem_init()
    f.snip_cpu_new.restype = ctypes.c_void_p
    f.cpu_set.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint64]
    f.cpu_set_f.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_double]
    f.cpu_get.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint64)]
    for val, expected in ((2.75, 2), (-2.75, 0xfffffffe), (0.5, 0)):
        cpu = f.snip_cpu_new()
        f.cpu_set(cpu, b"ESP", 0x001ff000)
        f.cpu_set(cpu, b"EBP", 0x001ff100)
        f.cpu_set(cpu, b"FPUControlWord", 0x027f)            # RC=near, как при старте CRT
        f.cpu_set_f(cpu, b"ST0", val)
        f.snip_ftol(ctypes.c_void_p(cpu))
        eax = ctypes.c_uint64()
        f.cpu_get(cpu, b"EAX", ctypes.byref(eax))
        assert eax.value == expected, (val, hex(eax.value))