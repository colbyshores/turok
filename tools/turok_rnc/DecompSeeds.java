import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import java.io.*;
import java.util.*;

public class DecompSeeds extends GhidraScript {
    public void run() throws Exception {
        String[] args = getScriptArgs();
        String outPath = args.length > 0 ? args[0] : "/tmp/rnc/boss_decomp.c";
        PrintWriter out = new PrintWriter(new FileWriter(outPath));
        DecompInterface dec = new DecompInterface();
        dec.openProgram(currentProgram);

        long[] seeds = {0x8004b088L, 0x8004b0a8L, 0x80048f94L, 0x80049cc0L};
        long rangeLo = 0x80048000L, rangeHi = 0x8004c400L;

        LinkedHashSet<Function> funcs = new LinkedHashSet<>();
        for (long s : seeds) {
            Address a = toAddr(s);
            Function f = getFunctionContaining(a);
            if (f == null) { try { disassemble(a); createFunction(a, null); } catch (Exception e) {} f = getFunctionContaining(a); }
            if (f != null) funcs.add(f);
        }
        Function f = getFirstFunction();
        while (f != null) {
            long ea = f.getEntryPoint().getOffset();
            if (ea >= rangeLo && ea < rangeHi) funcs.add(f);
            f = getFunctionAfter(f);
        }

        int okc = 0;
        for (Function fn : funcs) {
            out.println("// ================= " + fn.getName() + " @ " + fn.getEntryPoint() + " =================");
            DecompileResults r = dec.decompileFunction(fn, 90, monitor);
            if (r != null && r.decompileCompleted()) { out.println(r.getDecompiledFunction().getC()); okc++; }
            else out.println("// DECOMPILE FAILED: " + (r != null ? r.getErrorMessage() : "null"));
            out.println();
        }
        out.close();
        println("[DecompSeeds] wrote " + funcs.size() + " funcs (" + okc + " ok) -> " + outPath);
    }
}
