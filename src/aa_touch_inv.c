// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The investigation's touch screens** (aa_touch.h): 05, the dialogue's
// panel and the command menu; 06 Examine; 07 Move; 08 Talk; 09 Present.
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
// from. The ones that could only be inferred are marked STAND-IN.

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

// -- shared ---------------------------------------------------------------

#define PIC_BARRED     0x73     /* the one room that does not pan for one section */
#define SECTION_BARRED 0x12
#define FLAG_BARRED    0x45u
#define REST_FAR       0x100
#define REQ_ADVANCE    0x07
#define REQ_RECORD     0x18     /* "open the record" from R, wherever */
#define REQ_ROOM       0x15     /* opcode 34: a scripted move to a room */
#define REQ_BACK       0x14     /* Move: back */
#define REQ_TALK_BACK  0x16
#define REQ_PRESENT_END 0x17
#define REQ_MENU       0x42
#define REQ_AWAY       0x22     /* every screen's "go away" */
#define REQ_FADE2      0x20
#define STATE_MENU     10       /* game state 10: the Start menu */
#define STATE_RECORD   7
#define EFFECT_CHOOSE  0x2Bu
#define EFFECT_MOVE    0x2Au
#define EFFECT_BACK    0x2Cu
#define EFFECT_KEY     0x31u
#define IDLE_WORD      0x104u   /* game state 4, sub-state 1 */
#define ENTER_ROOM_WORD 0x504u
#define MENU_HOLD      10       /* [+0xE2C]: frames before the plates flip */
// sub_02037924 over the tables at 0x020BC518 (Talk) and 0x020BC560
// (Move): keyframes at 0 and 8, the end marker at the ninth call.
#define SLIDE_FRAMES   9
#define WORD_ANGLE_UP  0x8000u
#define WORD_ANGLE_HALF 0x4000u
#define WORD_ANGLE_LOW 0xC000u

static AaTouchScreen *Scr(AaTouch *t)
{
	return AaTouch_Screen(t);
}

// The loop every state has: sub_0203699C over the elements this screen
// took, then none.
static void FreeElements(AaGlobals *g, AaTouchScreen *s)
{
	unsigned i;

	for (i = 0; i < s->taken && i < 8; ++i)
		AaElement_Free(g->elements, s->element[i]);
	s->taken = 0;
}

static void Busy3(AaTouch *t)
{
	t->busy_word = 3;
}

// The test three screens make before offering the pan: the room is a
// wide one, and not scene 0x73 in section 0x12 with flag 0x45 set.
static int RoomPans(const AaGlobals *g)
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
static void PanArrows(AaGlobals *g)
{
	AaTouch *t = g->touch;

	if (!RoomPans(g))
		return;
	// sub_02037A0C(sl, n, 1, v): bit 0 of piece n to v. At the left
	// rest piece 8 (the arrow plate) is on and 10 off; at the far rest
	// the other way round.
	if (g->scene->scroll_x == 0) {
		AaPiece_Bits(&t->pieces, 10, AA_PIECE_WANTED, 1);
		AaPiece_Bits(&t->pieces, 8, AA_PIECE_WANTED, 0);
	} else if (g->scene->scroll_x == REST_FAR) {
		AaPiece_Bits(&t->pieces, 10, AA_PIECE_WANTED, 0);
		AaPiece_Bits(&t->pieces, 8, AA_PIECE_WANTED, 1);
	}
}

// The pan, as game state 4's [1] starts it (src/aa_invest.c has the
// same lines): effect, the scene's step, the state word put by, and
// sub-state 3.
static void StartPan(AaGlobals *g)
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

static void SetGameWord(AaGlobals *g, uint32_t word)
{
	g->state = (uint8_t) word;
	g->sub_state = (uint8_t) (word >> 8);
	g->state_b2 = (uint8_t) (word >> 16);
	g->state_b3 = (uint8_t) (word >> 24);
}

// sub_02037924's walk of a slide table for one slot: the slot's delay
// runs out first, then a frame a call, and the ninth call finds the
// table's end. 1 once it has arrived.
static int SlideIn(AaTouchSlot *s)
{
	if (s->delay) {
		s->delay--;
		return 0;
	}
	if (s->frame >= SLIDE_FRAMES)
		return 1;
	s->frame++;
	return s->frame >= SLIDE_FRAMES;
}

// Start (sub_02025C24(0), effect 0x31) and R (effect 0x31, the record),
// as the screens offer them behind globals + 0x90 bit 4.
static void KeyMenu(AaCtx *ctx, AaGlobals *g)
{
	AaState_Suspend(ctx, g);
	AaSound_Effect(EFFECT_KEY);
}


// The tap panel, slot 4 of states 05 and 0A (sub_0204E6B0 and its phase
// table at 0x020BC28C): phase 1 turns it in from 0xC000 by 0x800 a frame
// to 0x10000 -- eight frames -- and sets bit 0 of its byte +6; phase 3
// turns it out to 0x4000, eight frames, and sets bit 1; 5 and 6 are the
// same for a re-entry. The tap it takes is the port's A key.
#define PANEL_STEP     0x800u
#define PANEL_IN_FROM  0xC000u
#define PANEL_IN_END   0x10000u
#define PANEL_OUT_END  0x4000u

static void PanelStep(AaTouchScreen *s)
{
	switch (s->panel_phase) {
	case 0:                         /* 0x0204E658: init */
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

// The plates' flip when one is chosen (sub_02054210's phases): the
// chosen plate shrinks from 100 to 90 by 4, grows back by 8, slides
// over a nine-frame table, holds 31 frames, then turns by 0x5B0 a frame
// until 0x3C71. Frame counts, not the drawing.
#define FLIP_SHRINK    3
#define FLIP_GROW      2
#define FLIP_HOLD      31
#define FLIP_TURN      11       /* ceil(0x3C71 / 0x5B0) */
#define FLIP_FRAMES    (FLIP_SHRINK + FLIP_GROW + SLIDE_FRAMES + FLIP_HOLD + FLIP_TURN)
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
// sub_02054ABC's init, 1 the entrance above, 2 in place, 7 the chosen
// one's flip (sub_02054210, bit 1 at its end), 8 done. Talk and Present
// are hidden when no character is in the room (init's [+0x39], [+0x53]).
static void PlatesInit(AaGlobals *g, AaTouchScreen *s)
{
	unsigned i;

	for (i = 0; i < 4; ++i) {
		s->slot[i].phase = 0;
		s->slot[i].delay = 0;
		s->slot[i].frame = 0;
		s->slot[i].arrived = 0;
		s->slot[i].pressed = 0;
		s->slot[i].live = (uint8_t) (i < 2 || g->character_shown);
	}
	s->flags22 = 0;
	s->byte1d = 1;                  /* init hands straight to phase 1 */
	s->count = 0;
}

static void PlatesStep(AaTouchScreen *s)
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
	case 7:                         /* the chosen one flips */
		if (++s->count >= FLIP_FRAMES) {
			s->flags22 |= 2;
			s->byte1d = 8;
		}
		break;
	default:                        /* 2 in place, 8 done, 5 re-entry: nothing here */
		break;
	}
}

void AaTouch_State05(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = Scr(t);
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
				Busy3(t);
				t->byte_ea8 = 0;
			}
			AaPort_TouchVram(0);
			AaPort_TouchVram(0x0D);
			t->byte_698 = 1;
			// [display + 0x9E] = 0x1F04, [+0x9C] = 0x946: two words of
			// the display record the port does not model.
			s->byteb8 = 0;
			if (ctx->halt == 1) {
				Busy3(t);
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
		PanelStep(s);                   /* sub_0204E6B0(sl, 4) */
		if ((s->panel_bits & 1) && AaPiece_Settled(&t->pieces)
		    && t->busy_byte == 0) {
			t->busy_word = 0;
			t->request = 0;
			FreeElements(g, s);
			t->state[d] = AA_TS_PANEL;
			t->mode[d] = 2;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
		}
		break;
	case 2:
		switch (t->phase[d]) {
		case 0:
			PanelStep(s);                   /* sub_0204E6B0(sl, 4) */
			// The requests this screen answers, or, with none and
			// the script halted, the menu.
			if (t->request == 0) {
				if (ctx->halt == 1) {
					Busy3(t);
					s->panel_phase = 3;
					t->phase[d]++;
				}
				break;
			}
			FreeElements(g, s);
			Busy3(t);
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
			PanelStep(s);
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
			FreeElements(g, s);
			AaTouch_Layout(t, 5);
			t->busy_byte = RoomPans(g) ? 0x3E : 0x3C;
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
				PlatesStep(s);
			} else if (AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				PlatesStep(s);
				t->busy_word = 0;
				if (t->request != REQ_AWAY && t->request != REQ_RECORD)
					t->request = 0;
				FreeElements(g, s);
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
		PlatesStep(s);
		PanArrows(g);
		AaPort_CommandMenu(g->ui_bytea, g->character_shown ? 4 : 2, 1);
		if (g->state == STATE_RECORD) {
			if (t->request == REQ_RECORD) {
				FreeElements(g, s);
				Busy3(t);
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
				FreeElements(g, s);
				Busy3(t);
				t->state[d] = AA_TS_PANEL;
				t->mode[d] = 2;
				t->phase[d] = 2;
				t->state_b3[d] = 0;
				AaTouch_Push(t, AA_TS_MENU);
				t->state_b3[t->depth] = t->state_b3[d];
			}
			break;
		}
		count = g->character_shown ? 4 : 2;
		if (pad->pressed & AA_KEY_A) {
			AaSound_Effect(EFFECT_CHOOSE);
			FreeElements(g, s);
			Busy3(t);
			s->byte1d = 7;          /* the chosen plate flips */
			s->count = 0;
			t->mode[d]++;
			t->phase[d] = 0;
		} else if (pad->pressed & (AA_KEY_UP | AA_KEY_DOWN)) {
			AaSound_Effect(EFFECT_MOVE);
			if (count == 2)
				g->ui_bytea = (uint8_t) (1 - g->ui_bytea);
			else
				g->ui_bytea = (uint8_t) ((g->ui_bytea + 2) & 3);
		} else if (pad->pressed & (AA_KEY_LEFT | AA_KEY_RIGHT)) {
			AaSound_Effect(EFFECT_MOVE);
			if (count == 2)
				g->ui_bytea = (uint8_t) (1 - g->ui_bytea);
			else
				g->ui_bytea = (uint8_t) (g->ui_bytea ^ 1);
		} else {
			for (i = 0; i < count; ++i) {
				if (!AaElement_Hit(g->elements, AA_HIT_TAP, plate_rect[i][0],
				                   plate_rect[i][1], plate_rect[i][2],
				                   plate_rect[i][3]))
					continue;
				g->ui_bytea = (uint8_t) i;
				AaSound_Effect(EFFECT_CHOOSE);
				FreeElements(g, s);
				Busy3(t);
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
			PlatesStep(s);
			if (t->highlight == 2) {
				s->byte1d = 7;
				s->byte1e = 0;
				t->hold = MENU_HOLD;
				t->phase[d]++;
			}
			break;
		case 1:
			if (t->hold == 0)
				t->leaving = 1;
			else
				t->hold--;
			PlatesStep(s);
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
						PanArrows(g);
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
			FreeElements(g, s);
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
			PanelStep(s);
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
					SetGameWord(g, ENTER_ROOM_WORD);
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
		PlatesStep(s);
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
	AaTouchScreen *s = Scr(t);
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
			FreeElements(g, s);
			t->mode[d]++;
			return;
		}
		if (t->request == REQ_RECORD) {
			FreeElements(g, s);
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
		FreeElements(g, s);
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
	FreeElements(g, s);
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
// the way each frame, and snapped within five.
static void ExamineEase(AaGlobals *g, const AaTouchScreen *s)
{
	int d;

	d = (int) s->cursor_x - g->ex_x;
	if (d > -5 && d < 5)
		g->ex_x = s->cursor_x;
	else if (d != 0)
		g->ex_x = (int16_t) (g->ex_x + (d >> 2));
	d = (int) s->cursor_y - g->ex_y;
	if (d > -5 && d < 5)
		g->ex_y = s->cursor_y;
	else if (d != 0)
		g->ex_y = (int16_t) (g->ex_y + (d >> 2));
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
	AaTouchScreen *s = Scr(t);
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
			t->busy_byte = RoomPans(g) ? 0x2A : 0x28;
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
				FreeElements(g, s);
				t->mode[d] = 2;
				t->phase[d] = 0;
			}
		}
		break;
	case 2: {                               /* 0x02058908: the cursor */
		int on_arrows;

		e->examinable = 0;
		message = AaSpot_Message(g, g->scene->scroll_x, 0, s->cursor_x, s->cursor_y);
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
		AaPort_ExamineCursor(g->ex_x, g->ex_y, e->examinable, !s->flag21);
		// The cursor's art and piece 0xD by what is under it, and the
		// button set by the room.
		// sub_02037A0C(sl, 0x0D, 1, !examinable): piece 0x0D is up when
		// there is nothing under the cursor.
		AaPiece_Bits(&t->pieces, 0x0D, AA_PIECE_WANTED, e->examinable != 0);
		t->busy_byte = (uint8_t) (e->examinable ? (RoomPans(g) ? 0x26 : 0x24)
		                          : (RoomPans(g) ? 0x2A : 0x28));
		if (g->state == STATE_MENU) {
			if (t->request != REQ_AWAY)
				break;
			FreeElements(g, s);
			Busy3(t);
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
			FreeElements(g, s);
			Busy3(t);
			t->state[d] = AA_TS_EXAMINE;    /* 0x00000606 */
			t->mode[d] = 6;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
			break;
		}
		if (pad->pressed & AA_KEY_A) {
			FreeElements(g, s);
			Busy3(t);
			t->mode[d] = 5;
			t->phase[d] = 0;
			break;
		}
		if (pad->pressed & AA_KEY_B) {
			AaSound_Effect(EFFECT_BACK);
			Busy3(t);
			SetGameWord(g, IDLE_WORD);
			FreeElements(g, s);
			t->mode[d] = 4;
			t->phase[d] = 0;
			break;
		}
		if (!(pad->pressed & AA_KEY_L))
			break;
		if (!RoomPans(g))
			break;
		{
			int x = g->scene->scroll_x;

			if (x != 0 && x != 0x80 && x != REST_FAR)
				break;
		}
		StartPan(g);
		Busy3(t);
		t->mode[d] = 3;
		t->phase[d] = 0;
		break;
	}
	case 3:                                 /* 0x02058804: the pan's wait */
		if (g->scene->scrolling == 0) {
			PanArrows(g);
			t->mode[d] = 2;
			t->busy_word = 0;
		}
		break;
	case 4:                                 /* 0x02058798: leaving */
		if (t->phase[d] == 0) {
			e->phase = 0x1E;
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
			message = AaSpot_Message(g, g->scene->scroll_x, 0, s->cursor_x, s->cursor_y);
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
	/* sub_02043550: the cursor drawn unless +0x21 hides it (the port's
	   AaPort_ExamineCursor above carries the flag). */
}

// =========================================================================
// State 08, sub_0205548C: Talk. The list is src/aa_talk.c's; this is the
// screen round it: the labels slide in, the pad or the pen picks one,
// the topic's message runs in state 0A under game state 4's [8], and
// the list comes back.

#define TALK_ROWS      4
#define TALK_HIGHLIGHT_W 0x9C
#define TALK_HIGHLIGHT_H 0x1E
#define TALK_RISE      0x800    /* mode 3: the others rise 0x800 a frame to 0x8000 */
#define TALK_CHOSEN_STEP 0x14   /* the chosen one's counter runs to 0x14 */
#define TALK_SLIDE_OUT 8        /* mode 3 phase 2: the chosen slides left by 8 to -0x30 */
#define TALK_SLIDE_END (-0x30)
#define TALK_FALL      0x400    /* mode 4: the labels fall 0x400 a frame to 0xBFFF */
#define TALK_LEAVE_END 0xBFFF
#define TALK_RETURN    0x800    /* modes 5, 6: back down 0x800 a frame to 0 */

static void TalkSlots(AaGlobals *g, AaTouchScreen *s, int record)
{
	unsigned i;

	s->count = (uint8_t) AaTalk_Count(g, (unsigned) record);
	for (i = 0; i < TALK_ROWS; ++i) {
		AaTouchSlot *sl = &s->slot[i];

		sl->phase = 0;
		sl->frame = 0;
		sl->pressed = 0;
		sl->arrived = 1;
		sl->angle = 0x5555;     /* DAT_02056488: the resting angle */
		sl->size = 100;
		sl->delay = (uint8_t) (i * 5);
		sl->live = (uint8_t) (i < s->count);
	}
}

// sub_02037124(x + 2, y + 1, 0x9C, 0x1E, kind) round label `cursor`.
static void TalkHighlight(AaTouch *t, const AaTouchScreen *s, unsigned cursor, unsigned kind)
{
	const AaTouchSlot *sl = &s->slot[cursor & 3];

	AaTouch_Highlight(t, sl->x + 2, sl->y + 1, TALK_HIGHLIGHT_W, TALK_HIGHLIGHT_H, kind);
}

void AaTouch_State08(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = Scr(t);
	unsigned d = t->depth;
	int record = AaTalk_Find(g, g->character ? g->character->character : 0);
	unsigned i, arrived;
	uint8_t *cursor = &g->menu_cursor;

	switch (t->mode[d]) {
	case 0:
		switch (t->phase[d]) {
		case 0:
			t->byteea4 = 1;
			TalkSlots(g, s, record);
			*cursor = 0;
			t->highlight = 0;
			TalkHighlight(t, s, 0, 0);
			/* sub_02017AA8(2, 1, 1, 0x0C) */
			AaTouch_Layout(t, 8);
			t->phase[d]++;
			break;
		case 1:
			if (AaPiece_Cleared(&t->pieces)) {
				/* sub_02019878(0x01AB0F94, 0xE0, 0x20, 3) */
				AaPort_TouchArt(4);
				t->busy_byte = 0x3A;
				t->picture = g->scene->picture;
				t->phase[d]++;
			}
			break;
		case 2:
			/* sub_02018708(0x15); sub_0203ADD0(9) */
			AaPort_TouchVram(9);
			t->phase[d] = 0;
			t->mode[d]++;
			break;
		default:
			break;
		}
		break;
	case 1:
		switch (t->phase[d]) {
		case 0:
			/* sub_02017AA8(1, 1, 1, 0x0C) */
			t->phase[d]++;
			break;
		case 1:
			arrived = 0;
			for (i = 0; i < TALK_ROWS; ++i)
				arrived += SlideIn(&s->slot[i]) ? 1u : 0u;
			if (arrived == TALK_ROWS)
				t->phase[d]++;
			break;
		case 2:
			if (AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				t->busy_word = 0;
				t->request = 0;
				FreeElements(g, s);
				TalkHighlight(t, s, *cursor, 0);
				t->byte_e2a = 1;
				t->phase[d] = 0;
				t->mode[d]++;
			}
			break;
		default:
			break;
		}
		break;
	case 2:
		if (g->state == STATE_MENU) {
			if (t->request == REQ_AWAY) {
				FreeElements(g, s);
				Busy3(t);
				t->state[d] = AA_TS_TALK;       /* 0x00000508 | count << 24 */
				t->mode[d] = 5;
				t->phase[d] = 0;
				t->state_b3[d] = s->count;
				AaTouch_Push(t, AA_TS_MENU);
				t->state_b3[t->depth] = (uint8_t) (t->state_b3[d] + s->count);
			}
		} else if (pad->pressed & AA_KEY_START) {
			if (!(g->flags1 & AA_GF1_BIT4)) {
				KeyMenu(ctx, g);
				AaTouch_Request(t, REQ_AWAY, g->lives);
				Busy3(t);
			}
		} else if (pad->pressed & AA_KEY_R) {
			if (!(g->flags1 & AA_GF1_BIT4)) {
				AaSound_Effect(EFFECT_KEY);
				FreeElements(g, s);
				Busy3(t);
				t->highlight = 3;
				t->leaving = 1;
				t->mode[d] = 7;
				t->phase[d] = 0;
			}
		} else if (pad->pressed & AA_KEY_A) {
			if (AaTalk_Live(g, (unsigned) record, *cursor)) {
				AaSound_Effect(EFFECT_CHOOSE);
				FreeElements(g, s);
				Busy3(t);
				s->slot[*cursor].pressed = 1;
				t->mode[d]++;
				t->phase[d] = 0;
			}
		} else if (pad->pressed & (AA_KEY_UP | AA_KEY_DOWN)) {
			if (s->count != 1)
				AaSound_Effect(EFFECT_MOVE);
			if (pad->pressed & AA_KEY_UP)
				*cursor = (uint8_t) (*cursor == 0 ? s->count - 1 : *cursor - 1);
			else
				*cursor = (uint8_t) (*cursor + 1 < s->count ? *cursor + 1 : 0);
		} else if ((pad->pressed & AA_KEY_B) || t->request == REQ_TALK_BACK) {
			AaSound_Effect(EFFECT_BACK);
			FreeElements(g, s);
			Busy3(t);
			t->highlight = 3;
			t->leaving = 1;
			t->phase[d] = 0;
			t->mode[d] = 4;
		} else {
			for (i = 0; i < s->count; ++i) {
				int16_t rx, ry, rw, rh;

				if (!AaSlots_Rect(AA_SLOT_TALK_X, s->count, i, &rx, &ry, &rw, &rh)
				    || !AaElement_Hit(g->elements, AA_HIT_TAP, rx, ry, rw, rh)) {
					s->slot[i].pressed = 0;
					continue;
				}
				s->slot[i].pressed = 1;
				*cursor = (uint8_t) i;
				if (AaTalk_Live(g, (unsigned) record, i)) {
					AaSound_Effect(EFFECT_CHOOSE);
					FreeElements(g, s);
					Busy3(t);
					TalkHighlight(t, s, *cursor, 0);
					t->byte_e2a = 1;
					t->mode[d]++;
					t->phase[d] = 0;
				}
				break;
			}
		}
		if (t->highlight == 2)
			TalkHighlight(t, s, *cursor, 1);
		break;
	case 3:
		// The choice: the others rise and go, the chosen slides left,
		// the flag for "talked about" is set, and the message runs in
		// state 0A with game state 4 at sub-state 8, b2 3.
		switch (t->phase[d]) {
		case 0:
			if (t->highlight == 2) {
				for (i = 0; i < TALK_ROWS; ++i) {
					s->slot[i].angle = 0;
					s->slot[i].delay = (uint8_t) (i * 3);
				}
				s->slot[*cursor].delay = 0;
				t->phase[d]++;
			}
			break;
		case 1: {
			unsigned last = s->count ? s->count - 1u : 0u;

			for (i = 0; i < s->count; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (i == *cursor) {
					if (sl->delay < TALK_CHOSEN_STEP) {
						sl->delay++;
						sl->arrived = (uint8_t) (sl->delay % 10 < 6);
					} else if (s->count == 1) {
						t->phase[d]++;
					}
				} else if (sl->delay == 0) {
					unsigned a = sl->angle + TALK_RISE;

					if (a < WORD_ANGLE_UP) {
						sl->angle = (uint16_t) a;
					} else {
						sl->angle = WORD_ANGLE_UP;
						sl->arrived = 1;
						if (s->slot[*cursor].delay == TALK_CHOSEN_STEP) {
							if (last == *cursor) {
								if (i == s->count - 2u)
									t->phase[d]++;
							} else if (i == last) {
								t->phase[d]++;
							}
						}
					}
				} else {
					sl->delay--;
				}
			}
			break;
		}
		case 2:
			t->leaving = 1;
			s->slot[*cursor].x = (int16_t) (s->slot[*cursor].x - TALK_SLIDE_OUT);
			if (s->slot[*cursor].x < TALK_SLIDE_END) {
				s->slot[*cursor].x = TALK_SLIDE_END;
				t->phase[d]++;
			}
			break;
		case 3:
			if (record >= 0) {
				unsigned mark = g->scene->talk[record][8 + *cursor];

				if (!AaGlobals_Flag(g, 2, mark))
					AaGlobals_FlagSet(g, 2, mark, 1);
				AaVm_GoTo(ctx, g, AaTalk_Message(g, (unsigned) record, *cursor));
			}
			AaFrame_WindowStart(ctx, g, 5);
			g->state_b2 = 3;
			g->state_b3 = 0;
			t->state[d] = AA_TS_TALK;       /* 0x00000608 */
			t->mode[d] = 6;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_DIALOGUE);
			t->state_b3[t->depth] = t->mode[d];
			break;
		default:
			break;
		}
		break;
	case 4:
		// Leaving: the labels fall away, the second screen fades, and
		// game state 4 goes back to its idle sub-state.
		switch (t->phase[d]) {
		case 0:
			for (i = 0; i < TALK_ROWS; ++i) {
				s->slot[i].angle = 0xFFFF;
				s->slot[i].delay = (uint8_t) (i * 3);
			}
			/* sub_02017AA8(2, 1, 1, 0x0D) */
			t->phase[d]++;
			break;
		case 1:
			for (i = 0; i < TALK_ROWS; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				if ((int) sl->angle - TALK_FALL > (int) TALK_LEAVE_END) {
					sl->angle = (uint16_t) (sl->angle - TALK_FALL);
				} else {
					sl->angle = TALK_LEAVE_END;
					sl->arrived = 1;
				}
			}
			if (s->slot[3].angle == TALK_LEAVE_END)
				t->phase[d]++;
			break;
		case 2:
			AaPort_TouchVram(0);
			if (t->byteea4 == 1)
				t->byteea4 = 0;
			/* sub_02017AA8(1, 1, 1, 0x0D) */
			t->phase[d]++;
			break;
		case 3:
			SetGameWord(g, IDLE_WORD);
			AaTouch_Pop(t);
			break;
		default:
			break;
		}
		break;
	case 5:
		// Back from the system menu: the labels return.
		switch (t->phase[d]) {
		case 0:
			for (i = 0; i < TALK_ROWS; ++i) {
				s->slot[i].angle = 0x5555;
				s->slot[i].arrived = 0;
				s->slot[i].delay = (uint8_t) ((3 - i) * 3);
			}
			s->byte89 = 0;
			AaTouch_Layout(t, 8);
			t->busy_byte = 0x3A;
			*cursor = 0;
			t->highlight = 0;
			TalkHighlight(t, s, 0, 0);
			t->phase[d]++;
			break;
		case 1:
			for (i = 0; i < TALK_ROWS; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				sl->angle = (uint16_t) (sl->angle > TALK_RETURN ? sl->angle - TALK_RETURN : 0);
			}
			if (s->byte1e == 0 && AaPiece_Cleared(&t->pieces)) {
				AaPort_TouchArt(4);
				s->byte1e = 1;
			}
			if (s->slot[3].angle == 0 && s->byte1e == 1) {
				s->byte1e = 0;
				t->phase[d]++;
			}
			break;
		case 2:
			if (g->fade_kind == 0) {
				t->state[d] = AA_TS_TALK;   /* count << 24 | 0x208 */
				t->mode[d] = 2;
				t->phase[d] = 0;
				t->state_b3[d] = s->count;
				t->busy_word = 0;
				t->request = 0;
				FreeElements(g, s);
				TalkHighlight(t, s, *cursor, 0);
				t->byte_e2a = 1;
			}
			break;
		default:
			break;
		}
		break;
	case 6:
		// Back from a topic's message: the labels reloaded (a topic may
		// have opened) and they return.
		switch (t->phase[d]) {
		case 0:
			if (AaPiece_Cleared(&t->pieces)) {
				AaPort_TouchArt(4);
				AaTouch_Layout(t, 8);
				t->busy_byte = 0x3A;
				TalkSlots(g, s, record);
				for (i = 0; i < TALK_ROWS; ++i) {
					s->slot[i].angle = 0x5555;
					s->slot[i].arrived = 0;
					s->slot[i].delay = (uint8_t) ((3 - i) * 3);
					s->slot[i].pressed = 0;
				}
				s->byte89 = 0;
				t->phase[d]++;
			}
			break;
		case 1:
			if (g->fade_kind != 0)
				break;
			for (i = 0; i < TALK_ROWS; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				sl->angle = (uint16_t) (sl->angle > TALK_RETURN ? sl->angle - TALK_RETURN : 0);
			}
			if (s->slot[3].angle == 0) {
				*cursor = 0;
				t->highlight = 0;
				TalkHighlight(t, s, 0, 0);
				t->phase[d]++;
			}
			break;
		case 2:
			if (AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				t->busy_word = 0;
				t->request = 0;
				FreeElements(g, s);
				TalkHighlight(t, s, *cursor, 0);
				t->byte_e2a = 1;
				t->phase[d] = 0;
				t->mode[d] = 2;
			}
			break;
		default:
			break;
		}
		break;
	case 7:
		// To the record (R): the labels rise, then the state word is
		// put by and the record opens above this screen at mode 5.
		switch (t->phase[d]) {
		case 0:
			for (i = 0; i < TALK_ROWS; ++i) {
				s->slot[i].angle = 0;
				s->slot[i].delay = (uint8_t) (i * 3);
			}
			s->word7a = 0;
			t->phase[d]++;
			break;
		case 1:
			for (i = 0; i < TALK_ROWS; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				if (sl->angle + TALK_RISE < 0x5555u) {
					sl->angle = (uint16_t) (sl->angle + TALK_RISE);
				} else {
					sl->angle = 0x5555;
					sl->arrived = 1;
				}
			}
			if (s->slot[3].angle == 0x5555)
				t->phase[d]++;
			break;
		case 2:
			g->state_b2 = 0;
			g->return_state = (uint32_t) (g->state | g->sub_state << 8
			                              | g->state_b2 << 16 | g->state_b3 << 24);
			SetGameWord(g, STATE_RECORD);
			t->state[d] = AA_TS_TALK;       /* 0x00000508 | count << 24 */
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = s->count;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = (uint8_t) (t->state_b3[d] + s->count);
			break;
		default:
			break;
		}
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// =========================================================================
// State 07, sub_020569FC: Move. The list is src/aa_move.c's; the screen
// is the same shape as Talk's with a thumbnail beside it, and its own
// numbers: the chosen one flips over 60 frames, the others fall 0x600 a
// frame, and a place list of none goes straight to message 0xC2.

#define MOVE_NONE_MESSAGE 0xC2
#define MOVE_FLIP_FRAMES  0x3C
#define MOVE_FALL         0x600
#define MOVE_THUMB_X_IN   0x100
#define MOVE_THUMB_STEP_IN 0x14
#define MOVE_HIGHLIGHT_X  0x66
#define MOVE_RETURN       0x800
#define MOVE_RISE         0x400
#define MOVE_RISE_END     0x3FFF
#define MOVE_LEAVE_END    0xC000

static void MoveHighlight(AaTouch *t, const AaTouchScreen *s, unsigned cursor, unsigned kind)
{
	AaTouch_Highlight(t, MOVE_HIGHLIGHT_X, s->slot[cursor & 3].y + 1,
	                  TALK_HIGHLIGHT_W, TALK_HIGHLIGHT_H, kind);
}

static void MoveSlots(AaGlobals *g, AaTouchScreen *s, AaMove *m)
{
	unsigned i;

	AaMove_List(g, m);
	s->count = (uint8_t) m->count;
	for (i = 0; i < 4; ++i) {
		AaTouchSlot *sl = &s->slot[i];

		sl->angle = WORD_ANGLE_UP;
		sl->delay = (uint8_t) (6 + i * 3);
		sl->arrived = 1;
		sl->x = 0x32;
		sl->frame = 0;
		sl->pressed = 0;
		sl->live = (uint8_t) (m->place[i] != AA_MOVE_NONE);
	}
}

void AaTouch_State07(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = Scr(t);
	AaMove *m = g->move;
	unsigned d = t->depth;
	unsigned i, arrived;

	switch (t->mode[d]) {
	case 0:
		switch (t->phase[d]) {
		case 0:
			MoveSlots(g, s, m);
			s->word8c = MOVE_THUMB_X_IN;
			s->word8e = 0x30;
			m->cursor = 0;
			if (s->count == 0) {
				// No exit at all: the section's own message says so,
				// and the screen never comes up.
				AaFrame_WindowStart(ctx, g, 3);
				AaVm_GoTo(ctx, g, MOVE_NONE_MESSAGE);
				t->state[d - 1] = AA_TS_PANEL;
				t->mode[d - 1] = t->phase[d - 1] = t->state_b3[d - 1] = 0;
				t->depth = (uint8_t) (d - 1);
				SetGameWord(g, IDLE_WORD);
				break;
			}
			t->highlight = 0;
			MoveHighlight(t, s, 0, 0);
			/* sub_02017AA8(2, 1, 1, 0x0C) */
			AaTouch_Layout(t, 7);
			t->phase[d]++;
			break;
		case 1:
			if (AaPiece_Cleared(&t->pieces)) {
				t->busy_byte = 0x3A;
				AaPort_TouchArt(3);
				t->phase[d]++;
			}
			break;
		case 2:
			AaPort_TouchVram(8);
			t->phase[d] = 0;
			t->mode[d]++;
			break;
		default:
			break;
		}
		break;
	case 1:
		switch (t->phase[d]) {
		case 0:
			/* sub_02017AA8(1, 1, 1, 0x0C) */
			t->phase[d]++;
			break;
		case 1:
			if (s->word8c - MOVE_THUMB_STEP_IN < 5)
				s->word8c = 4;
			else
				s->word8c = (uint16_t) (s->word8c - MOVE_THUMB_STEP_IN);
			arrived = 0;
			for (i = 0; i < 4; ++i)
				arrived += SlideIn(&s->slot[i]) ? 1u : 0u;
			if (arrived == 4)
				t->phase[d]++;
			break;
		case 2:
			if (g->fade_kind == 0 && AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				t->busy_word = 0;
				t->request = 0;
				FreeElements(g, s);
				MoveHighlight(t, s, m->cursor, 0);
				t->byte_e2a = 1;
				t->phase[d] = 0;
				t->mode[d]++;
			}
			break;
		default:
			break;
		}
		break;
	case 2:
		if (g->state == STATE_MENU) {
			if (t->request == REQ_AWAY) {
				FreeElements(g, s);
				t->state[d] = AA_TS_MOVE;       /* 0x00000507 | count << 24 */
				t->mode[d] = 5;
				t->phase[d] = 0;
				t->state_b3[d] = s->count;
				AaTouch_Push(t, AA_TS_MENU);
				t->state_b3[t->depth] = (uint8_t) (s->count * 2 + 3 + t->mode[d]);
			}
		} else if (pad->pressed & AA_KEY_START) {
			if (!(g->flags1 & AA_GF1_BIT4))
				KeyMenu(ctx, g);
		} else if (pad->pressed & AA_KEY_R) {
			if (!(g->flags1 & AA_GF1_BIT4)) {
				AaSound_Effect(EFFECT_KEY);
				g->state_b2 = 0;
				g->return_state = (uint32_t) (g->state | g->sub_state << 8
				                              | g->state_b2 << 16 | g->state_b3 << 24);
				SetGameWord(g, STATE_RECORD);
				FreeElements(g, s);
				t->highlight = 3;
				t->leaving = 1;
				t->mode[d] = 7;
				t->phase[d] = 0;
			}
		} else if (pad->pressed & AA_KEY_A) {
			if (m->cursor < s->count && s->slot[m->cursor].live) {
				AaSound_Effect(EFFECT_CHOOSE);
				FreeElements(g, s);
				s->slot[m->cursor].pressed = 1;
				t->mode[d]++;
				t->phase[d] = 0;
			}
		} else if (pad->pressed & (AA_KEY_UP | AA_KEY_DOWN)) {
			if (s->count > 1)
				AaSound_Effect(EFFECT_MOVE);
			if (pad->pressed & AA_KEY_UP)
				m->cursor = (uint8_t) (m->cursor == 0 ? s->count - 1 : m->cursor - 1);
			else
				m->cursor = (uint8_t) (m->cursor + 1 < s->count ? m->cursor + 1 : 0);
		} else if (t->request == REQ_ROOM) {
			Busy3(t);
			FreeElements(g, s);
			t->mode[d]++;
			t->phase[d] = 0;
		} else if (t->request == REQ_BACK || (pad->pressed & AA_KEY_B)) {
			AaSound_Effect(EFFECT_BACK);
			Busy3(t);
			FreeElements(g, s);
			t->highlight = 3;
			t->leaving = 1;
			t->mode[d] = 6;
			t->phase[d] = 0;
		} else {
			for (i = 0; i < s->count; ++i) {
				int16_t rx, ry, rw, rh;

				if (!AaSlots_Rect(AA_SLOT_MOVE_X, s->count, i, &rx, &ry, &rw, &rh)
				    || !AaElement_Hit(g->elements, AA_HIT_TAP, rx, ry, rw, rh)) {
					s->slot[i].pressed = 0;
					continue;
				}
				if (s->slot[m->cursor].live) {
					AaSound_Effect(EFFECT_CHOOSE);
					s->slot[i].pressed = 1;
					m->cursor = (uint8_t) i;
					FreeElements(g, s);
					MoveHighlight(t, s, m->cursor, 0);
					t->mode[d]++;
					t->phase[d] = 0;
				}
				break;
			}
		}
		if (t->highlight == 2)
			MoveHighlight(t, s, m->cursor, 1);
		break;
	case 3:
		// The choice: the chosen plate flips for 60 frames while the
		// others fall, both screens fade, and the room is entered.
		switch (t->phase[d]) {
		case 0:
			if (t->highlight == 2) {
				for (i = 0; i < 4; ++i) {
					s->slot[i].angle = 0xFFFF;
					s->slot[i].delay = (uint8_t) (i * 3);
				}
				s->slot[m->cursor].delay = 0;
				t->phase[d]++;
			}
			break;
		case 1:
			for (i = 0; i < 4; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (i == m->cursor) {
					if (sl->delay < MOVE_FLIP_FRAMES) {
						sl->delay++;
						sl->arrived = (uint8_t) (sl->delay % 10 < 6);
					} else {
						t->leaving = 1;
						sl->delay = MOVE_FLIP_FRAMES;
					}
				} else if (sl->delay == 0) {
					if ((int) sl->angle - MOVE_FALL < 0x8001) {
						sl->angle = WORD_ANGLE_UP;
						sl->arrived = 1;
						if (s->slot[m->cursor].delay == MOVE_FLIP_FRAMES) {
							if ((m->cursor == 3 && i == 2)
							    || (m->cursor != 3 && i == 3))
								t->phase[d]++;
							g->fade_kind = 2;
							g->fade_period = 1;
							g->fade_step = 1;
							g->fade_counter = 0;
							g->fade_layers = 0x1F;
							AaPort_Fade(2, 0x1F);
						}
					} else {
						sl->angle = (uint16_t) (sl->angle - MOVE_FALL);
					}
					if (sl->angle < 0xAAAAu)
						sl->x = (int16_t) (sl->x + 8 < 0x32 ? sl->x + 8 : 0x32);
				} else {
					sl->delay--;
				}
			}
			break;
		case 2:
			t->phase[d]++;
			/* fall through: 0x02057844 */
		case 3:
			AaMove_Choose(g, m);
			t->mode[d]++;
			t->phase[d] = 0;
			break;
		default:
			break;
		}
		break;
	case 4:
		if (g->sub_state == 1) {
			t->state[d - 1] = AA_TS_PANEL;
			t->mode[d - 1] = t->phase[d - 1] = t->state_b3[d - 1] = 0;
			t->depth = (uint8_t) (d - 1);
		}
		break;
	case 5:
		// Back from the system menu: the list rebuilt and the labels
		// return.
		switch (t->phase[d]) {
		case 0:
			for (i = 0; i < 4; ++i) {
				s->slot[i].angle = WORD_ANGLE_HALF;
				s->slot[i].arrived = 0;
				s->slot[i].delay = (uint8_t) ((3 - i) * 3);
			}
			s->byte89 = 0;
			AaMove_List(g, m);
			m->cursor = 0;
			t->highlight = (uint8_t) (s->count == 0 ? 3 : 0);
			MoveHighlight(t, s, 0, 0);
			AaTouch_Layout(t, 7);
			t->busy_byte = 0x3A;
			t->phase[d]++;
			break;
		case 1:
			for (i = 0; i < 4; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				sl->angle = (uint16_t) (sl->angle + MOVE_RETURN < 0xFFFFu
				                        ? sl->angle + MOVE_RETURN : 0xFFFF);
			}
			s->word8c = (uint16_t) (s->word8c > MOVE_RETURN ? s->word8c - MOVE_RETURN : 0);
			if (s->byte1e == 0 && AaPiece_Cleared(&t->pieces)) {
				AaPort_TouchArt(3);
				s->byte1e = 1;
			}
			if (s->slot[3].angle == 0xFFFF && s->word8c == 0 && s->byte1e == 1) {
				s->byte1e = 0;
				t->phase[d]++;
			}
			break;
		case 2:
			if (g->fade_kind == 0) {
				t->busy_word = 0;
				t->request = 0;
				FreeElements(g, s);
				MoveHighlight(t, s, m->cursor, 0);
				t->byte_e2a = 1;
				t->mode[d] = 2;
				t->phase[d] = 0;
			}
			break;
		default:
			break;
		}
		break;
	case 6:
		// Leaving: the labels rise away over 12 frames and the game
		// goes back to its idle sub-state.
		switch (t->phase[d]) {
		case 0:
			for (i = 0; i < 4; ++i) {
				s->slot[i].angle = 0;
				s->slot[i].delay = (uint8_t) (i * 3);
			}
			s->byte87 = 0x0C;
			t->phase[d]++;
			break;
		case 1:
			if (s->byte87 == 0) {
				s->word8c = (uint16_t) (s->word8c + MOVE_THUMB_STEP_IN < MOVE_THUMB_X_IN
				                        ? s->word8c + MOVE_THUMB_STEP_IN : MOVE_THUMB_X_IN);
			} else {
				s->byte87--;
			}
			for (i = 0; i < 4; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				if (sl->angle + MOVE_RISE < MOVE_RISE_END) {
					sl->angle = (uint16_t) (sl->angle + MOVE_RISE);
				} else {
					sl->angle = MOVE_RISE_END;
					sl->arrived = 1;
				}
				if (sl->angle > 0x471Cu)
					sl->x = (int16_t) (sl->x + 8 < 0x32 ? sl->x + 8 : 0x32);
			}
			if (s->word8c == MOVE_THUMB_X_IN && s->slot[3].angle == MOVE_RISE_END)
				t->phase[d]++;
			break;
		case 2:
			if (g->fade_kind == 0) {
				AaPort_TouchVram(0);
				/* sub_02017AA8(1, 1, 1, 0x0D) */
				t->phase[d]++;
			}
			break;
		case 3:
			if (g->fade_kind == 0) {
				SetGameWord(g, IDLE_WORD);
				AaTouch_Pop(t);
			}
			break;
		default:
			break;
		}
		break;
	case 7:
		// To the record (R).
		switch (t->phase[d]) {
		case 0:
			for (i = 0; i < 4; ++i) {
				s->slot[i].angle = 0xFFFF;
				s->slot[i].delay = (uint8_t) (i * 3);
			}
			s->word8c = 0;
			t->phase[d]++;
			break;
		case 1:
			for (i = 0; i < 4; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				if ((int) sl->angle - MOVE_RETURN < (int) MOVE_LEAVE_END + 1) {
					sl->angle = MOVE_LEAVE_END;
					sl->arrived = 1;
				} else {
					sl->angle = (uint16_t) (sl->angle - MOVE_RETURN);
				}
			}
			s->word8c = (uint16_t) (s->word8c + MOVE_RETURN < WORD_ANGLE_UP
			                        ? s->word8c + MOVE_RETURN : WORD_ANGLE_UP);
			if (s->word8c == WORD_ANGLE_UP)
				s->byte89 = 1;
			if (s->slot[3].angle == MOVE_LEAVE_END)
				t->phase[d]++;
			break;
		case 2:
			t->state[d] = AA_TS_MOVE;       /* 0x00000507 | count << 24 */
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = s->count;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = (uint8_t) (s->count * 2 + 3 + 5);
			break;
		default:
			break;
		}
		break;
	default:
		g->state_trap = 1;
		break;
	}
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

void AaTouch_State0A(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = Scr(t);
	unsigned d = t->depth;

	(void) pad;
	switch (t->mode[d]) {
	case 0:
		if (ctx->halt == 1) {
			Busy3(t);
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
		t->busy_byte = 0x3C;
		AaPort_TouchArt(0);
		t->mode[d] = 1;
		return;
	case 1:
		PanelStep(s);                   /* sub_0204E6B0(sl, 2) */
		if (!(s->panel_bits & 1))
			return;
		if (!AaPiece_Settled(&t->pieces))
			return;
		if (t->busy_byte != 0)
			return;
		t->busy_word = 0;
		if (!(t->request == REQ_RECORD && g->state_b3 == 3) && t->request != REQ_FADE2)
			t->request = 0;
		FreeElements(g, s);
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
		PanelStep(s);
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
			SetGameWord(g, STATE_RECORD);
			return;
		case 1:                         /* the record */
			t->state[d] = AA_TS_DIALOGUE;   /* 0x0000050A: back at mode 5 */
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
			t->state_b3[t->depth] = t->state_b3[d];
			return;
		case 2:                         /* the choice screen */
			t->state[d] = AA_TS_DIALOGUE;   /* 0x0000040A */
			t->mode[d] = 4;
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
			SetGameWord(g, 0x0A04u | (uint32_t) g->state_b3 << 24);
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
				SetGameWord(g, STATE_RECORD);
			}
		} else {
			AaTouch_Layout(t, 10);
			t->state[d] = AA_TS_DIALOGUE;   /* 0x0000000A: from the top */
			t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
		}
		if (t->byte_ea8 != 1)
			return;
		if (g->state == 8)
			g->sub_state = 2;
		Busy3(t);
		t->byte_ea8 = 0;
		return;
	case 5: case 7:
		AaTouch_Layout(t, 10);
		t->busy_byte = 0x3C;
		t->state[d] = AA_TS_DIALOGUE;
		t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
		return;
	case 8:
		AaTouch_Layout(t, 10);
		t->busy_byte = 0x3C;
		t->state[d] = AA_TS_DIALOGUE;
		t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
		if (t->state[0] == AA_TS_PANEL)
			SetGameWord(g, g->return_state);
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
			SetGameWord(g, ENTER_ROOM_WORD);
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
	PanelStep(s);
	if (g->state == STATE_RECORD) {
		if (t->request != REQ_RECORD)
			return;
		if (t->restore_cursor != 0)
			t->restore_cursor = 2;
		FreeElements(g, s);
		Busy3(t);
		AaTouch_Layout(t, 0x23);
		s->byteb8 = 1;
		t->mode[d]++;
		t->phase[d] = 0;
		return;
	}
	if (g->state == STATE_MENU) {
		if (t->request != REQ_AWAY)
			return;
		FreeElements(g, s);
		Busy3(t);
		AaTouch_Layout(t, 0x23);
		t->state[d] = AA_TS_DIALOGUE;   /* 0x0000020A */
		t->mode[d] = 2;
		t->phase[d] = 0;
		t->state_b3[d] = 0;
		AaTouch_Push(t, AA_TS_MENU);
		t->state_b3[t->depth] = t->state_b3[d];
		return;
	}
	if (t->request == 0) {
		if (ctx->halt != 1)
			return;
		FreeElements(g, s);
		Busy3(t);
		s->byteb8 = 0;
		t->mode[d]++;
		t->phase[d] = 0;
		return;
	}
	FreeElements(g, s);
	Busy3(t);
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
		Busy3(t);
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
