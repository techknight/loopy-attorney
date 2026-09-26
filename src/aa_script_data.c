// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The packed script, and getting a **message** out of it.
//
// The generated header is half a megabyte of DEFLATE and is
// `static const`, so it is included **here and nowhere else**: one
// translation unit owns it, and everything else asks through these calls.
//
// ## Why this is a window and not a buffer
//
// The port used to unpack two whole sections -- 177,328 for the largest
// and 95,134 for the resident one, **272,462 bytes, 56% of its RAM**. It
// could not go on doing that: the character's save-under, a pristine copy
// of the background and the gavel's full-screen burst were all waiting
// for RAM that was sitting in script nobody was reading.
//
// The VM only ever wants two things (src/aa_vm.h, AaPort_Script*): a word
// of the section's table, and the bytes of the one message it is playing.
// So:
//
//   * the **table** is in ROM, unpacked, and read in place. 972 bytes at
//     the largest, 9,964 over all seventeen sections, and it packs badly
//     anyway -- so this costs no RAM and no inflate at all;
//   * the **body** is cut into AA_SCRIPT_CHUNK pieces packed on their
//     own, and a slot holds **two adjacent** ones. Two is enough because
//     the chunk is bigger than the longest message (the generator refuses
//     to emit otherwise), so a message that starts in one chunk ends in
//     the next at the latest.
//
// Two slots -- the resident section and the part being played -- at two
// chunks each is 131,072 bytes, which frees **141,390**. It costs 60,965
// bytes of ROM, because each chunk restarts DEFLATE with an empty window;
// tools/aa_script_gen.py has the measurement that chose the chunk size.
//
// ## What it costs when the window has to move
//
// Two chunks is 64 KB to inflate, which is about 240 ms on LoopyMSE and
// 500 on the console. That is a real hitch, so `AaScript_ChunkLoads()`
// counts them and `aahost walk` reports the number: a script that
// ping-ponged across a chunk boundary would say so there rather than on
// the hardware.
//

#include <string.h>

#include "aa_script_data.h"
#include "aa_inflate.h"
#include "aa_vm.h"

#include "aa_script_gen.h"

#define SLOTS 2
#define WINDOW_BYTES (AA_SCRIPT_CHUNK * AA_SCRIPT_WINDOW)

// A slot: which section it holds, which chunk its window starts at, and
// the window itself.
static struct {
	unsigned section;
	unsigned first;                 // the chunk at the window's head
	unsigned filled;                // bytes of the window that are real
	uint8_t window[WINDOW_BYTES];
} slot[SLOTS];

static unsigned chunk_loads;
static int last_error;

unsigned AaScript_Sections(void) { return AA_SCRIPT_SECTIONS; }
unsigned AaScript_WindowBytes(void) { return (unsigned) sizeof slot[0].window * SLOTS; }
unsigned AaScript_ChunkLoads(void) { return chunk_loads; }
int AaScript_LastError(void) { return last_error; }

unsigned AaScript_Section(int current)
{
	return slot[current & 1].section;
}

// A pointer into a window, as the window's number and the section offset
// AaPort_ScriptBody takes back: a suspended game's context is written
// position-free, as the DS's is (sub_02023E34 takes its buffer's base
// off +0x0C and +0x10 before the copy, sub_02023E10 puts it back).
int AaScript_Where(const void *p, int *current, uint32_t *at)
{
	const uint8_t *q = (const uint8_t *) p;
	int s;

	for (s = 0; s < SLOTS; ++s) {
		const AaScriptSection *sec = &aa_script_index[slot[s].section];

		if (slot[s].first == 0xFFFFu || q < slot[s].window
		    || q >= slot[s].window + slot[s].filled)
			continue;
		*current = s;
		*at = sec->table_bytes + slot[s].first * AA_SCRIPT_CHUNK
		      + (uint32_t) (q - slot[s].window);
		return 1;
	}
	return 0;
}

int AaScript_Open(int current, unsigned section)
{
	int s = current & 1;

	if (section >= AA_SCRIPT_SECTIONS || aa_script_index[section].table == 0)
		return 0;               // past the index, or a section not carried
	slot[s].section = section;
	slot[s].first = 0xFFFFu;        // nothing in the window yet
	slot[s].filled = 0;
	return 1;
}

// One chunk into the window at `at`. 0 on a decoder error, and the window
// is marked empty so the next call rebuilds rather than trusting half of
// one.
static int Inflate(int s, unsigned index, unsigned at)
{
	const AaScriptSection *sec = &aa_script_index[slot[s].section];
	const AaScriptChunk *c = &sec->chunk[index];
	int n = aa_inflate(&aa_script_packed[c->at], c->packed,
	                   slot[s].window + at,
	                   (unsigned) sizeof slot[s].window - at);

	if (n < 0 || (unsigned) n != c->raw) {
		last_error = n < 0 ? n : AA_INFLATE_ERR_DATA;
		slot[s].first = 0xFFFFu;
		slot[s].filled = 0;
		return 0;
	}
	chunk_loads++;
	return 1;
}

// Put chunks `first` and `first + 1` in the window.
//
// **The window must start at the chunk the message starts in**, not
// merely contain it: a message can run to the end of its own chunk and
// into the next, so a window of [first, first + 1] only covers a message
// beginning in `first`. That is the whole reason two chunks are enough,
// and getting it wrong would read past the window on exactly the longest
// messages.
//
// Moving **forward by one** is the ordinary case, because the script
// mostly runs in order, so that slides instead of reloading: the second
// chunk becomes the first and only one new chunk is inflated. Half the
// work, and it is the half that happens most.
static int Fill(int s, unsigned first)
{
	const AaScriptSection *sec = &aa_script_index[slot[s].section];
	unsigned i, at = 0;

	if (AA_SCRIPT_WINDOW == 2 && slot[s].first + 1 == first &&
	    slot[s].filled > AA_SCRIPT_CHUNK) {
		memmove(slot[s].window, slot[s].window + AA_SCRIPT_CHUNK,
		        slot[s].filled - AA_SCRIPT_CHUNK);
		at = slot[s].filled - AA_SCRIPT_CHUNK;
		slot[s].first = first;
		slot[s].filled = at;
		if (first + 1 >= sec->chunks)
			return 1;               // the section ends here
		if (!Inflate(s, first + 1, at))
			return 0;
		slot[s].filled = at + sec->chunk[first + 1].raw;
		return 1;
	}

	for (i = 0; i < AA_SCRIPT_WINDOW && first + i < sec->chunks; ++i) {
		if (!Inflate(s, first + i, at))
			return 0;
		at += sec->chunk[first + i].raw;
	}
	slot[s].first = first;
	slot[s].filled = at;
	return 1;
}

// -- what the VM asks for ----------------------------------------------

unsigned AaPort_ScriptCount(int current)
{
	const AaScriptSection *sec = &aa_script_index[slot[current & 1].section];

	return (unsigned) AaScript_Read32(sec->table);
}

uint32_t AaPort_ScriptWord(int current, unsigned index)
{
	const AaScriptSection *sec = &aa_script_index[slot[current & 1].section];

	// The table is 4 + 4 * count bytes; an index past it is a bad
	// section or a bad label, and 0 is what the caller then walks into
	// rather than reading ROM that is not the table's.
	if (4u + 4u * index + 4u > sec->table_bytes) {
		last_error = AA_INFLATE_ERR_DATA;
		return 0;
	}
	return AaScript_TableWord(sec->table, index);
}

const uint8_t *AaPort_ScriptBody(int current, uint32_t at)
{
	int s = current & 1;
	const AaScriptSection *sec = &aa_script_index[slot[s].section];
	uint32_t body;
	unsigned want, into;

	// The table's offsets are from the **section's** start, so the body
	// begins where the table ends.
	if (at < sec->table_bytes || at >= sec->table_bytes + sec->body_bytes) {
		last_error = AA_INFLATE_ERR_DATA;
		return slot[s].window;          // never a wild pointer
	}
	body = at - sec->table_bytes;
	want = (unsigned) (body / AA_SCRIPT_CHUNK);
	into = (unsigned) (body % AA_SCRIPT_CHUNK);

	// The window has to **start** at this chunk, for the reason Fill()
	// gives: a message beginning in the window's second chunk could run
	// past the window's end.
	if (slot[s].first != want && !Fill(s, want))
		return slot[s].window;
	return slot[s].window + into;
}
