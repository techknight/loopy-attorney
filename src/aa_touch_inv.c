// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The investigation's touch screens** (aa_touch.h): 05, the dialogue's
// panel and the command menu; 06 Examine; 09 Present; 0A the dialogue
// inside the investigation. 07 Move and 08 Talk are in aa_touch_menu.c,
// and what every screen shares in aa_touch_inv.h.
// Each routine is the one at its address in the table at 0x020B48E0,
// transcribed mode by mode and phase by phase from the decompilation
// (notes\docs\input.md, "The investigation's touch flow"). The drawing
// -- plates flipping through the 3D engine, labels sliding, the cursor's
// picture -- is the platform's; what is here is every test, counter and
// write to the game.
//
// Frame counts that gate the machine and are not plain counters in the
// state routine come from the slide tables and the slots' own phase
// routines, and each is named where it is used with what it was read
// from.

#include "aa_touch.h"
#include "aa_anim.h"
#include "aa_element.h"
#include "aa_render.h"
#include "aa_move.h"
#include "aa_sound.h"
#include "aa_spot.h"
#include "aa_talk.h"
#include "aa_state.h"
#include "aa_slots.h"
#include "aa_gen/aa_picture_gen.h"
#include "aa_touch_inv.h"

// -- shared (declared in aa_touch_inv.h) -----------------------------------

AaTouchScreen *AaInv_Scr(AaTouch *t)
{
	return AaTouch_Screen(t);
}

// The loop every state has: sub_0203699C over the elements this screen
// took, then none.
void AaInv_FreeElements(AaGlobals *g, AaTouchScreen *s)
{
	unsigned i;

	for (i = 0; i < s->taken && i < AA_TOUCH_ELEMENTS; ++i)
		AaElement_Free(g->elements, s->element[i]);
	s->taken = 0;
}

void AaInv_Busy3(AaTouch *t)
{
	t->busy_word = 3;
}

// The test three screens make before offering the pan: the room is a
// wide one, and not scene 0x73 in section 0x12 with flag 0x45 set.
int AaInv_RoomPans(const AaGlobals *g)
{
	unsigned pic = g->scene->picture;
	uint32_t flags = pic < AA_PICTURES ? aa_picture_flags[pic] : 0;

	if (!(flags & 3))
		return 0;
	if (pic == PIC_BARRED && AaGlobals_Flag(g, 0, FLAG_BARRED)
	    && g->section == SECTION_BARRED)
		return 0;
	return 1;
}

// sub_02037A0C(sl, 10, 1, x) / (sl, 8, 1, y): the two pan arrows, by the
// view's x -- piece 8 at the left rest, piece 10 at the right.
void AaInv_PanArrows(AaGlobals *g)
{
	AaTouch *t = g->touch;

	if (!AaInv_RoomPans(g))
		return;
	// sub_02037A0C(sl, n, 1, op): op 0 sets bit 0 of piece n, op 1
	// clears it (0x02037A0C-0x02037A40). At the left rest piece 10 is
	// wanted and 8 not; at the far rest the other way round
	// (sub_02058804). Read as "bit 0 to op" until 2026-10-26, which had
	// them the wrong way about.
	if (g->scene->scroll_x == 0) {
		AaPiece_Bits(&t->pieces, 10, AA_PIECE_WANTED, 0);
		AaPiece_Bits(&t->pieces, 8, AA_PIECE_WANTED, 1);
	} else if (g->scene->scroll_x == REST_FAR) {
		AaPiece_Bits(&t->pieces, 10, AA_PIECE_WANTED, 1);
		AaPiece_Bits(&t->pieces, 8, AA_PIECE_WANTED, 0);
	}
}

// The part of sub_02037B50 that layouts 5, 6, 16 and 28 (the command
// menu, Examine, the record's Check) and 14 (the trial's evidence
// examine) take from the room: **one** pan arrow, by where the view
// rests -- 10 at scroll 0, 8 at the far rest -- and none when the
// picture does not pan (sub_0201C82C(picture) & 3 == 0). 5 and 6 also
// make case 5's barred room (AaInv_RoomPans) a room that does not pan
// (0x02037D5C-0x02037E40, 0x02037E78-0x02037F58, 0x0203884C-0x020388C8):
// the arrow wanted and "wanted last frame" cleared, so it comes in
// anew; at a scroll between the rests neither. 14 tests the picture the
// examine shows (touch +0xE98) and wants 10 at scroll 0, 8 otherwise
// (0x020383B4-0x02038400). The port's rows wanted both every time until
// 2026-10-26: a room that does not pan held Examine's cursor above
// 0xA9, and the evidence examine always took the wide clamp.
void AaInv_LayoutPans(AaGlobals *g, unsigned layout)
{
	AaTouch *t = g->touch;
	int x = g->scene->scroll_x;
	unsigned arrow;

	if (layout == 0x0Eu) {
		unsigned pic = t->xexam_picture;

		if (!((pic < AA_PICTURES ? aa_picture_flags[pic] : 0) & 3))
			return;
		AaPiece_Want(&t->pieces, x == 0 ? 10u : 8u);
		return;
	}
	if (layout == 0x1Cu || layout == 0x10u) {
		unsigned pic = g->scene->picture;

		if (!((pic < AA_PICTURES ? aa_picture_flags[pic] : 0) & 3))
			return;
	} else if (!AaInv_RoomPans(g)) {
		return;
	}
	if (x == 0)
		arrow = 10;
	else if (x == REST_FAR || x == 0x80)
		arrow = 8;
	else
		return;
	AaPiece_Bits(&t->pieces, arrow, AA_PIECE_WANTED, 0);
	AaPiece_Bits(&t->pieces, arrow, AA_PIECE_BEFORE, 1);
}

// The pan, as game state 4's [1] starts it (src/aa_invest.c has the
// same lines): effect, the scene's step, the state word put by, and
// sub-state 3.
void AaInv_StartPan(AaGlobals *g)
{
	AaScene *scene = g->scene;
	int x = scene->scroll_x;

	AaSound_Effect(EFFECT_CHOOSE);
	scene->scrolling = 1;
	scene->scroll_dx = (int8_t) (x == 0 ? 6 : -6);
	g->return_state = (uint32_t) (g->state | g->sub_state << 8
	                              | g->state_b2 << 16 | g->state_b3 << 24);
	g->sub_state = 3;
	g->state_b3 = 0;
	g->state_b2 = 0;
}

void AaInv_SetGameWord(AaGlobals *g, uint32_t word)
{
	g->state = (uint8_t) word;
	g->sub_state = (uint8_t) (word >> 8);
	g->state_b2 = (uint8_t) (word >> 16);
	g->state_b3 = (uint8_t) (word >> 24);
}

// sub_02037924's walk of a slide table for one slot -- the tables at
// 0x020BC518 (Talk) and 0x020BC560 (Move), keyframes at 0 and 8, the
// end marker at the ninth call (SLIDE_FRAMES): the slot's delay runs
// out first, then a frame a call. 1 once it has arrived.
int AaInv_SlideIn(AaTouchSlot *s)
{
	if (s->delay) {
		s->delay--;
		return 0;
	}
	s->hidden = 0;                  /* +5 = 0 once the delay is out */
	// Frames 0..8 each a call that returns 0, and the end marker met on
	// the tenth (0x02037950); the port answered 1 on the ninth until
	// 2026-10-26, and Talk's and Move's plates came in a frame early.
	if (s->frame >= SLIDE_FRAMES)
		return 1;
	s->frame++;
	return 0;
}

// Start (sub_02025C24(0), effect 0x31) and R (effect 0x31, the record),
// as the screens offer them behind globals + 0x90 bit 4.
void AaInv_KeyMenu(AaCtx *ctx, AaGlobals *g)
{
	AaState_Suspend(ctx, g);
	AaSound_Effect(EFFECT_KEY);
}


// The tap panel, slot 4 of states 05 and 0A (sub_0204E6B0 and its phase
// table at 0x020BC28C): phase 1 turns it in from 0xC000 by 0x800 a frame
// to 0x10000 -- eight frames -- and sets bit 0 of its byte +6; phase 3
// turns it out to 0x4000, eight frames, and sets bit 1; 5 and 6 are the
// same for a re-entry. The tap it takes is the port's A key.

void AaInv_PanelStep(AaTouchScreen *s)
{
	switch (s->panel_phase) {
	case 0:                         /* 0x0204E658: init */
		// The slot's 0x1A bytes are cleared first (sub_020074EC), so
		// the arrived and gone bits of the last time do not carry over
		// -- the cross-examination's screen brings the panel back for
		// every statement (2026-09-23).
		s->panel_bits = 0;
		s->panel_angle = 0x4000;
		s->panel_phase = 1;
		s->panel_sub = 0;
		break;
	case 1:                         /* 0x0204E5C8 */
		if (s->panel_sub == 0) {
			s->panel_angle = PANEL_IN_FROM;
			s->panel_sub = 1;
		} else if (s->panel_angle + PANEL_STEP < PANEL_IN_END) {
			s->panel_angle = (uint16_t) (s->panel_angle + PANEL_STEP);
		} else {
			s->panel_angle = 0;
			s->panel_phase = 2;
			s->panel_sub = 0;
			s->panel_bits |= 1;
		}
		break;
	case 3:                         /* 0x0204E2BC */
		if (s->panel_angle + PANEL_STEP < PANEL_OUT_END) {
			s->panel_angle = (uint16_t) (s->panel_angle + PANEL_STEP);
		} else {
			s->panel_angle = PANEL_OUT_END;
			s->panel_bits |= 2;
		}
		break;
	case 5:                         /* 0x0204E23C */
		if (s->panel_sub == 0) {
			s->panel_angle = 0xFFFF;
			s->panel_sub = 1;
		} else if (s->panel_angle - PANEL_STEP > PANEL_IN_FROM) {
			s->panel_angle = (uint16_t) (s->panel_angle - PANEL_STEP);
		} else {
			s->panel_angle = PANEL_IN_FROM;
			s->panel_bits |= 2;
		}
		break;
	case 6:                         /* 0x0204E56C */
		if (s->panel_angle + PANEL_STEP < 0xFFFFu) {
			s->panel_angle = (uint16_t) (s->panel_angle + PANEL_STEP);
		} else {
			s->panel_angle = 0;
			s->panel_phase = 2;
			s->panel_sub = 0;
			s->panel_bits |= 1;
		}
		break;
	default:                        /* 2 idle, 4 the pulse */
		break;
	}
}

// =========================================================================
// State 05, sub_02059464: the dialogue's tap panel, and the command menu
// that comes up when the script halts.
//
// The record's slot 4 (+0x84) is the panel -- the striped plate the
// player taps to advance, sub_0204E6B0 -- and slot 0 holds the four
// command plates as one block (sub_02054BCC over +0x1C..+0x83). The
// port's A key is the tap; the plates' own phase machine (0x020BC53C)
// is modelled here by its counts.

// The plates' flip when one is chosen (sub_02054210's four subs): the
// chosen plate shrinks from 100 by 4 to 0x5A (4 frames), grows back by 8
// (3), then the other three walk their table -- 0x020BC614 for Examine
// and Talk (keys 0, 0xF, 0x1E: 32 calls), 0x020BC5E4 for Move and
// Present (keys 0, 0xC, 0x18: 26) -- while the chosen one closes in; then
// 8 frames held and 11 turns of 0x5B0 to 0x3C71. 58 or 52 frames: the
// port had 56 for all four until 2026-10-26. Frame counts, not drawing.
#define FLIP_SHRINK    4
#define FLIP_GROW      3
#define FLIP_WALK_02   32
#define FLIP_WALK_13   26
#define FLIP_HOLD      8
#define FLIP_TURN      11       /* ceil(0x3C71 / 0x5B0) */
#define FLIP_FRAMES(cursor) (FLIP_SHRINK + FLIP_GROW \
                             + (((cursor) & 1u) ? FLIP_WALK_13 : FLIP_WALK_02) \
                             + FLIP_HOLD + FLIP_TURN)
// The plates come in through the table's phase 1 (0x02054920): every
// frame the outer plates' x moves 8 toward its rest, the size 4 toward
// 100 and the angle 0x400 toward its end -- 0x4000 down to 0 for two of
// them -- and when all four are there the block goes to phase 2 with
// bit 0 of its byte +6 set. Sixteen frames, all four together.
#define PLATES_IN_FRAMES 16

// The plates' rectangles (0x020BC4F8, 8 bytes each), which are also
// their rest positions (0x020BC584): 112 x 32 at two columns and two
// rows, Examine, Move, Talk, Present.
static const int16_t plate_rect[4][4] = {
	{ 0x08, 0x34, 0x70, 0x20 },
	{ 0x88, 0x34, 0x70, 0x20 },
	{ 0x08, 0x6C, 0x70, 0x20 },
	{ 0x88, 0x6C, 0x70, 0x20 },
};

// sub_02037124(x - 6, y + 1, 0x7C, 0x1E, kind) round plate `cursor`.
static void PlateHighlight(AaTouch *t, unsigned cursor, unsigned kind)
{
	AaTouch_Highlight(t, plate_rect[cursor & 3][0] - 6, plate_rect[cursor & 3][1] + 1,
	                  0x7C, 0x1E, kind);
}

// The plates' block through its phase table (0x020BC53C): 0 is
// sub_02054ABC's init, 1 the entrance above, 2 in place, 5 the four
// leaving (sub_020546F8, below), 7 the chosen one's flip (sub_02054210,
// bit 1 at its end), 8 done. Talk and Present are hidden when no
// character is in the room (init's [+0x39], [+0x53]).
//
// Phase 5 is what R from the menu reaches (mode 4 sends the block there
// on the record's request) and it was a gap until the record's screens
// were transcribed (2026-09-23): one frame to set the slide up
// (sub_020540D8(0), the bottom pair's delay of four at +0x37), then
// each plate walks its slide table through sub_02037924 -- 0x020BC5B4 or
// 0x020BC644, keys 0, 0xA, 0xB: the end met on the 12th call -- the top
// pair at once and the bottom pair four frames later; when all four
// have walked it, bit 1 goes on and the block is at phase 8. 16 frames
// (13 until 2026-10-26: the record opened three frames early).
#define PLATES_OUT_DELAY 4
#define PLATES_OUT_CALLS 12
static void PlatesInit(AaGlobals *g, AaTouchScreen *s)
{
	unsigned i;

	for (i = 0; i < 4; ++i) {
		s->slot[i].phase = 0;
		s->slot[i].delay = 0;
		s->slot[i].frame = 0;
		s->slot[i].hidden = 0;
		s->slot[i].pressed = 0;
		s->slot[i].live = (uint8_t) (i < 2 || g->character_shown);
	}
	s->flags22 = 0;
	s->byte1d = 1;                  /* init hands straight to phase 1 */
	s->count = 0;
}

static void PlatesStep(const AaGlobals *g, AaTouchScreen *s)
{
	switch (s->byte1d) {            /* the block's phase */
	case 0:                         /* init, once more: sub_02054ABC */
		s->flags22 = 0;
		s->count = 0;
		s->byte1d = 1;
		break;
	case 1:                         /* coming in */
		if (++s->count >= PLATES_IN_FRAMES) {
			s->flags22 |= 1;
			s->byte1d = 2;
			s->count = 0;
		}
		break;
	case 5:                         /* leaving: sub_020546F8 */
		if (s->byte1e == 0) {
			s->count = 0;
			s->byte1e = 1;
		} else if (++s->count >= PLATES_OUT_DELAY + PLATES_OUT_CALLS) {
			s->flags22 |= 2;
			s->byte1d = 8;
			s->byte1e = 0;
		}
		break;
	case 7:                         /* the chosen one flips */
		if (++s->count >= FLIP_FRAMES(g->ui_bytea)) {
			s->flags22 |= 2;
			s->byte1d = 8;
		}
		break;
	default:                        /* 2 in place, 8 done: nothing here */
		break;
	}
}

void AaTouch_State05(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;
	unsigned count, i;

	switch (t->mode[d]) {
	case 0:
		switch (t->phase[d]) {
		case 0:
			if (t->byte_ea8 == 1) {
				if (t->state_b3[d] != 0) {
					t->state_b3[d]--;
					break;
				}
				if (g->state == 8)
					g->sub_state = 2;
				AaInv_Busy3(t);
				t->byte_ea8 = 0;
			}
			AaPort_TouchVram(0);
			AaPort_TouchVram(0x0D);
			t->byte_698 = 1;
			// [display + 0x9E] = 0x1F04, [+0x9C] = 0x946: two words of
			// the display record the port does not model.
			s->byteb8 = 0;
			if (ctx->halt == 1) {
				AaInv_Busy3(t);
				t->highlight = 3;
				t->mode[d] = 2;
				t->phase[d] = 2;
			} else {
				s->panel_phase = 0;
				s->panel_sub = 0;
				s->panel_bits = 0;
				g->ex_x = 0;    /* [0x020CDF24 + 4] = 0, [+ 10] = 0 */
				g->ui_bytea = 0;
				t->highlight = 3;
				AaTouch_Layout(t, 2);
				t->busy_byte = 0x3C;
				t->phase[d]++;
			}
			break;
		case 1:
			if (AaPiece_Cleared(&t->pieces)) {
				s->panel_phase = 0;
				/* sub_0204E6B0(sl, 4): the panel's own machine */
				AaPort_TouchArt(0);
				t->mode[d]++;
				t->phase[d] = 0;
			}
			break;
		case 2:
			if (AaPiece_Cleared(&t->pieces)) {
				s->panel_phase = 0;
				AaPort_TouchArt(1);
				t->mode[d] = 3;
				t->phase[d] = 0;
			}
			break;
		default:
			break;
		}
		break;
	case 1:
		// The panel up; when it has arrived, the elements settled and
		// no button set is pending, the request is cleared and this
		// record becomes kind 5 mode 2 (0x0205).
		AaInv_PanelStep(s);                   /* sub_0204E6B0(sl, 4) */
		if ((s->panel_bits & 1) && AaPiece_Settled(&t->pieces)
		    && t->busy_byte == 0) {
			t->busy_word = 0;
			// State 10's REQ_AWAY is kept, the port's own (see
			// state 0A's mode 1): mode 2 answers it.
			if (t->request != REQ_AWAY)
				t->request = 0;
			AaInv_FreeElements(g, s);
			t->state[d] = AA_TS_PANEL;
			t->mode[d] = 2;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
		}
		break;
	case 2:
		switch (t->phase[d]) {
		case 0:
			AaInv_PanelStep(s);                   /* sub_0204E6B0(sl, 4) */
			// The requests this screen answers, or, with none and
			// the script halted, the menu.
			if (t->request == 0) {
				if (ctx->halt == 1) {
					AaInv_Busy3(t);
					s->panel_phase = 3;
					t->phase[d]++;
				}
				break;
			}
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			switch (t->request) {
			case REQ_ADVANCE:
				AaPiece_Remember(&t->pieces);
				AaPiece_WantNone(&t->pieces);
				s->panel_phase = 3;
				s->byteb8 = 1;
				t->phase[d]++;
				break;
			case REQ_RECORD:
				s->panel_phase = 3;
				s->byteb8 = 2;
				t->phase[d]++;
				break;
			case REQ_ROOM:
				t->mode[d] = 7;
				t->phase[d] = 0;
				s->panel_phase = 3;
				break;
			case REQ_AWAY:
				// This record to 05/0/0/0 and the system menu (0F)
				// above it, with this record's b3.
				t->state[d] = AA_TS_PANEL;
				t->mode[d] = 0;
				t->phase[d] = 0;
				t->state_b3[d] = 0;
				AaTouch_Push(t, AA_TS_MENU);
				t->state_b3[t->depth] = t->state_b3[d];
				break;
			case 0x26: case 0x29: case 0x32: case 0x34:
				// The fifth case's screens (0x11, 0x13, 0x15 and one
				// by word): byteb8 3..6. Not cases 1-4's.
				s->panel_phase = 6;
				s->byteb8 = (uint8_t) (t->request == 0x26 ? 3 : t->request == 0x29 ? 4
				                       : t->request == 0x32 ? 5 : 6);
				t->phase[d]++;
				break;
			case REQ_MENU:
				t->request = 0;
				t->busy_byte = 2;
				AaTouch_Layout(t, 0x23);
				t->byte_698 = 0;
				/* [display + 0xA4] &= ~0x400 */
				t->state[d] = AA_TS_REST2;
				t->mode[d] = 0;
				t->phase[d] = 0;
				t->state_b3[d] = 0;
				break;
			case REQ_FADE2:
				/* sub_02017AA8(1, 1, 1, 0x1F): the second screen's fade */
				break;
			default:
				break;
			}
			break;
		case 1:
			// The panel gone: push what byteb8 says.
			AaInv_PanelStep(s);
			if (s->panel_bits & 2) {
				switch (s->byteb8) {
				case 1:         /* the choice screen */
					t->state[d] = AA_TS_PANEL;
					t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
					AaTouch_Push(t, AA_TS_CHOICE);
					t->state_b3[t->depth] = t->state_b3[d];
					break;
				case 2:         /* the court record */
					t->state[d] = AA_TS_PANEL;
					t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
					AaTouch_Push(t, AA_TS_RECORD);
					t->state_b3[t->depth] = t->state_b3[d];
					break;
				case 3: case 4: case 5: case 6:
					g->state_trap = 1;      /* the fifth case's */
					break;
				default:
					t->phase[d]++;
					break;
				}
			}
			break;
		case 2:
			// The command menu: layout 5 (pieces 17, 16, 47), the
			// button set (0x3E with the pan arrows, 0x3C without), and
			// the cursor reset to Examine when no character is there.
			AaInv_FreeElements(g, s);
			AaTouch_Layout(t, 5);
			AaInv_LayoutPans(g, 5);
			t->busy_byte = AaInv_RoomPans(g) ? 0x3E : 0x3C;
			if (g->character_shown == 0 && g->ui_bytea > 1)
				g->ui_bytea = 0;
			t->phase[d]++;
			break;
		case 3:
			if (AaPiece_Cleared(&t->pieces)) {
				AaPort_TouchArt(1);
				t->mode[d]++;
				t->phase[d] = 0;
			}
			break;
		default:
			break;
		}
		break;
	case 3:
		// The plates come in.
		switch (t->phase[d]) {
		case 0:
			PlatesInit(g, s);
			g->ui_bytea = 0;
			t->highlight = 0;
			PlateHighlight(t, g->ui_bytea, 0);
			t->phase[d]++;
			break;
		case 1:
			s->byte1d = 0;          /* slot 0's phase = 0: init, then the entrance */
			t->phase[d]++;
			break;
		case 2:
			if (!(s->flags22 & 1)) {
				PlatesStep(g, s);
			} else if (AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				PlatesStep(g, s);
				t->busy_word = 0;
				if (t->request != REQ_AWAY && t->request != REQ_RECORD)
					t->request = 0;
				AaInv_FreeElements(g, s);
				PlateHighlight(t, g->ui_bytea, 0);
				t->byte_e2a = 1;
				t->mode[d]++;
				t->phase[d] = 0;
			}
			break;
		default:
			break;
		}
		break;
	case 4:
		// The menu's input.
		PlatesStep(g, s);
		AaInv_PanArrows(g);
		AaPort_CommandMenu(g->ui_bytea, g->character_shown ? 4 : 2, 1);
		if (g->state == STATE_RECORD) {
			if (t->request == REQ_RECORD) {
				AaInv_FreeElements(g, s);
				AaInv_Busy3(t);
				s->byte1d = 5;  /* slot 0 phase 5: the plates go */
				s->byte1e = 0;
				s->flags22 &= (uint8_t) ~2u;
				t->leaving = 1;
				t->mode[d] = 8;
				t->phase[d] = 0;
			}
			break;
		}
		if (g->state == STATE_MENU) {
			if (t->request == REQ_AWAY) {
				AaInv_FreeElements(g, s);
				AaInv_Busy3(t);
				t->state[d] = AA_TS_PANEL;
				t->mode[d] = 2;
				t->phase[d] = 2;
				t->state_b3[d] = 0;
				AaTouch_Push(t, AA_TS_MENU);
				t->state_b3[t->depth] = t->state_b3[d];
				// The row goes with the plates, as on a plate taken
				// (mode 5): the question may end in the title, and
				// the next case's opening showed the row (the user,
				// perf34).
				AaPort_CommandMenu(g->ui_bytea, 0, 0);
			}
			break;
		}
		count = g->character_shown ? 4 : 2;
		if (pad->pressed & AA_KEY_A) {
			AaSound_Effect(EFFECT_CHOOSE);
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			s->byte1d = 7;          /* the chosen plate flips */
			s->count = 0;
			t->mode[d]++;
			t->phase[d] = 0;
		} else if (pad->pressed & (AA_KEY_LEFT | AA_KEY_RIGHT)) {
			// **Along the row, not across the square**: the DS's
			// plates are two by two and Left/Right flip the column
			// (ui_bytea ^ 1); the port shows the four words in one row
			// in the strip (D18), where that jumped Move -> Examine and
			// Talk -> Present under a Right (the user, perf11). Left
			// and Right step through the row, round at the ends. The
			// DS's Up and Down (the other row: 1 - ui_bytea with two
			// plates, +2 & 3 with four) are not taken: a row has no
			// other row, and the jump read as a fault (the user,
			// perf20; DIFFERENCES.md).
			AaSound_Effect(EFFECT_MOVE);
			if (pad->pressed & AA_KEY_RIGHT)
				g->ui_bytea = (uint8_t) ((g->ui_bytea + 1u) % count);
			else
				g->ui_bytea = (uint8_t) ((g->ui_bytea + count - 1u) % count);
		} else {
			for (i = 0; i < count; ++i) {
				if (!AaElement_Hit(g->elements, AA_HIT_TAP, plate_rect[i][0],
				                   plate_rect[i][1], plate_rect[i][2],
				                   plate_rect[i][3]))
					continue;
				g->ui_bytea = (uint8_t) i;
				AaSound_Effect(EFFECT_CHOOSE);
				AaInv_FreeElements(g, s);
				AaInv_Busy3(t);
				PlateHighlight(t, g->ui_bytea, 1);
				s->byte1d = 7;
				s->count = 0;
				t->mode[d]++;
				t->phase[d] = 0;
				break;
			}
		}
		if (t->highlight == 2)
			PlateHighlight(t, g->ui_bytea, 1);
		break;
	case 5:
		// The chosen plate flips; ten frames on, the screen is marked
		// leaving; when the flip is done, over to the command's state
		// -- cursor + 6 for both the touch screen and the game.
		switch (t->phase[d]) {
		case 0:
			PlatesStep(g, s);
			if (t->highlight == 2) {
				// The flip restarted whole (0x0205A1A4-0x0205A1B0),
				// its count with it.
				s->byte1d = 7;
				s->byte1e = 0;
				s->count = 0;
				t->hold = MENU_HOLD;
				t->phase[d]++;
			}
			break;
		case 1:
			if (t->hold == 0)
				t->leaving = 1;
			else
				t->hold--;
			PlatesStep(g, s);
			if (s->flags22 & 2) {
				g->sub_state = (uint8_t) (g->ui_bytea + 6);
				g->state_b3 = 0;
				g->state_b2 = 0;
				t->state[d] = AA_TS_PANEL;      /* 0x00020205 */
				t->mode[d] = 2;
				t->phase[d] = 2;
				t->state_b3[d] = 0;
				if (g->ui_bytea == AA_CMD_PRESENT) {
					t->mode[d] = 6;
					g->state_b3 = 2;
				} else {
					if (g->ui_bytea == AA_CMD_EXAMINE)
						AaInv_PanArrows(g);
					AaTouch_Push(t, (unsigned) (g->ui_bytea + 6));
				}
				t->state_b3[t->depth] = t->state_b3[d];
				AaPort_CommandMenu(g->ui_bytea, 0, 0);
			}
			break;
		default:
			break;
		}
		break;
	case 6:
		// Present: waiting for the record's request.
		if (t->request == REQ_RECORD) {
			AaInv_FreeElements(g, s);
			t->state[d] = AA_TS_PANEL;      /* 0x00020205 */
			t->mode[d] = 2;
			t->phase[d] = 2;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
		}
		break;
	case 7:
		// Opcode 34's move: the room number is the script's next token,
		// the pointer stepped past it, both screens fade, and game
		// state 4's [5] enters the room.
		if (t->phase[d] == 0) {
			AaInv_PanelStep(s);
			if (s->panel_bits & 2) {
				if (t->state[0] == AA_TS_TEXT) {
					t->depth = 0;
					t->state[0] = AA_TS_TEXT;
					t->mode[0] = t->phase[0] = t->state_b3[0] = 0;
				} else if (t->state[0] == AA_TS_PANEL) {
					g->room_index = (uint8_t) ctx->pc[1];
					ctx->pc += 2;
					g->fade_kind = 2;
					g->fade_period = 0;
					g->fade_step = 2;
					g->fade_counter = 0;
					g->fade_layers = 0x1F;
					AaPort_Fade(2, 0x1F);
					/* sub_02017AA8(2, 0, 2, 0x0D): the second screen's */
					AaInv_SetGameWord(g, ENTER_ROOM_WORD);
					t->phase[d]++;
				}
			}
		} else if (t->phase[d] == 1 && g->state_b2 == 1) {
			t->depth = 0;
			t->state[0] = AA_TS_PANEL;
			t->mode[0] = t->phase[0] = t->state_b3[0] = 0;
		}
		break;
	case 8:
		// After a present from the record: the plates gone, then the
		// record again.
		PlatesStep(g, s);
		if (s->flags22 & 2) {
			t->state[d] = AA_TS_PANEL;
			t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
		}
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// =========================================================================
// State 09, sub_020551F0: Present. Layout 9 and button set 0x18, then
// the record is asked for; request 0x17 (game state 4's [9]) ends it and
// 0x18 opens the record above it.

void AaTouch_State09(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;

	switch (t->mode[d]) {
	case 0:
		AaTouch_Layout(t, 9);
		t->busy_byte = 0x18;
		t->mode[d] = 0xF0;
		return;
	case 0xF0:
		if (!AaPiece_Cleared(&t->pieces))
			return;
		AaPort_TouchArt(5);
		t->mode[d] = 1;
		return;
	case 1:
		break;
	case 2:
		if (t->request == REQ_PRESENT_END) {
			t->busy_word = 3;
			AaInv_FreeElements(g, s);
			t->mode[d]++;
			return;
		}
		if (t->request == REQ_RECORD) {
			AaInv_FreeElements(g, s);
			t->state[d] = AA_TS_DIALOGUE;   /* 0x0000040A: kind 0A, mode 4 */
			t->mode[d] = 4;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
			return;
		}
		if (ctx->halt == 1)
			return;
		AaInv_FreeElements(g, s);
		t->busy_word = 3;
		t->state[d - 1] = AA_TS_PANEL;
		t->mode[d - 1] = t->phase[d - 1] = t->state_b3[d - 1] = 0;
		t->depth = (uint8_t) (d - 1);
		return;
	case 3:
		t->depth = (uint8_t) (d - 1);
		return;
	default:
		return;
	}
	// Mode 1: settled and no button set pending: the request cleared,
	// the elements freed, mode 2.
	if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
		return;
	t->busy_word = 0;
	t->request = 0;
	AaInv_FreeElements(g, s);
	t->mode[d]++;
}

// =========================================================================
// State 06, sub_020593FC: Examine, through the seven-entry table at
// 0x020BC4DC, then sub_02043550 draws the cursor unless +0x21 hides it.

#define EX_CURSOR_HOME_X 0x80
#define EX_CURSOR_HOME_Y 0x60
#define EX_CURSOR_MIN_X  8
#define EX_CURSOR_MAX_X  0xF9
#define EX_CURSOR_MIN_Y  0x18
#define EX_CURSOR_MIN_Y_PLATE 0x1F  /* under the Court Record plate, x >= 0xB1 */
#define EX_CURSOR_MAX_Y  0xA9
#define EX_CURSOR_MAX_Y_PLATE 0xA2  /* over Back and the plates */
#define EX_STEP          3
#define EX_LEAVE_FRAMES  0x1E
#define EX_MSG_NOTHING   0x2B
#define EX_MSG_FIRST     0x8D
#define EX_MSG_S12       0xBD
// sub_020535C4: the examine block's own machine, which zooms the room
// onto the touch screen on entry (phases 0-4), wipes it for an examine
// (0x0A-0x0D), and puts it away on leaving (0x1E-0x20). The scroll at
// display + 0x12 runs from 0x13F up by 8 past 0x1FF, and the character
// blends out over 16 frames.
#define EX_WIPE_FROM     0x13F
#define EX_WIPE_LIMIT    0x1FF
#define EX_WIPE_STEP     8
#define EX_BLEND_FRAMES  0x10
#define EX_LEAVE_FADE    0x10

static void ExamineCursorClamp(AaTouchScreen *s, const AaTouch *t)
{
	int x = s->cursor_x, y = s->cursor_y;

	if (x < EX_CURSOR_MIN_X + 1)
		x = EX_CURSOR_MIN_X;
	if (x > EX_CURSOR_MAX_X - 1)
		x = EX_CURSOR_MAX_X;
	if (x < 0xB1) {
		if (y < EX_CURSOR_MIN_Y + 1)
			y = EX_CURSOR_MIN_Y;
	} else if (y < EX_CURSOR_MIN_Y_PLATE + 1) {
		y = EX_CURSOR_MIN_Y_PLATE;
	}
	// The bottom: the plates at the right when something is examinable,
	// Back at the left, and the arrows when either is wanted.
	if ((x < 0xB1 || !t->ex.examinable) && x > 0x57
	    && (x < 0x61 || x > 0x9F
	        || (!(t->pieces.flags[8] & AA_PIECE_WANTED)
	            && !(t->pieces.flags[10] & AA_PIECE_WANTED)))) {
		if (y > EX_CURSOR_MAX_Y - 1)
			y = EX_CURSOR_MAX_Y;
	} else if (y > EX_CURSOR_MAX_Y_PLATE - 1) {
		y = EX_CURSOR_MAX_Y_PLATE;
	}
	s->cursor_x = (int16_t) x;
	s->cursor_y = (int16_t) y;
}

// The smoothed cursor at the investigation block's +0/+2: a quarter of
// the way each frame, and snapped within five. The quarter rounds
// toward zero (0x02058BB8-0x02058BC0: `asr`, `add ... lsr #30`, `asr
// #2`), so a move left or up steps no further than one right or down.
static void ExamineEase(AaGlobals *g, const AaTouchScreen *s)
{
	int d;

	d = (int) s->cursor_x - g->ex_x;
	if (d > -5 && d < 5)
		g->ex_x = s->cursor_x;
	else if (d != 0)
		g->ex_x = (int16_t) (g->ex_x + d / 4);
	d = (int) s->cursor_y - g->ex_y;
	if (d > -5 && d < 5)
		g->ex_y = s->cursor_y;
	else if (d != 0)
		g->ex_y = (int16_t) (g->ex_y + d / 4);
}

// sub_020353D8(0x020CDF24): what is under the cursor the player sees --
// the eased one at the block's +0/+2, not the target it eases toward,
// over the view's scroll both ways (scene +0x1C, +0x1E). The port
// tested the target with no vertical scroll until 2026-10-26: while
// the cursor moved the two were ~12 px apart.
static unsigned UnderCursor(const AaGlobals *g)
{
	return AaSpot_Message(g, g->scene->scroll_x, g->scene->scroll_y, g->ex_x, g->ex_y);
}

// sub_020535C4(&block[0xE00]): the examine block's machine, as far as the
// port models it -- phases and counts; the DS's BG copies and palette
// writes are the platform's wipe. Returns 0 when it has finished.
static int ExamineFx(AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchExamine *e = &t->ex;
	AaDisplay *d = g->display;

	switch (e->phase) {
	case 0:
		AaPort_PictureNow(g->scene->picture);
		// The DS loads this copy for the touch screen and pastes its
		// details at phase 2, while the top screen keeps the room as it
		// was; the port's one view *is* that copy, so the details go in
		// with it -- left to phase 2, the room's pasted photos were gone
		// for the blend's frames at every Examine (the user, perf21,
		// Grossberg's office). Phase 2's paste is then the same again.
		AaInvest_RoomDetail(g, g->scene->picture);
		/* sub_0201C83C(picture): its palette */
		// [0x020D36D7 + depth * 0xBC] is the record's **fourth byte**, b3:
		// 1 after an examine (the record is put back as 0x01000006), so
		// the re-entry skips the blend and the second screen's fade.
		if (t->state_b3[t->depth] == 1) {
			e->x = 0;       /* [+2] and [+3] */
			e->phase++;
		} else {
			if (g->character_shown)
				AaAnim_Fade(g, 0x0C, 1);
			/* sub_02017AA8(2, 1, 2, 8): the second screen's fade */
			e->x = EX_BLEND_FRAMES;
			e->phase++;
		}
		break;
	case 1:
		if (e->x-- != 0)
			break;
		/* the BG copy, the palette, the scroll */
		d->layer2_y = 0;
		e->phase++;
		break;
	case 2:
		/* fade2 done: the room shown on the touch screen */
		AaInvest_RoomDetail(g, g->scene->picture);
		e->phase++;
		break;
	case 3:
		d->layer2_y = (uint16_t) ((d->layer2_y - EX_WIPE_STEP) & EX_WIPE_LIMIT);
		if ((int16_t) d->layer2_y <= EX_WIPE_FROM) {
			d->layer2_y = 0;
			e->phase++;
		}
		break;
	case 4:
		e->phase = 0;
		return 0;
	case 0x0A:
		d->layer2_y = EX_WIPE_FROM;
		e->phase++;
		break;
	case 0x0B:
		if (d->layer2_y + EX_WIPE_STEP > EX_WIPE_LIMIT)
			d->layer2_y = 0;
		else
			d->layer2_y = (uint16_t) (d->layer2_y + EX_WIPE_STEP);
		if (d->layer2_y == 0) {
			if (g->character_shown) {
				AaAnim_Fade(g, 4, 1);
				e->x = EX_BLEND_FRAMES;
			} else {
				e->x = 0;
			}
			e->phase++;
		}
		break;
	case 0x0C:
		if (e->x-- != 0)
			break;
		if (!g->character_shown) {
			e->phase = 0;
			return 0;
		}
		e->x = EX_BLEND_FRAMES;
		e->phase++;
		break;
	case 0x0D:
		if (e->x-- == 0) {
			e->phase = 0;
			return 0;
		}
		break;
	case 0x1E:
		/* sub_02017AA8(2, 1, 1, 8): the second screen fades out */
		e->x = EX_LEAVE_FADE;
		e->phase++;
		break;
	case 0x1F:
		if (e->x-- == 0)
			e->phase++;
		break;
	case 0x20:
		AaPort_TouchVram(0);
		e->phase = 0;
		return 0;
	default:
		e->phase++;
		break;
	}
	return 1;
}

void AaTouch_State06(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaTouchExamine *e = &t->ex;
	unsigned d = t->depth;
	unsigned message;

	switch (t->mode[d]) {
	case 0:                                 /* 0x020592C4 */
		if (t->phase[d] == 0) {
			unsigned i;

			for (i = 0; i < 4; ++i)
				s->slot[i].phase = 0;
			s->flag21 = 1;
			e->examinable = 0;
			/* sub_0205359C: the press block reset */
			e->held = e->dragging = 0;
			e->x = e->y = 0x200;
			e->dx = e->dy = 0;
			AaTouch_Layout(t, 6);
			AaInv_LayoutPans(g, 6);
			t->busy_byte = AaInv_RoomPans(g) ? 0x2A : 0x28;
			t->phase[d]++;
		} else if (t->phase[d] == 1 && AaPiece_Cleared(&t->pieces)) {
			AaPort_TouchArt(2);
			/* sub_02019878(0x02F513A8, 0x100, 0x80, 3): the cursor's art */
			e->phase = 0;
			t->mode[d] = 1;
			t->phase[d] = 0;
		}
		break;
	case 1:                                 /* 0x020590AC */
		if (t->phase[d] == 0) {
			if (ExamineFx(g))
				break;
			if (!AaPiece_Settled(&t->pieces))
				break;
			if (t->busy_byte != 0)
				break;
			g->ex_x = 0;
			g->ex_y = 0x18;
			s->flag21 = 0;
			t->phase[d]++;
		} else if (t->phase[d] == 1) {
			// The cursor eases to the middle, snapping within five.
			int dx = EX_CURSOR_HOME_X - g->ex_x, dy = EX_CURSOR_HOME_Y - g->ex_y;

			g->ex_x = (int16_t) (g->ex_x + dx / 5);
			g->ex_y = (int16_t) (g->ex_y + dy / 5);
			dx = g->ex_x - EX_CURSOR_HOME_X;
			if (dx > -5 && dx < 5)
				g->ex_x = EX_CURSOR_HOME_X;
			dy = g->ex_y - EX_CURSOR_HOME_Y;
			if (dy > -5 && dy < 5)
				g->ex_y = EX_CURSOR_HOME_Y;
			if (g->ex_x == EX_CURSOR_HOME_X && g->ex_y == EX_CURSOR_HOME_Y) {
				s->cursor_x = EX_CURSOR_HOME_X;
				s->cursor_y = EX_CURSOR_HOME_Y;
				t->busy_word = 0;
				if (t->request == REQ_ADVANCE)
					t->request = 0;
				AaInv_FreeElements(g, s);
				t->mode[d] = 2;
				t->phase[d] = 0;
			}
		}
		break;
	case 2: {                               /* 0x02058908: the cursor */
		int on_arrows;

		e->examinable = 0;
		message = UnderCursor(g);
		if (message != EX_MSG_NOTHING
		    && !(g->section == 1 && message == EX_MSG_FIRST)
		    && !(g->section == SECTION_BARRED && message == EX_MSG_S12))
			e->examinable = 1;
		/* sub_02053430 / sub_02036844(1): the press-and-drag timing */
		on_arrows = AaElement_Hit(g->elements, AA_HIT_PRESS, 0xB0, 0xA2, 0x50, 7);
		if (AaElement_Hit(g->elements, AA_HIT_PRESS, 0, 0x10, 0x100, 0xA0) == 0
		    || AaElement_Hit(g->elements, AA_HIT_PRESS, 0xB0, 0x10, 0x50, 0x0C)
		    || AaElement_Hit(g->elements, AA_HIT_PRESS, 0, 0xA2, 0x58, 0x0C)
		    || on_arrows) {
			// The pen is off the room (or on a plate): the pad moves
			// the cursor three a frame.
			if (pad->held & AA_KEY_LEFT)
				s->cursor_x = (int16_t) (s->cursor_x - EX_STEP);
			if (pad->held & AA_KEY_RIGHT)
				s->cursor_x = (int16_t) (s->cursor_x + EX_STEP);
			if (pad->held & AA_KEY_UP)
				s->cursor_y = (int16_t) (s->cursor_y - EX_STEP);
			if (pad->held & AA_KEY_DOWN)
				s->cursor_y = (int16_t) (s->cursor_y + EX_STEP);
		} else if (!(t->pieces.flags[8] & AA_PIECE_WANTED)
		           && !(t->pieces.flags[10] & AA_PIECE_WANTED)) {
			s->cursor_x = (int16_t) g->elements->pointer.press_x;
			s->cursor_y = (int16_t) g->elements->pointer.press_y;
		} else if (!on_arrows) {
			s->cursor_x = (int16_t) g->elements->pointer.press_x;
			s->cursor_y = (int16_t) g->elements->pointer.press_y;
		}
		ExamineCursorClamp(s, t);
		ExamineEase(g, s);
		// The cursor's art and piece 0xD by what is under it, and the
		// button set by the room.
		// sub_02037A0C(sl, 0x0D, ...): piece 0x0D, the "Examine" plate
		// (its handler 0x02036938 presses A), is up while something is
		// under the cursor (+0xE0C, set at 0x02058924-0x02058970).
		// Set when something is under it (0x02058C44, r3 = 0), cleared when
	// not (0x02058CD8, r3 = 1): the last argument is "clear", and the
	// port had it the other way round until 2026-10-26.
	AaPiece_Bits(&t->pieces, 0x0D, AA_PIECE_WANTED, e->examinable == 0);
		t->busy_byte = (uint8_t) (e->examinable ? (AaInv_RoomPans(g) ? 0x26 : 0x24)
		                          : (AaInv_RoomPans(g) ? 0x2A : 0x28));
		if (g->state == STATE_MENU) {
			if (t->request != REQ_AWAY)
				break;
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			t->state[d] = AA_TS_EXAMINE;    /* 0x01000606 */
			t->mode[d] = 6;
			t->phase[d] = 0;
			t->state_b3[d] = 1;
			AaTouch_Push(t, AA_TS_MENU);
			t->state_b3[t->depth] = t->state_b3[d];
			t->picture = g->scene->picture;
			break;
		}
		if (g->state == STATE_RECORD) {
			if (t->request != REQ_RECORD)
				break;
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			t->state[d] = AA_TS_EXAMINE;    /* 0x00000606 */
			t->mode[d] = 6;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
			break;
		}
		if (pad->pressed & AA_KEY_A) {
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			t->mode[d] = 5;
			t->phase[d] = 0;
			break;
		}
		if (pad->pressed & AA_KEY_B) {
			AaSound_Effect(EFFECT_BACK);
			AaInv_Busy3(t);
			AaInv_SetGameWord(g, IDLE_WORD);
			AaInv_FreeElements(g, s);
			t->mode[d] = 4;
			t->phase[d] = 0;
			break;
		}
		if (!(pad->pressed & AA_KEY_L))
			break;
		if (!AaInv_RoomPans(g))
			break;
		{
			int x = g->scene->scroll_x;

			if (x != 0 && x != 0x80 && x != REST_FAR)
				break;
		}
		AaInv_StartPan(g);
		AaInv_Busy3(t);
		t->mode[d] = 3;
		t->phase[d] = 0;
		break;
	}
	case 3:                                 /* 0x02058804: the pan's wait */
		if (g->scene->scrolling == 0) {
			AaInv_PanArrows(g);
			t->mode[d] = 2;
			t->busy_word = 0;
		}
		break;
	case 4:                                 /* 0x02058798: leaving */
		if (t->phase[d] == 0) {
			e->phase = 0x1E;
			// **The character back as Examine goes.** The fades at the
			// way in and at each examine (0x0C, 4) are the DS's on the
			// room's copy that travels to the touch screen; its top
			// screen keeps the character throughout and shows it,
			// undimmed, as Back brightens it (screenshots\ref-ds-q-exam-c-
			// menu.png). The port's one view is that copy, so the
			// character is hidden while Examine is up, and nothing put
			// it back: Gumshoe stayed gone until the room was left and
			// entered again (the user, perf21).
			if (g->character_shown && g->character
			    && (g->character->flags & AA_OF_LIVE)) {
				g->character->flags &= ~(AA_OF_FADING | AA_OF_FADE_OUT | AA_OF_FADE_HIDE);
				AaAnim_Show(g->character, 1);
			}
			t->phase[d]++;
		} else if (t->phase[d] == 1 && ExamineFx(g) == 0) {
			AaTouch_Pop(t);
		}
		break;
	case 5:                                 /* 0x02058390: the examine */
		switch (t->phase[d]) {
		case 0:
			AaSound_Effect(EFFECT_CHOOSE);
			s->flag21 = 1;
			t->phase[d]++;
			break;
		case 1:
			/* the wipe's set-up: BG3, the palette, layer2 to 0x13F */
			g->display->layer2_x = 0;
			g->display->layer2_y = EX_WIPE_FROM;
			t->phase[d]++;
			break;
		case 2:
			if (g->display->layer2_y + EX_WIPE_STEP > EX_WIPE_LIMIT)
				g->display->layer2_y = 0;
			else
				g->display->layer2_y = (uint16_t) (g->display->layer2_y + EX_WIPE_STEP);
			if (g->display->layer2_y != 0)
				break;
			if (g->character_shown) {
				// The port's guard: the fade starts from full strength,
				// and on the port's one view (the DS's touch-screen copy)
				// the way in has already faded the character out. Faded
				// again, Gumshoe came back for the blend's frames at
				// every A and went (the user, perf24). The wait stays.
				if (g->character && (g->character->flags & AA_OF_DRAWN))
					AaAnim_Fade(g, 4, 1);
				s->byte1f = EX_BLEND_FRAMES;
			} else {
				s->byte1f = 0;
			}
			/* sub_0201BD98(picture, 0, 3, 0) */
			AaFrame_WindowStart(ctx, g, 5);
			t->phase[d]++;
			break;
		case 3:
			if (s->byte1f-- != 0)
				break;
			t->phase[d]++;
			break;
		case 4:
			message = UnderCursor(g);       /* 0x02058718 */
			AaVm_GoTo(ctx, g, message);
			g->ui_byte6 = 1;            /* [0x020CDF24 + 6] = 1 */
			t->state[d] = AA_TS_EXAMINE;    /* 0x01000006 */
			t->mode[d] = 0;
			t->phase[d] = 0;
			t->state_b3[d] = 1;
			AaTouch_Push(t, AA_TS_DIALOGUE);
			t->state_b3[t->depth] = t->state_b3[d];
			break;
		default:
			break;
		}
		break;
	case 6:                                 /* 0x02058294: back from the dialogue */
		if (t->state_b3[d] > 1)
			break;
		switch (t->phase[d]) {
		case 0:
			s->flag21 = 1;
			AaTouch_Layout(t, 6);
			AaInv_LayoutPans(g, 6);
			t->busy_byte = 4;
			t->phase[d]++;
			break;
		case 1:
			if (AaPiece_Cleared(&t->pieces)) {
				AaPort_TouchArt(2);
				t->phase[d]++;
			}
			break;
		case 2:
			if (AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				t->busy_word = 0;
				// REQ_AWAY kept, as in state 0A's mode 1.
				if (t->request != REQ_AWAY)
					t->request = 0;
				s->flag21 = 0;
				t->mode[d] = 2;
				t->phase[d] = 0;
			}
			break;
		default:
			break;
		}
		break;
	default:
		g->state_trap = 1;
		break;
	}
	// sub_02043550 after the mode, whatever the mode (0x02059424-
	// 0x0205944C): the cursor drawn every frame the record's +0x21 is
	// clear -- gliding in from the corner (mode 1), through a pan (3) and
	// while leaving (4) as well. Drawn in mode 2 alone until 2026-10-26:
	// it appeared at the middle, and went during a pan and Back.
	if (!s->flag21)
		AaPort_ExamineCursor(g->ex_x, g->ex_y, e->examinable, 1);
}

// =========================================================================
// State 0A, sub_020505AC: the dialogue inside the investigation -- a
// hotspot's message, a topic's, the room's own. It holds the tap panel
// (slot 2, sub_0204E6B0) while the script runs, answers the requests the
// script and the keys make, and pops back to the screen under it when
// the script halts.

#define REQ_CHOICE     0x07
#define REQ_EVIDENCE   0x1D     /* state 0E: the fifth case's */
#define REQ_REENTER    0x27     /* the parent re-shown at its mode 8 */
// The word the dialogue writes when the record comes back after a
// present (0x020512EC): game state 7 with b3 2, so the list re-opens in
// Present mode with its cursor restored. Not a plain 7 -- the port wrote
// that until 2026-09-23, and the list came back with no way out.
#define RECORD_AGAIN_WORD 0x02000007u

void AaTouch_State0A(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;

	(void) pad;
	switch (t->mode[d]) {
	case 0:
		if (ctx->halt == 1) {
			AaInv_Busy3(t);
			return;
		}
		AaTouch_Layout(t, 10);
		t->mode[d] = 0xF0;
		return;
	case 0xF0:
		if (!AaPiece_Cleared(&t->pieces))
			return;
		s->panel_phase = 0;
		s->panel_sub = 0;
		s->panel_bits = 0;
		// sub_0204E6B0(sl, 2) once here too (0x02050698): the panel's
		// init runs this frame, and it lands a frame sooner.
		AaInv_PanelStep(s);
		t->busy_byte = 0x3C;
		AaPort_TouchArt(0);
		t->mode[d] = 1;
		return;
	case 1:
		AaInv_PanelStep(s);                   /* sub_0204E6B0(sl, 2) */
		if (!(s->panel_bits & 1))
			return;
		if (!AaPiece_Settled(&t->pieces))
			return;
		if (t->busy_byte != 0)
			return;
		t->busy_word = 0;
		// (0x020506F8) -- and **the port keeps state 10's REQ_AWAY
		// too**, which the DS would drop here: the busy byte can run
		// out a frame before the plates settle, Start is taken in that
		// frame (nothing reads as busy), state 10 asks for the menu, and
		// this clear lost the request -- the question never came and
		// the game stood still (found by the suspend route, case 2).
		// Kept, mode 2 below answers it as it answers any Start.
		if (!(t->request == REQ_RECORD && g->state_b3 == 3) && t->request != REQ_FADE2
		    && t->request != REQ_AWAY)
			t->request = 0;
		AaInv_FreeElements(g, s);
		t->mode[d]++;
		t->phase[d] = 0;
		return;
	case 2:
		break;
	case 3:
		if (t->phase[d] == 0) {
			s->panel_phase = 3;     /* the panel leaves */
			t->phase[d]++;
		} else if (t->phase[d] != 1) {
			return;
		}
		AaInv_PanelStep(s);
		if (!(s->panel_bits & 2))
			return;
		switch (s->byteb8) {
		case 0:
			if (t->restore_cursor == 0) {
				AaTouch_Pop(t);
				return;
			}
			// The record again, with its cursor restored.
			t->state[d] = AA_TS_RECORD;
			t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
			AaInv_SetGameWord(g, RECORD_AGAIN_WORD);
			return;
		case 1:                         /* the record */
			// 0x020512F0 = 0x0000040A: back at mode 4, where the
			// pop-up's forced-show flag is honoured. (The port had
			// this and the choice's literal the other way round
			// until 2026-09-23, and an item added inside a dialogue
			// left the pop-up up for ever.)
			t->state[d] = AA_TS_DIALOGUE;
			t->mode[d] = 4;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
			return;
		case 2:                         /* the choice screen */
			t->state[d] = AA_TS_DIALOGUE;   /* 0x020512F4 = 0x0000050A: back at mode 5 */
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_CHOICE);
			t->state_b3[t->depth] = t->state_b3[d];
			return;
		case 4:
			// Back to the panel's screen at the bottom, with the
			// parent's own tidying: Talk's reload flag, Examine's
			// display words.
			if (g->fade_kind != 0)
				return;
			/* sub_02017AA8(1, 1, 1, 0x1F) */
			AaPort_TouchVram(0);
			t->restore_cursor = 0;
			if (d >= 1 && t->state[d - 1] == AA_TS_TALK)
				t->byteea4 = 0;
			if (d >= 1 && t->state[d - 1] == AA_TS_EXAMINE) {
				/* [display + 0x9E], [+0xA4] and the eight presets */
				AaPort_DisplayPreset(1);
			}
			t->depth = 0;
			t->state[0] = AA_TS_PANEL;
			t->mode[0] = t->phase[0] = t->state_b3[0] = 0;
			return;
		case 5:                         /* the record, presenting */
			t->state[d] = AA_TS_DIALOGUE;
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
			g->return_state = (uint32_t) (g->state | g->sub_state << 8
			                              | g->state_b2 << 16 | g->state_b3 << 24);
			AaInv_SetGameWord(g, 0x0A04u | (uint32_t) g->state_b3 << 24);
			return;
		default:
			g->state_trap = 1;      /* 3, 6..9: the fifth case's screens */
			return;
		}
	case 4:
		if (t->state_b3[d] != 0) {
			t->state_b3[d]--;
			return;
		}
		if (t->restore_cursor == 2)
			t->restore_cursor = 1;
		if (ctx->halt == 1) {
			if (t->restore_cursor == 0) {
				AaTouch_Pop(t);
			} else {
				t->state[d] = AA_TS_RECORD;
				t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
				AaPort_TouchArt(5);
				AaTouch_Layout(t, 9);
				t->busy_byte = 0x18;
				AaInv_SetGameWord(g, RECORD_AGAIN_WORD);
			}
		} else {
			// 0x0000F00A (0x02051098): mode 0xF0, the panel's wait --
			// not mode 0, which laid out 10 again a frame later and,
			// with the script halted, parked busy where the DS goes on.
			AaTouch_Layout(t, 10);
			t->state[d] = AA_TS_DIALOGUE;
			t->mode[d] = 0xF0;
			t->phase[d] = t->state_b3[d] = 0;
		}
		if (t->byte_ea8 != 1)
			return;
		if (g->state == 8)
			g->sub_state = 2;
		AaInv_Busy3(t);
		t->byte_ea8 = 0;
		return;
	case 5: case 7:
		// Back from the choice screen, the record or Start's menu:
		// 0x0000F00A (0x020510EC, 0x02051290), mode 0xF0.
		AaTouch_Layout(t, 10);
		t->busy_byte = 0x3C;
		t->state[d] = AA_TS_DIALOGUE;
		t->mode[d] = 0xF0;
		t->phase[d] = t->state_b3[d] = 0;
		return;
	case 8:
		AaTouch_Layout(t, 10);
		t->busy_byte = 0x3C;
		t->state[d] = AA_TS_DIALOGUE;
		t->mode[d] = 0xF0;              /* 0x0000F00A, 0x020512B4 */
		t->phase[d] = t->state_b3[d] = 0;
		if (t->state[0] == AA_TS_PANEL)
			AaInv_SetGameWord(g, g->return_state);
		return;
	case 6:
		// Opcode 34's room move, as state 05's mode 7 has it.
		if (t->phase[d] == 0) {
			t->restore_cursor = 0;
			if (t->state[0] == AA_TS_TEXT) {
				t->depth = 0;
				t->state[0] = AA_TS_TEXT;
				t->mode[0] = t->phase[0] = t->state_b3[0] = 0;
				return;
			}
			if (t->state[0] != AA_TS_PANEL)
				return;
			g->room_index = (uint8_t) ctx->pc[1];
			ctx->pc += 2;
			g->fade_kind = 2;
			g->fade_period = 0;
			g->fade_step = 2;
			g->fade_counter = 0;
			g->fade_layers = 0x1F;
			AaPort_Fade(2, 0x1F);
			AaInv_SetGameWord(g, ENTER_ROOM_WORD);
			t->phase[d]++;
		} else if (t->phase[d] == 1 && g->state_b2 == 1 && g->fade_kind == 0) {
			t->depth = 0;
			t->state[0] = AA_TS_PANEL;
			t->mode[0] = t->phase[0] = t->state_b3[0] = 0;
			/* the display's flags, the presets, VRAM mode 0 */
			AaPort_TouchVram(0);
			if (t->byteea4 == 1)
				t->byteea4 = 0;
			/* sub_02017AA8(1, 0, 2, 0x0F) */
		}
		return;
	default:
		g->state_trap = 1;
		return;
	}
	// Mode 2: the message runs. The panel steps; the record from game
	// state 7, the system menu from 10, and otherwise the requests --
	// or, with none and the script halted, the way out.
	AaInv_PanelStep(s);
	if (g->state == STATE_RECORD) {
		if (t->request != REQ_RECORD)
			return;
		if (t->restore_cursor != 0)
			t->restore_cursor = 2;
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		AaTouch_Layout(t, 0x23);
		s->byteb8 = 1;
		t->mode[d]++;
		t->phase[d] = 0;
		return;
	}
	if (g->state == STATE_MENU) {
		if (t->request != REQ_AWAY)
			return;
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		AaTouch_Layout(t, 0x23);
		// 0x0000070A (0x02050890): parked at mode 7, which on the
		// menu's pop lays out 10 again and brings the panel back in.
		// Read as 0x020A (mode 2) until 2026-10-26: after Start and back
		// inside a dialogue the panel stayed off until its message ended.
		t->state[d] = AA_TS_DIALOGUE;
		t->mode[d] = 7;
		t->phase[d] = 0;
		t->state_b3[d] = 0;
		AaTouch_Push(t, AA_TS_MENU);
		t->state_b3[t->depth] = t->state_b3[d];
		return;
	}
	if (t->request == 0) {
		if (ctx->halt != 1)
			return;
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		s->byteb8 = 0;
		t->mode[d]++;
		t->phase[d] = 0;
		return;
	}
	AaInv_FreeElements(g, s);
	AaInv_Busy3(t);
	AaTouch_Layout(t, 0x23);
	switch (t->request) {
	case REQ_ROOM:
		t->mode[d] = 6;
		t->phase[d] = 0;
		break;
	case REQ_RECORD:   s->byteb8 = 1; t->mode[d]++; t->phase[d] = 0; break;
	case REQ_CHOICE:   s->byteb8 = 2; t->mode[d]++; t->phase[d] = 0; break;
	case REQ_EVIDENCE: s->byteb8 = 3; t->mode[d]++; t->phase[d] = 0; break;
	case REQ_FADE2:    s->byteb8 = 4; t->mode[d]++; t->phase[d] = 0; break;
	case REQ_REENTER:
		if (d >= 1) {
			t->mode[d - 1] = 8;
			t->phase[d - 1] = 0;
		}
		AaInv_Busy3(t);
		AaTouch_Pop(t);
		break;
	case 0x2E: s->byteb8 = 5; t->mode[d]++; t->phase[d] = 0; break;
	case 0x29: s->byteb8 = 6; t->mode[d]++; t->phase[d] = 0; break;
	case 0x32: s->byteb8 = 7; t->mode[d]++; t->phase[d] = 0; break;
	case 0x34: s->byteb8 = 8; t->mode[d]++; t->phase[d] = 0; break;
	case 0x2F: s->byteb8 = 9; t->mode[d]++; t->phase[d] = 0; break;
	default:
		break;
	}
}
