// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **Touch state 04: the cross-examination's screen** (0x02052368, the
// 16-entry table at 0x020BC2CC; state 02's table has these same six as
// its 8-13). Under a testimony the DS's touch screen shows its own
// title, then the tap panel while a statement types, then the two
// plates -- previous and next statement -- with Press and Present. On
// the Loopy the strip stands in for all of it; what is transcribed here
// is the machine: what it waits for, what it answers, and when the
// game states see it move. Every number is the original's; the pieces'
// art and positions are noted where they are set and drawn by nothing.
//
//   0  (0x02052164) layout 0xF0, busy 4, the slots cleared; slot 0 at
//      (-0x100, 0x36) shown, 1 at (0, 0x36), 2 at (0x100, 0x84) shown,
//      3 at (0, 0x84); four label arts by name (the second by case);
//      then mode 1 at phase 0, b3 0.
//   1  (0x02051C20) **the title, interlocked with game state 6's
//      sub-state 3.** Phase 0 runs only while that sub-state is up, by
//      b3: 0 slots 0 and 2 to x 0; 1 slots 1, 3, 4, 5 shown, the
//      spread (slot 0's +3) 0, the level (slot 1's size) 0, the speed
//      (slot 0's +0x18) 0x19; 2 and 3 step the phase when the game's b2
//      reaches 4 (the words rising). Each frame of b3 2: the spread up
//      by 4 to 0x18; the level up by the speed -- held at 0xDD until
//      the game's flash starts, then one every sixth frame -- and at
//      0x100 a count of 0x14 frames, after which **b3 = 3**, which is
//      what the game's card waits for (XE_TOUCH_RISEN). The four
//      pieces' y follow the spread: 0x32 - s, 0x80 - s, and each plus
//      2s + 4. Phases 1-3 are the second screen's fades (4 then 3,
//      period 1, step 1, layers 0xD) and VRAM 0, then once the pieces
//      have settled, mode 3. The port has no second screen: the fades
//      pass at once.
//   3  (0x02051698) **a statement typing**: the tap panel (slot 4,
//      sub_0204E6B0) comes in with two palettes (0x02F51528/48 to
//      0x100/0x120 in slot 3); arrived, the busy word and the request
//      are cleared; then it waits (phase 2) for the statement to halt
//      (context flag 8), a tap on the panel, or A while not waiting or
//      skipping -- or, under game state 10, request 0x22 pushes the
//      menu with this record at mode 3 phase 5 -- and sends the panel
//      out (busy 3); gone and settled, layout 4, busy 8, art set 10,
//      the plates (slot 4's phase 0); arrived and the busy byte spent,
//      the busy word cleared, the request too unless 0x0B, the
//      elements freed, **mode 4**. Phase 5 is the way back from the
//      menu: the panel again.
//   2  (0x02051A68) **back from a press or a present** (the record
//      0x0204): layout 0xF0, busy 0x3C, slots 0-3 at (-0xA0, 0x18),
//      (0x120, 0x18), (-0x80, 0x9E), (0x100, 0x9E), the two palettes;
//      settled, layout 4, busy 8, art 10, the plates; arrived and the
//      byte spent, the busy word and request cleared, the elements
//      freed, mode 4.
//   4  (0x02051444) **the plates up** (sub_0204DF10 on slot 4 first,
//      every frame). Phase 0 with a request: the elements freed, busy
//      3, and 0x0B (press) mode 5 with code 0, 0x18 (the record) code
//      1, 0x0C (present) code 2, 0x22 the menu over this record at
//      mode 2. With none: while the statement is not halted, layout 4
//      again with busy 8 and the busy word 3, phase 1; Y held (a DS
//      key the Loopy has not got) swaps in layout 0x15. Phase 1: the
//      pieces arrived and the byte spent, the busy word cleared, phase
//      0.
//   5  (0x0205131C) **leaving**: layout 0xF0, the plates sent out;
//      gone and settled, by the code: 1 this record 0x0204 and the
//      record (0B) pushed; 2 the stack emptied to state 02 at mode 1
//      (0x00010002), layout 2, busy 0x3C; else popped.
//   6, 7 (0x02051318, 0x02051314) `bx lr`.
//
// **The plates** (slots 4 and 5, sub_0204DF10's table at 0x020BC260):
//   0  (0x0204DE8C) cleared; slot 4 at (-0x6A, 0x41), slot 5 at (0x100,
//      0x41), both size 100, slot 4 hidden; phase 1.
//   1  (0x0204DDC4) shown; slot 4's x up 10 a frame to 0x10, slot 5's
//      down to 0x86; there, "previous" greyed (its +4 = 3) when the
//      statement is the testimony's first (the context's message - 1
//      is globals +0x2C); phase 2, bit 0 (arrived).
//   2  (0x0204DC84) the greying kept up; while the statement has
//      halted, the two tap rectangles (sub_02036C18) are the touch
//      screen's next and previous (sub_02036844(2) and (1)) -- the
//      port's pad does that through game state 6; otherwise **request
//      0x47 (next) or 0x46 (previous)** is taken: the request cleared,
//      that plate pressed (+4 = 1), phase 4.
//   4  (0x0204DA50) the pressed plate shrinks four a frame to 0x5F,
//      grows eight a frame back to 100, its press cleared; then the
//      greying, phase 2. The other plate grows back to 100 meanwhile.
//   3  (0x0204DC04) leaving: slot 4's x down 8 to -0x6A, slot 5's up
//      to 0x100; there, phase 0 and bit 1 (gone).

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_state.h"
#include "aa_element.h"
#include "aa_render.h"
#include "aa_touch.h"
#include "aa_touch_inv.h"

#define XE_LAYOUT_ENTRY   0xF0u
#define XE_LAYOUT_PLATES  4u
#define XE_LAYOUT_ALT     0x15u   /* Y held on the DS */
#define XE_LAYOUT_TEXT    2u
#define XE_BUSY_ENTRY     4u
#define XE_BUSY_BACK      0x3Cu
#define XE_BUSY_PLATES    8u
#define XE_BUSY_ALT       10u
#define XE_ART_PLATES     10u
#define XE_PAL_A          0x02F51528u
#define XE_PAL_B          0x02F51548u
#define XE_PAL_DEST_A     0x100u
#define XE_PAL_DEST_B     0x120u
#define XE_PAL_LEN        0x20u
#define XE_PAL_SLOT       3u
#define XE_TITLE_SPEED    0x19u
#define XE_TITLE_HOLD     0xDDu
#define XE_TITLE_FULL     0x100u
#define XE_TITLE_EVERY    6u
#define XE_TITLE_COUNT    0x14u
#define XE_TITLE_SPREAD   0x18u
#define XE_TITLE_Y_TOP    0x32
#define XE_TITLE_Y_LOW    0x80
#define XE_GAME_CARD      3u      /* game state 6's sub-state */
#define XE_GAME_RISING    4u      /* and its b2 */
#define XE_GAME_MENU      10u
#define XE_REQ_MENU       0x22u
#define XE_REQ_PRESS      0x0Bu
#define XE_REQ_RECORD     0x18u
#define XE_REQ_PRESENT    0x0Cu
#define XE_REQ_NEXT       0x47u
#define XE_REQ_PREV       0x46u
#define XE_CODE_PRESS     0u
#define XE_CODE_RECORD    1u
#define XE_CODE_PRESENT   2u
#define XE_MENU_WORD_MODE 3u      /* 0x00050304: this record at mode 3, phase 5 */
#define XE_MENU_WORD_PHASE 5u
#define XE_BACK_MODE      2u      /* 0x0204 */
#define XE_RESET_MODE     1u      /* 0x00010002: state 02 at mode 1 */
#define PLATE_X_LEFT      0x10
#define PLATE_X_RIGHT     0x86
#define PLATE_Y           0x41
#define PLATE_X_OFF_LEFT  (-0x6A)
#define PLATE_X_OFF_RIGHT 0x100
#define PLATE_STEP_IN     10
#define PLATE_STEP_OUT    8
#define PLATE_SIZE        100
#define PLATE_SIZE_SMALL  0x5F
#define PLATE_SHRINK      4
#define PLATE_GROW        8
#define PLATE_GREY        3u
#define PLATE_PRESSED     1u

// -- the plates, slots 4 and 5 ---------------------------------------------

static void PlatesGrey(const AaCtx *ctx, const AaGlobals *g, AaTouchScreen *s)
{
	if ((unsigned) (ctx->message - 1) == g->testimony_first)
		s->plate[0].pressed = PLATE_GREY;
}

static void PlateGrow(AaTouchSlot *p)
{
	if (p->size + PLATE_GROW < PLATE_SIZE)
		p->size = (uint16_t) (p->size + PLATE_GROW);
	else
		p->size = PLATE_SIZE;
}

// sub_0204DF10(block, 4): the plates' own machine on slot 4's phase.
static void Plates(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s)
{
	AaTouchSlot *left = &s->plate[0], *right = &s->plate[1];
	AaTouchSlot *chosen;

	switch (s->panel_phase) {
	case 0:                                 /* 0x0204DE8C */
		memset(s->plate, 0, sizeof s->plate);   /* the 0x34 bytes of both */
		s->panel_bits = 0;
		s->panel_sub = 0;
		s->panel_angle = 0;
		left->x = PLATE_X_OFF_LEFT;
		left->y = PLATE_Y;
		left->size = PLATE_SIZE;
		right->x = PLATE_X_OFF_RIGHT;
		right->y = PLATE_Y;
		right->size = PLATE_SIZE;
		left->hidden = 1;              /* +5: hidden */
		s->panel_phase = 1;
		s->panel_sub = 0;
		break;
	case 1:                                 /* 0x0204DDC4 */
		left->hidden = 0;
		if (left->x < PLATE_X_LEFT)
			left->x = (int16_t) (left->x + PLATE_STEP_IN);
		else
			left->x = PLATE_X_LEFT;
		if (right->x > PLATE_X_RIGHT)
			right->x = (int16_t) (right->x - PLATE_STEP_IN);
		else
			right->x = PLATE_X_RIGHT;
		if (left->x != PLATE_X_LEFT || right->x != PLATE_X_RIGHT)
			break;
		PlatesGrey(ctx, g, s);
		s->panel_phase = 2;
		s->panel_sub = 0;
		s->panel_bits |= 1;
		break;
	case 2:                                 /* 0x0204DC84 */
		PlatesGrey(ctx, g, s);
		if (ctx->flags & AA_CF_HALTED)
			break;                  /* the touch screen's taps: none here */
		if (t->request == XE_REQ_NEXT) {
			t->request = 0;
			left->live = 1;         /* +2: which plate */
			s->panel_phase = 4;
			s->panel_sub = 0;
			right->pressed = PLATE_PRESSED;
		} else if (t->request == XE_REQ_PREV) {
			t->request = 0;
			left->live = 0;
			s->panel_phase = 4;
			s->panel_sub = 0;
			left->pressed = PLATE_PRESSED;
		}
		break;
	case 3:                                 /* 0x0204DC04 */
		if (left->x - PLATE_STEP_OUT > PLATE_X_OFF_LEFT)
			left->x = (int16_t) (left->x - PLATE_STEP_OUT);
		else
			left->x = PLATE_X_OFF_LEFT;
		if (right->x + PLATE_STEP_OUT < PLATE_X_OFF_RIGHT)
			right->x = (int16_t) (right->x + PLATE_STEP_OUT);
		else
			right->x = PLATE_X_OFF_RIGHT;
		if (left->x != PLATE_X_OFF_LEFT || right->x != PLATE_X_OFF_RIGHT)
			break;
		s->panel_phase = 0;
		s->panel_sub = 0;
		s->panel_bits |= 2;
		break;
	case 4:                                 /* 0x0204DA50 */
		chosen = left->live ? right : left;
		if (s->panel_sub == 0) {
			if ((int) chosen->size - PLATE_SHRINK < PLATE_SIZE_SMALL + 1) {
				chosen->size = PLATE_SIZE_SMALL;
				s->panel_sub++;
			} else {
				chosen->size = (uint16_t) (chosen->size - PLATE_SHRINK);
			}
		} else if (s->panel_sub == 1) {
			if (chosen->size + PLATE_GROW < PLATE_SIZE) {
				chosen->size = (uint16_t) (chosen->size + PLATE_GROW);
			} else {
				chosen->size = PLATE_SIZE;
				chosen->pressed = 0;
				s->panel_sub++;
			}
		} else if (s->panel_sub == 2) {
			if (ctx->flags & AA_CF_HALTED) {
				if ((unsigned) (ctx->message - 1) == g->testimony_first)
					left->pressed = PLATE_GREY;
				else
					left->pressed = 0;
				s->panel_phase = 2;
				s->panel_sub = 0;
			}
			/* else: the touch screen's taps; none here */
		}
		PlateGrow(left->live ? left : right);
		break;
	default:
		break;
	}
}

// -- the screen ---------------------------------------------------------------

static void Palettes(void)
{
	AaPort_Transfer(XE_PAL_A, XE_PAL_DEST_A, XE_PAL_LEN, XE_PAL_SLOT);
	AaPort_Transfer(XE_PAL_B, XE_PAL_DEST_B, XE_PAL_LEN, XE_PAL_SLOT);
}

// fill8(record + 0x1C, 0, 0x9C) (0x020521C0): all of it, as the record's
// detail does too -- the fields by name until 2026-10-26, some missed.
static void ClearRecord(AaTouchScreen *s)
{
	AaTouch_ScreenFill1C(s);
}

static void PlatesUp(AaTouch *t, AaTouchScreen *s)
{
	AaTouch_Layout(t, XE_LAYOUT_PLATES);
	t->busy_byte = XE_BUSY_PLATES;
	AaPort_TouchArt(XE_ART_PLATES);
	s->panel_phase = 0;
}

// The wait shared by mode 2's phase 2 and mode 3's phase 4: the plates
// arrived, the pieces too, the busy byte spent.
static int PlatesArrived(const AaTouch *t, const AaTouchScreen *s)
{
	return (s->panel_bits & 1) && AaPiece_Settled(&t->pieces) && t->busy_byte == 0;
}

static void Mode0(AaTouch *t, AaTouchScreen *s, unsigned d)
{
	if (t->phase[d] == 0) {
		AaTouch_Layout(t, XE_LAYOUT_ENTRY);
		t->busy_byte = XE_BUSY_ENTRY;
		ClearRecord(s);
		s->slot[0].hidden = 1;
		s->slot[0].x = -0x100;
		s->slot[0].y = 0x36;
		s->slot[1].x = 0;
		s->slot[1].y = 0x36;
		s->slot[2].hidden = 1;
		s->slot[2].x = 0x100;
		s->slot[2].y = 0x84;
		s->slot[3].x = 0;
		s->slot[3].y = 0x84;
		// sub_02042FE8 x4: the labels' art by name into the record's
		// art slots (0x020BC40C..; the second by case: section 0, 1-4,
		// 5-0xA, 0xB-0x10, 0x11 and up). Drawn by nothing on the Loopy.
		t->phase[d]++;
		return;
	}
	if (t->phase[d] != 1)
		return;
	t->mode[d]++;
	t->phase[d] = 0;
	t->state_b3[d] = 0;
}

static void Mode1(AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	AaTouchSlot *sl = s->slot;
	unsigned spread;

	switch (t->phase[d]) {
	case 0:
		break;
	case 1:
		AaFrame_Fade2Start(g, 4, 1, 1, 0xD);  /* sub_02017AA8: the second screen's fade */
		t->phase[d]++;
		return;
	case 2:
		if (g->fade2_kind != 0)         /* 0x020520B8: the second screen's fade done */
			return;
		AaPort_TouchVram(0);
		AaFrame_Fade2Start(g, 3, 1, 1, 0xD);  /* sub_02017AA8 */
		t->phase[d]++;
		return;
	case 3:
		if (g->fade2_kind != 0)         /* 0x02052100 */
			return;
		if (AaPiece_Settled(&t->pieces)) {
			t->mode[d] = 3;
			t->phase[d] = 0;
		}
		return;
	default:
		return;
	}
	if (g->sub_state != XE_GAME_CARD)
		return;
	switch (t->state_b3[d]) {
	case 0:
		sl[2].x = 0;
		sl[0].x = 0;
		t->state_b3[d]++;
		break;
	case 1:
		sl[1].hidden = 1;
		sl[3].hidden = 1;
		s->plate[0].hidden = 1;        /* +0x89 */
		s->plate[1].hidden = 1;        /* +0xA3 */
		sl[0].delay = 0;
		sl[1].size = 0;
		sl[0].byte18 = XE_TITLE_SPEED;
		t->state_b3[d]++;
		break;
	case 2:
		if (g->state_b2 == XE_GAME_RISING)
			t->phase[d] = 1;
		sl[0].delay = (uint8_t) (sl[0].delay + 4);
		sl[1].size = (uint16_t) (sl[1].size + sl[0].byte18);
		if (sl[1].byte18 == 0) {
			if (g->fade_kind == 0) {
				if (sl[1].size > XE_TITLE_HOLD - 1)
					sl[1].size = XE_TITLE_HOLD;
			} else {
				sl[1].byte18 = 1;
				sl[0].byte18 = 0;
			}
		} else {
			sl[0].byte18 = 0;
			if (++sl[2].byte18 % XE_TITLE_EVERY == 0) {
				sl[2].byte18 = 0;
				sl[0].byte18 = 1;
			}
		}
		if (sl[0].delay > XE_TITLE_SPREAD - 1)
			sl[0].delay = XE_TITLE_SPREAD;
		if (sl[1].size > XE_TITLE_FULL - 1) {
			sl[1].size = XE_TITLE_FULL;
			if (++sl[3].byte18 > XE_TITLE_COUNT - 1)
				t->state_b3[d]++;
		}
		spread = sl[0].delay;
		sl[0].y = (int16_t) (XE_TITLE_Y_TOP - (int) spread);
		sl[2].y = (int16_t) (XE_TITLE_Y_LOW - (int) spread);
		sl[1].y = (int16_t) (sl[0].y + (int) spread * 2 + 4);
		sl[3].y = (int16_t) (sl[2].y + (int) spread * 2 + 4);
		break;
	case 3:
		if (g->state_b2 == XE_GAME_RISING)
			t->phase[d] = 1;
		break;
	default:
		break;
	}
	// sub_0203F4A0 x8: the pieces "eff00a" (four), "eff00b" (two, at y
	// + 4 while the spread is up), "eff000" and "eff001" (at
	// level - 0x100 and 0x100 - level). Drawn by nothing on the Loopy.
}

static void Mode2(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	switch (t->phase[d]) {
	case 0:
		AaTouch_Layout(t, XE_LAYOUT_ENTRY);
		t->busy_byte = XE_BUSY_BACK;
		ClearRecord(s);
		s->slot[0].hidden = 1;
		s->slot[0].x = -0xA0;
		s->slot[0].y = 0x18;
		s->slot[1].x = 0x120;
		s->slot[1].y = 0x18;
		s->slot[2].x = -0x80;
		s->slot[2].y = 0x9E;
		s->slot[3].x = 0x100;
		s->slot[3].y = 0x9E;
		Palettes();
		t->phase[d]++;
		break;
	case 1:
		if (!AaPiece_Cleared(&t->pieces))
			return;
		PlatesUp(t, s);
		t->phase[d]++;
		break;
	case 2:
		Plates(ctx, g, t, s);
		if (!PlatesArrived(t, s))
			return;
		t->busy_word = 0;
		t->request = 0;
		AaInv_FreeElements(g, s);
		t->mode[d] = 4;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

static void Mode3(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s,
                  unsigned d, const AaPad *pad)
{
	switch (t->phase[d]) {
	case 0:
		s->panel_phase = 0;
		AaInv_PanelStep(s);
		Palettes();
		t->phase[d]++;
		break;
	case 1:
		AaInv_PanelStep(s);
		if (!(s->panel_bits & 1))
			return;
		t->busy_word = 0;
		t->request = 0;
		t->phase[d]++;
		break;
	case 2:
		AaInv_PanelStep(s);
		if (g->state == XE_GAME_MENU) {
			if (t->request != XE_REQ_MENU)
				return;
			AaInv_FreeElements(g, s);
			t->busy_word = 3;
			t->mode[d] = XE_MENU_WORD_MODE;
			t->phase[d] = XE_MENU_WORD_PHASE;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_MENU);
			return;
		}
		// 0x02051820: [+0xEA7] == 1 (sub_02036F98), the byte the wait
		// opcode sets when it advances under fast-forward, sends the
		// panel out as the halt does: B held through a testimony read
		// before brings the plates up at its first skipped wait.
		if (!t->skipped && !(ctx->flags & AA_CF_HALTED)) {
			if (!(pad->pressed & AA_KEY_A))
				return;
			if (ctx->flags & (AA_CF_SKIPPING | AA_CF_IN_WAIT))
				return;
		}
		t->busy_word = 3;
		s->panel_phase = 3;
		t->phase[d]++;
		break;
	case 3:
		AaInv_PanelStep(s);
		if (!(s->panel_bits & 2) || !AaPiece_Cleared(&t->pieces))
			return;
		PlatesUp(t, s);
		t->phase[d]++;
		break;
	case 4:
		Plates(ctx, g, t, s);
		if (!PlatesArrived(t, s))
			return;
		t->busy_word = 0;
		if (t->request != XE_REQ_PRESS)
			t->request = 0;
		AaInv_FreeElements(g, s);
		t->mode[d] = 4;
		t->phase[d] = 0;
		break;
	case 5:
		if (g->fade2_kind != 0)         /* 0x020519DC: the second screen's fade done */
			break;
		s->panel_phase = 0;
		AaInv_PanelStep(s);
		t->request = 0;
		t->busy_word = 0;
		Palettes();
		t->busy_byte = XE_BUSY_ENTRY;
		t->phase[d] = 1;
		break;
	default:
		break;
	}
}

static void Mode4(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s,
                  unsigned d, const AaPad *pad)
{
	Plates(ctx, g, t, s);
	if (t->phase[d] == 1) {
		if (AaPiece_Settled(&t->pieces) && t->busy_byte == 0) {
			t->busy_word = 0;
			t->phase[d]--;
		}
		return;
	}
	if (t->phase[d] != 0)
		return;
	if (t->request != 0) {
		AaInv_FreeElements(g, s);
		t->busy_word = 3;
		switch (t->request) {
		case XE_REQ_PRESS:
			s->byteb8 = XE_CODE_PRESS;
			t->mode[d] = 5;
			t->phase[d] = 0;
			break;
		case XE_REQ_RECORD:
			s->byteb8 = XE_CODE_RECORD;
			t->mode[d] = 5;
			t->phase[d] = 0;
			break;
		case XE_REQ_PRESENT:
			s->byteb8 = XE_CODE_PRESENT;
			t->mode[d] = 5;
			t->phase[d] = 0;
			break;
		case XE_REQ_MENU:
			t->mode[d] = XE_BACK_MODE;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_MENU);
			break;
		default:
			break;          /* left for whoever answers it, busy meanwhile */
		}
		return;
	}
	if (!(ctx->flags & AA_CF_HALTED)) {
		t->busy_byte = XE_BUSY_PLATES;
		AaTouch_Layout(t, XE_LAYOUT_PLATES);
		t->busy_word = 3;
		t->phase[d]++;
		return;
	}
	// Y held (DS 0x800) with [+0xE72] bit 0 clear: busy 10, layout
	// 0x15; released with bit 3 set: layout 4 again. The Loopy's pad
	// has no Y, so the plates stay as they are.
	(void) pad;
}

static void Mode5(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	switch (t->phase[d]) {
	case 0:
		AaTouch_Layout(t, XE_LAYOUT_ENTRY);
		s->panel_phase = 3;
		t->phase[d]++;
		break;
	case 1:
		Plates(ctx, g, t, s);
		if ((s->panel_bits & 2) && AaPiece_Cleared(&t->pieces))
			t->phase[d]++;
		break;
	case 2:
		if (s->byteb8 == XE_CODE_RECORD) {
			t->mode[d] = XE_BACK_MODE;
			t->phase[d] = 0;
			t->state_b3[d] = 0;
			AaTouch_Push(t, AA_TS_RECORD);
		} else if (s->byteb8 == XE_CODE_PRESENT) {
			t->depth = 0;
			t->state[0] = AA_TS_TEXT;
			t->mode[0] = XE_RESET_MODE;
			t->phase[0] = 0;
			t->state_b3[0] = 0;
			AaTouch_Layout(t, XE_LAYOUT_TEXT);
			t->busy_byte = XE_BUSY_BACK;
		} else {
			AaTouch_Pop(t);
		}
		break;
	default:
		break;
	}
}

void AaTouch_State04(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	AaTouchScreen *s = AaTouch_Screen(t);

	switch (t->mode[d]) {
	case 0: Mode0(t, s, d); break;
	case 1: Mode1(g, t, s, d); break;
	case 2: Mode2(ctx, g, t, s, d); break;
	case 3: Mode3(ctx, g, t, s, d, pad); break;
	case 4: Mode4(ctx, g, t, s, d, pad); break;
	case 5: Mode5(ctx, g, t, s, d); break;
	case 6: case 7: break;          /* bx lr */
	default:
		// 8-15 (0x02050448..): the portrait modes state 02 shares,
		// reached by nothing that pushes this screen in cases 1-4.
		g->state_trap = 1;
		break;
	}
}
