// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The Talk and Move screens** of the touch machine, states 08 and 07
// (src/aa_touch.h), split out of src/aa_touch_inv.c when that file
// reached the size the commit guard refuses. Everything they share with
// the other screens is in src/aa_touch_inv.h; the reading is
// notes\docs\input.md, "The investigation's touch flow".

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
#define TALK_SLIDE_OUT 8        /* mode 3 phase 2: the chosen slides up by 8 to -0x30 */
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
		int16_t rx, ry, rw, rh;

		sl->phase = 0;
		sl->frame = 0;
		sl->pressed = 0;
		sl->hidden = 1;
		sl->angle = 0x5555;     /* DAT_02056488: the resting angle */
		sl->size = 100;
		sl->delay = (uint8_t) (i * 5);
		sl->live = (uint8_t) (i < s->count);
		// 0x02055644: the slot's x and y from the Talk table at
		// 0x020BC6F4, row count - 1 -- the rectangle the highlight
		// (TalkHighlight) and the label follow. Missed on the first
		// transcription, which put the frame at the top of the screen.
		sl->x = AA_SLOT_TALK_X;
		sl->y = (i < s->count
		         && AaSlots_Rect(AA_SLOT_TALK_X, s->count, i, &rx, &ry, &rw, &rh))
		        ? ry : 0;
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
	AaTouchScreen *s = AaInv_Scr(t);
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
			AaFrame_Fade2Start(g, 2, 1, 1, 0x0C);  /* sub_02017AA8 */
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
			if (g->fade2_kind != 0) /* 0x0205575C */
				break;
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
			AaFrame_Fade2Start(g, 1, 1, 1, 0x0C);  /* sub_02017AA8 */
			t->phase[d]++;
			break;
		case 1:
			arrived = 0;
			for (i = 0; i < TALK_ROWS; ++i)
				arrived += AaInv_SlideIn(&s->slot[i]) ? 1u : 0u;
			if (arrived == TALK_ROWS)
				t->phase[d]++;
			break;
		case 2:
			if (g->fade2_kind == 0  /* 0x0205586C */
			    && AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				t->busy_word = 0;
				t->request = 0;
				AaInv_FreeElements(g, s);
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
				AaInv_FreeElements(g, s);
				AaInv_Busy3(t);
				t->state[d] = AA_TS_TALK;       /* 0x00000508 | count << 24 */
				t->mode[d] = 5;
				t->phase[d] = 0;
				t->state_b3[d] = s->count;
				AaTouch_Push(t, AA_TS_MENU);
			}
		} else if (pad->pressed & AA_KEY_START) {
			if (!(g->flags1 & AA_GF1_BIT4)) {
				AaInv_KeyMenu(ctx, g);
				AaTouch_Request(t, REQ_AWAY, g->lives);
				AaInv_Busy3(t);
			}
		} else if (pad->pressed & AA_KEY_R) {
			if (!(g->flags1 & AA_GF1_BIT4)) {
				AaSound_Effect(EFFECT_KEY);
				AaInv_FreeElements(g, s);
				AaInv_Busy3(t);
				t->highlight = 3;
				t->leaving = 1;
				t->mode[d] = 7;
				t->phase[d] = 0;
			}
		} else if (pad->pressed & AA_KEY_A) {
			if (AaTalk_Live(g, (unsigned) record, *cursor)) {
				AaSound_Effect(EFFECT_CHOOSE);
				AaInv_FreeElements(g, s);
				AaInv_Busy3(t);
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
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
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
					AaInv_FreeElements(g, s);
					AaInv_Busy3(t);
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
						sl->hidden = (uint8_t) (sl->delay % 10 < 6);
					} else if (s->count == 1) {
						t->phase[d]++;
					}
				} else if (sl->delay == 0) {
					unsigned a = sl->angle + TALK_RISE;

					if (a < WORD_ANGLE_UP) {
						sl->angle = (uint16_t) a;
					} else {
						sl->angle = WORD_ANGLE_UP;
						sl->hidden = 1;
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
		case 2: {
			// The chosen plate's **y** (0x02055F94: the slot's +0xA) up by
			// 8 a frame until it would reach -0x30 -- 10 to 22 frames by
			// its row. The port moved x from the screen's left, 7 frames
			// always, until 2026-10-26: each topic's message started 3 to
			// 15 frames early. (The plates are drawn at their places;
			// the slide is the timing alone.)
			int y = s->slot[*cursor].y - TALK_SLIDE_OUT;

			t->leaving = 1;
			if (y > TALK_SLIDE_END) {
				s->slot[*cursor].y = (int16_t) y;
			} else {
				s->slot[*cursor].y = TALK_SLIDE_END;
				t->phase[d]++;
			}
			break;
		}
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
			AaFrame_Fade2Start(g, 2, 1, 1, 0x0D);  /* sub_02017AA8 */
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
					sl->hidden = 1;
				}
			}
			if (s->slot[3].angle == TALK_LEAVE_END)
				t->phase[d]++;
			break;
		case 2:
			if (g->fade2_kind != 0) /* 0x0205615C */
				break;
			AaPort_TouchVram(0);
			if (t->byteea4 == 1)
				t->byteea4 = 0;
			AaFrame_Fade2Start(g, 1, 1, 1, 0x0D);  /* sub_02017AA8 */
			t->phase[d]++;
			break;
		case 3:
			if (g->fade2_kind != 0) /* 0x020561B0 */
				break;
			AaInv_SetGameWord(g, IDLE_WORD);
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
				s->slot[i].hidden = 0;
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
			// Slot 0's angle, the last plate back (delays (3 - i) * 3;
			// 0x02056314); slot 3's, which this tested, moved on nine
			// frames early.
			if (s->slot[0].angle == 0 && s->byte1e == 1) {
				s->byte1e = 0;
				t->phase[d]++;
			}
			break;
		case 2:
			if (g->fade_kind == 0 && g->fade2_kind == 0) {  /* 0x02056358 the second's */
				t->state[d] = AA_TS_TALK;   /* count << 24 | 0x208 */
				t->mode[d] = 2;
				t->phase[d] = 0;
				t->state_b3[d] = s->count;
				t->busy_word = 0;
				t->request = 0;
				AaInv_FreeElements(g, s);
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
					s->slot[i].hidden = 0;
					s->slot[i].delay = (uint8_t) ((3 - i) * 3);
					s->slot[i].pressed = 0;
				}
				s->byte89 = 0;
				t->phase[d]++;
			}
			break;
		case 1:
			if (g->fade2_kind != 0)         /* 0x020565F0: the second screen's alone */
				break;
			for (i = 0; i < TALK_ROWS; ++i) {
				AaTouchSlot *sl = &s->slot[i];

				if (sl->delay) {
					sl->delay--;
					continue;
				}
				sl->angle = (uint16_t) (sl->angle > TALK_RETURN ? sl->angle - TALK_RETURN : 0);
			}
			if (s->slot[0].angle == 0) {    /* slot 0's, 0x02056644 */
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
				AaInv_FreeElements(g, s);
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
					sl->hidden = 1;
				}
			}
			if (s->slot[3].angle == 0x5555)
				t->phase[d]++;
			break;
		case 2:
			g->state_b2 = 0;
			g->return_state = (uint32_t) (g->state | g->sub_state << 8
			                              | g->state_b2 << 16 | g->state_b3 << 24);
			AaInv_SetGameWord(g, STATE_RECORD);
			t->state[d] = AA_TS_TALK;       /* 0x00000508 | count << 24 */
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = s->count;
			AaTouch_Push(t, AA_TS_RECORD);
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
	AaMove_MarkFixed(g, m);         // sub_020569FC, 0x02056CE8 / 0x02056D28
	s->count = (uint8_t) m->count;
	for (i = 0; i < 4; ++i) {
		AaTouchSlot *sl = &s->slot[i];
		int16_t rx, ry, rw, rh;

		sl->angle = WORD_ANGLE_UP;
		sl->delay = (uint8_t) (6 + i * 3);
		sl->hidden = 1;
		sl->x = 0x32;
		// 0x02056E10: the y from the Move table at 0x020BC674, row
		// count - 1 (the x is the 0x32 above, not the table's); the
		// highlight (MoveHighlight) follows it.
		sl->y = (i < s->count
		         && AaSlots_Rect(AA_SLOT_MOVE_X, s->count, i, &rx, &ry, &rw, &rh))
		        ? ry : 0;
		sl->frame = 0;
		sl->pressed = 0;
		sl->live = (uint8_t) (m->place[i] != AA_MOVE_NONE);
	}
}

void AaTouch_State07(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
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
				AaInv_SetGameWord(g, IDLE_WORD);
				break;
			}
			t->highlight = 0;
			MoveHighlight(t, s, 0, 0);
			AaFrame_Fade2Start(g, 2, 1, 1, 0x0C);  /* sub_02017AA8 */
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
			if (g->fade2_kind != 0) /* 0x02056F50 */
				break;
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
			AaFrame_Fade2Start(g, 1, 1, 1, 0x0C);  /* sub_02017AA8 */
			t->phase[d]++;
			break;
		case 1:
			if (s->word8c - MOVE_THUMB_STEP_IN < 5)
				s->word8c = 4;
			else
				s->word8c = (uint16_t) (s->word8c - MOVE_THUMB_STEP_IN);
			arrived = 0;
			for (i = 0; i < 4; ++i)
				arrived += AaInv_SlideIn(&s->slot[i]) ? 1u : 0u;
			if (arrived == 4)
				t->phase[d]++;
			break;
		case 2:
			if (g->fade2_kind == 0  /* 0x02057088: the second screen's alone */
			    && AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
				t->busy_word = 0;
				t->request = 0;
				AaInv_FreeElements(g, s);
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
				AaInv_FreeElements(g, s);
				t->state[d] = AA_TS_MOVE;       /* 0x00000507 | count << 24 */
				t->mode[d] = 5;
				t->phase[d] = 0;
				t->state_b3[d] = s->count;
				AaTouch_Push(t, AA_TS_MENU);
			}
		} else if (pad->pressed & AA_KEY_START) {
			if (!(g->flags1 & AA_GF1_BIT4))
				AaInv_KeyMenu(ctx, g);
		} else if (pad->pressed & AA_KEY_R) {
			if (!(g->flags1 & AA_GF1_BIT4)) {
				AaSound_Effect(EFFECT_KEY);
				g->state_b2 = 0;
				g->return_state = (uint32_t) (g->state | g->sub_state << 8
				                              | g->state_b2 << 16 | g->state_b3 << 24);
				AaInv_SetGameWord(g, STATE_RECORD);
				AaInv_FreeElements(g, s);
				t->highlight = 3;
				t->leaving = 1;
				t->mode[d] = 7;
				t->phase[d] = 0;
			}
		} else if (pad->pressed & AA_KEY_A) {
			if (m->cursor < s->count && s->slot[m->cursor].live) {
				AaSound_Effect(EFFECT_CHOOSE);
				AaInv_FreeElements(g, s);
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
			AaInv_Busy3(t);
			AaInv_FreeElements(g, s);
			t->mode[d]++;
			t->phase[d] = 0;
		} else if (t->request == REQ_BACK || (pad->pressed & AA_KEY_B)) {
			AaSound_Effect(EFFECT_BACK);
			AaInv_Busy3(t);
			AaInv_FreeElements(g, s);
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
					AaInv_FreeElements(g, s);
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
						sl->hidden = (uint8_t) (sl->delay % 10 < 6);
					} else {
						t->leaving = 1;
						sl->delay = MOVE_FLIP_FRAMES;
					}
				} else if (sl->delay == 0) {
					if ((int) sl->angle - MOVE_FALL < 0x8001) {
						sl->angle = WORD_ANGLE_UP;
						sl->hidden = 1;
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
							AaFrame_Fade2Start(g, 2, 1, 1, 0x0D);   /* 0x020577F0 */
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
				s->slot[i].hidden = 0;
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
			// The thumbnail's **turn** back, +0x94 (0x02057B1C), not its x
			// (+0x8C): stepping x, which this did until 2026-10-26, left
			// the thumbnail 4 px left after every return from Start or
			// the record. And slot 0's angle, the last plate back
			// (0x02057B60), not slot 3's: nine frames early.
			s->panel_angle = (uint16_t) (s->panel_angle > MOVE_RETURN
			                             ? s->panel_angle - MOVE_RETURN : 0);
			if (s->byte1e == 0 && AaPiece_Cleared(&t->pieces)) {
				AaPort_TouchArt(3);
				s->byte1e = 1;
			}
			if (s->slot[0].angle == 0xFFFF && s->panel_angle == 0 && s->byte1e == 1) {
				s->byte1e = 0;
				t->phase[d]++;
			}
			break;
		case 2:
			if (g->fade_kind == 0 && g->fade2_kind == 0) {  /* 0x02057BBC the second's */
				t->busy_word = 0;
				t->request = 0;
				AaInv_FreeElements(g, s);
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
				if (s->byte87 == 1)     /* 0x02057D08 */
					AaFrame_Fade2Start(g, 2, 1, 1, 0x0D);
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
					sl->hidden = 1;
				}
				if (sl->angle > 0x471Cu)
					sl->x = (int16_t) (sl->x + 8 < 0x32 ? sl->x + 8 : 0x32);
			}
			if (s->word8c == MOVE_THUMB_X_IN && s->slot[3].angle == MOVE_RISE_END)
				t->phase[d]++;
			break;
		case 2:                 /* the second screen's fade alone (0x02057DBC) */
			if (g->fade2_kind == 0) {
				AaPort_TouchVram(0);
				AaFrame_Fade2Start(g, 1, 1, 1, 0x0D);  /* sub_02017AA8 */
				t->phase[d]++;
			}
			break;
		case 3:                 /* 0x02057DF8 */
			if (g->fade2_kind == 0) {
				AaInv_SetGameWord(g, IDLE_WORD);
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
			s->panel_angle = 0;             /* the thumbnail's turn, +0x94 */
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
					sl->hidden = 1;
				} else {
					sl->angle = (uint16_t) (sl->angle - MOVE_RETURN);
				}
			}
			s->panel_angle = (uint16_t) (s->panel_angle + MOVE_RETURN < WORD_ANGLE_UP
			                             ? s->panel_angle + MOVE_RETURN : WORD_ANGLE_UP);
			if (s->panel_angle == WORD_ANGLE_UP)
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
