// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// BENCH=inflate: how fast the cartridge's decoder (src/aa_inflate.c) runs
// on the machine in front of you. Not a build to ship.
//
// LoopyMSE cannot answer this: it charges nothing for a data access, and
// the decoder is little else. The console can. The ROM unpacks one real
// full-screen picture (src/aa_gen/aa_bench.h, taken from the user's own
// game ROM at build time) and shows it in the game view, which is also the
// proof that the decode is right; then it unpacks it ten times over, again
// and again, and writes in the status strip:
//
//   left number    milliseconds per unpack, to a tenth (the clock ticks
//                  every 2 ms and ten unpacks are timed, so a tenth of a
//                  millisecond is two tenths of resolution, no better)
//   right number   kilobytes unpacked per second (1 KB = 1024 bytes)
//   the box        lit bright when the unpacked bytes match the length and
//                  hash the build computed, dark when they do not
//

#ifdef LP_BENCH_INFLATE

#include <string.h>

#include "loopy.h"

#include "lp_clock.h"
#include "lp_video.h"

#include "aa_inflate.h"
#include "aa_screen.h"

#include "aa_bench.h"

#define RUNS  10
#define SCALE 4                 // a 3x5 digit drawn 12x20

// One more byte than the picture needs, so an unpack that runs long shows.
static uint8_t raw[AA_BENCH_RAW_LEN + 1];

// Digits 0-9 on a 3x5 grid, row by row from the top, three bits a row.
static const uint16_t digit[10] = {
	075557, 026227, 071747, 071717, 055711,
	074717, 074757, 071111, 075757, 075717
};

static uint8_t ink, paper;

static void Box(int x, int y, int w, int h, uint8_t c)
{
	uint8_t *fb = LP_Fb();
	int r;

	for (r = 0; r < h; ++r)
		memset(fb + (y + r) * LP_FB_W + x, c, (size_t) w);
	LP_FbTouch(x, y, w, h);
}

static int Digit(int x, int y, unsigned d)
{
	unsigned row, col;

	for (row = 0; row < 5; ++row)
		for (col = 0; col < 3; ++col)
			if (digit[d] & (1u << ((4 - row) * 3 + (2 - col))))
				Box(x + (int) col * SCALE, y + (int) row * SCALE, SCALE,
				    SCALE, ink);
	return x + 4 * SCALE;
}

// v in decimal, with a point before the last `decimals` digits.
static int Number(int x, int y, uint32_t v, unsigned decimals)
{
	char buf[12];
	unsigned n = 0, i;

	do {
		buf[n++] = (char) (v % 10);
		v /= 10;
	} while (v || n <= decimals);
	for (i = n; i-- > 0;) {
		x = Digit(x, y, (unsigned) buf[i]);
		if (decimals && i == decimals) {
			Box(x - SCALE / 2, y + 4 * SCALE, SCALE, SCALE, ink);
			x += SCALE;
		}
	}
	return x;
}

static uint32_t Fnv1a(const uint8_t *p, unsigned n)
{
	uint32_t h = 0x811C9DC5u;

	while (n--)
		h = (h ^ *p++) * 0x01000193u;
	return h;
}

static uint16_t Colour(unsigned i)
{
	return (uint16_t) ((raw[2 * i] << 8) | raw[2 * i + 1]);
}

static unsigned Luma(uint16_t c)
{
	return ((c >> 10) & 31) * 2 + ((c >> 5) & 31) * 5 + (c & 31);
}

void LP_BenchInflate(void)
{
	int got, ok;
	unsigned i, lo = 0, hi = 0;
	uint8_t *fb;

	got = aa_inflate(aa_bench_packed, sizeof aa_bench_packed, raw, sizeof raw);
	ok = got == (int) AA_BENCH_RAW_LEN &&
	     Fnv1a(raw, AA_BENCH_RAW_LEN) == AA_BENCH_RAW_FNV1A;

	// The picture's own 256 colours; entry 0 shows through as the backdrop.
	// The strip borrows its darkest and brightest entries.
	for (i = 0; i < AA_BENCH_PALETTE / 2; ++i) {
		LP_PalSet(i, Colour(i));
		if (Luma(Colour(i)) < Luma(Colour(lo)))
			lo = i;
		if (Luma(Colour(i)) > Luma(Colour(hi)))
			hi = i;
	}
	LP_BackdropSet(Colour(0));
	paper = (uint8_t) lo;
	ink = (uint8_t) hi;

	fb = LP_Fb();
	memcpy(fb + AA_VIEW_Y * LP_FB_W, raw + AA_BENCH_PALETTE,
	       AA_VIEW_W * AA_VIEW_H);
	LP_FbTouchAll();
	LP_VideoPresent();
	LP_FbTouchAll();            // both VRAM pages have to carry it
	LP_VideoPresent();

	for (;;) {
		uint32_t t0 = LP_ClockMS(), ms;
		int x;

		for (i = 0; i < RUNS; ++i)
			(void) aa_inflate(aa_bench_packed, sizeof aa_bench_packed, raw,
			                  sizeof raw);
		ms = LP_ClockMS() - t0;         // for RUNS unpacks
		if (ms == 0)
			ms = 1;

		Box(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, paper);
		// ms for ten unpacks is tenths of a millisecond for one
		x = Number(8, AA_STRIP_Y + 6, ms, 1);
		(void) x;
		Number(120, AA_STRIP_Y + 6,
		       (uint32_t) AA_BENCH_RAW_LEN * RUNS * 1000u / 1024u / ms, 0);
		Box(AA_STRIP_W - 28, AA_STRIP_Y + 6, 20, 20, ok ? ink : paper);
		if (!ok)
			Box(AA_STRIP_W - 24, AA_STRIP_Y + 10, 12, 12, ink);
		LP_VideoPresent();
	}
}

#endif
