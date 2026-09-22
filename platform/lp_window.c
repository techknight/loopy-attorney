// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The dialogue box.
//
// The original draws it as a **nine-patch on the script context's
// tilemap** -- `sub_0201AA98` writes one byte a cell from a table in the
// ARM9, rows 16 to 23 of 32 cells, which is y = 128..191 across the whole
// screen (`notes\docs\text.md`, and the table is in
// `tools/aa_window_gen.py`). Opcode `1C` mode 0 shows it and loads its
// palette; modes 1 and 4 clear those same map words.
//
// The port composites instead of scrolling a tilemap, so "show" and
// "clear" are a flag here and the box is laid down each frame under the
// text. Two things make that affordable:
//
//   * the box uses **four colours** -- 0 transparent, and three that fit
//     in the text layer's own bank at entries 13..15, so the window costs
//     the port no palette at all (which matters: see D11 in
//     `notes\decisions-needed.md`);
//   * its body is one flat tile, so six of the eight rows are a memset.
//
// **The slide** (opcode `1C` modes 2 and 3) scrolls the layer rather than
// moving anything: the display record's `text_scroll_y` runs from `0x1AF`
// to 0 in 21 frames, four lines at a time, and the box rises with it.
// That is honoured here. The **text canvas does not move with it yet** --
// on the DS both are on the same layer and one scroll register carries
// them; here the canvas has a placement of its own (platform/lp_text.c).
//

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"

#include "lp_video.h"
#include "lp_window.h"

#include "aa_window_gen.h"

static int shown;
static unsigned draws;

unsigned LP_WindowDraws(void) { return draws; }
int LP_WindowShown(void) { return shown; }

void AaPort_WindowShow(void)
{
	unsigned i;

	shown = 1;
	for (i = 0; i < AA_WINDOW_COLOURS; ++i)
		LP_PalSet(aa_window_colour[i].at, aa_window_colour[i].rgb);
}

void AaPort_WindowClear(void)
{
	shown = 0;
}

// Sub-command 43 clears `0x140` words from `+0x40` of the same map -- rows
// 2 to 11, which is the item icon's box, not this one. Nothing of the
// dialogue box changes.
void AaPort_BoxClear(void)
{
}

// One 8x8 cell, a byte a pixel with 0 transparent.
static void Cell(const uint8_t *px, int x, int y)
{
	uint8_t *fb = LP_Fb();
	unsigned row, col;

	for (row = 0; row < 8; ++row) {
		int yy = y + (int) row;
		uint8_t *dst;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		dst = fb + yy * LP_FB_W + x;
		for (col = 0; col < 8; ++col) {
			uint8_t c = px[row * 8 + col];

			if (c && x + (int) col >= 0 && x + (int) col < LP_FB_W)
				dst[col] = c;
		}
	}
}

void LP_WindowDraw(const AaDisplay *d)
{
	int dy = 0;
	unsigned r, c;
	int top;

	if (!shown)
		return;
	// The layer's scroll, in the original's terms: 0 is home and 0x1AF is
	// 81 lines down (the slide comes up four a frame from there).
	if (d && d->text_scroll_y)
		dy = (int) (0x200u - d->text_scroll_y);
	top = AA_WINDOW_ROW0 * 8 + dy;
	if (top >= LP_FB_H)
		return;

	for (r = 0; r < AA_WINDOW_ROWS; ++r) {
		int y = top + (int) r * 8;

		if (y >= LP_FB_H || y + 8 <= 0)
			continue;
		for (c = 0; c < AA_WINDOW_COLS; ++c) {
			unsigned tile = aa_window_map[r][c];

			if (!tile)
				continue;               // cell 0 is nothing
			Cell(aa_window_tile[tile], (int) c * 8, y);
		}
	}
	LP_FbTouch(0, top, AA_WINDOW_COLS * 8, AA_WINDOW_ROWS * 8);
	draws++;
}
