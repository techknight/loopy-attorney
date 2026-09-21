// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Export every function's decompiled C, a function index and a plain
// disassembly listing into a directory (default build/decomp; gitignored:
// all of it is derived from the game).
//
//   functions.txt   ADDR  size  name          one per function
//   all.c           every function's C, in address order
//   listing.txt     address, bytes, mnemonic, operands, EOL comments
//
// A reading aid beside tools/dis_sh2.py, which stays the ground truth for
// coverage and citations.
//
//@category Shanghai
import java.io.File;
import java.io.PrintWriter;

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.CodeUnit;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionManager;
import ghidra.program.model.listing.Instruction;

public class ExportDecomp extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		File out = new File(args.length > 0 ? args[0] : "build/decomp");
		out.mkdirs();

		FunctionManager fm = currentProgram.getFunctionManager();
		DecompInterface ifc = new DecompInterface();
		ifc.setOptions(new DecompileOptions());
		ifc.openProgram(currentProgram);

		int n = 0;
		try (PrintWriter index = new PrintWriter(new File(out, "functions.txt"));
		     PrintWriter all = new PrintWriter(new File(out, "all.c"))) {
			for (Function f : fm.getFunctions(true)) {
				monitor.checkCancelled();
				long addr = f.getEntryPoint().getOffset();
				long size = f.getBody().getNumAddresses();
				index.printf("%08X %6d %s%n", addr, size, f.getName());
				DecompileResults res = ifc.decompileFunction(f, 60, monitor);
				String c = res.decompileCompleted()
					? res.getDecompiledFunction().getC()
					: "/* decompile failed: " + res.getErrorMessage() + " */\n";
				all.printf("// ---- %s @ %08X (%d bytes)%n%s%n", f.getName(), addr, size, c);
				++n;
			}
		}
		ifc.dispose();

		int m = 0;
		try (PrintWriter lst = new PrintWriter(new File(out, "listing.txt"))) {
			for (CodeUnit cu : currentProgram.getListing().getCodeUnits(true)) {
				monitor.checkCancelled();
				if (!(cu instanceof Instruction))
					continue;
				Instruction ins = (Instruction) cu;
				Function f = fm.getFunctionAt(ins.getAddress());
				if (f != null)
					lst.printf("%n%s:%n", f.getName());
				String cmt = ins.getComment(CodeUnit.EOL_COMMENT);
				lst.printf("%08X  %-12s %-8s %s%s%n", ins.getAddress().getOffset(),
					bytesOf(ins), ins.getMnemonicString(), operandsOf(ins),
					cmt == null ? "" : "   ; " + cmt);
				++m;
			}
		}
		println("ExportDecomp: " + n + " functions, " + m + " instructions -> " + out);
	}

	private static String bytesOf(Instruction ins) {
		StringBuilder sb = new StringBuilder();
		try {
			for (byte b : ins.getBytes())
				sb.append(String.format("%02X", b & 0xFF));
		} catch (Exception e) {
			sb.append("??");
		}
		return sb.toString();
	}

	private static String operandsOf(Instruction ins) {
		StringBuilder sb = new StringBuilder();
		for (int i = 0; i < ins.getNumOperands(); ++i) {
			if (i > 0)
				sb.append(',');
			sb.append(ins.getDefaultOperandRepresentation(i));
		}
		return sb.toString();
	}
}
