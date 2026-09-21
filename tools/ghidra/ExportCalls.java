// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// List every call to one routine with the arguments the decompiler can
// resolve, one line per call site:
//
//   CALLSITE  in CALLER  arg1  arg2  ...
//
// An argument prints as a hex constant; as pool@ADDR=VALUE when it is a word
// loaded from a fixed address (an ARM literal pool: the value is read from
// the program's memory); or as ? when it is computed at run time (a
// parameter, a table lookup) and has to be followed by hand.
//
// The game keeps its big archive's directory as constants at the call sites
// of its one read routine, so this list is that directory. Derived from the
// game's code: the output belongs under build/.
//
// Arguments: TARGET_HEX [output file]
//
//@category LoopyAttorney
import java.io.File;
import java.io.PrintWriter;
import java.util.Iterator;
import java.util.Set;
import java.util.TreeMap;

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.pcode.HighFunction;
import ghidra.program.model.pcode.PcodeOp;
import ghidra.program.model.pcode.PcodeOpAST;
import ghidra.program.model.pcode.Varnode;

public class ExportCalls extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		if (args.length < 1) {
			println("ExportCalls: TARGET_HEX [output file]");
			return;
		}
		Address target = toAddr(Long.parseLong(args[0], 16));
		Function tf = getFunctionAt(target);
		if (tf == null) {
			println("ExportCalls: no function at " + target);
			return;
		}
		File out = new File(args.length > 1 ? args[1] : "build/decomp/calls_" + args[0] + ".txt");
		out.getParentFile().mkdirs();

		DecompInterface ifc = new DecompInterface();
		ifc.setOptions(new DecompileOptions());
		ifc.openProgram(currentProgram);

		TreeMap<Long, String> lines = new TreeMap<>();
		Set<Function> callers = tf.getCallingFunctions(monitor);
		for (Function f : callers) {
			monitor.checkCancelled();
			DecompileResults res = ifc.decompileFunction(f, 120, monitor);
			HighFunction hf = res.getHighFunction();
			if (hf == null) {
				lines.put(f.getEntryPoint().getOffset(),
					String.format("%08X  in %s  (decompile failed)", f.getEntryPoint().getOffset(), f.getName()));
				continue;
			}
			Iterator<PcodeOpAST> ops = hf.getPcodeOps();
			while (ops.hasNext()) {
				PcodeOpAST op = ops.next();
				if (op.getOpcode() != PcodeOp.CALL)
					continue;
				Varnode dest = op.getInput(0);
				if (dest == null || !dest.isAddress() || !dest.getAddress().equals(target))
					continue;
				long site = op.getSeqnum().getTarget().getOffset();
				StringBuilder sb = new StringBuilder();
				sb.append(String.format("%08X  in %s", site, f.getName()));
				for (int i = 1; i < op.getNumInputs(); ++i)
					sb.append("  ").append(describe(op.getInput(i), 0));
				lines.put(site, sb.toString());
			}
		}
		ifc.dispose();

		try (PrintWriter w = new PrintWriter(out)) {
			w.printf("# calls to %s @ %08X: %d sites in %d routines%n",
				tf.getName(), target.getOffset(), lines.size(), callers.size());
			for (String s : lines.values())
				w.println(s);
		}
		println("ExportCalls: " + lines.size() + " call sites in " + callers.size() + " routines -> " + out);
	}

	// A constant, a word at a fixed address, or (through copies and casts)
	// whatever one of those feeds; otherwise unknown.
	private String describe(Varnode v, int depth) {
		if (v == null || depth > 6)
			return "?";
		if (v.isConstant())
			return String.format("%X", v.getOffset());
		if (v.isAddress()) {
			try {
				int word = currentProgram.getMemory().getInt(v.getAddress());
				return String.format("pool@%08X=%X", v.getAddress().getOffset(), word & 0xFFFFFFFFL);
			} catch (Exception e) {
				return String.format("mem@%08X", v.getAddress().getOffset());
			}
		}
		PcodeOp def = v.getDef();
		if (def == null)
			return "?";
		switch (def.getOpcode()) {
		case PcodeOp.COPY:
		case PcodeOp.CAST:
		case PcodeOp.INT_ZEXT:
		case PcodeOp.INT_SEXT:
			return describe(def.getInput(0), depth + 1);
		case PcodeOp.LOAD: {
			// LOAD from a constant address: the literal pool again.
			Varnode ptr = def.getInput(1);
			if (ptr != null && ptr.isConstant()) {
				try {
					Address a = toAddr(ptr.getOffset());
					int word = currentProgram.getMemory().getInt(a);
					return String.format("pool@%08X=%X", a.getOffset(), word & 0xFFFFFFFFL);
				} catch (Exception e) {
					return "?";
				}
			}
			return "?";
		}
		default:
			return "?";
		}
	}
}
