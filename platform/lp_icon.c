// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The item icon window** -- opcodes 13 and 14, sub_02030290 (the core's
// AaFrame_IconWindow, src/aa_frame.c): a box that grows a cell a frame
// on the text layer, from cell 0x21 rightwards (style 0) or from cell
// 0x3E leftwards (style 1), and the item's 64 x 64 icon shown inside it
// once it is full, at (16, 16) or (176, 16) (sub_020300F4's two OAM
// records; notes\docs\script_vm.md).
//
// The box (sub_0202FF68, sub_0202FDDC): for a level n, the corners 0x30,
// 0x32, 0x35, 0x37, n cells of the edges 0x31 (top), 0x36 (bottom), 0x33
// and 0x34 (the sides), and n x n of the fill 0x38 -- the same 4bpp tile
// block the dialogue box is cut from (state3_sub0's second transfer), so
// tools/aa_window_gen.py carries these nine beside the box's own and
// they draw through the same ink map, into the same text bank.
//
// The icon: the item's icon block from the pack (the one the record
// screen draws in its grid), composited into the framebuffer with a
// palette bank of its own, reserved from the objects' four while it is
// up (platform/lp_anim.h: a screen that needs sixteen colours over a
// scene that is still showing). The DS's sprite palette 1 is what this
// stands for.
//
// The text layer's scroll (the window's slide) is not applied to the
// box: the icon window is only ever up while the dialogue box rests.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_vm.h"
#include "aa_gen/aa_window_gen.h"

#include "lp_anim.h"
#include "lp_fade.h"
#include "lp_icon.h"
#include "lp_port.h"
#include "lp_video.h"

#define ICON_SIDE       64u
#define ICON_BYTES      (ICON_SIDE * ICON_SIDE / 2u + 32u)
#define BOX_CELL0_X     1               /* cell 0x21: column 1, row 1 */
#define BOX_CELL0_Y     1
#define BOX_RIGHT_COL   30              /* cell 0x3E: column 30, row 1 */
#define ICON_X0         16
#define ICON_X1         176
#define ICON_Y          16

// The nine tiles by their place: TL, T, TR, L, R, BL, B, BR, fill --
// tiles 0x30..0x38 in that order (aa_iconbox_tile[t - 0x30]).
enum { T_TL, T_T, T_TR, T_L, T_R, T_BL, T_B, T_BR, T_FILL };

static uint8_t icon[ICON_BYTES];
static unsigned icon_item = 0xFFFFu, icon_style;
static int icon_have, icon_shown;
static int box_on;
static unsigned box_level, box_style;
static int bank_held;
static unsigned loads;
static int last_result;

int LP_IconUp(void) { return box_on || icon_shown; }
unsigned LP_IconLoads(void) { return loads; }
int LP_IconLastResult(void) { return last_result; }

void AaPort_IconLoad(unsigned item, unsigned style)
{
	icon_style = style & 1u;
	if (item == icon_item && icon_have)
		return;
	icon_have = 0;
	icon_item = item;
	if (!AaPack_ItemHas(item)) {
		last_result = -1;
		LP_PortTrap(LP_TRAP_ICON);
		return;
	}
	last_result = AaPack_ItemBlock(item, AA_ITEM_ICON, icon, sizeof icon);
	if (last_result < 0) {
		LP_PortTrap(LP_TRAP_ICON);
		return;
	}
	icon_have = 1;
	loads++;
}

void AaPort_IconBox(unsigned level, unsigned style)
{
	box_on = 1;
	box_level = level > 8u ? 8u : level;
	box_style = style & 1u;
}

// Every growing frame clears the map before drawing the box again; the
// port draws from scratch each frame, so this only takes the box down
// until IconBox puts it back.
void AaPort_IconBoxClear(void)
{
	box_on = 0;
}

void AaPort_IconShown(int shown)
{
	icon_shown = shown != 0;
}

// The tear-down's last act: the corners cleared, the box gone.
void AaPort_IconCorners(void)
{
	box_on = 0;
	icon_shown = 0;
	if (bank_held) {
		bank_held = 0;
		LP_AnimReserveBanks(0);
	}
}

// One 4bpp tile through the window's ink map (as platform/lp_window.c
// draws a name tag).
static void Tile(unsigned t, int x, int y)
{
	const uint8_t *raw = aa_iconbox_tile[t];
	uint8_t *fb = LP_Fb();
	unsigned row, b;

	if (x < 0 || x + 8 > LP_FB_W)
		return;
	for (row = 0; row < 8; ++row) {
		int yy = y + (int) row;
		uint8_t *dst;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		dst = fb + yy * LP_FB_W + x;
		for (b = 0; b < 4; ++b) {
			unsigned v = raw[row * 4 + b];
			uint8_t c;

			c = aa_window_ink[v & 15u];
			if (c)
				dst[b * 2] = c;
			c = aa_window_ink[v >> 4];
			if (c)
				dst[b * 2 + 1] = c;
		}
	}
}

static void BoxDraw(void)
{
	unsigned n = box_level, r, c;
	int col0 = box_style ? BOX_RIGHT_COL - (int) n - 1 : BOX_CELL0_X;
	int row0 = BOX_CELL0_Y;

	for (r = 0; r <= n + 1u; ++r) {
		int y = (row0 + (int) r) * 8;

		for (c = 0; c <= n + 1u; ++c) {
			int x = (col0 + (int) c) * 8;
			unsigned t;

			if (r == 0)
				t = c == 0 ? T_TL : (c == n + 1u ? T_TR : T_T);
			else if (r == n + 1u)
				t = c == 0 ? T_BL : (c == n + 1u ? T_BR : T_B);
			else
				t = c == 0 ? T_L : (c == n + 1u ? T_R : T_FILL);
			Tile(t, x, y);
		}
	}
	LP_FbTouch(col0 * 8, row0 * 8, ((int) n + 2) * 8, ((int) n + 2) * 8);
}

static void IconDraw(void)
{
	uint8_t *fb = LP_Fb();
	const uint8_t *pal = icon + ICON_SIDE * ICON_SIDE / 2u;
	unsigned base, i, y;
	int x0 = icon_style ? ICON_X1 : ICON_X0;

	if (!bank_held) {
		bank_held = 1;
		LP_AnimReserveBanks(1);
	}
	base = LP_AnimReservedBase();
	for (i = 1; i < 16u; ++i)
		LP_PalSetFaded(base + i, (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]));
	for (y = 0; y < ICON_SIDE; ++y) {
		const uint8_t *src = icon + y * (ICON_SIDE / 2u);
		uint8_t *dst = fb + (ICON_Y + (int) y) * LP_FB_W + x0;
		unsigned x;

		for (x = 0; x < ICON_SIDE; ++x) {
			unsigned v = (src[x >> 1] >> ((x & 1u) * 4u)) & 15u;

			if (v)
				dst[x] = (uint8_t) (base + v);
		}
	}
	LP_FbTouch(x0, ICON_Y, (int) ICON_SIDE, (int) ICON_SIDE);
}

void LP_IconDraw(void)
{
	if (box_on)
		BoxDraw();
	if (icon_shown && icon_have)
		IconDraw();
	else if (bank_held && !icon_shown) {
		bank_held = 0;
		LP_AnimReserveBanks(0);
	}
}
