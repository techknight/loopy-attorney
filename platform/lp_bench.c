// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// BENCH=inflate: how fast the cartridge's decoders run on the machine in
// front of you. Not a build to ship.
//
// LoopyMSE cannot answer this: it charges nothing for a data access, and a
// decoder is little else. The console can. The ROM carries one real
// full-screen picture (src/aa_gen/aa_bench.h, taken from the user's own
// game ROM at build time) packed two ways, shows it in the game view -- the
// proof that the decode is right -- and then times four ways of producing
// its 49,664 bytes, ten runs each, over and over. A panel near the top left
// (24 lines down, inside a television's safe area) has a line for each, top
// to bottom:
//
//   1  DEFLATE, inner loop variant 1 (C shifts: calls to libgcc's helpers)
//   2  DEFLATE, inner loop variant 2 (shifts by switch, masks by table):
//      the default since the console measured it a quarter faster
//   3  the plain LZSS of platform/lp_lz.c (no bit stream, no variable shifts)
//   4  a plain copy of the unpacked bytes: what the memory bus alone costs
//
// A line reads: milliseconds per run, to a tenth (the clock ticks every
// 2 ms and ten runs are timed, so the last digit is good to two tenths);
// kilobytes produced per second (1 KB = 1024 bytes); and a box, solid when
// that method's output matched the length and hash the build computed,
// hollow when it did not.
//

#ifdef LP_BENCH_INFLATE

#include <string.h>

#include "loopy.h"

#include "lp_clock.h"
#include "lp_lz.h"
#include "lp_video.h"

#include "aa_inflate.h"
#include "aa_screen.h"

#include "aa_bench.h"

int aa_inflate_alt(const uint8_t *src, unsigned src_len, uint8_t *dst,
                  unsigned dst_cap);

#define RUNS    10
#define SCALE   3               // a 3x5 digit drawn 9x15
#define LINES   4
#define PITCH   18
#define PANEL_W 176
// Down from the top edge: a television hides the first lines of the picture
// (the first version of this panel started at line 2 and its top line was
// partly lost on the user's set).
#define PANEL_Y 24

// One more byte than the picture needs, so an unpack that runs long shows.
static uint8_t raw[AA_BENCH_RAW_LEN + 1];
static uint8_t good[AA_BENCH_RAW_LEN];      // a known-right copy, to copy from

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

// v in decimal, right-aligned in `width` digit cells, with a point before
// the last `decimals` digits.
static void Number(int x, int y, uint32_t v, unsigned decimals, unsigned width)
{
	char buf[12];
	unsigned n = 0, i;

	do {
		buf[n++] = (char) (v % 10);
		v /= 10;
	} while (v || n <= decimals);
	if (n < width)
		x += (int) (width - n) * 4 * SCALE;
	for (i = n; i-- > 0;) {
		x = Digit(x, y, (unsigned) buf[i]);
		if (decimals && i == decimals) {
			Box(x - 1, y + 4 * SCALE, SCALE, SCALE, ink);
			x += SCALE + 1;
		}
	}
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
	return (uint16_t) ((good[2 * i] << 8) | good[2 * i + 1]);
}

static unsigned Luma(uint16_t c)
{
	return ((c >> 10) & 31) * 2 + ((c >> 5) & 31) * 5 + (c & 31);
}

// Produce the picture's bytes in `raw` by method m. Returns the length, or
// a negative error.
static int Run(unsigned m)
{
	switch (m) {
	case 0:     // variant 1: no longer the default, built as the alternate
		return aa_inflate_alt(aa_bench_packed, sizeof aa_bench_packed, raw,
		                      sizeof raw);
	case 1:     // variant 2: the default
		return aa_inflate(aa_bench_packed, sizeof aa_bench_packed, raw,
		                  sizeof raw);
	case 2:
		LP_LzDecode(raw, aa_bench_lzss, AA_BENCH_RAW_LEN);
		return (int) AA_BENCH_RAW_LEN;
	default:
		memcpy(raw, good, AA_BENCH_RAW_LEN);
		return (int) AA_BENCH_RAW_LEN;
	}
}

void LP_BenchInflate(void)
{
	uint8_t ok[LINES];
	unsigned i, m, lo = 0, hi = 0;
	uint8_t *fb;

	// Each method once, checked; the first right answer is kept to show
	// and to copy from.
	for (m = 0; m < LINES; ++m) {
		int got;

		memset(raw, 0, sizeof raw);
		if (m == LINES - 1 && !ok[0] && !ok[1] && !ok[2])
			memset(good, 0, sizeof good);
		got = Run(m);
		ok[m] = got == (int) AA_BENCH_RAW_LEN &&
		        Fnv1a(raw, AA_BENCH_RAW_LEN) == AA_BENCH_RAW_FNV1A;
		if (ok[m] && m < LINES - 1)
			memcpy(good, raw, AA_BENCH_RAW_LEN);
	}

	// The picture's own 256 colours; entry 0 shows through as the backdrop.
	// The panel borrows its darkest and brightest entries.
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
	memcpy(fb + AA_VIEW_Y * LP_FB_W, good + AA_BENCH_PALETTE,
	       AA_VIEW_W * AA_VIEW_H);
	Box(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, paper);
	LP_FbTouchAll();
	LP_VideoPresent();
	LP_FbTouchAll();            // both VRAM pages have to carry it
	LP_VideoPresent();

	for (;;) {
		for (m = 0; m < LINES; ++m) {
			uint32_t t0 = LP_ClockMS(), ms;
			int y = PANEL_Y + 4 + (int) m * PITCH;

			for (i = 0; i < RUNS; ++i)
				(void) Run(m);
			ms = LP_ClockMS() - t0;     // for RUNS runs
			if (ms == 0)
				ms = 1;

			Box(0, y - 2, PANEL_W, PITCH, paper);
			// ms for ten runs is tenths of a millisecond for one
			Number(4, y, ms, 1, 5);
			Number(84, y,
			       (uint32_t) AA_BENCH_RAW_LEN * RUNS * 1000u / 1024u / ms,
			       0, 5);
			Box(PANEL_W - 18, y, 14, 14, ink);
			if (!ok[m])
				Box(PANEL_W - 15, y + 3, 8, 8, paper);
			LP_VideoPresent();
		}
	}
}

#endif
