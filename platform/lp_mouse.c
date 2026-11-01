// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The XN-110 mouse on the Loopy** (decision D1; notes\docs\mouse.md).
// The port's own: the DS has a stylus, and what a click stands for is
// src/aa_mouse.c's. This file shapes the mouse's motion into the pointer,
// draws the arrow, and holds the frame's targets for the drawing code.
//
// The motion is shaped as loopy-maniac measured it on a real XN-110
// (+X right, +Y **up**, ~145 counts a centimetre, halved to ~70 px/cm),
// with the remainder carried so slow movement is not lost. The arrow is
// one 16 x 16 hardware sprite in the font's own white and dark blue
// (palette bank 0: colours 3 and 11, which never change), in OAM entry 15
// and char cells 32, 33, 40, 41 -- after everything platform/lp_cursor.c
// uses (entries 0-14, cells 0-31).

#include <stdint.h>
#include <string.h>

#include "loopy.h"
#include "aa_mouse.h"
#include "aa_vm.h"
#include "lp_input.h"
#include "lp_mouse.h"
#include "lp_platform.h"
#include "lp_video.h"

#define MOUSE_X_SIGN  1
#define MOUSE_Y_SIGN  (-1)
#define MOUSE_DIV     2

#define ARROW_OAM     15u
#define ARROW_TILE    32u               // cells 32, 33, 40, 41
#define ARROW_PALSLOT 0u                // bank 0: the font's fixed colours
#define INK_FILL      3u                // white
#define INK_EDGE      11u               // the strip's dark blue

static AaMouse mouse;
static int on, rem_x, rem_y;
static uint8_t cells[4][32];

// The arrow, 16 x 16: '#' the edge, 'o' the fill, the tip at (0, 0).
static const char *const arrow[16] = {
	"#...............",
	"##..............",
	"#o#.............",
	"#oo#............",
	"#ooo#...........",
	"#oooo#..........",
	"#ooooo#.........",
	"#oooooo#........",
	"#ooooooo#.......",
	"#oooooooo#......",
	"#ooooo#####.....",
	"#oo#oo#.........",
	"#o#.#oo#........",
	"##..#oo#........",
	"#....#oo#.......",
	".....####.......",
};

static unsigned Ink(char c)
{
	return c == '#' ? INK_EDGE : c == 'o' ? INK_FILL : 0u;
}

// Four 8 x 8 cells, left pixel in the high nibble (the Loopy's order;
// tools/aa_cursor_gen.py swaps the DS's to it).
static void Bake(void)
{
	unsigned q, r, b;

	for (q = 0; q < 4u; ++q) {
		unsigned ox = (q & 1u) * 8u, oy = (q >> 1) * 8u;

		for (r = 0; r < 8u; ++r)
			for (b = 0; b < 4u; ++b) {
				const char *row = arrow[oy + r];

				cells[q][r * 4u + b] = (uint8_t) (Ink(row[ox + 2u * b]) << 4
				                                  | Ink(row[ox + 2u * b + 1u]));
			}
	}
}

void LP_MouseInit(void)
{
	AaMouse_Init(&mouse);
	Bake();
	LP_TileUploadLater(ARROW_TILE, cells[0], 2);
	LP_TileUploadLater(ARROW_TILE + 8u, cells[2], 2);
	on = 0;
	rem_x = rem_y = 0;
}

int LP_MouseOn(void) { return on; }

// A click's choice still pressing its keys is dropped: the title's reset
// (a quit within the few frames a click on No takes could otherwise
// steer the title's own menu, which reads the same cursor).
void LP_MouseCancel(void)
{
	mouse.go.active = 0;
}
int LP_MouseX(void) { return mouse.x; }
int LP_MouseY(void) { return mouse.y; }

int LP_MouseInput(unsigned *held, unsigned *pressed)
{
	int32_t dx, dy;
	uint16_t edges;
	unsigned buttons = 0, now;
	int mx, my;

	*held = 0;
	*pressed = 0;
	// The scan follows the device (platform/lp_video.c): without the
	// switch the mouse's counters stay still.
	if (LP_MousePresent() != on) {
		on = LP_MousePresent();
		LP_VideoScanMouse(on);
	}
	if (!on)
		return 0;
	// With the clock's interrupt held off, which places the arrow from
	// the same counts (LP_MouseTick): between the take and the move it
	// would see neither the motion nor the pointer moved by it.
	{
		uint32_t sr = LP_IrqBlock();

		LP_MouseTake(&dx, &dy, &edges);
		rem_x += MOUSE_X_SIGN * (int) dx;
		rem_y += MOUSE_Y_SIGN * (int) dy;
		mx = rem_x / MOUSE_DIV;
		my = rem_y / MOUSE_DIV;
		rem_x -= mx * MOUSE_DIV;
		rem_y -= my * MOUSE_DIV;
		AaMouse_Move(&mouse, mx, my);
		LP_IrqRestore(sr);
	}
	// A click shorter than a frame is only in the edges: it counts as
	// down for this frame, and up by the next.
	now = LP_MouseHeld() | edges;
	if (now & MOUSE_BTN_LEFT)
		buttons |= AA_MOUSE_LEFT;
	if (now & MOUSE_BTN_RIGHT)
		buttons |= AA_MOUSE_RIGHT;
	*pressed = AaMouse_Keys(&mouse, buttons, held);
	return 1;
}

unsigned LP_MouseTap(void)
{
	return AaMouse_Tap(&mouse);
}

void LP_MouseBegin(void)
{
	AaMouse_Begin(&mouse);
}

unsigned LP_MouseList(AaMouseCurrent current, const void *arg,
                      unsigned prev_key, unsigned next_key, int wraps)
{
	return AaMouse_List(&mouse, current, arg, prev_key, next_key, wraps);
}

unsigned LP_MouseGrid(AaMouseCurrent current, const void *arg, unsigned cols,
                      unsigned horiz_key, unsigned vert_key)
{
	return AaMouse_Grid(&mouse, current, arg, cols, horiz_key, vert_key);
}

void LP_MouseTarget(int x, int y, int w, int h, unsigned kind,
                    unsigned list, unsigned index, unsigned key)
{
	AaMouse_Target(&mouse, x, y, w, h, kind, list, index, key);
}

static int Middle(const AaMouseTarget *t, int *x, int *y)
{
	*x = t->x + t->w / 2;
	*y = t->y + t->h / 2;
	return 1;
}

int LP_MouseFindKey(unsigned key, int *x, int *y)
{
	unsigned i;

	for (i = 0; i < mouse.targets; ++i)
		if (mouse.target[i].kind == AA_MT_KEY && mouse.target[i].key == key)
			return Middle(&mouse.target[i], x, y);
	return 0;
}

int LP_MouseFindItem(unsigned index, int *x, int *y)
{
	unsigned i;

	for (i = 0; i < mouse.targets; ++i)
		if (mouse.target[i].kind != AA_MT_KEY && mouse.target[i].index == index)
			return Middle(&mouse.target[i], x, y);
	return 0;
}

// **The arrow moves every field, not every frame** (the user, perf43:
// choppy in the game, smooth on the title). A frame in the game takes
// several fields on the console, and the arrow placed with it moved as
// seldom. So while it is shown the clock's interrupt places it
// (LP_MouseTick): where the pointer is plus the motion counted since the
// frame took its counts -- where the next frame will put it -- written
// to OAM in the lines below the picture (LP_OamPokeInBlank). The frame
// itself only says whether it is shown.
static volatile uint8_t arrow_live;

static uint32_t ArrowEntry(int x, int y)
{
	return LP_OAM_ENTRY(x, y, LP_OBJ_16X16, ARROW_PALSLOT, 0, 0, ARROW_TILE);
}

void LP_MouseDraw(int hide)
{
	if (!on || hide) {
		arrow_live = 0;
		LP_OamHide(ARROW_OAM);
		return;
	}
	if (!arrow_live)
		LP_OamSet(ARROW_OAM, ArrowEntry(mouse.x, mouse.y));
	arrow_live = 1;
}

// From LP_ClockISR, every tick: the frame's sums done again with the
// counts not yet taken.
void LP_MouseTick(void)
{
	int32_t dx, dy;
	int x, y;

	if (!arrow_live || !LP_MousePeek(&dx, &dy))
		return;
	x = mouse.x + (rem_x + MOUSE_X_SIGN * (int) dx) / MOUSE_DIV;
	y = mouse.y + (rem_y + MOUSE_Y_SIGN * (int) dy) / MOUSE_DIV;
	if (x < 0)
		x = 0;
	if (x > AA_MOUSE_W - 1)
		x = AA_MOUSE_W - 1;
	if (y < 0)
		y = 0;
	if (y > AA_MOUSE_H - 1)
		y = AA_MOUSE_H - 1;
	(void) LP_OamPokeInBlank(ARROW_OAM, ArrowEntry(x, y));
}
