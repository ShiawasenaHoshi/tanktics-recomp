// Выгрузка raw P-code для рекомпилятора Tanktics.
// Аргумент скрипта: абсолютный путь выходной папки; необязательный второй — файл missing_entries.txt.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.lang.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.pcode.*;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.program.model.scalar.Scalar;
import ghidra.program.model.symbol.RefType;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ExportPcode extends GhidraScript {
    private boolean isCodeStart(Address a) {
        MemoryBlock b = currentProgram.getMemory().getBlock(a);
        return b != null && b.isExecute() && getInstructionAt(a) != null;
    }

    private void tryCreate(long off, Set<Long> created, Set<Long> failed) throws Exception {
        Address a = toAddr(off);
        MemoryBlock b = currentProgram.getMemory().getBlock(a);
        if (b == null || !b.isExecute()) return;
        if (getFunctionAt(a) != null) return;
        if (getFunctionContaining(a) != null) return;
        if (getInstructionAt(a) == null) disassemble(a);
        if (getInstructionAt(a) == null) { failed.add(off); return; }
        Function f = createFunction(a, null);
        if (f == null) failed.add(off); else created.add(off);
    }

    private String vn(Varnode v) {
        if (v == null) return "null";
        String sp = v.getAddress().getAddressSpace().getName();
        if (v.isConstant()) sp = "const";
        else if (v.isRegister()) sp = "register";
        else if (v.isUnique()) sp = "unique";
        else if (v.getAddress().isMemoryAddress()) sp = "ram";
        return "[\"" + sp + "\"," + Long.toUnsignedString(v.getOffset()) + "," + v.getSize() + "]";
    }

    private static String esc(String s) {
        return s.replace("\\", "\\\\").replace("\"", "\\\"");
    }

    private boolean hasScale4(PcodeOp[] ops) {
        for (PcodeOp op : ops) {
            if (op.getOpcode() == PcodeOp.INT_MULT) {
                Varnode c = op.getInput(1);
                if (c != null && c.isConstant() && c.getOffset() == 4) return true;
            }
            if (op.getOpcode() == PcodeOp.INT_LEFT) {
                Varnode c = op.getInput(1);
                if (c != null && c.isConstant() && c.getOffset() == 2) return true;
            }
        }
        return false;
    }

    private Long jumpTableBase(PcodeOp[] ops) {
        if (!hasScale4(ops)) return null;
        for (PcodeOp op : ops) {
            if (op.getOpcode() != PcodeOp.INT_ADD) continue;
            for (int i = 0; i < op.getNumInputs(); i++) {
                Varnode in = op.getInput(i);
                if (in == null || !in.isConstant()) continue;
                long v = in.getOffset();
                Address a = toAddr(v);
                MemoryBlock b = currentProgram.getMemory().getBlock(a);
                if (b != null && b.isInitialized()) return v;
            }
        }
        return null;
    }

    private int recoverJumpTables() throws Exception {
        Memory mem = currentProgram.getMemory();
        int tables = 0, targets = 0;
        for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
            PcodeOp[] ops = ins.getPcode();
            if (ops.length == 0 || ops[ops.length - 1].getOpcode() != PcodeOp.BRANCHIND) continue;
            Long tableBase = jumpTableBase(ops);
            if (tableBase == null) continue;
            Address baseAddr = toAddr(tableBase);
            MemoryBlock dataBlk = mem.getBlock(baseAddr);
            if (dataBlk == null || !dataBlk.isInitialized()) continue;
            Function func = getFunctionContaining(ins.getAddress());
            if (func == null) continue;
            long entry = func.getEntryPoint().getOffset();
            long hi = func.getBody().getMaxAddress().getOffset() + 1 + 0x4000L;
            long lo = entry - 0x1000L;
            MemoryBlock codeBlk = mem.getBlock(func.getEntryPoint());
            ArrayList<Address> dests = new ArrayList<>();
            Address ta = baseAddr;
            for (int i = 0; i < 512; i++) {
                if (!dataBlk.contains(ta)) break;
                long v = Integer.toUnsignedLong(mem.getInt(ta));
                Address dest = toAddr(v);
                MemoryBlock cb = mem.getBlock(dest);
                if (cb == null || !cb.isExecute() || codeBlk == null || !cb.equals(codeBlk)) break;
                if (v < lo || v >= hi) break;
                if (getInstructionAt(dest) == null) disassemble(dest);
                if (getInstructionAt(dest) == null) break;
                dests.add(dest);
                ta = ta.add(4);
            }
            if (dests.size() <= 1) continue;
            for (Address d : dests) {
                ins.addMnemonicReference(d, RefType.COMPUTED_JUMP, SourceType.ANALYSIS);
            }
            CreateFunctionCmd.fixupFunctionBody(currentProgram, func, monitor);
            tables++;
            targets += dests.size();
        }
        println("ExportPcode: recovered " + tables + " jump tables, " + targets + " targets");
        return tables;
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        Path out = Paths.get(args[0]);
        Files.createDirectories(out);
        Set<Long> created = new TreeSet<>(), failed = new TreeSet<>();

        recoverJumpTables();

        // 0. Неопосредственные указатели на код в STORE/COPY (MOV imm32 → mem и т.п.).
        for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
            for (PcodeOp op : ins.getPcode()) {
                int opc = op.getOpcode();
                if (opc != PcodeOp.COPY && opc != PcodeOp.STORE) continue;
                Varnode vout = op.getOutput();
                if (vout == null || !vout.getAddress().isMemoryAddress()) continue;
                for (int j = 0; j < op.getNumInputs(); j++) {
                    Varnode in = op.getInput(j);
                    if (in == null || !in.isConstant()) continue;
                    long v = in.getOffset();
                    if (in.getSize() <= 4) v = Integer.toUnsignedLong((int) v);
                    if (v < 0x401000L || v >= 0x4c0000L) continue;
                    Address a = toAddr(v);
                    MemoryBlock b = currentProgram.getMemory().getBlock(a);
                    if (b != null && b.isExecute()) tryCreate(v, created, failed);
                }
            }
        }

        // 1. Указатели в код из непосредственных операндов инструкций.
        for (Instruction ins : currentProgram.getListing().getInstructions(true)) {
            for (int i = 0; i < ins.getNumOperands(); i++) {
                for (Object o : ins.getOpObjects(i)) {
                    if (o instanceof Scalar) {
                        long v = ((Scalar) o).getUnsignedValue();
                        if (v >= 0x401000L && v < 0x4c0000L && isCodeStart(toAddr(v))) tryCreate(v, created, failed);
                    }
                }
            }
        }
        // 2. Указатели в код из инициализированных неисполняемых секций.
        for (MemoryBlock b : currentProgram.getMemory().getBlocks()) {
            if (b.isExecute() || !b.isInitialized()) continue;
            for (Address a = b.getStart(); a.compareTo(b.getEnd().subtract(3)) <= 0; a = a.add(4)) {
                long v = Integer.toUnsignedLong(currentProgram.getMemory().getInt(a));
                if (v >= 0x401000L && v < 0x4c0000L && isCodeStart(toAddr(v))) tryCreate(v, created, failed);
            }
        }
        // 3. Адреса из missing_entries.txt.
        if (args.length > 1 && Files.exists(Paths.get(args[1]))) {
            for (String line : Files.readAllLines(Paths.get(args[1]))) {
                line = line.trim();
                if (!line.isEmpty()) tryCreate(Long.parseLong(line.replace("0x", ""), 16), created, failed);
            }
        }
        analyzeChanges(currentProgram);

        // registers.json
        try (PrintWriter w = new PrintWriter(out.resolve("registers.json").toFile(), "UTF-8")) {
            w.print("[");
            boolean first = true;
            for (Register r : currentProgram.getLanguage().getRegisters()) {
                if (!r.getAddress().isRegisterAddress() || r.isProcessorContext()) continue;
                w.print((first ? "" : ",") + "{\"name\":\"" + esc(r.getName()) + "\",\"offset\":" + r.getOffset()
                        + ",\"size\":" + r.getMinimumByteSize() + ",\"base\":\"" + esc(r.getBaseRegister().getName()) + "\"}");
                first = false;
            }
            w.println("]");
        }
        // userops.json
        Language lang = currentProgram.getLanguage();
        try (PrintWriter w = new PrintWriter(out.resolve("userops.json").toFile(), "UTF-8")) {
            w.print("[");
            for (int i = 0; i < lang.getNumberOfUserDefinedOpNames(); i++)
                w.print((i == 0 ? "" : ",") + "\"" + esc(lang.getUserDefinedOpName(i)) + "\"");
            w.println("]");
        }
        // functions.json + insns.jsonl
        try (PrintWriter fw = new PrintWriter(out.resolve("functions.json").toFile(), "UTF-8");
             PrintWriter iw = new PrintWriter(new BufferedWriter(new FileWriter(out.resolve("insns.jsonl").toFile())))) {
            fw.print("[");
            boolean first = true;
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                if (f.isExternal() || f.isThunk() && f.getBody().getNumAddresses() == 0) continue;
                long entry = f.getEntryPoint().getOffset();
                MemoryBlock blk = currentProgram.getMemory().getBlock(f.getEntryPoint());
                StringBuilder rs = new StringBuilder();
                for (AddressRange r : f.getBody()) {
                    if (rs.length() > 0) rs.append(",");
                    rs.append("[").append(r.getMinAddress().getOffset()).append(",").append(r.getMaxAddress().getOffset() + 1).append("]");
                }
                fw.print((first ? "" : ",") + "{\"entry\":" + entry + ",\"name\":\"" + esc(f.getName()) + "\",\"block\":\""
                        + esc(blk == null ? "?" : blk.getName()) + "\",\"ranges\":[" + rs + "]}");
                first = false;
                for (Instruction ins : currentProgram.getListing().getInstructions(f.getBody(), true)) {
                    StringBuilder sb = new StringBuilder();
                    sb.append("{\"a\":").append(ins.getAddress().getOffset()).append(",\"n\":").append(ins.getLength())
                      .append(",\"m\":\"").append(esc(ins.getMnemonicString())).append("\",\"f\":").append(entry).append(",\"ops\":[");
                    PcodeOp[] ops = ins.getPcode();
                    boolean hasBranchInd = false;
                    for (int k = 0; k < ops.length; k++) {
                        PcodeOp op = ops[k];
                        if (op.getOpcode() == PcodeOp.BRANCHIND) hasBranchInd = true;
                        sb.append(k == 0 ? "" : ",").append("[\"").append(op.getMnemonic()).append("\",").append(vn(op.getOutput())).append(",[");
                        for (int j = 0; j < op.getNumInputs(); j++) sb.append(j == 0 ? "" : ",").append(vn(op.getInput(j)));
                        sb.append("]]");
                    }
                    sb.append("]");
                    if (hasBranchInd) {
                        sb.append(",\"flows\":[");
                        Address[] fl = ins.getFlows();
                        for (int k = 0; k < fl.length; k++) sb.append(k == 0 ? "" : ",").append(fl[k].getOffset());
                        sb.append("]");
                    }
                    sb.append("}");
                    iw.println(sb);
                }
            }
            fw.println("]");
        }
        try (PrintWriter w = new PrintWriter(out.resolve("created.json").toFile(), "UTF-8")) {
            w.println("{\"created\":" + created + ",\"failed\":" + failed + "}");
        }
        println("ExportPcode: created " + created.size() + " functions, failed " + failed.size());
    }
}