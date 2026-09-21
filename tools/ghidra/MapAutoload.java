// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Add the memory the BinaryLoader does not know about.
//
// The ARM9's startup copies blocks out of its own segment to other
// addresses (here the ITCM and the DTCM) and clears a BSS region; a flat
// import has none of those, so every call into them dangles. Arguments:
//
//   HEXADDR@file     an initialised block loaded from the file
//                    (tools/aa_rom.py --extract writes them)
//   bss@START:END    an uninitialised block, hex, END exclusive
//
// The separator is '@' because analyzeHeadless.bat is a batch file, and
// batch splits an argument at '='.
//
//@category LoopyAttorney
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.mem.MemoryBlock;

public class MapAutoload extends GhidraScript {
	@Override
	public void run() throws Exception {
		Memory mem = currentProgram.getMemory();
		for (String arg : getScriptArgs()) {
			int eq = arg.indexOf('@');
			if (eq < 0) {
				println("MapAutoload: ignoring '" + arg + "'");
				continue;
			}
			String key = arg.substring(0, eq);
			String val = arg.substring(eq + 1);
			if (key.equals("bss")) {
				String[] ends = val.split(":");
				long start = Long.parseLong(ends[0], 16);
				long end = Long.parseLong(ends[1], 16);
				Address a = toAddr(start);
				if (mem.getBlock(a) != null) {
					println("MapAutoload: bss already mapped at " + a);
					continue;
				}
				MemoryBlock b = mem.createUninitializedBlock("bss", a, end - start, false);
				b.setRead(true);
				b.setWrite(true);
				// Interrupt handlers set flags the main loop spins on;
				// without this the decompiler folds such a wait into an
				// endless loop and prunes what follows it.
				b.setVolatile(true);
				println("MapAutoload: bss " + a + " +" + Long.toHexString(end - start));
				continue;
			}
			long start = Long.parseLong(key, 16);
			Address a = toAddr(start);
			File f = new File(val);
			if (mem.getBlock(a) != null) {
				println("MapAutoload: already mapped at " + a);
				continue;
			}
			try (InputStream in = new FileInputStream(f)) {
				MemoryBlock b = mem.createInitializedBlock(
					"autoload_" + Long.toHexString(start), a, in, f.length(), monitor, false);
				b.setRead(true);
				b.setWrite(true);
				b.setExecute(true);
			}
			println("MapAutoload: " + a + " +" + Long.toHexString(f.length()) + " from " + f.getName());
		}
	}
}
