import os
import sys

from .model import Model
from .regs import RegFile


def cmd_regs(pcode_dir, out_dir):
    rf = RegFile(Model(pcode_dir).registers)
    open(os.path.join(out_dir, "cpu_regs.h"), "w").write(rf.struct_header())
    open(os.path.join(out_dir, "cpu_regs.c"), "w").write(rf.accessors_source())
    print("regs: %d base registers" % len(rf.bases))


def main(argv):
    if len(argv) >= 3 and argv[0] == "regs":
        cmd_regs(argv[1], argv[2])
    elif len(argv) >= 3 and argv[0] == "gen":
        from .emit import generate
        generate(argv[1], argv[2], argv[3:])
    elif len(argv) >= 4 and argv[0] == "snippet":
        from .emit import generate_snippets
        generate_snippets(argv[1], argv[2], argv[3])
    else:
        print("usage: python3 -m tools.recomp regs PCODE OUT | gen PCODE OUT [--overrides FILE] [--relocs FILE] | snippet PCODE LIST OUT")
        return 2
    return 0


sys.exit(main(sys.argv[1:]))