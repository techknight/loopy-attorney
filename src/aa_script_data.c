// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The packed script, and getting a section out of it.
//
// The generated header is a little under half a megabyte of DEFLATE and
// is `static const`, so it is included **here and nowhere else**: one
// translation unit owns it, and everything else asks through these two
// calls. (That is the same rule the other generated headers follow; this
// one just makes the cost of breaking it obvious.)
//
// The script is the first thing the cartridge carries that no table can
// stand in for -- the VM walks the real bytes (tools/aa_script_gen.py).
//

#include "aa_script_data.h"
#include "aa_inflate.h"

#include "aa_script_gen.h"

unsigned AaScript_Sections(void)
{
	return AA_SCRIPT_SECTIONS;
}

unsigned AaScript_RawSize(unsigned section)
{
	if (section >= AA_SCRIPT_SECTIONS)
		return 0;
	return aa_script_index[section].raw;
}

int AaScript_Unpack(unsigned section, uint8_t *dst, unsigned cap)
{
	const AaScriptSection *s;

	if (section >= AA_SCRIPT_SECTIONS)
		return AA_INFLATE_ERR_DATA;
	s = &aa_script_index[section];
	if (cap < s->raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_script_packed[s->at], s->packed, dst, cap);
}
