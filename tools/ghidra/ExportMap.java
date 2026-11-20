// Ghidra headless post-script: dump every function, with the strings it references and
// its callers/callees counts, as TSV for tools/buildmap. Output path is the first script arg.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.address.*;
import ghidra.program.model.data.StringDataInstance;
import java.io.*;
import java.util.*;

public class ExportMap extends GhidraScript {
    @Override
    public void run() throws Exception {
        String out = getScriptArgs()[0];
        Listing listing = currentProgram.getListing();
        ReferenceManager refs = currentProgram.getReferenceManager();
        try (PrintWriter w = new PrintWriter(new FileWriter(out + "/functions.tsv"));
             PrintWriter sw = new PrintWriter(new FileWriter(out + "/function_strings.tsv"));
             PrintWriter cw = new PrintWriter(new FileWriter(out + "/calls.tsv"))) {
            w.println("addr\tsize\tghidra_name\tsource\tis_thunk\tcallers\tcallees");
            sw.println("func_addr\tref_addr\tstring_addr\tstring");
            cw.println("from_func\tcall_addr\tto_addr");
            FunctionIterator it = listing.getFunctions(true);
            while (it.hasNext() && !monitor.isCancelled()) {
                Function f = it.next();
                AddressSetView body = f.getBody();
                int callers = f.getCallingFunctions(monitor).size();
                int callees = f.getCalledFunctions(monitor).size();
                w.printf("%s\t%d\t%s\t%s\t%s\t%d\t%d%n", f.getEntryPoint(), body.getNumAddresses(),
                    f.getName(true), f.getSymbol().getSource(), f.isThunk(), callers, callees);
                AddressIterator ai = refs.getReferenceSourceIterator(body, true);
                while (ai.hasNext()) {
                    Address from = ai.next();
                    for (Reference r : refs.getReferencesFrom(from)) {
                        if (r.getReferenceType().isCall()) {
                            cw.printf("%s\t%s\t%s%n", f.getEntryPoint(), from, r.getToAddress());
                            continue;
                        }
                        Data d = listing.getDataAt(r.getToAddress());
                        if (d != null && d.hasStringValue()) {
                            String s = StringDataInstance.getStringDataInstance(d).getStringValue();
                            if (s != null)
                                sw.printf("%s\t%s\t%s\t%s%n", f.getEntryPoint(), from, r.getToAddress(),
                                    s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r"));
                        }
                    }
                }
            }
        }
        println("exported map data to " + out);
    }
}
