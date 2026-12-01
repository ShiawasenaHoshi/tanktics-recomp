import json
import os


class Model:
    """Выгрузка Ghidra: функции, инструкции, регистры, userops."""

    def __init__(self, pcode_dir):
        self.dir = pcode_dir
        self.functions = json.load(open(os.path.join(pcode_dir, "functions.json")))
        self.registers = json.load(open(os.path.join(pcode_dir, "registers.json")))
        self.userops = json.load(open(os.path.join(pcode_dir, "userops.json")))
        self.entries = {f["entry"] for f in self.functions}
        self._insns = None

    def insns_by_function(self):
        """dict entry -> list of insn dicts, отсортировано по адресу."""
        if self._insns is None:
            res = {}
            with open(os.path.join(self.dir, "insns.jsonl")) as f:
                for line in f:
                    ins = json.loads(line)
                    res.setdefault(ins["f"], []).append(ins)
            for v in res.values():
                v.sort(key=lambda i: i["a"])
            self._insns = res
        return self._insns