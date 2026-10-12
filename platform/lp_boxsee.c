// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The see-through dialogue box (LP_BOX_SEE).
//
// The DS blends its box with the scene under it: the box at full weight
// plus seven sixteenths of what lies below (BLDCNT 0x1D42, BLDALPHA
// 0x071F), so the floor plan's window and a character's hands show dimly
// through. The Loopy cannot blend a bitmap with itself, but its VDP can
// **average two screens**, A and B (blend mode 1). So while the box is
// see-through:
//
//   * the bitmap and both OBJ engines go to both screens, where the
//     average of a pixel with itself is the pixel;
//   * the box's inside is not drawn in the bitmap (platform/lp_window.c),
//     so the scene is there;
//   * a BG0 layer over the box's eight rows sends the box's own blue to
//     screen B only, so there the scene and the blue average: half the
//     scene plus half the blue, where the DS has seven sixteenths and all
//     of it -- near enough by eye, and nothing times anything;
//   * where the bitmap draws the box's frame, the name tag's join, the
//     text or the arrow (the bank-0 colours, 1-15 bar the body's) the
//     layer has a hole, so those are averaged with themselves and stay
//     crisp.
//
// Nothing changes part-way down the screen, so nothing depends on when
// an interrupt is taken (a first trial swapped the palette with IRQ0 and
// the frame copy's DMA bursts, which hold the CPU for lines at a time,
// put snow and undimmed lines on the console). Tile VRAM is written only
// in the blank: a cell is remade there from the frame going up, the cells
// the text, the arrow and the tag touched first and a few more each
// blank in turn, so every cell is looked at again within a few frames.

#include <stdint.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_video.h"
#include "lp_window.h"

#ifndef LP_BOX_SEE
#define LP_BOX_SEE 0
#endif

#define ROW0 16u                        // the box's map rows 16-23
#define ROWS 8u
#define COLS 32u
#define CELLS (ROWS * COLS)
#define CELL_SOLID 48u                  // char cell: all the box's blue
#define CELL0 64u                       // char cells 64-319: one a map cell
#define SCREEN_B (1u << 11)             // the map cell's screen select
#define CAP 32u                         // cells remade a blank
#define ROLL 8u                         // of which, at least, in turn

static uint32_t dirty[CELLS / 32u];
static unsigned roll, rolled;           // the turn, and cells since a full mark
static int drawn, drawn_was, want, on, built;
static unsigned body = 0x100u;
static uint8_t solid_ok;

int LP_BoxSeeOn(void)
{
	return on;
}

void LP_BoxSeeDirtyAll(void)
{
	unsigned i;

	for (i = 0; i < CELLS / 32u; ++i)
		dirty[i] = 0xFFFFFFFFu;
	rolled = 0;
	built = 0;
}

// The screen rectangle's cells, to be remade at the next blank.
void LP_BoxSeeDirty(int x, int y, int w, int h)
{
	int r0, r1, c0, c1, r, c;

	if (!LP_BOX_SEE || w <= 0 || h <= 0)
		return;
	r0 = y / 8 - (int) ROW0;
	r1 = (y + h - 1) / 8 - (int) ROW0;
	c0 = x / 8;
	c1 = (x + w - 1) / 8;
	if (r0 < 0) r0 = 0;
	if (r1 >= (int) ROWS) r1 = (int) ROWS - 1;
	if (c0 < 0) c0 = 0;
	if (c1 >= (int) COLS) c1 = (int) COLS - 1;
	for (r = r0; r <= r1; ++r)
		for (c = c0; c <= c1; ++c) {
			unsigned k = (unsigned) r * COLS + (unsigned) c;

			dirty[k >> 5] |= 1u << (k & 31u);
		}
}

// Each frame, before it is drawn: whether the box is drawn at all this
// frame, whether it may be see-through, and its body's palette entry.
void LP_BoxSeeFrame(int box_drawn, int may, unsigned body_index)
{
	drawn = box_drawn;
	want = may;
	if (body_index != body) {
		body = body_index & 0xFFu;
		solid_ok = 0;
		LP_BoxSeeDirtyAll();
	}
	if (drawn && !drawn_was)
		LP_BoxSeeDirtyAll();    // what the cells knew was another screen's
	drawn_was = drawn;
}

// One cell from the frame going up: a hole wherever the bitmap has the
// box's frame, the tag, the text or the arrow, the blue elsewhere.
static void Remake(unsigned k)
{
	const uint8_t *fb = LP_Fb();
	unsigned r = k / COLS, c = k % COLS, y, x, holes = 0;
	uint8_t cell[32];
	uint8_t b = (uint8_t) (body & 15u);

	for (y = 0; y < 8u; ++y) {
		const uint8_t *src = fb + ((ROW0 + r) * 8u + y) * LP_FB_W + c * 8u;

		for (x = 0; x < 8u; x += 2u) {
			unsigned p0 = src[x], p1 = src[x + 1u];
			unsigned n0 = (p0 && p0 < 16u && p0 != body) ? 0u : b;
			unsigned n1 = (p1 && p1 < 16u && p1 != body) ? 0u : b;

			holes += (n0 == 0u) + (n1 == 0u);
			cell[y * 4u + x / 2u] = (uint8_t) (n0 << 4 | n1);
		}
	}
	if (!holes) {
		LP_Bg0Cell(c, ROW0 + r, (uint16_t) (CELL_SOLID | SCREEN_B));
		return;
	}
	LP_TileUpload4(CELL0 + k, cell, 1);
	LP_Bg0Cell(c, ROW0 + r, (uint16_t) ((CELL0 + k) | SCREEN_B));
}

static void Config(int see)
{
	if (see) {
		VDP.BLEND = BLEND_MATH_HALF;
		VDP.SCREENPRIO = BLEND_MATH_ADD | SCREEN_A_ENABLE | SCREEN_B_ENABLE
		               | PRIORITY_BM_A | PRIORITY_BG0_B | PRIORITY_OBJ0_A;
		VDP.LAYER_CTRL = LAYER_SCREEN(3, 3, 3, 3)
		               | LAYER_ENABLE_BG0 | LAYER_ENABLE_BG1
		               | LAYER_ENABLE_OBJ0 | LAYER_ENABLE_OBJ1
		               | LAYER_ENABLE_BM0;
		return;
	}
	// platform/lp_video.c's own (LP_VideoInit).
	VDP.BLEND = BLEND_MATH;
	VDP.SCREENPRIO = BLEND_MATH_ADD | SCREEN_A_ENABLE
	               | PRIORITY_BM_A | PRIORITY_BG0_B | PRIORITY_OBJ0_A;
	VDP.LAYER_CTRL = LAYER_SCREEN(LAYER_SCREEN_A, LAYER_SCREEN_A,
	                              LAYER_SCREEN_A, LAYER_SCREEN_A)
	               | LAYER_ENABLE_BG0 | LAYER_ENABLE_BG1
	               | LAYER_ENABLE_OBJ0 | LAYER_ENABLE_OBJ1
	               | LAYER_ENABLE_BM0;
}

// In the blank, with the frame just drawn going up (platform/lp_video.c,
// before BG0's map is published).
void LP_BoxSeeVblank(int shaken)
{
	unsigned n = 0, i, k;
	int see;

	if (!LP_BOX_SEE)
		return;
	if (!solid_ok && body < 16u) {
		uint8_t cell[32];
		uint8_t v = (uint8_t) ((body & 15u) << 4 | (body & 15u));

		for (i = 0; i < 32u; ++i)
			cell[i] = v;
		LP_TileUpload4(CELL_SOLID, cell, 1);
		solid_ok = 1;
	}
	if (drawn) {
		// The cells asked for first, then the turn.
		for (i = 0; i < CELLS / 32u && n < CAP - ROLL; ++i)
			while (dirty[i] && n < CAP - ROLL) {
				uint32_t m = dirty[i];
				unsigned bit = 0;

				while (!(m & 1u)) {
					m >>= 1;
					++bit;
				}
				dirty[i] &= ~(1u << bit);
				Remake(i * 32u + bit);
				++n;
			}
		for (; n < CAP; ++n) {
			k = roll;
			roll = (roll + 1u) % CELLS;
			dirty[k >> 5] &= ~(1u << (k & 31u));
			Remake(k);
			if (rolled < CELLS)
				++rolled;
		}
		if (rolled >= CELLS) {
			for (i = 0; i < CELLS / 32u && !dirty[i]; ++i)
				;
			if (i == CELLS / 32u)
				built = 1;
		}
	} else {
		built = 0;
	}
	// On for the page going up when the game asked for it and every cell
	// has been made -- or it was on, and this frame was drawn see-through.
	see = drawn && want && !shaken && body < 16u && (on || built);
	if (see && !on) {
		// The Examine cursor's line leaves BG0 scrolled; its shadow went
		// out earlier in this blank, so the registers as well.
		LP_Bg0Scroll(0, 0);
		VDP.BG_SCROLL[0] = 0;
		VDP.BG_SCROLL[1] = 0;
	}
	if (see || on)
		Config(see);
	on = see;
}
