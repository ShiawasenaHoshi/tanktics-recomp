import re


class RegError(Exception):
    pass


CTYPE = {1: "uint8_t", 2: "uint16_t", 4: "uint32_t", 8: "uint64_t", 10: "double"}


def cname(name):
    return re.sub(r"[^A-Za-z0-9_]", "_", name)


class RegFile:
    def __init__(self, registers):
        bases = {}
        for r in registers:
            if r["name"] == r["base"]:
                bases[r["name"]] = (r["offset"], r["size"])
        # Базовые регистры в порядке смещения; при совпадении смещения — больший первым.
        self.bases = sorted(
            [(cname(n), off, sz, CTYPE.get(sz, "bytes")) for n, (off, sz) in bases.items()],
            key=lambda b: (b[1], -b[2]),
        )

    def _find(self, offset, size):
        for name, off, sz, ctype in self.bases:
            if off <= offset and offset + size <= off + sz:
                return name, off, sz, ctype
        raise RegError("нет регистра для offset=0x%x size=%d" % (offset, size))

    def read(self, offset, size):
        name, off, sz, ctype = self._find(offset, size)
        if ctype == "double":
            if offset == off and size == 10:
                return "c->%s" % name
            raise RegError("доступ к части x87-регистра %s: offset=0x%x size=%d" % (name, offset, size))
        if ctype == "bytes":
            raise RegError("доступ к регистру-массиву %s не поддерживается" % name)
        if offset == off and size == sz:
            return "c->%s" % name
        shift = (offset - off) * 8
        return "((%s)(c->%s >> %d))" % (CTYPE[size], name, shift)

    def write(self, offset, size, expr):
        name, off, sz, ctype = self._find(offset, size)
        if ctype == "double":
            if offset == off and size == 10:
                return "c->%s = (double)(%s);" % (name, expr)
            raise RegError("запись в часть x87-регистра %s" % name)
        if ctype == "bytes":
            raise RegError("запись в регистр-массив %s не поддерживается" % name)
        if offset == off and size == sz:
            return "c->%s = (%s)(%s);" % (name, ctype, expr)
        shift = (offset - off) * 8
        mask = ((1 << (size * 8)) - 1) << shift
        return "c->%s = (c->%s & ~(%s)0x%xu) | ((%s)(%s)(%s) << %d);" % (
            name, name, ctype, mask, ctype, CTYPE[size], expr, shift)

    def struct_header(self):
        lines = ["/* СГЕНЕРИРОВАНО python3 -m tools.recomp regs — из языка x86:LE:32 Ghidra, не из игры. */",
                 "#pragma once", "#include <stdint.h>", "", "typedef struct CPU {"]
        for name, off, sz, ctype in self.bases:
            if ctype == "bytes":
                lines.append("    uint8_t %s[%d]; /* 0x%x */" % (name, sz, off))
            else:
                lines.append("    %s %s; /* 0x%x */" % (ctype, name, off))
        lines += ["} CPU;", "",
                  "int cpu_set(CPU *c, const char *name, uint64_t v);",
                  "int cpu_get(CPU *c, const char *name, uint64_t *v);",
                  "int cpu_set_f(CPU *c, const char *name, double v);",
                  "int cpu_get_f(CPU *c, const char *name, double *v);", ""]
        return "\n".join(lines)

    def accessors_source(self):
        out = ["/* СГЕНЕРИРОВАНО python3 -m tools.recomp regs. */", "#include <string.h>", '#include "cpu_regs.h"', ""]
        for fn, is_f in (("cpu_set", False), ("cpu_get", False), ("cpu_set_f", True), ("cpu_get_f", True)):
            setter = fn.startswith("cpu_set")
            vt = "double" if is_f else "uint64_t"
            sig = "int %s(CPU *c, const char *name, %s %sv)" % (fn, vt, "" if setter else "*")
            out.append(sig + " {")
            for name, off, sz, ctype in self.bases:
                if ctype == "bytes" or (ctype == "double") != is_f:
                    continue
                if setter:
                    out.append('    if (!strcmp(name, "%s")) { c->%s = (%s)v; return 0; }' % (name, name, ctype))
                else:
                    out.append('    if (!strcmp(name, "%s")) { *v = (%s)c->%s; return 0; }' % (name, vt, name))
            out += ["    return -1;", "}", ""]
        return "\n".join(out)