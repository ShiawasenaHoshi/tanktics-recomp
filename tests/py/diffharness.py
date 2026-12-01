import ctypes
import json
import os
import random
import subprocess

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL
from unicorn import x86_const as X

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GPR = ["EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"]
FLAGS = {"CF": 0, "PF": 2, "ZF": 6, "SF": 7, "DF": 10, "OF": 11}   # AF не сравнивается
SCRATCH = 0x10000000
SKIP_MNEMONICS = {"CALL", "RET", "JMP", "INT", "INT3", "HLT", "IRET", "CPUID", "RDTSC", "IN", "OUT",
                  "MOVD", "MOVQ", "EMMS"}


def skip_mnemonic(m):
    base = m.split(".")[0]
    if base in SKIP_MNEMONICS or base.startswith("J") or base.startswith("LOOP") or base.startswith("REP"):
        return True
    if base.startswith("P") and base not in ("PUSH", "PUSHF", "PUSHFD", "POP", "POPF", "POPFD"):
        return True
    return False


def pick_insns(pcode_dir, per_mnemonic=3):
    picked, seen = [], {}
    for line in open(os.path.join(pcode_dir, "insns.jsonl")):
        ins = json.loads(line)
        m = ins["m"].split(".")[0]
        if skip_mnemonic(ins["m"]):
            continue
        if any(op[0] in ("BRANCH", "CBRANCH", "BRANCHIND", "CALL", "CALLIND", "RETURN", "CALLOTHER") for op in ins["ops"]):
            continue
        if any(v and v[0] == "register" and v[1] in (0x110, 0x114) for op in ins["ops"] for v in [op[1]] + op[2]):
            continue                                     # fs:/gs: — у Unicorn другая база сегмента
        if seen.get(m, 0) >= per_mnemonic:
            continue
        seen[m] = seen.get(m, 0) + 1
        picked.append(ins)
    return picked


def build_lib(pcode_dir, insns, exe_path):
    out = os.path.join(ROOT, "build", "snip")
    os.makedirs(out, exist_ok=True)
    lst = os.path.join(out, "list.txt")
    with open(lst, "w") as f:
        for ins in insns:
            f.write("%x %x i%x\n" % (ins["a"], ins["a"] + ins["n"], ins["a"]))
    csrc = os.path.join(out, "snippets.c")
    subprocess.check_call(["python3", "-m", "tools.recomp", "snippet", pcode_dir, lst, csrc], cwd=ROOT)
    lib = os.path.join(out, "libsnip.dylib")
    rt = [os.path.join(ROOT, "runtime", n) for n in ("mem.c", "x87.c", "userops.c", "cpu_regs.c")]
    subprocess.check_call(["clang", "-std=c11", "-O0", "-w", "-shared", "-fPIC",
                           "-I", os.path.join(ROOT, "runtime"), "-I", os.path.join(ROOT, "win32"),
                           "-o", lib, csrc, os.path.join(ROOT, "tests", "c", "snippet_shim.c")] + rt)
    so = ctypes.CDLL(lib)
    so.snip_mem_init.restype = ctypes.c_int
    so.snip_mem_base.restype = ctypes.POINTER(ctypes.c_uint8)
    so.snip_cpu_new.restype = ctypes.c_void_p
    so.cpu_set.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint64]
    so.cpu_get.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint64)]
    assert so.snip_mem_init() == 0
    image = open(exe_path, "rb").read()
    return so, image


def load_image(write, image):
    """Секции PE в память по виртуальным адресам (без pefile — разбор заголовка вручную)."""
    import struct
    pe = struct.unpack_from("<I", image, 0x3c)[0]
    nsec = struct.unpack_from("<H", image, pe + 6)[0]
    opt = struct.unpack_from("<H", image, pe + 20)[0]
    sec = pe + 24 + opt
    for i in range(nsec):
        vsize, va, rsize, rptr = struct.unpack_from("<IIII", image, sec + i * 40 + 8)
        write(0x400000 + va, image[rptr:rptr + min(rsize, vsize)])


def random_state(rng, pointers):
    regs = {}
    for r in GPR:
        regs[r] = SCRATCH + 0x80000 + rng.randrange(-0x1000, 0x1000) if pointers else rng.getrandbits(32)
    regs["ESP"] = SCRATCH + 0x90000
    for f in FLAGS:
        regs[f] = rng.getrandbits(1)
    regs["DF"] = 0
    return regs


BIT_TEST = {"BTS", "BTR", "BTC", "BT"}


def tune_mem_insns(mnemonic, regs, pointers):
    """Некоторые mem-инструкции используют GPR и как индекс бита, а не только как указатель."""
    base = mnemonic.split(".")[0]
    if pointers and base in BIT_TEST:
        regs["EAX"] = 0x25


def tune_div_regs(mnemonic, regs):
    """DIV/IDIV дают #DE при нулевом делителе или переполнении частного — фиксируем безопасные операнды.
    IDIV с MIN_INT/-1 тоже #DE (в C это UB); такие операнды в дифф не гоняем."""
    base = mnemonic.split(".")[0]
    if base not in ("DIV", "IDIV"):
        return
    regs["EAX"] = 0x1000
    regs["EDX"] = 0
    for r in ("ECX", "EBX", "EBP", "ESI", "EDI"):
        v = regs.get(r, 0)
        if v in (0, 0xFFFFFFFF):
            regs[r] = 0x101
        elif base == "IDIV" and v & 0x80000000:
            regs[r] = (v & 0x7FFFFFFF) or 0x101


def run_unicorn(ins, regs, image, scratch):
    mu = Uc(UC_ARCH_X86, UC_MODE_32)
    mu.mem_map(0x400000, 0x300000, UC_PROT_ALL)
    mu.mem_map(SCRATCH, 0x100000, UC_PROT_ALL)
    load_image(mu.mem_write, image)
    mu.mem_write(SCRATCH, scratch)
    for r in GPR:
        mu.reg_write(getattr(X, "UC_X86_REG_" + r), regs[r])
    efl = 0x2
    for f, bit in FLAGS.items():
        efl |= regs[f] << bit
    mu.reg_write(X.UC_X86_REG_EFLAGS, efl)
    mu.emu_start(ins["a"], ins["a"] + ins["n"])
    out = {r: mu.reg_read(getattr(X, "UC_X86_REG_" + r)) for r in GPR}
    efl = mu.reg_read(X.UC_X86_REG_EFLAGS)
    for f, bit in FLAGS.items():
        out[f] = (efl >> bit) & 1
    out["mem"] = bytes(mu.mem_read(SCRATCH, 0x100000))
    return out


def run_ours(so, ins, regs, image, scratch, base_view):
    cpu = so.snip_cpu_new()
    load_image(lambda a, b: ctypes.memmove(ctypes.addressof(base_view.contents) + a, b, len(b)), image)
    ctypes.memmove(ctypes.addressof(base_view.contents) + SCRATCH, scratch, len(scratch))
    for name, v in regs.items():
        assert so.cpu_set(cpu, name.encode(), v) == 0, name
    getattr(so, "snip_i%x" % ins["a"])(ctypes.c_void_p(cpu))
    out = {}
    for name in list(GPR) + list(FLAGS):
        v = ctypes.c_uint64()
        so.cpu_get(cpu, name.encode(), ctypes.byref(v))
        out[name] = v.value
    out["mem"] = ctypes.string_at(ctypes.addressof(base_view.contents) + SCRATCH, 0x100000)
    return out


def flags_defined(mnemonic):
    """Флаги, которые инструкция оставляет неопределёнными по документации Intel, не сравниваются."""
    undefined = {
        "MUL": {"SF", "ZF", "PF"}, "IMUL": {"SF", "ZF", "PF"},
        "DIV": set(FLAGS), "IDIV": set(FLAGS),
        "SHL": {"OF"}, "SHR": {"OF"}, "SAR": {"OF"}, "ROL": {"OF"}, "ROR": {"OF"},
        "RCL": {"OF"}, "RCR": {"OF"}, "SHLD": {"OF"}, "SHRD": {"OF"},
        "AND": set(), "BSF": {"CF", "OF", "SF", "PF"}, "BSR": {"CF", "OF", "SF", "PF"},
    }
    return [f for f in FLAGS if f not in undefined.get(mnemonic.split(".")[0], set())]