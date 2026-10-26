// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **Touch state 02: the trial's text screen** (sub_020533FC, sixteen
// modes through the table at 0x020BC2AC). On the DS it is the touch
// screen under a courtroom message: the text box's copy, a portrait of
// the speaker with the four eye strips (modes 6 and 8-15, which are the
// cross-examination state 04's own table too), and the machine that
// turns the script's requests into the other screens -- the choice
// (03), the cross-examination (04), the court record (0B), the trial's
// Examine (0E), the menu (0F) -- and takes them back. The port draws
// none of the portrait (the view has the speaker already,
// DIFFERENCES.md); what is here is the machine, modes 0 to 7:
//
//   0  the entry (0x02053214): VRAM mode 0xD then 0, the five slots
//      cleared, layout 2, busy byte 0x3C, the pieces waited for;
//   1  the panel's arrival (0x02053128): then the busy word off, and
//      every request but 07 and 2E dropped;
//   2  the wait (0x02052D28): the panel steps; a request maps to +0xB8
//      and sends the panel down (mode 3), or acts at once;
//   3  the panel gone (0x020528F4): the request's screen pushed, with
//      this record parked at mode 4 and +0xB8 in its third byte;
//   4  the return (0x0205287C): the pop-up's forced-show flag honoured
//      (game state 8 to sub-state 2), layout 2, busy 0x3C, mode 1 with
//      b2 1;
//   5  (0x020527D0) the fifth case's model viewer pushed after the
//      second screen fades: not ported, it traps;
//   6  the portrait (0x020525EC): four phases on the second screen's
//      fades, then mode 4. The port has no second screen and never
//      steps its fade kind (DIFFERENCES.md), so the phases pass;
//   7  the shout (0x0205239C): layout 0x22, busy 0x5A, the game
//      state's sub-state set to 10, art 0x17, the two plates 0x30/0x3B
//      by the DS's Y held against +0xE73, and the microphone -- or
//      A, which every shout has beside it -- takes it to mode 2;
//      request 0x22 pushes the menu.
//
// Every literal is the ROM's, decoded (notes\docs\input.md, "Touch
// state 02's modes").

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_touch.h"
#include "aa_touch_inv.h"
#include "aa_element.h"
#include "aa_render.h"
#include "aa_anim.h"

#define TRIAL_LAYOUT_ENTRY   2u
#define TRIAL_LAYOUT_LEAVE   0xF0u
#define TRIAL_LAYOUT_MENU    0x23u
#define TRIAL_LAYOUT_SHOUT   0x22u
#define TRIAL_BUSY_ENTRY     0x3Cu
#define TRIAL_BUSY_LEAVE     4u
#define TRIAL_BUSY_SHOUT     0x5Au
#define TRIAL_BUSY_RESET     2u
#define TRIAL_ART_SHOUT      0x17u
#define TRIAL_SHOUT_SUBSTATE 10u
#define TRIAL_FRAME_X0       0
#define TRIAL_FRAME_Y0       0x12
#define TRIAL_DEMO_MESSAGE   0x81u   /* the record opened in this message: +0xE9D = 0x14 */
#define TRIAL_DEMO_BYTE      0x14u
#define TRIAL_PIECE_SHOUT_A  0x30u
#define TRIAL_PIECE_SHOUT_B  0x3Bu
// The shout's plates swap on the DS's Y held (0x020CDEDC [0] & 0x800,
// 0x020524B0): the Loopy's pad has none (DIFFERENCES.md, the plates), so
// the swap never comes. Not flags1's bit 11, which the port read here.
#define TRIAL_SHOUT_Y        0x800u
#define TRIAL_LAST_PART      0x11u   /* the fifth case: request 0x31 goes on to mode 3 */
#define TRIAL_SHOUT_ART_A    0x02F51528u
#define TRIAL_SHOUT_ART_B    0x02F51548u

// The screens a request pushes, by the +0xB8 code mode 2 leaves for
// mode 3 (0x020528F4).
#define CODE_NONE    0
#define CODE_CHOICE  1
#define CODE_XEXAM   2
#define CODE_XEXAM2  3
#define CODE_RECORD  4
#define CODE_REST2   5
#define CODE_EXAMINE 6
#define CODE_MENU    8
#define CODE_RESET   0x0A
#define CODE_CASE5_A 0x0B
#define CODE_CASE5_B 0x0C
#define CODE_CASE5_C 0x0D
#define CODE_CASE5_D 0x0E
#define CODE_BACK    0x0F
#define CODE_SHOUT   0x10

#define REQ_MENU_TRIAL 0x22u
#define REQ_CHOICE_T   0x07u
#define REQ_RECORD_T   0x18u
#define REQ_CASE_END   0x31u
#define REQ_PRESENT_T  0x2Eu

// The stack reset request 0x31 makes: touch state 01 at mode 5, the
// case-end reveal. 0x02052F80-0x02052FA0 stores the word 0x00000501 (pool
// 0x02053120): phase 0, for cases 1-3. After case 4 (part 0x11) the arm
// at 0x02052F60 parks this screen on code 0xA instead, and 0x020528F4
// stores 0x00020501 (pool 0x02052D1C): phase 2.
#define TRIAL_RESET_STATE 0x01u
#define TRIAL_RESET_MODE  5u
#define TRIAL_RESET_PHASE_CASE 0u
#define TRIAL_RESET_PHASE_LAST 2u

//
// The five fills (0x02053298-0x020532E4, 0x02053354-0x020533A0) are the
// record's 0x1A-byte slots at +0x1C, +0x36, +0x6A, +0x84 and +0x9E:
// every slot but the one at +0x50. Each range under the port's names for
// it (the fields other screens give the same bytes included):
static void ClearSlots(AaTouchScreen *s)
{
	memset(&s->slot[0], 0, sizeof s->slot[0]);      /* +0x1C */
	s->byte1d = s->byte1e = s->byte1f = 0;
	s->flag21 = s->flags22 = 0;
	s->cursor_x = s->cursor_y = 0;
	s->word28 = s->word2a = 0;
	s->byte2f = 0;
	memset(&s->slot[1], 0, sizeof s->slot[1]);      /* +0x36 */
	s->dir38 = 0;
	s->byte39 = s->byte3b = 0;
	s->word42 = 0;
	memset(&s->slot[3], 0, sizeof s->slot[3]);      /* +0x6A */
	s->byte6f = 0;
	s->word78 = 0;
	s->word7a = 0;
	memset(s->plate, 0, sizeof s->plate);           /* +0x84, +0x9E */
	s->panel_phase = s->panel_sub = 0;
	s->byte87 = s->byte89 = 0;
	s->panel_bits = 0;
	s->word8c = s->word8e = 0;
	s->panel_angle = 0;
	s->bytea0 = 0;
	s->worda6 = s->worda8 = s->wordac = 0;
	s->slot[0].hidden = s->flag21 = 1;              /* +0x21 */
	s->slot[1].hidden = s->byte3b = 1;              /* +0x3B */
	s->word3e = TRIAL_FRAME_X0;
	s->word40 = TRIAL_FRAME_Y0;
}

// Push `kind` above this record at `mode`. (Every push in 0x020528F4
// copies this record's byte +4 up, the art's slot base: see
// AaTouch_Push.)
static void PushOver(AaTouch *t, unsigned d, unsigned kind, unsigned mode)
{
	(void) d;
	AaTouch_Push(t, kind);
	t->mode[t->depth] = (uint8_t) mode;
}

// This record parked at mode 4 with the code in its third byte
// (0x02052D18 = 0x0402 | code << 16).
static void ParkAtReturn(AaTouch *t, unsigned d, unsigned code)
{
	t->state[d] = AA_TS_TEXT;
	t->mode[d] = 4;
	t->phase[d] = 0;
	(void) code;                    /* the third byte: read by nothing the port has */
}

// The whole stack reset to the title's state (0x02052D1C): depth 0,
// busy byte 2.
static void ResetToTitle(AaTouch *t, unsigned phase)
{
	t->depth = 0;
	t->busy_byte = TRIAL_BUSY_RESET;
	t->state[0] = TRIAL_RESET_STATE;
	t->mode[0] = TRIAL_RESET_MODE;
	t->phase[0] = (uint8_t) phase;
	t->state_b3[0] = 0;
}

static void FreeAll(AaGlobals *g, AaTouchScreen *s)
{
	AaInv_FreeElements(g, s);
}

// Mode 2's map: the request to the code, and whether the panel goes
// down first (0x02052D28). Answers -1 for a request the map has not got.
static int RequestCode(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	unsigned req = t->request;

	switch (req) {
	case 0x06: case 0x01: s->byteb8 = CODE_NONE; break;
	case 0x07: s->byteb8 = CODE_CHOICE; break;
	case 0x09: s->byteb8 = CODE_XEXAM; break;
	case 0x0A: s->byteb8 = CODE_XEXAM2; break;
	case 0x18: s->byteb8 = CODE_RECORD; break;
	case 0x42: s->byteb8 = CODE_REST2; break;
	case 0x1D: s->byteb8 = CODE_EXAMINE; break;
	case 0x30:
		// The fifth case's model viewer: mode 5, which traps.
		s->byteb8 = 7;
		t->mode[d] = 5;
		t->phase[d] = 0;
		return 1;
	case 0x22:
		// The menu at once, this record parked at mode 4 with 8 above.
		s->byteb8 = CODE_MENU;
		ParkAtReturn(t, d, CODE_MENU);
		PushOver(t, d, AA_TS_MENU, 0);
		return 1;
	case 0x31:
		// A case's end: the stack reset to the title's state -- unless
		// the part is the fifth case's, whose ending goes through the
		// panel (code 0xA does the same reset once it is down).
		if (g->section != TRIAL_LAST_PART) {
			ResetToTitle(t, TRIAL_RESET_PHASE_CASE);
			return 1;
		}
		s->byteb8 = CODE_RESET;
		break;
	case 0x2E:
		// The record at once, this record parked at mode 4 first
		// (0x02052FB4-0x02052FBC: 0x402), so that the return lays its
		// pieces out again -- pushed as it stood until 2026-10-26, the
		// strip's pieces stayed off after the record closed. In message
		// 0x81 (case 1's guided first look) the record's own demo byte
		// is set.
		ParkAtReturn(t, d, 0);
		PushOver(t, d, AA_TS_RECORD, 0);
		if (ctx->message == TRIAL_DEMO_MESSAGE)
			t->demo = TRIAL_DEMO_BYTE;
		return 1;
	case 0x35: s->byteb8 = CODE_CASE5_A; break;
	case 0x33: s->byteb8 = CODE_CASE5_B; break;
	case 0x2F: s->byteb8 = CODE_CASE5_C; break;
	case 0x3E: s->byteb8 = CODE_CASE5_D; break;
	case 0x48:
		AaTouch_Layout(t, TRIAL_LAYOUT_MENU);
		t->busy_byte = TRIAL_BUSY_LEAVE;
		s->byteb8 = CODE_BACK;
		break;
	case 0x49: s->byteb8 = CODE_SHOUT; break;
	default:
		return -1;
	}
	s->panel_phase = 3;             /* the panel leaves */
	t->mode[d] = 3;
	t->phase[d] = 0;
	return 1;
}

void AaTouch_State02(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;

	switch (t->mode[d]) {
	case 0:                                 /* 0x02053214 */
		if (t->phase[d] == 0) {
			AaPort_TouchVram(0x0D);
			t->byte_698 = 1;
			/* [display + 0x9E] = 0x1F04, [+0xA4] |= 0x400: the DS's registers */
			if (AaPiece_Cleared(&t->pieces)) {
				ClearSlots(s);
				AaPort_TouchArt(0);     /* sub_020437CC, whatever r0 held */
				t->mode[d] = 1;
				t->phase[d] = 0;
			} else {
				t->phase[d]++;
			}
			AaTouch_Layout(t, TRIAL_LAYOUT_ENTRY);
			t->busy_byte = TRIAL_BUSY_ENTRY;
			AaPort_TouchVram(0);
		} else if (t->phase[d] == 1 && AaPiece_Cleared(&t->pieces)) {
			ClearSlots(s);
			s->panel_phase = 0;
			AaInv_PanelStep(s);
			AaPort_TouchArt(0);
			t->mode[d] = 1;
			t->phase[d] = 0;
		}
		break;
	case 1:                                 /* 0x02053128 */
		if (t->phase[d] == 0) {
			AaInv_PanelStep(s);
			if (s->panel_bits & 1)
				t->phase[d]++;
		} else if (t->phase[d] == 1) {
			AaInv_PanelStep(s);
			if (!AaPiece_Settled(&t->pieces) && t->busy_byte != 0)
				break;
			t->busy_word = 0;
			if (t->request != REQ_CHOICE_T && t->request != REQ_PRESENT_T)
				t->request = 0;
			FreeAll(g, s);
			t->mode[d] = 2;
			t->phase[d] = 0;
		}
		break;
	case 2:                                 /* 0x02052D28: the wait */
		AaInv_PanelStep(s);
		if (t->request == 0)
			break;
		FreeAll(g, s);
		AaTouch_Layout(t, TRIAL_LAYOUT_LEAVE);
		AaInv_Busy3(t);
		if (RequestCode(ctx, g, t, s, d) < 0) {
			// Past 0x49, or one of the requests other states own: the
			// map's chain ends without it, and the busy word stays
			// until the request is answered elsewhere.
			t->request = 0;
			t->busy_word = 0;
		}
		break;
	case 3:                                 /* 0x020528F4: the panel gone */
		AaInv_PanelStep(s);
		if (!(s->panel_bits & 2))
			break;
		if (!AaPiece_Settled(&t->pieces))
			break;
		t->request = 0;
		switch (s->byteb8) {
		case CODE_NONE:
			// The message over: the screen rests (the record 0).
			t->state[d] = AA_TS_REST;
			t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
			break;
		case CODE_CHOICE:
			ParkAtReturn(t, d, CODE_CHOICE);
			PushOver(t, d, AA_TS_CHOICE, 0);
			break;
		case CODE_XEXAM:
			ParkAtReturn(t, d, CODE_XEXAM);
			PushOver(t, d, AA_TS_TEXT2, 0);
			break;
		case CODE_XEXAM2:
			ParkAtReturn(t, d, CODE_XEXAM2);
			PushOver(t, d, AA_TS_TEXT2, 2);
			break;
		case CODE_RECORD:
			ParkAtReturn(t, d, CODE_RECORD);
			PushOver(t, d, AA_TS_RECORD, 0);
			break;
		case CODE_REST2:
			t->state[d] = AA_TS_REST2;
			t->mode[d] = t->phase[d] = t->state_b3[d] = 0;
			break;
		case CODE_EXAMINE:
			ParkAtReturn(t, d, CODE_EXAMINE);
			PushOver(t, d, 0x0E, 0);
			break;
		case CODE_RESET:
			ResetToTitle(t, TRIAL_RESET_PHASE_LAST);
			break;
		case CODE_CASE5_A: case CODE_CASE5_B: case CODE_CASE5_C: case CODE_CASE5_D:
			g->state_trap = 1;      /* 0x16, 0x14, 0x17, 0x12: the fifth case's */
			break;
		case CODE_BACK:
			t->mode[d] = 2;
			break;
		case CODE_SHOUT:
			t->mode[d] = 7;
			t->phase[d] = 0;
			break;
		default:
			break;
		}
		break;
	case 4:                                 /* 0x0205287C: the return */
		if (t->byte_ea8 == 1) {
			if (g->state == 8)
				g->sub_state = 2;
			AaInv_Busy3(t);
			t->byte_ea8 = 0;
		}
		AaTouch_Layout(t, TRIAL_LAYOUT_ENTRY);
		t->busy_byte = TRIAL_BUSY_ENTRY;
		// 0x00010002 stored whole (0x020528DC): state 02, **mode 0 at
		// phase 1** -- the wait for the pieces to clear and the panel's
		// reset before mode 1 -- not mode 1, as this read until
		// 2026-10-26 (the busy word cleared some ten frames early after
		// every screen pushed over the trial's text).
		t->mode[d] = 0;
		t->phase[d] = 1;
		break;
	case 5:                                 /* 0x020527D0: the fifth case's viewer */
		g->state_trap = 1;
		break;
	case 6:                                 /* 0x020525EC: the portrait */
		switch (t->phase[d]) {
		case 0:
			/* sub_02017AA8(3, 1, 4, 0x1F): the second screen's fade */
			AaTouch_Layout(t, TRIAL_LAYOUT_LEAVE);
			t->busy_byte = TRIAL_BUSY_LEAVE;
			AaPort_TouchVram(1);
			/* sub_02042FE8: the speaker's portrait texture, from the
			   table at 0x020BC444 -- not drawn (DIFFERENCES.md) */
			s->word3e = (int16_t) 0xFF00;
			s->word40 = 0;
			s->byte3b = 0;
			t->phase[d]++;
			break;
		case 1:
			/* [display + 0x68] += 0xE: the portrait's scroll */
			if ((int) s->word3e + 0x10 < 0)
				s->word3e = (int16_t) (s->word3e + 0x10);
			else
				s->word3e = 0;
			if (!AaAnim_Find(g, 2)) {
				/* sub_02017AA8(2, 1, 2, 0xD) */
				t->phase[d]++;
			}
			break;
		case 2:
			/* the second screen's fade done: at once here */
			s->byte3b = 1;
			AaPort_TouchVram(0);
			/* sub_02017AA8(1, 1, 2, 0xD) */
			t->phase[d]++;
			break;
		case 3:
			/* [display + 0x9C] = 0xB44 */
			t->mode[d] = 4;
			t->phase[d] = 0;
			break;
		default:
			break;
		}
		break;
	case 7:                                 /* 0x0205239C: the shout */
		switch (t->phase[d]) {
		case 0:
			AaTouch_Layout(t, TRIAL_LAYOUT_SHOUT);
			t->busy_byte = TRIAL_BUSY_SHOUT;
			g->sub_state = TRIAL_SHOUT_SUBSTATE;
			t->phase[d]++;
			return;
		case 1:
			if (!AaPiece_Cleared(&t->pieces))
				return;
			AaPort_TouchArt(TRIAL_ART_SHOUT);
			AaPort_Transfer(TRIAL_SHOUT_ART_A, 0x120, 0x20, 3);
			AaPort_Transfer(TRIAL_SHOUT_ART_B, 0x140, 0x20, 3);
			t->phase[d]++;
			return;
		case 2:
			break;
		case 3:
			if ((pad->held & TRIAL_SHOUT_Y) && !(t->byte_e73 & 1)) {
				AaPiece_Bits(&t->pieces, TRIAL_PIECE_SHOUT_A, AA_PIECE_WANTED, 1);
				AaPiece_Bits(&t->pieces, TRIAL_PIECE_SHOUT_B, AA_PIECE_WANTED, 0);
			}
			if (!(pad->held & TRIAL_SHOUT_Y) && (t->byte_e73 & 8)) {
				AaPiece_Bits(&t->pieces, TRIAL_PIECE_SHOUT_A, AA_PIECE_WANTED, 0);
				AaPiece_Bits(&t->pieces, TRIAL_PIECE_SHOUT_B, AA_PIECE_WANTED, 1);
			}
			if (t->request == REQ_MENU_TRIAL) {
				t->state[d] = AA_TS_TEXT;       /* 0x0702: back at mode 7 */
				t->mode[d] = 7;
				t->phase[d] = 0;
				PushOver(t, d, AA_TS_MENU, 0);
				// and on to the A test the same frame (0x02052578):
				// A then puts this record, under the menu, at mode 2.
			}
			// The microphone (sub_020973B4(0), the first word) or A:
			// the shout is always an alternative to a button
			// (DIFFERENCES.md), and the port has no microphone.
			if (!(pad->pressed & AA_KEY_A))
				return;
			/* 0x0205259C: A taken out of the held word; sub_02036844(1),
			   bit 0 of [sl + 0x220]: the deferred presses, not ported */
			/* [globals + 0x2B] = 0: the microphone's */
			t->mode[d] = 2;
			t->phase[d] = 0;
			return;
		default:
			return;
		}
		// Phase 2's tail: the pieces settled and the busy byte gone.
		if (!AaPiece_Settled(&t->pieces))
			return;
		if (t->busy_byte != 0)
			return;
		/* [0x020CDF10] = 1 if 0; [globals + 0x2B] = 1 */
		t->request = 0;
		t->busy_word = 0;
		t->phase[d]++;
		break;
	default:
		g->state_trap = 1;      /* modes 8-15 are state 04's table, not this one's */
		break;
	}
}
