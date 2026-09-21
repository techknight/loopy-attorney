// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Write the routine list tools/cited.py reads: one line per function,
//
//   sub_XXXXXXXX  callers  instructions  bytes  name
//
// where bytes is the extent from the entry to the body's last address, so
// "the routine containing this address" is a simple range test. Derived
// from the game's code: the output belongs under build/.
//
//@category LoopyAttorney
import java.io.File;
import java.io.PrintWriter;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class ExportRoutines extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		File out = new File(args.length > 0 ? args[0] : "build/decomp/routines.txt");
		out.getParentFile().mkdirs();
		int n = 0;
		try (PrintWriter w = new PrintWriter(out)) {
			for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
				monitor.checkCancelled();
				long entry = f.getEntryPoint().getOffset();
				long extent = f.getBody().getMaxAddress().getOffset() - entry + 1;
				int insts = 0;
				InstructionIterator it = currentProgram.getListing().getInstructions(f.getBody(), true);
				while (it.hasNext()) {
					Instruction ignored = it.next();
					++insts;
				}
				int callers = f.getCallingFunctions(monitor).size();
				w.printf("sub_%08X %d %d %d %s%n", entry, callers, insts, extent, f.getName());
				++n;
			}
		}
		println("ExportRoutines: " + n + " routines -> " + out);
	}
}
