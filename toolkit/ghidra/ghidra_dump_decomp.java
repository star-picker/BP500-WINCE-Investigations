// Dump all decompiled functions to a file (ARM PE)
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import java.io.*;
import java.nio.file.*;

public class DumpDecomp extends GhidraScript {
    public void run() throws Exception {
        String outPath = System.getProperty("user.home") + "\\mats_decomp.c";
        // allow override via script arg
        String[] args = getScriptArgs();
        if (args.length > 0) outPath = args[0];
        DecompInterface ifc = new DecompInterface();
        ifc.openProgram(currentProgram);
        StringBuilder sb = new StringBuilder();
        sb.append("// ").append(currentProgram.getName()).append("\n");
        FunctionManager fm = currentProgram.getFunctionManager();
        int n = 0;
        for (Function f : fm.getFunctions(true)) {
            if (monitor.isCancelled()) break;
            try {
                DecompileResults r = ifc.decompileFunction(f, 60, monitor);
                if (r != null && r.decompileCompleted()) {
                    sb.append("\n/* ==== ").append(f.getName()).append(" @ ").append(f.getEntryPoint()).append(" ==== */\n");
                    sb.append(r.getDecompiledFunction().getC());
                    n++;
                }
            } catch (Exception e) {
                sb.append("\n/* FAIL ").append(f.getName()).append(": ").append(e).append(" */\n");
            }
            if (n % 100 == 0) println("decompiled " + n);
        }
        Files.write(Paths.get(outPath), sb.toString().getBytes("UTF-8"));
        println("DONE functions=" + n + " -> " + outPath);
    }
}
