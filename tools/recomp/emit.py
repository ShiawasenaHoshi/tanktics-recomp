import os
import re

from .model import Model
from .ops import GenError, OpTranslator
from .regs import CTYPE, RegFile


class FunctionEmitter:
    def __init__(self, model, regfile, func, insns, overrides, relocs=frozenset()):
        self.model = model
        self.rf = regfile
        self.func = func
        self.insns = insns
        self.overrides = overrides
        self.relocs = relocs
        self.addrs = {i["a"] for i in insns}
        self.uniques = set()
        self.insn = None

    # --- контекст для OpTranslator ---
    def label(self, addr, idx=None):
        return "L_%08x" % addr if idx is None else "L_%08x_%d" % (addr, idx)

    def uses_unique(self, off, size):
        self.uniques.add((off, size))

    def branch(self, t):
        if t in self.addrs:
            return "goto L_%08x;" % t
        if t in self.model.entries and t not in self.overrides:
            return "{ FN_LEAVE(); f_%08x(c); return; }" % t
        return "{ FN_LEAVE(); dispatch(c, 0x%xu); return; }" % t

    def call(self, t):
        if t in self.model.entries and t not in self.overrides:
            return "f_%08x(c);" % t
        return "dispatch(c, 0x%xu);" % t

    def branchind(self, expr):
        flows = self.insn.get("flows") or []
        if not flows:
            return ["{ FN_LEAVE(); dispatch(c, %s); return; }" % expr]
        lines = ["{ uint32_t t_ = %s; switch (t_) {" % expr]
        for t in sorted(set(flows)):
            lines.append("  case 0x%xu: %s" % (t, self.branch(t)))
        lines.append("  default: FN_LEAVE(); dispatch(c, t_); return; } }")
        return lines

    # --- генерация ---
    def body(self):
        tr = OpTranslator(self.rf, self.model.userops, self)
        out = []
        for k, ins in enumerate(self.insns):
            self.insn = ins
            out.append("L_%08x: /* %s */" % (ins["a"], ins["m"]))
            for idx, op in enumerate(ins["ops"]):
                out.append("L_%08x_%d:" % (ins["a"], idx))
                for line in tr.translate(op, idx):
                    out.append("  " + _fix_return(line))
            out.append("L_%08x_%d: ;" % (ins["a"], len(ins["ops"])))
            nxt = self.insns[k + 1]["a"] if k + 1 < len(self.insns) else None
            fall = ins["a"] + ins["n"]
            if nxt != fall:
                out.append("  " + self.branch(fall))
        return out

    def emit(self):
        e = self.func["entry"]
        head = ["void f_%08x(CPU *c) {" % e, "  uint32_t ra = MEM32(c->ESP);", "  FN_ENTER(0x%xu);" % e]
        try:
            body = self.body()
        except GenError as err:
            self.error = str(err)
            msg = re.sub(r'["\\]', "'", str(err))
            return "void f_%08x(CPU *c) { fatal(c, \"not generated: 0x%08x: %s\"); }\n" % (e, e, msg)
        decls = []
        for off, size in sorted(self.uniques):
            decls.append("  %s u%x_%d = 0;" % (CTYPE[size], off, size))
        tail = ['  fatal(c, "fell off end of 0x%08x");' % e, "}", ""]
        return "\n".join(head + decls + body + tail)


def _fix_return(line):
    return line.replace("ra); return;", "ra); FN_LEAVE(); return;")


def module_name(func):
    blk = func["block"]
    if blk == ".text":
        return "text_%02d" % ((func["entry"] - 0x406000) // 0x10000)
    return re.sub(r"[^A-Za-z0-9_]", "_", blk).strip("_") or "misc"


def write_if_changed(path, text):
    if os.path.exists(path) and open(path).read() == text:
        return False
    open(path, "w").write(text)
    return True


def write_relocs(out_dir, relocs):
    lines = ['#include <stdint.h>']
    lines += ["uint32_t g_reloc_%08x = 0x%xu;" % (a, a) for a in sorted(relocs)]
    return write_if_changed(os.path.join(out_dir, "relocs.c"), "\n".join(lines) + "\n")


def generate(pcode_dir, out_dir, extra):
    overrides = set()
    if "--overrides" in extra:
        path = extra[extra.index("--overrides") + 1]
        overrides = {int(l.split()[0], 16) for l in open(path) if l.strip() and not l.startswith("#")}
    relocs = set()
    if "--relocs" in extra:
        path = extra[extra.index("--relocs") + 1]
        relocs = {int(l.split()[0], 16) for l in open(path) if l.strip() and not l.startswith("#")}
    model = Model(pcode_dir)
    rf = RegFile(model.registers)
    by_func = model.insns_by_function()
    os.makedirs(out_dir, exist_ok=True)
    modules, errors = {}, []
    for func in model.functions:
        insns = by_func.get(func["entry"], [])
        fe = FunctionEmitter(model, rf, func, insns, overrides, relocs)
        src = fe.emit()
        if getattr(fe, "error", None):
            errors.append("0x%08x %s: %s" % (func["entry"], func["name"], fe.error))
        modules.setdefault(module_name(func), []).append(src)
    changed = 0
    for mod, srcs in modules.items():
        text = '#include "recomp.h"\n#include "funcs.h"\n\n' + "\n".join(srcs)
        changed += write_if_changed(os.path.join(out_dir, mod + ".c"), text)
    entries = sorted(model.entries)
    protos = "".join("void f_%08x(CPU *c);\n" % e for e in entries)
    reloc_decls = "".join("extern uint32_t g_reloc_%08x;\n" % a for a in sorted(relocs))
    write_if_changed(os.path.join(out_dir, "funcs.h"), '#pragma once\n#include "recomp.h"\n' + protos + reloc_decls)
    write_relocs(out_dir, relocs)
    table = ['#include "funcs.h"', "const GuestFn g_guest_fns[] = {"]
    table += ["  {0x%xu, f_%08x}," % (e, e) for e in entries]
    table += ["};", "const unsigned g_guest_fn_count = %d;" % len(entries), ""]
    write_if_changed(os.path.join(out_dir, "dispatch_table.c"), "\n".join(table))
    report = ["functions: %d" % len(entries), "modules: %d" % len(modules), "errors: %d" % len(errors)] + errors
    open(os.path.join(out_dir, "report.txt"), "w").write("\n".join(report) + "\n")
    print("gen: %d functions, %d modules (%d changed), %d errors" % (len(entries), len(modules), changed, len(errors)))


def generate_snippets(pcode_dir, list_file, out_c):
    model = Model(pcode_dir)
    rf = RegFile(model.registers)
    insns = {}
    for lst in model.insns_by_function().values():
        for i in lst:
            insns[i["a"]] = i
    parts = ['#include "recomp.h"', "#include <stdio.h>",
             "void dispatch(CPU *c, uint32_t a) { (void)c; fprintf(stderr, \"snippet dispatch 0x%x\\n\", a); }", ""]
    for line in open(list_file):
        if not line.strip():
            continue
        start, end, name = line.split()
        start, end = int(start, 16), int(end, 16)
        chunk, a = [], start
        while a < end:
            chunk.append(insns[a])
            a += insns[a]["n"]
        func = {"entry": start, "name": name, "block": "snip", "ranges": [[start, end]]}
        fe = FunctionEmitter(model, rf, func, chunk, set())
        fe.model = _SnippetModel(model)          # переходы наружу не уходят в настоящие функции
        src = fe.emit()
        src = src.replace("void f_%08x(CPU *c)" % start, "void snip_%s(CPU *c)" % name)
        src = src.replace("{ FN_LEAVE(); dispatch(c, 0x%xu); return; }" % end, "{ FN_LEAVE(); return; }")
        parts.append(src)
    open(out_c, "w").write("\n".join(parts))


class _SnippetModel:
    def __init__(self, model):
        self.entries = set()
        self.userops = model.userops