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

#include <stddef.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_title.h"
#include "aa_save.h"
#include "aa_touch.h"
#include "aa_element.h"

// sub_0203BE18.
int AaTouch_Busy(const AaTouch *t)
{
	return t->busy_word != 0 || t->request != 0 || t->busy_byte != 0;
}

// **Request 0x42 stands until it is replaced.** State 00 turns it into
// state 1B (0x0203ACA4: `streq r1, [r5]`, the record word) and leaves
// +0xE30 alone, and state 1B (0x0203AB9C) acts on 02, 05 and 0D only --
// so on the DS 0x42 holds the machine busy through the investigation's
// opening lines (sections 1, 5, 11) until the script asks for 0D,
// which sub_0203BE50 accepts in state 1B over it. Start and R wait the
// same while. (Read 2026-10-13; notes\trap-audit.md, item 6.)
int AaTouch_RequestKept(const AaTouch *t)
{
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0;

	return t->request == 0x42 && t->state[d] == AA_TS_REST2;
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

void AaTouch_Reset(AaTouch *t)
{
	memset(t, 0, sizeof *t);
}

// Every name for a byte of a record's slots sits at the DS's offset
// (+0x1C being slot 0's first byte), so the names share the bytes as the
// DS's code does.
#define AT(field, off) \
	_Static_assert(offsetof(AaTouchScreen, field) - offsetof(AaTouchScreen, slot) \
	               == (off) - 0x1C, #field " at " #off)
_Static_assert(sizeof(AaTouchSlot) == 0x1A, "a slot is 0x1A bytes");
_Static_assert(offsetof(AaTouchSlot, x) == 8 && offsetof(AaTouchSlot, angle) == 0x10
               && offsetof(AaTouchSlot, size) == 0x16 && offsetof(AaTouchSlot, byte18) == 0x18,
               "a slot's fields");
AT(byte1d, 0x1D); AT(byte1e, 0x1E); AT(byte1f, 0x1F);
AT(flag21, 0x21); AT(flags22, 0x22); AT(cursor_x, 0x24); AT(cursor_y, 0x26);
AT(word28, 0x28); AT(word2a, 0x2A); AT(byte2f, 0x2F);
AT(dir38, 0x38); AT(byte39, 0x39); AT(byte3b, 0x3B);
AT(word3e, 0x3E); AT(word40, 0x40); AT(word42, 0x42);
AT(byte52, 0x52); AT(byte55, 0x55); AT(word58, 0x58); AT(word5a, 0x5A);
AT(word5c, 0x5C); AT(word5e, 0x5E); AT(word60, 0x60);
AT(byte6f, 0x6F); AT(word78, 0x78); AT(word7a, 0x7A);
AT(panel_phase, 0x84); AT(panel_sub, 0x85); AT(byte87, 0x87); AT(byte89, 0x89);
AT(panel_bits, 0x8A); AT(word8c, 0x8C); AT(word8e, 0x8E); AT(panel_angle, 0x94);
AT(plate, 0x84); AT(bytea0, 0xA0); AT(worda6, 0xA6); AT(worda8, 0xA8); AT(wordac, 0xAC);
_Static_assert(sizeof(((AaTouchScreen *) 0)->slot) == 0xB8 - 0x1C, "the slots end at +0xB8");
#undef AT

// fill8(record + 0x1C, 0, 0x9C), which several screens run: +0x1C to
// +0xB7, the six slots.
void AaTouch_ScreenFill1C(AaTouchScreen *s)
{
	memset(s->slot, 0, sizeof s->slot);
}

AaTouchScreen *AaTouch_Screen(AaTouch *t)
{
	return &t->scr[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
}

// A push stores the new record's whole first word, the kind with mode,
// phase and b3 (+3) all 0, and then sets its byte +4 -- the parent's,
// or Talk's +4 + b3 (0x020559D8) and Move's b3 * 2 + 3 + +4
// (0x020571D4): the slot base sub_02042FE8 draws the touch screen's art
// from (0x02052218). The port draws no such slots and keeps no byte +4.
// Until 2026-10-26 it wrote those values into the new screen's b3, so
// pushed screens started with b3 1-12 where the DS has 0.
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
// (notes\docs\input.md, "The 36 layouts"); 0xFF ends a set. Layouts 5,
// 6, 14, 16 and 28 also consult the room for **one** pan arrow (piece 10
// or 8, or none): not in these rows, which cannot see the room, but in
// AaInv_LayoutPans, which their callers run after (src/aa_touch_inv.c).
// The rows had both arrows until 2026-10-26.
//
// **Re-based by address, 2026-09-23.** The switch is `add pc, pc, r1,
// lsl #2` at 0x02037B6C, so entry N of the table at 0x02037B74 is
// layout N; the first walk counted from 0x02037B70 and every row from
// 3 up sat one place too high (layout 7, the Move screen, read as
// {5, 2}, layout 6's set). The record's layouts made it show: 0xB read
// as {5}, and the list has eight plates. Each row here was read back
// from its block in the listing.
//
// Two layouts decide inside the routine and the table cannot say so:
// 0xB picks the tab's plates by the cursor block's +8, and 9 adds 0x30
// with globals + 0x0B == 1. AaTouch_Layout does both below.
static const uint8_t layouts[36][11] = {
	[2]  = { 5, 0xFF },
	[3]  = { 5, 0xFF },
	[4]  = { 17, 16, 47, 51, 55, 58, 0xFF },
	[5]  = { 5, 0xFF },
	[6]  = { 21, 6, 0xFF },
	[7]  = { 5, 2, 0xFF },
	[8]  = { 5, 2, 0xFF },
	[9]  = { 2, 14, 38, 41, 46, 43, 44, 45, 0xFF },
	[10] = { 5, 0xFF },
	[11] = { 2, 46, 43, 44, 45, 0xFF },
	[13] = { 21, 0xFF },
	[14] = { 3, 0xFF },
	[16] = { 21, 0xFF },
	[17] = { 49, 0xFF },
	[18] = { 21, 0xFF },
	[19] = { 2, 23, 0xFF },
	[20] = { 21, 0xFF },
	[21] = { 51, 55, 58, 0xFF },
	[22] = { 52, 56, 59, 0xFF },
	[23] = { 54, 56, 59, 0xFF },
	[24] = { 32, 39, 42, 46, 43, 44, 45, 0xFF },
	[25] = { 3, 0xFF },
	[26] = { 18, 21, 26, 27, 30, 31, 28, 29, 60, 68, 0xFF },
	[27] = { 15, 24, 25, 0xFF },
	[28] = { 21, 0xFF },
	[29] = { 21, 0xFF },
	[30] = { 3, 6, 19, 9, 11, 0xFF },
	[31] = { 3, 6, 0, 35, 36, 0xFF },
	[32] = { 14, 37, 40, 46, 43, 44, 45, 0xFF },
	[33] = { 4, 6, 21, 0xFF },
	[34] = { 48, 53, 57, 0xFF },
	[0]  = { 0xFF }, [1] = { 0xFF }, [12] = { 0xFF }, [15] = { 0xFF }, [35] = { 0xFF },
};

void AaTouch_Layout(AaTouch *t, unsigned layout)
{
	unsigned i;

	AaPiece_Remember(&t->pieces);
	AaPiece_WantNone(&t->pieces);
	if (layout >= 36u) {
		AaPort_TouchLayout(layout);
		return;
	}
	for (i = 0; i < 11u && layouts[layout][i] != 0xFF; ++i)
		AaPiece_Want(&t->pieces, layouts[layout][i]);
	// Layout 0xB, the court record's (0x020381F8): the tab's own plates
	// and furniture, the other tab's plate cleared outright.
	if (layout == 0x0Bu) {
		static const uint8_t evidence[] = { 7, 0x26, 0x29, 0x2E, 0x2B, 0x2C, 0x2D };
		static const uint8_t profile[] = { 0x14, 0x25, 0x28, 0x2E, 0x2B, 0x2C, 0x2D };
		const uint8_t *set = t->cursor.profiles ? profile : evidence;

		for (i = 0; i < 7u; ++i)
			AaPiece_Want(&t->pieces, set[i]);
		AaPiece_Bits(&t->pieces, t->cursor.profiles ? 7u : 0x14u, AA_PIECE_WANTED, 1);
	}
	// Layout 9, the trial's record (0x02037FDC): 0x30 with b3 == 1 --
	// which is the trial's present, Phase B's; not wanted here.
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
	/* 0x0203AD34: byte +4 = 4, the art's slot base (AaTouch_Push); b3 stays 0 */
	for (i = 0; i < s->taken && i < 8; ++i)
		AaElement_Free(g->elements, s->element[i]);
	s->taken = 0;
}

// State 1B (0x0203AB9C): the other resting one, with the backdrop for
// mode 2 loaded on its first frame; 02 -> 01, 05 -> 02 (with the second
// screen's fade), 0D -> 05. Each is a `str r0, [r4]` of the whole
// record word: the new kind at mode 0, phase 0, b3 0 (this one's mode
// is 1 by then, and state 02's mode 1 is a return from a screen, not
// its start).
void AaTouch_State1B(AaGlobals *g)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	unsigned kind;

	if (t->mode[d] == 0) {
		AaPort_TouchVram(2);
		t->mode[d]++;
	} else if (t->mode[d] != 1) {
		return;
	}
	switch (t->request) {
	case 0x02: kind = AA_TS_TITLE; break;
	case 0x05:
		kind = AA_TS_TEXT;
		AaFrame_Fade2Start(g, 1, 0, 1, 0x1F);   /* sub_02017AA8, 0x0203AC40 */
		break;
	case 0x0D: kind = AA_TS_PANEL; break;
	default: return;
	}
	t->state[d] = (uint8_t) kind;
	t->mode[d] = 0;
	t->phase[d] = 0;
	t->state_b3[d] = 0;
}

// sub_020373B0's dispatch on [+0xE29], the highlight rectangle's own
// machine (0x020B47E4): 0 resets it to the whole screen and steps to 1;
// 1 waits for [+0xE2A] and then moves a quarter of the way a frame
// (sub_02037054), four steps and a snap, to 2; 2 rests; 3 hides it.
static void HighlightFrame(AaTouch *t)
{
	AaHighlight *h = &t->hl;
	unsigned i;

	switch (t->highlight) {
	case 0:                         /* 0x02037014 */
		h->now[0] = h->now[1] = 0;
		h->now[2] = 0x100;
		h->now[3] = 0xC0;
		t->leaving = 1;
		t->byte_e2a = 0;
		t->highlight = 1;
		h->steps = 0;
		break;
	case 1:                         /* 0x02036FC8 */
		if (t->byte_e2a != 1)
			break;
		t->leaving = 0;
		for (i = 0; i < 4; ++i)
			h->now[i] = (int16_t) (h->now[i] + h->delta[i]);
		if (++h->steps > 3) {
			for (i = 0; i < 4; ++i)
				h->now[i] = h->target[i];
			t->highlight = 2;
			t->byte_e2a = 0;
		}
		break;
	case 3:                         /* 0x02036FB8 */
		t->leaving = 1;
		break;
	default:
		break;
	}
	/* sub_0203721C: the four corners drawn unless [+0xE28] */
	if (!t->leaving)
		AaPort_Highlight(h->now[0], h->now[1], h->now[2], h->now[3], t->highlight);
}

// sub_02037124(x, y, w, h, kind): kind 0 sets the target and a quarter
// of the way from the whole screen; kind 1 puts the rectangle there at
// once.
void AaTouch_Highlight(AaTouch *t, int x, int y, int w, int h, unsigned kind)
{
	AaHighlight *hl = &t->hl;
	unsigned i;

	if (kind == 0) {
		hl->target[0] = (int16_t) x;
		hl->target[1] = (int16_t) y;
		hl->target[2] = (int16_t) w;
		hl->target[3] = (int16_t) h;
		hl->now[0] = hl->now[1] = 0;
		hl->now[2] = 0x100;
		hl->now[3] = 0xC0;
		for (i = 0; i < 4; ++i) {
			int d = (i < 2) ? hl->target[i] - hl->now[i]
			                : (hl->target[i - 2] + hl->target[i]) - (hl->now[i - 2] + hl->now[i]);

			hl->delta[i] = (int16_t) (d / 4);
		}
		hl->steps = 0;
	} else {
		hl->now[0] = (int16_t) x;
		hl->now[1] = (int16_t) y;
		hl->now[2] = (int16_t) w;
		hl->now[3] = (int16_t) h;
	}
}

void AaTouch_Frame(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned kind = t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];

	switch (kind) {
	case AA_TS_REST:     AaTouch_State00(g); break;
	case AA_TS_TITLE:    AaTouch_State01(ctx, g, pad); break;
	case AA_TS_CHOICE:   AaTouch_State03(ctx, g, pad); break;
	case AA_TS_REST2:    AaTouch_State1B(g); break;
	case AA_TS_PANEL:    AaTouch_State05(ctx, g, pad); break;
	case AA_TS_EXAMINE:  AaTouch_State06(ctx, g, pad); break;
	case AA_TS_MOVE:     AaTouch_State07(ctx, g, pad); break;
	case AA_TS_TALK:     AaTouch_State08(ctx, g, pad); break;
	case AA_TS_PRESENT:  AaTouch_State09(ctx, g); break;
	case AA_TS_TEXT:     AaTouch_State02(ctx, g, pad); break;
	case AA_TS_TEXT2:    AaTouch_State04(ctx, g, pad); break;
	case AA_TS_XEXAM:    AaTouch_State0E(ctx, g, pad); break;
	case AA_TS_DIALOGUE: AaTouch_State0A(ctx, g, pad); break;
	case AA_TS_RECORD:   AaTouch_State0B(ctx, g, pad); break;
	case AA_TS_DETAIL:   AaTouch_State0C(ctx, g, pad); break;
	case AA_TS_MENU:     AaTouch_State0F(ctx, g, pad); break;
	case AA_TS_ERASE:    AaTouch_State1C(ctx, g, pad); break;
	default:
		// 0D: the fifth case's viewer. 19, the GBA cartridge's offer,
		// is unreachable
		// as read (notes\docs\menu.md).
		break;
	}
	// sub_020373B0 is the tail of the screens that draw the highlight,
	// not of the machine's frame: states 03 (0x0203AB7C), 05
	// (0x0205A53C), 07 (0x0205826C), 08 (0x020569E8), the title's
	// (0x0204AA70, 0x0204D93C) and the save and menu screens' draws
	// (0x02044F4C-0x02047D10). Elsewhere +0xE29 stands still. (Those
	// routines' early returns, which skip the tail, are not followed.)
	switch (kind) {
	case AA_TS_TITLE: case AA_TS_CHOICE: case AA_TS_PANEL: case AA_TS_MOVE:
	case AA_TS_TALK: case AA_TS_MENU: case AA_TS_ERASE:
		HighlightFrame(t);
		break;
	default:
		break;
	}
	// sub_0203C214: the one-frame echo.
	if (t->busy_echo)
		t->busy_echo = 0;
	else if (AaTouch_Busy(t))
		t->busy_echo = 1;
	g->ctx_flags = ctx->flags;
	for (kind = 0; kind < AA_PIECES; ++kind)
		AaPiece_Frame(g, pad, kind);    /* sub_02038E88 x 69 */
	// sub_02038C0C: the button set at +0xE32 built, once, and cleared.
	if (t->busy_byte) {
		AaPort_TouchButtons(t->busy_byte);
		t->busy_byte = 0;
	}
	/* sub_0203AD7C: a display flag by the second screen's fade */
	t->skipped = 0;                 /* [+0xEA7] = 0 */
}
