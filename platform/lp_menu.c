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
#include "aa_anim.h"
#include "aa_inflate.h"
#include "aa_move.h"
#include "aa_pointer.h"
#include "aa_screen.h"
#include "aa_slots.h"
#include "aa_talk.h"
#include "aa_vm.h"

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

// The Move screen's thumbnail: 128 x 128 at four bits (decision D10),
// with **a palette of its own** -- each was quantised on its own pixels,
// so it cannot share the labels'.
#define THUMB_W 128u
#define THUMB_H 128u
#define THUMB_BYTES (THUMB_W * THUMB_H / 2u)    // 0x2000

static uint8_t art[AA_SLOTS_MAX][BYTES];
static uint8_t thumb[THUMB_BYTES];
static int thumb_place = -1;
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
	thumb_place = -1;
	LP_AnimReserveBanks(0);
	if (drew) {
		LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
		drew = 0;
	}
}

// **The Move screen's thumbnail**, and it takes the third reserved bank
// because its sixteen colours are its own.
//
// D11 gave the cast four banks; a Move screen spends three of them --
// the labels plain, the labels selected, and this -- which leaves one,
// and the investigation's menus have no character up.
int LP_MenuThumb(unsigned place)
{
	const uint16_t *pal = 0;
	unsigned base, i;

	if (!loaded || is_talk)
		return 0;
	last_result = AaPack_Thumb(place, thumb, sizeof thumb, &pal);
	if (last_result < 0 || !pal)
		return 0;
	LP_AnimReserveBanks(3);
	Palette();                      // the two label banks again, moved
	base = LP_AnimReservedBase() + 2u * LP_PAL_BANK_SIZE;
	for (i = 0; i < 16u; ++i)
		LP_PalSetFaded(base + i, pal[i]);
	thumb_place = (int) place;
	return 1;
}

// A 4bpp block of any width into the frame, which the labels and the
// thumbnail share. Index 0 is transparent either way.
static void BlitAt(const uint8_t *block, unsigned bw, unsigned bh,
                   int x0, int y0, unsigned base)
{
	uint8_t *fb = LP_Fb();
	unsigned y;

	for (y = 0; y < bh; ++y) {
		const uint8_t *src = &block[y * (bw / 2u)];
		int yy = y0 + (int) y;
		unsigned x;

		if (yy < 0 || yy >= AA_VIEW_H)
			continue;
		for (x = 0; x < bw; x += 2u) {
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
	// The thumbnail first, so a label overlapping it wins -- which is
	// the order the DS's layers have it in, the labels being sprites
	// over the picture.
	//
	// **Where it goes is a stand-in and says so.** The labels' own x
	// and y are the ROM's (src\aa_slots.c); the thumbnail's have not
	// been read yet, and 128 wide beside a label at 110 leaves exactly
	// the screen's left-hand 110 for it, centred in the 192. That is an
	// inference from the two numbers either side of it, not a reading,
	// and notes\todo.md carries it as one.
	if (thumb_place >= 0)
		BlitAt(thumb, THUMB_W, THUMB_H,
		       (AA_SLOT_MOVE_X + AA_SLOT_X_BIAS - (int) THUMB_W) / 2,
		       (AA_VIEW_H - (int) THUMB_H) / 2,
		       LP_AnimReservedBase() + 2u * LP_PAL_BANK_SIZE);
	for (i = 0; i < loaded; ++i) {
		int16_t x, y, w, h;

		// **The original's own layout**, chosen by how many entries
		// the list has: src\aa_slots.c, and the x is the menu's --
		// topics at the left of the screen, places at the right
		// beside their thumbnails.
		if (!AaSlots_Rect(is_talk ? AA_SLOT_TALK_X : AA_SLOT_MOVE_X,
		                  loaded, i, &x, &y, &w, &h))
			continue;
		BlitAt(art[i], LABEL_W, LABEL_H, x, y,
		       LP_AnimReservedBase()
		       + (i == selected ? LP_PAL_BANK_SIZE : 0u));
	}
	LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
	drew = 1;
}

// -- driven by the touch machine ----------------------------------------
//
// Which layout the machine last asked for (AaPort_TouchLayout), and the
// numbers the open menu was built from, so the Move thumbnail can
// follow the cursor without asking the list again.
#define LAYOUT_MOVE 7u
#define LAYOUT_TALK 8u

static unsigned layout_wanted;
static uint8_t numbers[AA_SLOTS_MAX];
static unsigned selected;

void LP_MenuLayout(unsigned layout) { layout_wanted = layout; }
unsigned LP_MenuSelected(void) { return selected; }

// The Talk screen's list, the way state 08 reads it (src/aa_touch_inv.c,
// AaTouch_State08): the first live record for the room whose key is the
// character in it, and its live topics -- which are always the first
// `count` of the four (a census of the 129 records: no gap before a
// live one).
static unsigned TalkNumbers(const AaGlobals *g)
{
	int record = AaTalk_Find(g, g->character ? g->character->character : 0);
	unsigned count, i;

	if (record < 0)
		return 0;
	count = AaTalk_Count(g, (unsigned) record);
	if (count > AA_SLOTS_MAX)
		count = AA_SLOTS_MAX;
	for (i = 0; i < count; ++i)
		numbers[i] = g->scene->talk[record][AA_TALK_FIRST + i];
	return count;
}

// The Move screen's, which state 07 builds with AaMove_List and keeps
// in the globals' list.
static unsigned MoveNumbers(const AaGlobals *g)
{
	const AaMove *m = g->move;
	unsigned i, n = 0;

	if (!m)
		return 0;
	for (i = 0; i < m->count && i < AA_SLOTS_MAX; ++i) {
		if (m->place[i] == AA_MOVE_NONE)
			continue;
		numbers[n++] = m->place[i];
	}
	return n;
}

void LP_MenuSync(const AaGlobals *g)
{
	int talk = layout_wanted == LAYOUT_TALK;
	int move = layout_wanted == LAYOUT_MOVE;
	unsigned n;

	if (!g || (!talk && !move)) {
		LP_MenuClose();
		return;
	}
	if (!loaded || (is_talk != 0) != talk) {
		LP_MenuClose();
		n = talk ? TalkNumbers(g) : MoveNumbers(g);
		if (!n || !LP_MenuOpen(talk, numbers, n))
			return;
	}
	selected = talk ? g->menu_cursor : (g->move ? g->move->cursor : 0u);
	if (selected >= loaded)
		selected = 0;
	// The thumbnail follows the highlighted place (the DS slides a
	// new one in at +0x8C when the cursor moves).
	if (move && thumb_place != (int) numbers[selected])
		LP_MenuThumb(numbers[selected]);
}
