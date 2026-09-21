// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Seed the analysis with the entry points the port's tracer knows.
//
// Ghidra's BinaryLoader sets no entry point, so without this the
// auto-analysis finds nothing but what its own heuristics reach. The
// file is tools/sh2_entries.txt, shared with tools/dis_sh2.py:
//   HEXADDR [name]      (# comments)
//
//@category Shanghai
import java.io.BufferedReader;
import java.io.FileReader;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.SourceType;

public class SeedEntries extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		String path = args.length > 0 ? args[0] : "tools/sh2_entries.txt";
		int n = 0;

		// Code and rodata -- [0x06010000, 0x0605483C) -- are constant:
		// marking them read-only lets the decompiler propagate the literal
		// pools, so a call through a pool entry reads as a direct call.
		// From 0x0605483C the image is the program's initialised data, used
		// in place (the C-runtime stub's data copy is empty: both ends are
		// 0x060A40A8), then .bss 0x0607CFCC..0x060A24DC and more variables
		// beyond it; all of that must stay writable or the decompiler folds
		// every global into the constant the file happens to hold. The bound
		// is the first linker symbol the
		// stub reads, at 0x06053494.
		Address dataStart = toAddr(0x0605483CL);
		MemoryBlock code = currentProgram.getMemory().getBlock(toAddr(0x06010000L));
		if (code != null && code.contains(dataStart)) {
			currentProgram.getMemory().split(code, dataStart);
			code = currentProgram.getMemory().getBlock(toAddr(0x06010000L));
			code.setWrite(false);
			code.setName("code_rodata");
			MemoryBlock data = currentProgram.getMemory().getBlock(dataStart);
			data.setName("data_bss");
			// Volatile: the frame loop spins on flags that interrupt
			// handlers set (main waits on a V-blank flag). Without this
			// the decompiler folds `x = 0; while (x == 0);` into an
			// endless loop and prunes everything after it as unreachable
			// -- seen on main itself.
			data.setVolatile(true);
		}
		try (BufferedReader br = new BufferedReader(new FileReader(path))) {
			String line;
			while ((line = br.readLine()) != null) {
				line = line.replaceAll("#.*", "").trim();
				if (line.isEmpty())
					continue;
				String[] parts = line.split("\\s+");
				long off = Long.parseLong(parts[0], 16);
				Address a = toAddr(off);
				disassemble(a);
				Function f = getFunctionAt(a);
				if (f == null)
					f = createFunction(a, parts.length > 1 ? parts[1] : null);
				if (f != null && parts.length > 1)
					f.setName(parts[1], SourceType.USER_DEFINED);
				++n;
			}
		}
		println("SeedEntries: " + n + " entries from " + path);
	}
}
