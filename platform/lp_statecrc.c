// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// LP_STATE_CRC: see lp_statecrc.h.

#ifdef LP_STATE_CRC

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loopy.h"
#include "lp_statecrc.h"

// The linker script's names (tools/loopy.ld), bound by their own spelling:
// the toolchain puts an underscore in front of a C name.
extern char data_start[] __asm__("__data_link_start");
extern char bss_end[] __asm__("__bss_link_end");

static const char *later, *armed;
static unsigned seq;

// The objects of a first build's work RAM, one hash each, when
// tools/aa_statecrc.py --gen has written them (a second build then
// carries the table in ROM, which leaves work RAM where it was): a
// 256-byte chunk holds dozens of small statics, and one counter in it
// would mark them all. LP_STATE_CRC=2 asks for it.
#if LP_STATE_CRC == 2
#include "aa_gen/lp_statecrc_syms.h"
#define HAVE_SYMS 1
#endif

// A 32-bit fingerprint over 16-bit words: a rotate by one and an xor and
// an add a word (the SH-1 has no barrel shifter and no 32-bit multiply,
// so no CRC table and no FNV). It only has to tell two runs apart.
static uint32_t Hash(const volatile uint16_t *p, unsigned words)
{
	uint32_t h = 0x811C9DC5u;

	while (words--) {
		uint16_t w = *p++;

		h = ((h << 1) | (h >> 31)) ^ w;
		h += w;
	}
	return h;
}

// One line per eight hashes, each line led by its first chunk's number.
static void Chunks(char what, const volatile uint16_t *p, unsigned chunks, unsigned words)
{
	unsigned i;

	for (i = 0; i < chunks; ++i) {
		if (i % 8u == 0u)
			printf("Y %c %x", what, i);
		printf(" %08lx", (unsigned long) Hash(p + i * words, words));
		if (i % 8u == 7u || i == chunks - 1u)
			printf("\n");
	}
}

void LP_StateCrcDump(const char *tag)
{
	uintptr_t lo = (uintptr_t) data_start & ~(uintptr_t) 0xFF;
	uintptr_t hi = ((uintptr_t) bss_end + 0xFFu) & ~(uintptr_t) 0xFF;

	printf("Y begin %s %u ram %lx %lx\n", tag, seq++, (unsigned long) lo, (unsigned long) hi);
#ifdef HAVE_SYMS
	{
		unsigned i;

		printf("Y syms %x %lx\n", LP_STATECRC_SYMS, (unsigned long) LP_STATECRC_SIG);
		for (i = 0; i < LP_STATECRC_SYMS; ++i) {
			if (i % 8u == 0u)
				printf("Y s %x", i);
			// Halfwords over the object's span rounded out to them; an odd
			// byte's neighbour comes along, which only ever adds a name.
			printf(" %08lx", (unsigned long) Hash(
			       (const volatile uint16_t *) (lp_statecrc_syms[i].at & ~1ul),
			       (lp_statecrc_syms[i].size + 1u + (lp_statecrc_syms[i].at & 1u)) / 2u));
			if (i % 8u == 7u || i == LP_STATECRC_SYMS - 1u)
				printf("\n");
		}
	}
#else
	Chunks('r', (const volatile uint16_t *) lo, (unsigned) ((hi - lo) / 256u), 128u);
#endif
	Chunks('b', VDP.BITMAP_VRAM, 0x20000u / 4096u, 2048u);
	Chunks('t', VDP.TILE_VRAM, 0x10000u / 4096u, 2048u);
	printf("Y o %08lx\n", (unsigned long) Hash((const volatile uint16_t *) VDP.OAM, 0x100u));
	printf("Y p %08lx\n", (unsigned long) Hash(VDP.PALETTE, 0x100u));
	// The registers one by one: few, and a differing one is named.
	printf("Y g %x %x %x %x %x %x %x %x\n", VDP.MODE, VDP.BM_CTRL, VDP.BM_SUBPAL,
	       VDP.BG_CTRL, VDP.OBJ_CTRL, VDP.CHARBASE, VDP.BLEND, VDP.LAYER_CTRL);
	printf("Y h %x %x %x %x %x %x %x %x\n", VDP.SCREENPRIO, VDP.BACKDROP_A, VDP.BACKDROP_B,
	       VDP.BG_SCROLL[0], VDP.BG_SCROLL[1], VDP.BG_SUBPAL[0], VDP.BG_SUBPAL[1],
	       VDP.OBJ_SUBPAL[0]);
	printf("Y m %lx %lx %lx %lx\n",
	       (unsigned long) Hash(VDP.BM_SCROLLX, 4u), (unsigned long) Hash(VDP.BM_SCROLLY, 4u),
	       (unsigned long) Hash(VDP.BM_SCREENX, 4u), (unsigned long) Hash(VDP.BM_WIDTH, 4u));
	printf("Y end %s\n", tag);
}

void LP_StateCrcLater(const char *tag)
{
	later = tag;
}

void LP_StateCrcArm(const char *tag)
{
	armed = tag;
}

void LP_StateCrcFire(const char *tag)
{
	if (armed && strcmp(armed, tag) == 0) {
		later = armed;
		armed = 0;
	}
}

void LP_StateCrcFrame(void)
{
	if (later) {
		const char *tag = later;

		later = 0;
		LP_StateCrcDump(tag);
	}
}

#endif
