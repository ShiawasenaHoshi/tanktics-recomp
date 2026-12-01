from .regs import CTYPE, RegError


class GenError(Exception):
    pass


KNOWN_USEROPS = {"LOCK", "UNLOCK", "segment", "cpuid", "rdtsc"}

# Userops из выгрузки, для которых генерируется uo_* без утверждения семантики (см. отчёт).
EMITTED_USEROPS = KNOWN_USEROPS | {"out", "swi"}

SIGNED = {1: "int8_t", 2: "int16_t", 4: "int32_t", 8: "int64_t"}

BIN = {
    "INT_ADD": "+", "INT_SUB": "-", "INT_MULT": "*", "INT_AND": "&", "INT_OR": "|", "INT_XOR": "^",
}
CMP_U = {"INT_EQUAL": "==", "INT_NOTEQUAL": "!=", "INT_LESS": "<", "INT_LESSEQUAL": "<="}
CMP_S = {"INT_SLESS": "<", "INT_SLESSEQUAL": "<="}
BOOL = {"BOOL_AND": "&", "BOOL_OR": "|", "BOOL_XOR": "^"}
FBIN = {"FLOAT_ADD": "+", "FLOAT_SUB": "-", "FLOAT_MULT": "*", "FLOAT_DIV": "/"}
FCMP = {"FLOAT_EQUAL": "==", "FLOAT_NOTEQUAL": "!=", "FLOAT_LESS": "<", "FLOAT_LESSEQUAL": "<="}


class OpTranslator:
    def __init__(self, regfile, userops, ctx):
        self.rf = regfile
        self.userops = userops
        self.ctx = ctx

    # --- varnodes -------------------------------------------------------
    def ty(self, vn):
        t = CTYPE.get(vn[2])
        if t is None:
            raise GenError("размер varnode %d не поддерживается: %r" % (vn[2], vn))
        return t

    def ram_addr(self, off):
        if off in getattr(self.ctx, "relocs", ()):
            return "(uint32_t)g_reloc_%08x" % off
        return "(uint32_t)0x%xu" % off

    def rd(self, vn):
        space, off, size = vn
        if space == "const":
            if size == 10:
                raise GenError("константа размера 10")
            if size == 4 and off in getattr(self.ctx, "relocs", ()):
                return "(uint32_t)g_reloc_%08x" % off
            return "(%s)0x%xu" % (self.ty(vn), off & ((1 << (size * 8)) - 1))
        if space == "register":
            try:
                return self.rf.read(off, size)
            except RegError as e:
                raise GenError(str(e))
        if space == "unique":
            self.ctx.uses_unique(off, size)
            return "u%x_%d" % (off, size)
        if space == "ram":
            return self.load_expr(size, self.ram_addr(off))
        raise GenError("пространство %s" % space)

    def wr(self, vn, expr):
        space, off, size = vn
        if space == "register":
            try:
                return self.rf.write(off, size, expr)
            except RegError as e:
                raise GenError(str(e))
        if space == "unique":
            self.ctx.uses_unique(off, size)
            return "u%x_%d = (%s)(%s);" % (off, size, self.ty(vn), expr)
        if space == "ram":
            return self.store_stmt(size, self.ram_addr(off), expr)
        raise GenError("запись в пространство %s" % space)

    def load_expr(self, size, addr):
        if size == 10:
            return "f80_load(%s)" % addr
        if size not in (1, 2, 4, 8):
            raise GenError("LOAD размера %d" % size)
        return "MEM%d(%s)" % (size * 8, addr)

    def store_stmt(self, size, addr, val):
        if size == 10:
            return "f80_store(%s, %s);" % (addr, val)
        if size not in (1, 2, 4, 8):
            raise GenError("STORE размера %d" % size)
        return "WMEM%d(%s, %s);" % (size * 8, addr, val)

    def fval(self, vn):
        """Значение varnode как плавающее (double/float выражение)."""
        e = self.rd(vn)
        if vn[2] == 10:
            return e
        if vn[2] == 4:
            return "f32b(%s)" % e
        if vn[2] == 8:
            return "f64b(%s)" % e
        raise GenError("float размера %d" % vn[2])

    def fout(self, vn, expr):
        if vn[2] == 10:
            return self.wr(vn, expr)
        if vn[2] == 4:
            return self.wr(vn, "b32f((float)(%s))" % expr)
        if vn[2] == 8:
            return self.wr(vn, "b64f((double)(%s))" % expr)
        raise GenError("float-выход размера %d" % vn[2])

    def target(self, vn, idx):
        """Цель BRANCH/CBRANCH: относительная внутри инструкции или абсолютная."""
        if vn[0] == "const":
            rel = vn[1]
            if rel >= 1 << 63:
                rel -= 1 << 64
            return "goto %s;" % self.ctx.label(self.ctx.insn["a"], idx + rel)
        if vn[0] == "ram":
            return self.ctx.branch(vn[1])
        raise GenError("цель перехода %r" % (vn,))

    # --- ops -----------------------------------------------------------
    def translate(self, op, idx):
        name, out, ins = op
        t = self.ty(out) if out is not None and out[2] != 10 else None
        r = self.rd

        if name == "COPY":
            return [self.wr(out, r(ins[0]))]
        if name == "LOAD":
            return [self.wr(out, self.load_expr(out[2], r(ins[1])))]
        if name == "STORE":
            return [self.store_stmt(ins[2][2], r(ins[1]), r(ins[2]))]
        if name in BIN:
            a, b = r(ins[0]), r(ins[1])
            if out[2] in (1, 2):
                expr = "(%s)((uint32_t)(%s)%s %s (uint32_t)(%s)%s)" % (t, t, a, BIN[name], t, b)
            else:
                expr = "(%s)((%s)%s %s (%s)%s)" % (t, t, a, BIN[name], t, b)
            return [self.wr(out, expr)]
        if name in CMP_U:
            ti = self.ty(ins[0])
            return [self.wr(out, "(uint8_t)((%s)%s %s (%s)%s)" % (ti, r(ins[0]), CMP_U[name], ti, r(ins[1])))]
        if name in CMP_S:
            ts = SIGNED[ins[0][2]]
            return [self.wr(out, "(uint8_t)((%s)%s %s (%s)%s)" % (ts, r(ins[0]), CMP_S[name], ts, r(ins[1])))]
        if name == "INT_CARRY":
            ti = self.ty(ins[0])
            a, b = r(ins[0]), r(ins[1])
            return [self.wr(out, "(uint8_t)((%s)((%s)%s + (%s)%s) < (%s)%s)" % (ti, ti, a, ti, b, ti, a))]
        if name in ("INT_SCARRY", "INT_SBORROW"):
            n = ins[0][2] * 8
            return [self.wr(out, "op_%s%d(%s, %s)" % ("scarry" if name == "INT_SCARRY" else "sborrow", n, r(ins[0]), r(ins[1])))]
        if name in ("INT_LEFT", "INT_RIGHT", "INT_SRIGHT"):
            n = out[2] * 8
            fn = {"INT_LEFT": "shl", "INT_RIGHT": "shr", "INT_SRIGHT": "sar"}[name]
            return [self.wr(out, "op_%s%d(%s, (uint64_t)%s)" % (fn, n, r(ins[0]), r(ins[1])))]
        if name in ("INT_DIV", "INT_REM", "INT_SDIV", "INT_SREM"):
            n = out[2] * 8
            return [self.wr(out, "op_%s%d(c, %s, %s)" % (name[4:].lower(), n, r(ins[0]), r(ins[1])))]
        if name == "INT_ZEXT":
            return [self.wr(out, "(%s)%s" % (t, r(ins[0])))]
        if name == "INT_SEXT":
            return [self.wr(out, "(%s)(%s)(%s)%s" % (t, SIGNED[out[2]], SIGNED[ins[0][2]], r(ins[0])))]
        if name == "INT_2COMP":
            return [self.wr(out, "(%s)(0u - (%s)%s)" % (t, t, r(ins[0])))]
        if name == "INT_NEGATE":
            return [self.wr(out, "(%s)(~(%s)%s)" % (t, t, r(ins[0])))]
        if name == "BOOL_NEGATE":
            return [self.wr(out, "(uint8_t)(!%s)" % r(ins[0]))]
        if name in BOOL:
            return [self.wr(out, "(uint8_t)(%s %s %s)" % (r(ins[0]), BOOL[name], r(ins[1])))]
        if name == "PIECE":
            lo_bits = ins[1][2] * 8
            return [self.wr(out, "(%s)(((%s)%s << %d) | (%s)%s)" % (t, t, r(ins[0]), lo_bits, t, r(ins[1])))]
        if name == "SUBPIECE":
            if ins[0][2] == 10:
                raise GenError("SUBPIECE от float10")
            ti = self.ty(ins[0])
            return [self.wr(out, "(%s)((%s)%s >> %d)" % (t, ti, r(ins[0]), ins[1][1] * 8))]
        if name == "POPCOUNT":
            return [self.wr(out, "(%s)__builtin_popcountll((uint64_t)%s)" % (t, r(ins[0])))]
        if name == "LZCOUNT":
            return [self.wr(out, "op_lzcount(%s, %d)" % (r(ins[0]), ins[0][2] * 8))]
        # --- float ---
        if name in FBIN:
            return [self.fout(out, "(%s %s %s)" % (self.fval(ins[0]), FBIN[name], self.fval(ins[1])))]
        if name in FCMP:
            return [self.wr(out, "(uint8_t)(%s %s %s)" % (self.fval(ins[0]), FCMP[name], self.fval(ins[1])))]
        if name == "FLOAT_NAN":
            return [self.wr(out, "(uint8_t)isnan(%s)" % self.fval(ins[0]))]
        if name == "FLOAT_NEG":
            return [self.fout(out, "(-(%s))" % self.fval(ins[0]))]
        if name in ("FLOAT_ABS", "FLOAT_SQRT", "FLOAT_CEIL", "FLOAT_FLOOR"):
            fn = {"FLOAT_ABS": "fabs", "FLOAT_SQRT": "sqrt", "FLOAT_CEIL": "ceil", "FLOAT_FLOOR": "floor"}[name]
            return [self.fout(out, "%s(%s)" % (fn, self.fval(ins[0])))]
        if name in ("FLOAT_ROUND", "ROUND"):
            return [self.fout(out, "x87_round(c, %s)" % self.fval(ins[0]))]
        if name == "INT2FLOAT":
            return [self.fout(out, "(double)(%s)%s" % (SIGNED[ins[0][2]], r(ins[0])))]
        if name == "FLOAT2FLOAT":
            return [self.fout(out, "(double)%s" % self.fval(ins[0]))]
        if name == "TRUNC":
            return [self.wr(out, "(%s)ftrunc_i%d(%s)" % (t, out[2] * 8, self.fval(ins[0])))]
        # --- control flow ---
        if name == "BRANCH":
            return [self.target(ins[0], idx)]
        if name == "CBRANCH":
            return ["if (%s) { %s }" % (r(ins[1]), self.target(ins[0], idx))]
        if name == "CALL":
            if ins[0][0] != "ram":
                raise GenError("CALL не в ram")
            return [self.ctx.call(ins[0][1])]
        if name == "CALLIND":
            return ["dispatch(c, %s);" % r(ins[0])]
        if name == "RETURN":
            return ["RET_CHECK(c, %s, ra); return;" % r(ins[0])]
        if name == "BRANCHIND":
            return self.ctx.branchind(r(ins[0]))
        if name == "CALLOTHER":
            uname = self.userops[ins[0][1]]
            if uname not in EMITTED_USEROPS:
                raise GenError("неизвестный userop %s в 0x%x" % (uname, self.ctx.insn["a"]))
            args = ", ".join(["c"] + [r(v) for v in ins[1:]])
            call = "uo_%s(%s)" % (uname, args)
            return [self.wr(out, call) if out is not None else call + ";"]
        raise GenError("опкод %s не поддерживается (0x%x %s)" % (name, self.ctx.insn["a"], self.ctx.insn["m"]))