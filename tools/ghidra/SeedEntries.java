// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Seed the analysis with known entry points.
//
// Ghidra's BinaryLoader sets no entry point, so without this the
// auto-analysis finds nothing but what its own heuristics reach. The file
// (tools/arm9_entries.txt and its siblings) is
//   HEXADDR [name]      (# comments)
// and an odd address is a Thumb routine at the even address below it, the
// way the game's own pointers say so.
//
//@category LoopyAttorney
import java.io.BufferedReader;
import java.io.FileReader;
import java.math.BigInteger;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.SourceType;

public class SeedEntries extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		if (args.length < 1) {
			println("SeedEntries: no entries file given");
			return;
		}
		String path = args[0];
		Register tmode = currentProgram.getProgramContext().getRegister("TMode");
		int n = 0;

		try (BufferedReader br = new BufferedReader(new FileReader(path))) {
			String line;
			while ((line = br.readLine()) != null) {
				line = line.replaceAll("#.*", "").trim();
				if (line.isEmpty())
					continue;
				String[] parts = line.split("\\s+");
				long off = Long.parseLong(parts[0], 16);
				boolean thumb = (off & 1) != 0;
				Address a = toAddr(off & ~1L);
				if (tmode != null)
					currentProgram.getProgramContext().setValue(tmode, a, a,
						thumb ? BigInteger.ONE : BigInteger.ZERO);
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
