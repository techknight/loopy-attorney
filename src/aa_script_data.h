// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The packed script in the cartridge (src/aa_script_data.c), and the one
// reading of a section's table that both hosts share.
//
// A section is laid out as the game holds it: a u32 message count, a u32
// table of `count` offsets from the section's own start, then 16-bit
// tokens. The cartridge keeps the table **unpacked in ROM** and two
// chunks of the body in RAM; the harness keeps whole sections read from
// a file. Either way the table is read the same way, so it is read here.

#ifndef __AA_SCRIPT_DATA_H__
#define __AA_SCRIPT_DATA_H__

#include <stdint.h>

// A 32-bit word in the machine's byte order, whatever the alignment.
//
// **Byte order is the point of this, not a detail.** The cartridge's
// sections are byte-swapped by tools/aa_script_gen.py so that a native
// read on the big-endian SH-1 gives the right number, and the harness
// reads the ROM's little-endian dump on a little-endian host. One
// reading serves both precisely because it is native on each.
static inline uint32_t AaScript_Read32(const uint8_t *p)
{
	uint32_t v = 0;
	unsigned i;

	for (i = 0; i < 4; ++i)
		((uint8_t *) &v)[i] = p[i];
	return v;
}

// Entry `index` of a section's table (message offsets, then labels).
static inline uint32_t AaScript_TableWord(const uint8_t *table, unsigned index)
{
	return AaScript_Read32(table + 4 + 4 * index);
}

// Sections 0..n-1 are cases 1-4.
unsigned AaScript_Sections(void);

// **Point a slot at a section.** Slot 0 is the resident section, slot 1
// the part being played. Returns 0 if there is no such section. Nothing
// is unpacked here: a chunk arrives when a message in it is asked for.
int AaScript_Open(int current, unsigned section);

// Which section a slot holds, or 0xFFFF.
unsigned AaScript_Section(int current);
// A pointer into window `*current`'s bytes as the section offset
// AaPort_ScriptBody takes back (a suspended game's context). 0 when it
// is in neither window.
int AaScript_Where(const void *p, int *current, uint32_t *at);

// How much RAM the windows take, and how many chunk loads have happened
// -- the number that says whether the window is big enough in practice.
unsigned AaScript_WindowBytes(void);
unsigned AaScript_ChunkLoads(void);
int AaScript_LastError(void);

#endif
