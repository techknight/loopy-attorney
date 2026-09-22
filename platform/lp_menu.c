// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The investigation's two menus**: the Talk screen's topic labels and
// the Move screen's place labels.
//
// They are one screen twice. The DS draws both from the same 128 x 32
// 4bpp container at two bases, tests both with the same rectangle out of
// the same sixteen-record table, and **marks the selected one the same
// way** -- by swapping its palette, not by drawing a cursor on it. That
// last is the third place this port has found that mechanism, after the
// choice answers (D15) and before it expected to.
//
// So this file takes which menu it is and does the rest identically:
//
//     src\aa_slots.h    where a label sits, by how many there are
//     src\aa_pack.h     the label's pixels and the menu's five palettes
//     this              the blit, and which one is gold
//
// What it does **not** do is decide anything. The list, the cursor and
// the outcome are the core's (src\aa_move.c, src\aa_talk.c), and where
// the cursor goes is the pointer's (src\aa_pointer.h). This is the
// pixels only.

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_pointer.h"
#include "aa_screen.h"
#include "aa_slots.h"

#include "lp_anim.h"
#include "lp_fade.h"
#include "lp_menu.h"
#include "lp_video.h"

// The label's own shape. Declared here the way platform/lp_choice.c
// declares the answer plate's, because the generated AA_PACK_LABEL_*
// live in src/aa_gen and the port layer reads the pack through
// src/aa_pack.h. AaPack_LabelWidth() and its pair check these against
// what was baked, so a mismatch is caught rather than drawn.
#define LABEL_W 128u
#define LABEL_H 32u
#define BYTES   (LABEL_W * LABEL_H / 2u)        // 0x800, 4 bits a pixel

static uint8_t art[AA_SLOTS_MAX][BYTES];
static unsigned loaded;
static int is_talk;
static int last_result;
static int drew;

unsigned LP_MenuLoaded(void) { return loaded; }
int LP_MenuLastResult(void) { return last_result; }
int LP_MenuUp(void) { return loaded != 0; }

// The two palettes a menu needs at once: plain, and **the selected
// one**. Same shape as the choice screen's, and for the same reason --
// both are on screen together, so both want a bank (D15).
static void Palette(void)
{
	const uint16_t *(*pal)(unsigned) = is_talk ? AaPack_TalkPalette
	                                           : AaPack_MovePalette;
	unsigned base = LP_AnimReservedBase();
	unsigned i;

	for (i = 0; i < 16u; ++i) {
		LP_PalSetFaded(base + i, pal(AA_LABEL_PAL_PLAIN)[i]);
		LP_PalSetFaded(base + LP_PAL_BANK_SIZE + i,
		               pal(AA_LABEL_PAL_ON)[i]);
	}
}

int LP_MenuOpen(int talk, const uint8_t *numbers, unsigned count)
{
	unsigned i;

	if (!numbers || count == 0 || count > AA_SLOTS_MAX)
		return 0;
	// **The shape this file declared, against the shape that was
	// baked.** Cheap, once a menu opens, and it turns "the generator
	// changed and nobody told the backend" from a screen of garbage
	// into a menu that does not come up.
	if (AaPack_LabelWidth() != LABEL_W || AaPack_LabelHeight() != LABEL_H
	    || AaPack_LabelRaw() != BYTES)
		return 0;
	is_talk = talk != 0;
	for (i = 0; i < count; ++i) {
		last_result = talk ? AaPack_TalkLabel(numbers[i], art[i], BYTES)
		                   : AaPack_MoveLabel(numbers[i], art[i], BYTES);
		if (last_result < 0)
			return 0;       // a number the pack does not carry
	}
	loaded = count;
	LP_AnimReserveBanks(2);         // plain and selected
	Palette();
	return 1;
}

void LP_MenuClose(void)
{
	if (!loaded)
		return;
	loaded = 0;
	LP_AnimReserveBanks(0);
	if (drew) {
		LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
		drew = 0;
	}
}

// One label into the frame: 4bpp, low nibble the left pixel, index 0
// transparent -- the same form platform/lp_choice.c draws an answer
// from, and platform/lp_layer2.c the gavel. `on` picks the second
// reserved bank, which is the original's own mark for the selection.
static void Blit(const uint8_t *block, int x0, int y0, int on)
{
	uint8_t *fb = LP_Fb();
	unsigned base = LP_AnimReservedBase() + (on ? LP_PAL_BANK_SIZE : 0u);
	unsigned y;

	for (y = 0; y < LABEL_H; ++y) {
		const uint8_t *src = &block[y * (LABEL_W / 2u)];
		int yy = y0 + (int) y;
		unsigned x;

		if (yy < 0 || yy >= AA_VIEW_H)
			continue;
		for (x = 0; x < LABEL_W; x += 2u) {
			int xx = x0 + (int) x;
			uint8_t b = *src++;

			if (xx < 0 || xx + 1 >= AA_VIEW_W)
				continue;
			if (b & 15u)
				fb[yy * LP_FB_W + xx] =
				        (uint8_t) (base + (b & 15u));
			if (b >> 4)
				fb[yy * LP_FB_W + xx + 1] =
				        (uint8_t) (base + (b >> 4));
		}
	}
}

void LP_MenuDraw(unsigned selected)
{
	unsigned i;

	if (!loaded)
		return;
	// Whatever the labels covered last frame comes back first, the rule
	// every overlay in this port follows.
	if (drew)
		LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
	for (i = 0; i < loaded; ++i) {
		int16_t x, y, w, h;

		// **The original's own layout**, chosen by how many entries
		// the list has: src\aa_slots.c, and the x is the menu's --
		// topics at the left of the screen, places at the right
		// beside their thumbnails.
		if (!AaSlots_Rect(is_talk ? AA_SLOT_TALK_X : AA_SLOT_MOVE_X,
		                  loaded, i, &x, &y, &w, &h))
			continue;
		Blit(art[i], x, y, i == selected);
	}
	LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
	drew = 1;
}
