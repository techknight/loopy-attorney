// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **Touch state 03, the choice screen** (its mode table at 0x020B4808;
// notes\docs\input.md, "State 3, the choice screen"). On the DS the two
// or three answers are plates on the touch screen; here they are drawn
// in the view by the platform (platform/lp_choice.c, decisions D13-D15),
// and the confirm -- request 8, mode 3 (0x0203A070), the blink and
// AaVm_ChoiceResolve -- is the platform's as well (platform/lp_game.c).
// What this file keeps is the screen's own machine: its set-up, and what
// it does **when the game leaves it and comes back**, for Start's save
// question and R's court record, both of which a player can ask for
// while a choice waits. Without it each of those requests was answered
// by nobody and the game waited for ever.
//
//   mode 0  (0x0203A7DC) the answer count from the choice records, the
//           plates put at y -100, the cursor to the first answer, layout
//           3; then the art set 0xB once the old pieces are gone.
//   mode 1  (0x0203A630) the plates slide down 8 a frame to their rows;
//           once the pieces settle, the busy word and the request
//           cleared, and mode 2.
//   mode 2  (0x0203A304) the answers up. Under game state 10 (Start) the
//           busy word is 3, and request 0x22 parks this record at mode 6
//           and pushes the save question (0F) above it; under game state
//           7 (the record) request 0x18 sends it to mode 4. Its tap test
//           and request 8 are the platform's (above).
//   mode 4  (0x02039FA4) the plates slide up 16 a frame to -50; then
//           this record parks at mode 5 and the record (0B) is pushed.
//   mode 5  (0x02039D78) back from the record: the plates slide down 16
//           a frame to their rows, layout 3, the art set, mode 2.
//   mode 6  (0x02039B68) back from the question: layout 3, the art set,
//           and once the fade is done, mode 2 (the DS waits for both
//           screens' fades; the port has one).
//
// The plates are kept for their timing: where they are is what decides
// how many frames each of these takes, and the port's answers are shown
// only while the plates are at rest (AaChoice_Away).

#include "aa_touch.h"
#include "aa_touch_inv.h"
#include "aa_element.h"
#include "aa_vm.h"

// REQ_AWAY (0x22, state 10's), REQ_RECORD (0x18, state 7's), STATE_MENU
// and STATE_RECORD are the investigation's names (src/aa_touch_inv.h).
#define TS_BELOW_OTHER    0x10u         // a record below this kind takes layout 0x23
#define LAYOUT_CHOICE     3u            // sub_02037B50(sl, 3)
#define LAYOUT_OTHER      0x23u
#define BUSY_CHOICE       0x40u
#define BUSY_OTHER        6u
#define ART_CHOICE        0x0Bu         // sub_020437CC(0xB)
#define PLATE_START       (-100)        // mvn #0x63
#define PLATE_OFF         (-50)         // mvn #0x31
#define STEP_IN           8
#define STEP_BACK         16
#define HIGHLIGHT_DX      9             // sub_02037124(x + 9, y + 1, 0xEE, 0x1E, kind)
#define HIGHLIGHT_DY      1
#define HIGHLIGHT_W       0xEE
#define HIGHLIGHT_H       0x1E
#define PLATES            3u

// The answers' rectangles, the table at 0x020B4848 (x, y, w, h; indexed
// `b3 * 3 + answer`, b3 being the record's third byte, the answer count
// less two). Only y is read by the machine: every x is 0, and the tap
// test that reads the rest is the platform's. Entry 2 is all zero, and
// the slides move that third plate even under a two-answer choice.
static const int16_t plate_rest[2][PLATES] = {
	{ 57, 119, 0 },
	{ 44, 88, 132 },
};

// The three plates' y (+0x1C + n * 0x1A, +0xA).
static int16_t plate_y[PLATES];

static int Rest(const AaTouch *t, unsigned d, unsigned n)
{
	return plate_rest[t->state_b3[d] ? 1 : 0][n];
}

int AaChoice_RestY(unsigned answers, unsigned n)
{
	return n < PLATES ? plate_rest[answers == 3u ? 1 : 0][n] : 0;
}

// sub_02037124 on the answer the cursor is at.
static void Highlight(const AaCtx *ctx, AaTouch *t, unsigned d, unsigned kind)
{
	unsigned n = ctx->selection < PLATES ? ctx->selection : 0u;

	AaTouch_Highlight(t, HIGHLIGHT_DX, Rest(t, d, n) + HIGHLIGHT_DY, HIGHLIGHT_W,
	                  HIGHLIGHT_H, kind);
}

// Push `kind` above this record. The original writes the new record's
// first word as `kind` (so its third byte is 0) and copies byte 4, the
// count of answer pictures, which the port does not keep.
static void PushAbove(AaTouch *t, unsigned kind)
{
	AaTouch_Push(t, kind);
}

// Each plate `step` nearer its row, snapped once within 8 of it (the
// original's `y + 8 < rest` test for both steps). 1 when all are there.
static int SlideDown(AaTouch *t, unsigned d, int step)
{
	int all = 1;
	unsigned n;

	for (n = 0; n < PLATES; ++n) {
		int rest = Rest(t, d, n);

		if (plate_y[n] + STEP_IN < rest) {
			plate_y[n] = (int16_t) (plate_y[n] + step);
			all = 0;
		} else {
			plate_y[n] = (int16_t) rest;
		}
	}
	return all;
}

static void Mode0(AaCtx *ctx, AaGlobals *g, AaTouch *t, unsigned d)
{
	unsigned n;

	if (t->phase[d] == 0) {
		t->state_b3[d] = (uint8_t) AaPort_ChoiceShape(ctx, g);
		/* the answers' pictures: platform/lp_choice.c (LP_ChoiceOpen) */
		for (n = 0; n < PLATES; ++n)
			plate_y[n] = PLATE_START;
		t->highlight = 0;
		ctx->selection = 0;
		Highlight(ctx, t, d, 0);
		if (d != 0 && t->state[d - 1] == TS_BELOW_OTHER) {
			AaTouch_Layout(t, LAYOUT_OTHER);
			t->busy_byte = BUSY_OTHER;
		} else {
			AaTouch_Layout(t, LAYOUT_CHOICE);
			t->busy_byte = BUSY_CHOICE;
		}
		t->phase[d]++;
	} else if (t->phase[d] == 1) {
		if (!AaPiece_Cleared(&t->pieces))
			return;
		AaPort_TouchArt(ART_CHOICE);
		t->mode[d] = 1;
		t->phase[d] = 0;
	}
}

static void Mode1(AaCtx *ctx, AaGlobals *g, AaTouch *t, unsigned d)
{
	if (t->phase[d] == 0) {
		// The first slide: the new y is stored only while under the
		// row, so this one is `y += 8` against `y + 8 < rest`.
		if (SlideDown(t, d, STEP_IN))
			t->phase[d]++;
	} else if (t->phase[d] == 1) {
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			return;
		t->busy_word = 0;
		t->request = 0;                 /* 0x0203A718: cleared either way */
		AaInv_FreeElements(g, &t->scr[d]);
		t->byte_e2a = 1;
		Highlight(ctx, t, d, 0);
		t->mode[d] = 2;
		t->phase[d] = 0;
	}
}

static void Mode2(AaCtx *ctx, AaGlobals *g, AaTouch *t, unsigned d)
{
	if (g->state == STATE_MENU) {
		AaInv_FreeElements(g, &t->scr[d]);
		t->busy_word = 3;
		if (t->request == REQ_AWAY) {
			t->highlight = 3;
			t->leaving = 1;
			t->mode[d] = 6;         /* 0x603 | b3 << 24 */
			t->phase[d] = 0;
			PushAbove(t, AA_TS_MENU);
		}
	} else if (g->state == STATE_RECORD) {
		AaInv_FreeElements(g, &t->scr[d]);
		t->busy_word = 3;
		if (t->request == REQ_RECORD) {
			t->highlight = 3;
			t->leaving = 1;
			t->mode[d] = 4;
			t->phase[d] = 0;
		}
	}
	// Otherwise a request (8, the confirm) and the tap test are the
	// platform's, D13.
	if (t->highlight == 2)
		Highlight(ctx, t, d, 1);
}

static void Mode4(AaTouch *t, unsigned d)
{
	int all = 1;
	unsigned n;

	for (n = 0; n < PLATES; ++n) {
		if (plate_y[n] > PLATE_OFF) {
			plate_y[n] = (int16_t) (plate_y[n] - STEP_BACK);
			all = 0;
		} else {
			plate_y[n] = PLATE_OFF;
		}
	}
	if (!all)
		return;
	if (t->restore_cursor != 0)
		t->restore_cursor = 2;
	t->mode[d] = 5;                 /* 0x503 | b3 << 24 */
	t->phase[d] = 0;
	PushAbove(t, AA_TS_RECORD);
}

static void Mode5(AaCtx *ctx, AaTouch *t, unsigned d)
{
	switch (t->phase[d]) {
	case 0:
		if (!SlideDown(t, d, STEP_BACK))
			return;
		AaTouch_Layout(t, LAYOUT_CHOICE);
		t->busy_byte = BUSY_CHOICE;
		t->phase[d]++;
		return;
	case 1:
		if (!AaPiece_Cleared(&t->pieces))
			return;
		AaPort_TouchArt(ART_CHOICE);
		t->highlight = 0;
		Highlight(ctx, t, d, 0);
		t->phase[d]++;
		return;
	default:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			return;
		t->busy_word = 0;
		t->request = 0;
		t->byte_e2a = 1;
		Highlight(ctx, t, d, 0);
		if (t->restore_cursor == 2)
			t->restore_cursor = 1;
		t->mode[d] = 2;
		t->phase[d] = 0;
		return;
	}
}

static void Mode6(AaCtx *ctx, AaGlobals *g, AaTouch *t, unsigned d)
{
	switch (t->phase[d]) {
	case 0:
		AaTouch_Layout(t, LAYOUT_CHOICE);
		t->busy_byte = BUSY_CHOICE;
		t->highlight = 0;
		Highlight(ctx, t, d, 0);
		t->phase[d]++;
		return;
	case 1:
		if (!AaPiece_Cleared(&t->pieces))
			return;
		AaPort_TouchArt(ART_CHOICE);
		t->phase[d]++;
		return;
	default:
		// The DS waits for both screens' fades (+0x46, +0x4E). The
		// port has one screen and waits for its one fade, as game
		// state 12 does (DIFFERENCES.md, "One fade, not two"): the
		// second's kind is kept and never stepped, so a wait on it
		// never ends once any script has faded that screen.
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0 || g->fade_kind != 0)
			return;
		t->busy_word = 0;
		t->request = 0;
		AaInv_FreeElements(g, &t->scr[d]);
		t->byte_e2a = 1;
		Highlight(ctx, t, d, 0);
		t->mode[d] = 2;
		t->phase[d] = 0;
		return;
	}
}

void AaTouch_State03(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	(void) pad;
	switch (t->mode[d]) {
	case 0: Mode0(ctx, g, t, d); break;
	case 1: Mode1(ctx, g, t, d); break;
	case 2: Mode2(ctx, g, t, d); break;
	case 3: break;                  /* the confirm: the platform's (D13) */
	case 4: Mode4(t, d); break;
	case 5: Mode5(ctx, t, d); break;
	case 6: Mode6(ctx, g, t, d); break;
	default:
		g->state_trap = 1;
		break;
	}
}

int AaChoice_Away(const AaTouch *t)
{
	unsigned d = t->depth;

	if (d >= AA_TOUCH_DEPTH || t->state[d] != AA_TS_CHOICE)
		return 1;
	if (t->mode[d] == 4)
		return 1;
	return t->mode[d] == 5 && t->phase[d] == 0;
}

int AaChoice_PlateY(unsigned n)
{
	return n < PLATES ? plate_y[n] : 0;
}
