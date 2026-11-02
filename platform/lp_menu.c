// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The investigation's two menus**: the Talk screen's topic labels and
// the Move screen's place labels.
//
// They are one screen twice. The DS draws both from the same 128 x 32
// 4bpp container at two bases and tests both with the same rectangle out
// of the same sixteen-record table. **The highlighted one is marked by a
// frame**, not by its palette: the highlight block (+0xE10) follows the
// label's rectangle and sub_0203721C draws four orange corners round it
// (platform/lp_cursor.c, LP_FrameShow) -- ref-ds-inv-move.png has
// "Office" on a white plate inside that frame. **The labels' second,
// gold palette is the pressed plate's**: a tap on a plate or A on the
// highlighted one sets the plate record's +4 (0x0205751C and 0x02057324
// in Move, 0x02055C8C and 0x02055B28 in Talk), and the draw hands that
// byte to the 3D path as the texture's palette index (0x02057FCC, all
// three pieces), so the chosen plate turns gold from that frame -- and
// blinks, +5 hiding it six frames in ten (0x020576BC), until the room
// fades. (A first version of this file drew the gold as the highlight,
// by analogy with the choice answers' D15.)
//
// So this file takes which menu it is and does the rest identically:
//
//     src\aa_slots.h    where a label sits, by how many there are
//     src\aa_pack.h     the label's pixels and the menu's palettes
//     this              the blit, the thumbnail and the frame
//
// What it does **not** do is decide anything. The list, the cursor and
// the outcome are the core's (src\aa_move.c, src\aa_talk.c, and the
// machine in src\aa_touch_inv.c that moves the cursor, slides the
// thumbnail and places the highlight). This is the pixels only.

#include <stdint.h>
#include <string.h>
#ifdef LP_MENU_GUARD_TRACE
#include <stdio.h>
#endif

#include "aa_pack.h"
#include "aa_anim.h"
#include "aa_inflate.h"
#include "aa_move.h"
#include "aa_pointer.h"
#include "aa_screen.h"
#include "aa_slots.h"
#include "aa_talk.h"
#include "aa_touch.h"
#include "aa_vm.h"
#include "aa_gen/aa_menu_ends_gen.h"
#include "aa_gen/aa_static_gen.h"
#include "aa_gen/aa_talk_mark_gen.h"

#include "lp_anim.h"
#include "lp_cursor.h"
#include "lp_fade.h"
#include "lp_menu.h"
#include "lp_platform.h"
#include "lp_video.h"
#include "lp_mouse.h"
#include "lp_scene.h"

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
//
// **How much of it shows, and where.** sub_020569FC draws it as one
// textured quad, `sub_02040A74(x, y, 0x80, 0x60, ...)` with texture
// record 0x76 + slot and the texture window passed explicitly --
// (0, 0, 0x80, 0x5E) at 0x02058128..0x02058184, the record's own 126
// used only for a -1 -- so the top 128 x 94 of the texture on a 128 x 96
// quad: one texel a pixel across, two rows shown twice, nearest texel.
// Every pixel is opaque (the green key is in rows the quad never shows).
// x and y are the record's +0x8C and +0x8E, which the machine slides from
// 0x100 to its rest at 4 with y 0x30 (src\aa_touch_inv.c,
// AaTouchScreen.word8c/word8e).
//
// **A place never visited shows TV static**, as on the DS: records
// 0xC6..0xC8 (thumb1d/e/f, tools/aa_static_gen.py) in turn, each for five
// frames (0x020BA884 on, `0xC6 + counter / 5`, the counter at 0x02314738
// going round 15), each frame shifted sideways by a random 0..127 texels,
// wrapping (u = -sub_0201A20C(0x80); the repeat flag sub_02040A74 gives
// these three records alone). The port drew nothing there, and the
// pictures that did show had up to 60% of their pixels left out -- index
// 0 taken as transparent (the user, perf11).
#define THUMB_W 128u
#define THUMB_H 128u
#define THUMB_BYTES (THUMB_W * THUMB_H / 2u)    // 0x2000
#define THUMB_SHOW_W 128
#define THUMB_SHOW_H 96
#define THUMB_TEX_H  94

// The banks a menu keeps back: the labels' palette, the frame's, --
// Move only -- the thumbnail's, and the labels' gold palette last.
#define BANK_LABELS 0u
#define BANK_FRAME  1u
#define BANK_THUMB  2u
static unsigned GoldBank(void);
static unsigned BanksWanted(void);

static uint8_t art[AA_SLOTS_MAX][BYTES];
static uint8_t thumb[THUMB_BYTES];
static int thumb_place = -1;
static int thumb_x, thumb_y, thumb_shown;
static int thumb_static;                // the static, not a picture
static int static_laid;                 // the thumb bank holds the static's greys
static unsigned static_counter;         // 0x02314738: round 15, a frame each
static uint32_t static_rng = 1;         // sub_0201A20C's state (its seed: Open)
static int frame_x, frame_y, frame_w, frame_h, frame_wanted;
static unsigned loaded;
static int is_talk;
static int last_result;
static int drew;
// Each plate's +4 and +5, copied from the touch machine by the sync.
static uint8_t plate_pressed[AA_SLOTS_MAX], plate_hidden[AA_SLOTS_MAX];
// **The Talk plates' tick**: a topic already talked about (group 2
// flag, the talk record's byte 8 + slot) has OBJ art kind 0x6B at x 2,
// eight lines above its slot (0x02056990-0x020569C0, sub_020442B4;
// screenshots/ref-ds-q-talk-after1.png). The port had none (the
// user, perf21). Drawn in the live palette's nearest colours, as the
// interface sprites are: it costs no bank.
static uint8_t talked[AA_SLOTS_MAX];
static uint8_t mark_map[16];
static unsigned mark_map_made;

static void MarkMap(void)
{
	unsigned gen = LP_FadeChanges() + LP_SceneLoads() + 1u, c, i;

	if (mark_map_made == gen)
		return;
	mark_map[0] = 0;
	for (c = 1; c < 16u; ++c) {
		unsigned rgb = aa_talk_mark_pal[c], best = 1;
		int r = (int) ((rgb >> 10) & 31u), gg = (int) ((rgb >> 5) & 31u), b = (int) (rgb & 31u);
		int best_d = 0x7FFFFFFF;

		for (i = 1; i < 256u; ++i) {
			unsigned q = LP_FadeBase(i);
			int dr = r - (int) ((q >> 10) & 31u), dg = gg - (int) ((q >> 5) & 31u),
			    db = b - (int) (q & 31u);
			int d = dr * dr + dg * dg + db * db;

			if (d < best_d) {
				best_d = d;
				best = i;
				if (d == 0)
					break;
			}
		}
		mark_map[c] = (uint8_t) best;
	}
	mark_map_made = gen;
}

static void MarkBlit(int x0, int y0)
{
	uint8_t *fb = LP_Fb();
	unsigned y, x;

	for (y = 0; y < AA_TALK_MARK_H; ++y) {
		const uint8_t *src = &aa_talk_mark[y * (AA_TALK_MARK_W / 2u)];
		int yy = y0 + (int) y;

		if (yy < 0 || yy >= AA_VIEW_H)
			continue;
		for (x = 0; x < AA_TALK_MARK_W; x += 2u) {
			int xx = x0 + (int) x;
			uint8_t b = *src++;

			if (xx < 0 || xx + 1 >= AA_VIEW_W)
				continue;
			if (b & 15u)
				fb[yy * LP_FB_W + xx] = mark_map[b & 15u];
			if (b >> 4)
				fb[yy * LP_FB_W + xx + 1] = mark_map[b >> 4];
		}
	}
}

static unsigned GoldBank(void) { return is_talk ? 2u : 3u; }
static unsigned BanksWanted(void) { return is_talk ? 3u : 4u; }

unsigned LP_MenuLoaded(void) { return loaded; }
int LP_MenuLastResult(void) { return last_result; }
int LP_MenuUp(void) { return loaded != 0; }

// The labels' palette, into the first reserved bank, and the gold one
// into the last. (The frame's colours go into the second when the frame
// is shown, by platform/lp_cursor.c.)
static void Palette(void)
{
	const uint16_t *(*pal)(unsigned) = is_talk ? AaPack_TalkPalette
	                                           : AaPack_MovePalette;
	unsigned base = LP_AnimReservedBase() + BANK_LABELS * LP_PAL_BANK_SIZE;
	unsigned gold = LP_AnimReservedBase() + GoldBank() * LP_PAL_BANK_SIZE;
	unsigned i;

	for (i = 0; i < 16u; ++i) {
		LP_PalSetFaded(base + i, pal(AA_LABEL_PAL_PLAIN)[i]);
		LP_PalSetFaded(gold + i, pal(AA_LABEL_PAL_ON)[i]);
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
	memset(plate_pressed, 0, sizeof plate_pressed);
	memset(plate_hidden, 0, sizeof plate_hidden);
	LP_AnimReserveBanks(BanksWanted());
	Palette();
	return 1;
}

void LP_MenuClose(void)
{
	if (!loaded)
		return;
	loaded = 0;
	thumb_place = -1;
	thumb_shown = 0;
	static_laid = 0;
	LP_FrameHide();
	LP_AnimReserveBanks(0);
	if (drew) {
		LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
		drew = 0;
	}
}

// **The Move screen's thumbnail**, and it takes the third reserved bank
// because its sixteen colours are its own.
//
// D11 gave the cast four banks; a Move screen spends all four -- the
// labels, the frame, this, and the labels' gold -- and a Talk screen
// three; the investigation's menus have no character up.
int LP_MenuThumb(unsigned place)
{
	const uint16_t *pal = 0;
	unsigned base, i;

	if (!loaded || is_talk)
		return 0;
	last_result = AaPack_Thumb(place, thumb, sizeof thumb, &pal);
	if (last_result < 0 || !pal)
		return 0;
	LP_AnimReserveBanks(BanksWanted());
	Palette();                      // the label banks again, moved
	LP_FrameHide();                 // and the frame's, re-shown by the sync
	base = LP_AnimReservedBase() + BANK_THUMB * LP_PAL_BANK_SIZE;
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

// The thumbnail's quad: the texture's top 128 x 94 on 128 x 96, a texel
// a pixel across from column `u` round (0 for a picture, the static's
// shift for the static), nearest texel down. Opaque. From work RAM, with
// the row's texel worked out once a row: the old loop made three libgcc
// calls a pixel (two variable shifts and a divide) from the cartridge.
LP_RAMLEAF static void BlitThumb(uint8_t *fb, const uint8_t *tex, int x0, int y0,
                                 unsigned u, unsigned base)
{
	int y;

	for (y = 0; y < THUMB_SHOW_H; ++y) {
		int yy = y0 + y;
		// floor(y * 94 / 96) without the divide: two of the 96 rows
		// show a texel row twice.
		unsigned ty = (unsigned) y - (unsigned) (y > 0) - (unsigned) (y > 48);
		const uint8_t *src = tex + ty * (THUMB_W / 2u);
		int x;

		if (yy < 0 || yy >= AA_VIEW_H)
			continue;
		for (x = 0; x < THUMB_SHOW_W; ++x) {
			int xx = x0 + x;
			unsigned tx = ((unsigned) x + u) & 127u;
			unsigned b = src[tx >> 1];

			if (xx < 0 || xx >= AA_VIEW_W)
				continue;
			fb[yy * LP_FB_W + xx] = (uint8_t) (base + ((tx & 1u) ? b >> 4 : b & 15u));
		}
	}
}

// sub_0201A20C(range): the DS's random numbers, ((state >> 16) * range)
// >> 16 after state = state * 0x5D588B65 + 0x269EC3 (0x0201A284).
static unsigned StaticRandom128(void)
{
	static_rng = static_rng * 0x5D588B65u + 0x269EC3u;
	return (unsigned) (static_rng >> 25);   // ((s >> 16) * 0x80) >> 16
}

void LP_MenuDraw(unsigned selected)
{
	unsigned i;

	(void) selected;                // the frame marks it; the pressed one is gold
	if (!loaded)
		return;
	// Whatever the labels covered last frame comes back first, the rule
	// every overlay in this port follows.
	if (drew)
		LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
	// The thumbnail first, so a label overlapping it wins -- which is
	// the order the DS's layers have it in, the labels being sprites
	// over the picture. Where it goes is the machine's +0x8C/+0x8E.
	if (thumb_shown && thumb_static) {
		unsigned frame = static_counter < 5u ? 0u : static_counter < 10u ? 1u : 2u;
		unsigned u = (0u - StaticRandom128()) & 127u;

		BlitThumb(LP_Fb(), aa_static_pixels[frame], thumb_x, thumb_y, u,
		          LP_AnimReservedBase() + BANK_THUMB * LP_PAL_BANK_SIZE);
		static_counter = static_counter == 14u ? 0u : static_counter + 1u;
	} else if (thumb_place >= 0 && thumb_shown) {
		BlitThumb(LP_Fb(), thumb, thumb_x, thumb_y, 0,
		          LP_AnimReservedBase() + BANK_THUMB * LP_PAL_BANK_SIZE);
	}
	for (i = 0; i < loaded; ++i) {
		int16_t x, y, w, h;

		// **The original's own layout**, chosen by how many entries
		// the list has: src\aa_slots.c, and the x is the menu's --
		// topics at the left of the screen, places at the right
		// beside their thumbnails.
		if (!AaSlots_Rect(is_talk ? AA_SLOT_TALK_X : AA_SLOT_MOVE_X,
		                  loaded, i, &x, &y, &w, &h))
			continue;
		// +5: the plate is not drawn (before its entrance, the
		// chosen one's blink, the others once they have fallen).
		if (plate_hidden[i])
			continue;
		// **The plate is three pieces** on the DS: the label between
		// two ends cut from sai_15 (tools/aa_menu_ends_gen.py), each
		// at the piece table's dx from the plate's x -- Move's plate
		// at 0, its pieces at 102, 116 and 243 (0x020BC804); Talk's
		// at 1, its pieces at +1, +16 and +143 (0x020BC774) -- where
		// the ends' quads are 16 wide with pixels in one half only:
		// the left end's right half, the right end's left. The port
		// had the label alone, 6 (Move) and 8 (Talk) pixels left of
		// the DS's, and no ends: plates without their rounded edges,
		// off centre in the frame (the user, perf9). The DS's own
		// capture of Move sits a pixel left of these numbers, which
		// its 3D path (a rest angle of 0xFFFF) accounts for; the
		// numbers are the table's.
		{
			unsigned base = LP_AnimReservedBase()
			              + (plate_pressed[i] ? GoldBank() : BANK_LABELS)
			                * LP_PAL_BANK_SIZE;
			int px = is_talk ? 1 : 0;
			int left = px + (is_talk ? 1 : 102) + 8;
			int label = px + (is_talk ? 16 : 116);
			int right = px + (is_talk ? 143 : 243);

			// **The label last.** The left end's opaque columns
			// run to label column 1, and a long label's text starts
			// there ("Wright & Co. Law Offices", "Studio - Main
			// Gate"): drawn over the label, the end cut its first
			// letter (the user, perf32). The label's own column 0
			// and 127 are the plate's fill and edge, so on top it
			// changes nothing else.
			BlitAt(aa_menu_end_left, AA_MENU_END_W, AA_MENU_END_H,
			       left, y, base);
			BlitAt(aa_menu_end_right, AA_MENU_END_W, AA_MENU_END_H,
			       right, y, base);
			BlitAt(art[i], LABEL_W, LABEL_H, label, y, base);
		}
		if (is_talk && talked[i]) {
			MarkMap();
			MarkBlit(AA_TALK_MARK_X, y + AA_TALK_MARK_DY);
		}
	}
	LP_FbTouch(0, 0, AA_VIEW_W, AA_VIEW_H);
	drew = 1;
}

// sub_02037124's rectangle, as the highlight block moves it each frame
// (src/aa_touch.c, HighlightFrame): drawn by the sync below while a
// label row is up, because the command menu's plates get the same call
// and the port has no plates to frame there.
void AaPort_Highlight(int x, int y, int w, int h, unsigned kind)
{
	(void) kind;
	frame_x = x;
	frame_y = y;
	frame_w = w;
	frame_h = h;
	frame_wanted = 1;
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
	unsigned n, top;

	// **Only while the screen itself is on top.** The layout is the
	// last one asked for, and the screen after Move can take frames to
	// ask for its own: entering a room with the script idle, the panel
	// (state 05) goes straight to its mode 2 without a layout call. The
	// plates' flags were read from whatever screen was on top, the
	// panel's, none hidden -- so Move's list came back over the new
	// room for those frames (the user, perf32). The DS's panel resets
	// the touch screen's backdrop on its first frame
	// (AaPort_TouchVram(0), 0x0D), so nothing of Move is left there.
	top = (g && g->touch) ? g->touch->state[g->touch->depth] : 0u;
	if ((move && top != AA_TS_MOVE) || (talk && top != AA_TS_TALK)) {
#ifdef LP_MENU_GUARD_TRACE
		// For a capture: each frame the guard turns away, and on what.
		printf("Z menu-guard %u %u\n", (unsigned) layout_wanted, top);
#endif
		talk = move = 0;
	}
	if (!g || (!talk && !move)) {
		LP_MenuClose();
		frame_wanted = 0;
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
	// The plates' +4 (pressed: gold) and +5 (hidden), as the machine
	// keeps them (src/aa_touch_menu.c).
	{
		const AaTouchScreen *s = &g->touch->scr[g->touch->depth];
		unsigned i;

		int record = talk ? AaTalk_Find(g, g->character ? g->character->character : 0) : -1;
		// The talked tick only while the plates are at rest: the DS
		// draws it in the Talk record's mode 2 alone (0x02056970-
		// 0x02056978), not while they come in, leave or rise.
		int at_rest = talk && g->touch->mode[g->touch->depth] == 2u;

		for (i = 0; i < loaded && i < AA_SLOTS_MAX; ++i) {
			plate_pressed[i] = s->slot[i].pressed;
			plate_hidden[i] = s->slot[i].hidden;
			talked[i] = (uint8_t) (at_rest && record >= 0
			                       && AaGlobals_Flag(g, 2, g->scene->talk[record][8 + i]));
		}
	}
	// The thumbnail follows the highlighted place, at the machine's
	// slide position, and only for a place already visited (globals +
	// 0x28C is 1 there: sub_020569FC draws record 0x76 + slot for those
	// and the three fixed pictures for the rest).
	if (move) {
		const AaTouchScreen *s = &g->touch->scr[g->touch->depth];
		unsigned place = numbers[selected];

		int seen = place < AA_PLACES && g->place[place] == 1u;

		if (seen) {
			// The picture by story progress (AaMove_Picture).
			unsigned pic = AaMove_Picture(g, place);

			if (thumb_place != (int) pic || static_laid)
				LP_MenuThumb(pic);
			static_laid = 0;
		} else if (!static_laid && loaded) {
			// The static's greys into the thumbnail's bank; the
			// place's own picture is unpacked again when one comes.
			unsigned base = LP_AnimReservedBase() + BANK_THUMB * LP_PAL_BANK_SIZE, i;

			LP_AnimReserveBanks(BanksWanted());
			Palette();              // the label banks again, moved
			LP_FrameHide();         // and the frame's, re-shown below
			base = LP_AnimReservedBase() + BANK_THUMB * LP_PAL_BANK_SIZE;
			for (i = 0; i < 16u; ++i)
				LP_PalSetFaded(base + i, aa_static_palette[i]);
			static_laid = 1;
		}
		thumb_static = !seen;
		thumb_x = s->word8c;
		thumb_y = s->word8e;
		thumb_shown = 1;
	} else {
		thumb_shown = 0;
	}
	if (frame_wanted && loaded)
		LP_FrameShow(frame_x, frame_y, frame_w, frame_h,
		             LP_AnimReservedBase() / LP_PAL_BANK_SIZE + BANK_FRAME);
	else
		LP_FrameHide();
	frame_wanted = 0;
}

// **The mouse** (decision D1): each row of the Move or Talk list is a
// target that moves the list to it and takes it.
void LP_MenuTargets(unsigned list)
{
	unsigned i;

	for (i = 0; i < loaded; ++i) {
		int16_t x, y, w, h;

		if (AaSlots_Rect(is_talk ? AA_SLOT_TALK_X : AA_SLOT_MOVE_X, loaded, i,
		                 &x, &y, &w, &h))
			LP_MouseTarget(x, y, w, h, AA_MT_CHOOSE, list, i, AA_KEY_A);
	}
}
