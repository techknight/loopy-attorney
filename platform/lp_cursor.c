// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The Examine screen's cursor**, which on the DS is `sub_02043550(x, y,
// _, prio)`: a 16 x 16 box at (x - 8, y - 8), a vertical line down the
// screen from row 16 to row 175 at the box's column, and a horizontal
// line across the whole width at its row -- twenty-seven OBJ entries out
// of the touch screen's art table, kinds 0x3B..0x3D, in a palette that
// pulses through four blocks (tools/aa_cursor_gen.py has the reading).
//
// The Loopy cannot draw it the same way: its OBJ budget is **128 sprite
// pixels a scanline** on real hardware (loopy-puzzlebobble/docs/vram.md),
// and the horizontal line alone is sixteen sprites wide. So the three
// pieces go to three places:
//
//   * the box is one 16 x 16 hardware sprite;
//   * the vertical line is ten more, stacked -- one sprite wide, so
//     any scanline carries at most the line and the box, 32 pixels;
//   * the horizontal line is **a row of BG0**, every cell the line's
//     tile, with the layer scrolled so that row lands on the cursor's
//     y. BG0 is the one tile layer the VDP will put above the bitmap
//     (PRIORITY_BG0_B; BG1 is always underneath), and nothing else in
//     the port uses it.
//
// Every number -- the 8-pixel offset, rows 16..175, the pulse's
// `(frames >> 2) % 6` folded to 0 1 2 3 2 1 -- is the DS routine's.
// The cursor's own position and clamps are the machine's
// (src/aa_touch_inv.c); this only draws where it is told, and only on
// the frames it is told.

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_touch.h"
#include "aa_gen/aa_cursor_gen.h"

#include "lp_anim.h"
#include "lp_cursor.h"
#include "lp_fade.h"
#include "lp_video.h"

// Char cells 0..31. A 16 x 16 sprite with tile N is cells N, N+1, N+8,
// N+9 (lp_video.h), so the two cursor sprites take tiles 2 and 4 and
// the BG row's cell sits between them at 6; the menus' frame corners
// (below) are tiles 16, 18, 20 and 22. Cell 0 stays empty: it is what
// an untouched BG map cell shows.
#define CELL_BLOCK   32u
#define TILE_BOX     2u
#define TILE_VLINE   4u
#define CELL_HLINE   6u
#define TILE_FRAME   16u            // + 2 per corner

#define OAM_BOX      0u
#define OAM_VLINE    1u             // ten of them, 1..10
#define VLINES       10u
#define VLINE_Y0     16
#define OAM_FRAME    11u            // four corners, 11..14
#define PALSLOT      3u             // the slot both layers point at the bank
#define PALSLOT_FRAME 2u            // the frame's own bank

// **The menus' highlight frame**, sub_0203721C: four 16 x 16 quads at
// the corners of the highlight rectangle -- (x + 5, y), (x + w - 21,
// y), (x + 5, y + h - 16), (x + w - 21, y + h - 16) -- textured with
// the quarters of `sai_1f` (tools/aa_cursor_gen.py). The DS draws it
// round the Talk and Move labels and the command menu's plates; the
// port's plates are the strip's words, so platform/lp_menu.c asks for
// it only while a label row is up.
#define FRAME_INSET_X 5
#define FRAME_INSET_R 21
#define FRAME_SIZE    16

#define OFFSET       8              // (x - 8, y - 8): the box's top-left

static uint8_t cells[CELL_BLOCK][32];
static int cursor_x, cursor_y, examinable, shown, wanted;
static int up;
static unsigned pulse_applied = 0xFFu;
static unsigned bank_cursor, bank_frame;
static int frame_up;

// One register holds both sprites' banks (LP_ObjSubpal sets all four
// slots), so whichever of the two changes writes both.
static void Subpal(void)
{
	LP_ObjSubpal(0, 0, 1, bank_frame, bank_cursor);
}

int LP_CursorUp(void) { return up; }
int LP_CursorExaminable(void) { return up && examinable; }

void LP_CursorInit(void)
{
	memset(cells, 0, sizeof cells);
	memcpy(cells[TILE_BOX], aa_cursor_box[0], 32);
	memcpy(cells[TILE_BOX + 1], aa_cursor_box[1], 32);
	memcpy(cells[TILE_BOX + 8], aa_cursor_box[2], 32);
	memcpy(cells[TILE_BOX + 9], aa_cursor_box[3], 32);
	memcpy(cells[TILE_VLINE], aa_cursor_vline[0], 32);
	memcpy(cells[TILE_VLINE + 1], aa_cursor_vline[1], 32);
	memcpy(cells[TILE_VLINE + 8], aa_cursor_vline[2], 32);
	memcpy(cells[TILE_VLINE + 9], aa_cursor_vline[3], 32);
	memcpy(cells[CELL_HLINE], aa_cursor_hline, 32);
	{
		unsigned k;

		for (k = 0; k < 4u; ++k) {
			unsigned t = TILE_FRAME + 2u * k;

			memcpy(cells[t], aa_frame_cells[k][0], 32);
			memcpy(cells[t + 1], aa_frame_cells[k][1], 32);
			memcpy(cells[t + 8], aa_frame_cells[k][2], 32);
			memcpy(cells[t + 9], aa_frame_cells[k][3], 32);
		}
	}
	// The layers are up by now, so the copy waits for a blanking.
	LP_TileUploadLater(0, cells, CELL_BLOCK);
	up = 0;
	wanted = 0;
}

void AaPort_ExamineCursor(int x, int y, int is_examinable, int is_shown)
{
	cursor_x = x;
	cursor_y = y;
	examinable = is_examinable;
	shown = is_shown;
	wanted = 1;
}

static void Row(int on)
{
	unsigned cx;
	uint16_t cell = on ? LP_BG_CELL(CELL_HLINE, PALSLOT, 0, 0) : 0;

	for (cx = 0; cx < LP_BG_COLS; ++cx)
		LP_Bg0Cell(cx, 0, cell);
}

static void Hide(void)
{
	unsigned i;

	if (!up)
		return;
	up = 0;
	for (i = 0; i <= VLINES; ++i)
		LP_OamHide(i);
	Row(0);
	LP_AnimReserveBanks(0);
	pulse_applied = 0xFFu;
}

// sub_02043550's palette step: (frames >> 2) % 6, and 4 and 5 fold back
// to 2 and 1.
static unsigned Pulse(const AaGlobals *g)
{
	unsigned n = (unsigned) (g->frames >> 2) % 6u;

	return n > 3u ? 6u - n : n;
}

void LP_CursorDraw(const AaGlobals *g)
{
	unsigned base, bank, pulse, i;
	int bx, by;

	if (!wanted || !shown || !g) {
		wanted = 0;
		Hide();
		return;
	}
	wanted = 0;
	if (!up) {
		up = 1;
		LP_AnimReserveBanks(1);
		Row(1);
	}
	base = LP_AnimReservedBase();
	bank = base / LP_PAL_BANK_SIZE;
	bank_cursor = bank;
	Subpal();
	LP_BgSubpal(0, 0, 1, 2, bank);
	pulse = Pulse(g);
	if (pulse != pulse_applied) {
		pulse_applied = pulse;
		for (i = 1; i < AA_CURSOR_COLOURS; ++i)
			LP_PalSetFaded(base + i, aa_cursor_pal[pulse][i]);
	}
	bx = cursor_x - OFFSET;
	by = cursor_y - OFFSET;
	LP_OamSet(OAM_BOX, LP_OAM_ENTRY(bx, by, LP_OBJ_16X16, PALSLOT, 0, 0, TILE_BOX));
	for (i = 0; i < VLINES; ++i)
		LP_OamSet(OAM_VLINE + i,
		          LP_OAM_ENTRY(bx, VLINE_Y0 + (int) i * 16, LP_OBJ_16X16,
		                       PALSLOT, 0, 0, TILE_VLINE));
	// The line is row AA_CURSOR_LINE of map row 0, and the VDP shows map
	// row (screen row + scroll) on each line, so a scroll of -(y - 8)
	// puts map row 0's top on the box's top and the line on screen row
	// y - 8 + AA_CURSOR_LINE, as the DS's line sprite at (.., y - 8) has
	// it. The scroll was AA_CURSOR_LINE - (y - 8), which put the line on
	// the box's top edge, seven rows above the vertical line's crossing
	// (the user's photos, perf43).
	LP_Bg0Scroll(0, (uint16_t) ((0 - by) & 0xFF));
}

void LP_FrameShow(int x, int y, int w, int h, unsigned bank)
{
	static const int dx[4] = { FRAME_INSET_X, -FRAME_INSET_R, FRAME_INSET_X, -FRAME_INSET_R };
	static const int dy[4] = { 0, 0, -FRAME_SIZE, -FRAME_SIZE };
	unsigned k;

	if (!frame_up || bank != bank_frame) {
		bank_frame = bank;
		Subpal();
		for (k = 1; k < 16u; ++k)
			LP_PalSetFaded(bank * LP_PAL_BANK_SIZE + k, aa_frame_pal[k]);
		frame_up = 1;
	}
	for (k = 0; k < 4u; ++k) {
		int cx = x + (dx[k] < 0 ? w + dx[k] : dx[k]);
		int cy = y + (dy[k] < 0 ? h + dy[k] : dy[k]);

		// Past an edge the corner is hidden, as the DS's 3D engine
		// clips it: the OAM's x is nine bits, and the record's return
		// rides the frame out to x 259 -- which came back in at the
		// left edge on the console (the user, 2026-09-26).
		if (cx >= LP_FB_W || cx <= -16 || cy >= LP_FB_H || cy <= -16) {
			LP_OamHide(OAM_FRAME + k);
			continue;
		}
		LP_OamSet(OAM_FRAME + k,
		          LP_OAM_ENTRY(cx, cy, LP_OBJ_16X16, PALSLOT_FRAME, 0, 0,
		                       TILE_FRAME + 2u * k));
	}
}

void LP_FrameHide(void)
{
	unsigned k;

	if (!frame_up)
		return;
	frame_up = 0;
	for (k = 0; k < 4u; ++k)
		LP_OamHide(OAM_FRAME + k);
}
