// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The touch screen's state machine, as far as the interpreter deals with it:
// the busy test (sub_0203BE18) and the rules by which a request is accepted
// (sub_0203BE50). Transcribed from the switch's branch table at 0x0203BE6C
// (USA ROM) and the blocks it leads to, not from the decompiler's grouping
// of the cases, which folds several of them wrongly.
//
// sub_0203C250, the machine's frame, and the states are at the end of
// this file and in src/aa_touch_inv.c.

#include "aa_vm.h"
#include "aa_touch.h"
#include "aa_element.h"

// sub_0203BE18.
int AaTouch_Busy(const AaTouch *t)
{
	return t->busy_word != 0 || t->request != 0 || t->busy_byte != 0;
}

// sub_0203BE50.
int AaTouch_Request(AaTouch *t, unsigned request, int lives)
{
	unsigned state = t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
	int ok;

	switch (request) {
	case 0x01:
		ok = t->depth == 0;
		break;
	case 0x04:
		ok = state == 1;
		break;
	case 0x05: case 0x0D:
		ok = state == 0 || state == 0x1B || state == 0x10;
		break;
	case 0x06:
		ok = state == 2;
		break;
	case 0x07:
		ok = state == 2 || state == 5 || state == 10 || state == 0x10;
		break;
	case 0x08:
		ok = state == 3;
		break;
	case 0x09: case 0x0A:
		ok = state == 2 && lives >= 1;
		break;
	case 0x0B: case 0x0C:
		ok = state == 4;
		break;
	case 0x0F: case 0x10: case 0x11:
		ok = state == 5;
		break;
	case 0x13:
		ok = state == 6;
		break;
	case 0x14:
		ok = state == 7;
		break;
	case 0x16:
		ok = state == 8;
		break;
	case 0x17:
		ok = state == 9;
		break;
	case 0x18:
		ok = state != 0x0B;
		break;
	case 0x19: case 0x1A: case 0x1B:
		ok = state >= 0x0B && state <= 0x0D;
		break;
	case 0x1C:
		ok = state == 0x0D;
		break;
	case 0x1D:
		ok = state == 2 || state == 0x0E;
		break;
	case 0x1F:
		ok = state == 0x0C;
		break;
	case 0x42:                              // stored, but reported as refused
		t->request = (uint8_t) request;
		return 0;
	case 0x00: case 0x0E: case 0x12:
		return 0;
	default:
		// 02 03 15 1E 20, 21-41 and 43-49: always. Anything above 0x49
		// is outside the table.
		ok = request <= 0x49;
		break;
	}
	if (!ok)
		return 0;
	t->request = (uint8_t) request;
	return 1;
}

// -- the frame, the stack, the layouts -------------------------------------

AaTouchScreen *AaTouch_Screen(AaTouch *t)
{
	return &t->scr[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
}

void AaTouch_Push(AaTouch *t, unsigned kind)
{
	if (t->depth + 1u >= AA_TOUCH_DEPTH)
		return;
	t->depth++;
	t->state[t->depth] = (uint8_t) kind;
	t->mode[t->depth] = 0;
	t->phase[t->depth] = 0;
	t->state_b3[t->depth] = 0;
}

void AaTouch_Pop(AaTouch *t)
{
	if (t->depth)
		t->depth--;
}

// The 36 layouts of sub_02037B50, walked out of its branch table
// (notes\docs\input.md, "The 36 layouts"); 0xFF ends a set. Layouts 6,
// 7, 15, 17 and 29 also consult the room for the pan arrows (pieces 8
// and 10), which the states set themselves.
static const uint8_t layouts[36][11] = {
	[3]  = { 5, 0xFF },
	[4]  = { 5, 0xFF },
	[5]  = { 17, 16, 47, 0xFF },
	[6]  = { 5, 10, 0xFF },
	[7]  = { 21, 6, 10, 8, 0xFF },
	[8]  = { 5, 2, 0xFF },
	[9]  = { 5, 2, 0xFF },
	[10] = { 2, 14, 38, 41, 46, 43, 44, 45, 48, 0xFF },
	[11] = { 5, 0xFF },
	[12] = { 2, 7, 20, 38, 41, 46, 43, 44, 45, 0xFF },
	[14] = { 21, 0xFF },
	[15] = { 10, 8, 3, 0xFF },
	[17] = { 21, 10, 8, 0xFF },
	[18] = { 49, 0xFF },
	[19] = { 21, 0xFF },
	[20] = { 2, 23, 0xFF },
	[21] = { 21, 0xFF },
	[22] = { 51, 55, 58, 0xFF },
	[23] = { 52, 56, 59, 0xFF },
	[24] = { 54, 56, 59, 0xFF },
	[25] = { 32, 39, 42, 46, 43, 44, 45, 0xFF },
	[26] = { 3, 0xFF },
	[27] = { 18, 21, 26, 27, 30, 31, 28, 29, 60, 68, 0xFF },
	[28] = { 15, 24, 25, 0xFF },
	[29] = { 21, 10, 8, 0xFF },
	[30] = { 21, 0xFF },
	[31] = { 3, 6, 19, 9, 11, 0xFF },
	[32] = { 3, 6, 0, 35, 36, 0xFF },
	[33] = { 14, 37, 40, 46, 43, 44, 45, 0xFF },
	[34] = { 4, 6, 21, 0xFF },
	[35] = { 48, 53, 57, 0xFF },
	[0]  = { 0xFF }, [1] = { 0xFF }, [2] = { 0xFF }, [13] = { 0xFF }, [16] = { 0xFF },
};

void AaTouch_Layout(AaTouch *t, unsigned layout)
{
	unsigned i;

	AaPiece_Remember(&t->pieces);
	AaPiece_WantNone(&t->pieces);
	if (layout < 36)
		for (i = 0; i < 11 && layouts[layout][i] != 0xFF; ++i)
			AaPiece_Want(&t->pieces, layouts[layout][i]);
	AaPort_TouchLayout(layout);
}

// State 00 (0x0203AC50): the resting one, which turns a request into a
// new screen -- 02 -> 01, 05 -> 02, 0D -> 05, 42 -> 1B, 43 -> 1C -- and
// then marks the machine busy, clears the wish list and queues what the
// old record had taken.
void AaTouch_State00(AaGlobals *g)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	AaTouchScreen *s = AaTouch_Screen(t);
	unsigned i;

	switch (t->request) {
	case 0x02: t->state[d] = AA_TS_TITLE; break;
	case 0x05: t->state[d] = AA_TS_TEXT; break;
	case 0x0D: t->state[d] = AA_TS_PANEL; break;
	case 0x42: t->state[d] = AA_TS_REST2; break;
	case 0x43: t->state[d] = AA_TS_ERASE; break;
	default: break;
	}
	if (t->state[d] == AA_TS_REST)
		return;
	t->mode[d] = 0;
	t->phase[d] = 0;
	t->state_b3[d] = 0;
	t->busy_word = 1;
	for (i = 0; i < AA_PIECES; ++i)
		t->pieces.flags[i] = 0;
	t->state_b3[d] = 4;             /* *(u8 *)((u32 *) record + 1) = 4: byte 4 */
	for (i = 0; i < s->taken && i < 8; ++i)
		AaElement_Free(g->elements, s->element[i]);
	s->taken = 0;
}

// State 1B (0x0203AB9C): the other resting one, with the backdrop for
// mode 2 loaded on its first frame; 02 -> 01, 05 -> 02 (with the second
// screen's fade), 0D -> 05.
void AaTouch_State1B(AaGlobals *g)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	if (t->mode[d] == 0) {
		AaPort_TouchVram(2);
		t->mode[d]++;
	} else if (t->mode[d] != 1) {
		return;
	}
	switch (t->request) {
	case 0x02: t->state[d] = AA_TS_TITLE; break;
	case 0x05: t->state[d] = AA_TS_TEXT; /* sub_02017AA8(1, 0, 1, 0x1F) */ break;
	case 0x0D: t->state[d] = AA_TS_PANEL; break;
	default: break;
	}
}

// The 69 pieces' own machines (sub_02038E88, eight phases each) are not
// transcribed: **STAND-IN** -- a wanted piece has arrived the frame
// after it was wanted, and one no longer wanted has gone. The frame
// counts of a plate sliding in are the pieces' and are still to be
// read; the states' own counters are exact.
static void PiecesStep(AaPieces *p)
{
	unsigned i;

	for (i = 0; i < AA_PIECES; ++i) {
		if (p->flags[i] & AA_PIECE_WANTED) {
			p->flags[i] |= AA_PIECE_ARRIVED;
			p->flags[i] &= (uint8_t) ~AA_PIECE_GONE;
		} else if (p->flags[i] & AA_PIECE_BEFORE) {
			p->flags[i] |= AA_PIECE_GONE;
			p->flags[i] &= (uint8_t) ~AA_PIECE_ARRIVED;
		}
	}
}

void AaTouch_Frame(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned kind = t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];

	switch (kind) {
	case AA_TS_REST:     AaTouch_State00(g); break;
	case AA_TS_REST2:    AaTouch_State1B(g); break;
	case AA_TS_PANEL:    AaTouch_State05(ctx, g, pad); break;
	case AA_TS_EXAMINE:  AaTouch_State06(ctx, g, pad); break;
	case AA_TS_MOVE:     AaTouch_State07(ctx, g, pad); break;
	case AA_TS_TALK:     AaTouch_State08(ctx, g, pad); break;
	case AA_TS_PRESENT:  AaTouch_State09(ctx, g); break;
	case AA_TS_DIALOGUE: AaTouch_State0A(ctx, g, pad); break;
	case AA_TS_RECORD:
	case AA_TS_DETAIL:
		// The court record's two screens are game state 7's in this port
		// (src/aa_state.c, the platform's lp_record.c): the record's mode
		// 9 pops the stack on Back, and here the pop follows the game
		// state leaving 7. **A bridge, not a transcription**, until 0B
		// and 0C are transcribed.
		if (g->state != 7 && t->depth)
			AaTouch_Pop(t);
		break;
	default:
		// 02, 03, 04, 0A, 0B, 0C, 0F, 19, 1C: the trial's screens,
		// the record and the menus are driven elsewhere in the port
		// for now (src/aa_state.c, the platform); the machine leaves
		// them alone.
		break;
	}
	// sub_0203C214: the one-frame echo.
	if (t->busy_echo)
		t->busy_echo = 0;
	else if (AaTouch_Busy(t))
		t->busy_echo = 1;
	PiecesStep(&t->pieces);         /* sub_02038E88 x 69 */
	// sub_020373B0 -> sub_0203721C: the highlight rectangle's own machine
	// on [+0xE29]. sub_02037124(kind 0) sets it moving a quarter of the way
	// a frame; **STAND-IN**: it is taken to arrive after four frames, when
	// the byte goes to 2, "following the cursor". 3 is off.
	if (t->highlight == 0) {
		if (++t->highlight_wait >= 4) {
			t->highlight = 2;
			t->highlight_wait = 0;
		}
	} else {
		t->highlight_wait = 0;
	}
	// sub_02038C0C: the button set at +0xE32 built, once, and cleared.
	if (t->busy_byte) {
		AaPort_TouchButtons(t->busy_byte);
		t->busy_byte = 0;
	}
	/* sub_0203AD7C: a display flag by the second screen's fade */
	t->skipped = 0;                 /* [+0xEA7] = 0 */
}
