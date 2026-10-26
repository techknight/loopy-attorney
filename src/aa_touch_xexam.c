// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **Touch state 0E: the trial's evidence examine** (0x02050510, the
// 8-entry table at 0x020BC2EC -- the same routines state 04's table has
// as its 8-15). Opcode 3E leaves a row number in the interface block's
// byte 9, opcode 3F asks for request 0x1D, the text screen pushes this,
// and the player moves a cursor over the scene's picture and checks a
// spot (X, request 0x1E): mode 5 tests the cursor's 16 x 16 box against
// the row's two quadrilaterals (tools/aa_xexam_gen.py) and runs the
// message the spot earns, then pops. On the DS the top screen shows the
// desaturated bench (picture 0x70) with the examined picture sliding
// up over it and a cursor sprite (ID 0x1F), and the touch screen the
// picture with its own cursor; the Loopy has one screen, and the view
// is the examined picture with the cursor (DIFFERENCES.md). The
// machine below is the original's; what it draws is noted where it is
// set and drawn by the platform or by nothing.
//
//   0  (0x02050448) the cursor's palettes (0x02F513A8 to 0x120, 0x80
//      bytes; 0x02F51588 to 0xE0, 0x20; slot 3); slot 0 cleared, hidden,
//      at (0x80, 0x60); the examine block reset (sub_0205359C); the
//      window down; the text box's tilemap rows cleared; mode 1.
//   1  (0x0204FFE4) phase 0: the picture to show is the scene's
//      (+0xE98), the second screen fades out (2, 1, 2, 9); phase 1: the
//      art set 0xD, layout 0xE, busy 0x36 (a wide or tall picture, its
//      flags & 3) or 0x38, preset 0xC, layer 2 on at (0, 0), the second
//      screen's layers and palettes set up by the picture's bit 31, the
//      touch screen's picture map built and uploaded, picture 0x70
//      loaded and shown; phase 2: the display's bits (+0xA4: 0x800 off,
//      0x400 off, 0x200 on), the examined picture loaded, pasted
//      (sub_0205D77C) and shown, the second screen fades in (1, 1, 0,
//      9), the sprites' y offset (context +0x6E) + 8; phase 3: +8 more
//      each frame while layer 2's y goes down by 8 (nine bits) until it
//      is 0x13F or under -- the picture slides up over 24 frames --
//      then layer 2 off, +0xA4 0x200 off and 0x800 on, y 0x13F, the
//      window shown, the offset - 8, the name tag away and back, the
//      banner's phase 0; mode 2.
//   2  (0x0204FE08) phase 0: the answer banner's entrance run
//      (sub_020373DC with object 0x44) until it says done, the pieces
//      arrived and the busy byte spent: slot 0 shown, the eased cursor
//      (ui +0, +2) at (0, 0x18); phase 1: it eases a third of the way
//      each frame to (0x80, 0x60), snapping within 8 and 6; phase 2:
//      the busy word and request cleared, the elements freed, mode 3.
//   3  (0x0204FA30) **the cursor.** Held Left/Right/Up/Down move slot
//      0's point three a frame (the pen, when down, puts it where the
//      pen is: none here), then the clamps: y at least 0x10, or 0x20
//      between x 0x51 and 0xAF; y at most 0xA9, or 0xA2 between 0x61 and
//      0x9F while the pan arrows are up; with y under 0x20, x past 0x58
//      is pushed to 0xB1; x at least 8; with y under 0x20 and x under
//      0xA8, x at most 0x50; else x at most 0xF9. The eased cursor
//      closes a quarter of the gap a frame, snapping within 5. With no
//      request, L on a wide or tall picture (flags & 3) starts the pan
//      (mode 7); a request frees the elements and sets busy 3: 0x1E
//      goes to mode 4, 0x22 pushes the menu over this record at mode 6.
//   4  (0x0204F610) **the check.** Phase 0: slot 0 hidden, a count of
//      10, the box (0, 0)-(0x100, 0xC0) given per-frame steps toward
//      the cursor (a tenth of the way), "Take That!" (object 4) with
//      effect 0x37, the window down, the text rows cleared, the banner
//      sent down (phase 10); phase 1: the box closes for ten frames,
//      then sits at the cursor +/- 8, a flash from white on the second
//      screen (3, 1, 8, 0x1F), a count of 0x29; phase 2: the count runs
//      out; mode 5. The four corner sprites are drawn by nothing here.
//   5  (0x0204EF00) **the answer.** Phase 0: layer 2 on, +0xA4 0x200 on
//      and 0x800 off, the offset - 16, the cursor sprite (ID 0x1F) made
//      and put at the cursor - 0x10; the fifth case's picture 0x77 with
//      a scroll goes to phase 3 (the floor plan 0xF1), else phase 1:
//      layer 2's y up by 8 a frame (the picture slides back down), the
//      offset - 8, until the second screen's copy passes 0xBF; the
//      offset 0; phase 2: the display presets and bits back, VRAM modes,
//      +0x698 = 1, the scene's picture (or 0xF1) loaded and shown, then
//      **the box (scroll + cursor - 8, 16 x 16, clamped at 0; x + 0x78
//      for 0xF1) against the row's quads**: the first's message, the
//      second's, or the miss's, through the go-to; the script on; the
//      cursor sprite put back; the second screen fades in; **the stack
//      popped**.
//   6  (0x0204EE68) back from the menu: layout 0xE, busy 4; cleared,
//      art 0xD, mode 3.
//   7  (0x0204EC78) **the pan**: phase 0: the scroll's speed 6 from x 0,
//      -6 from 0x80 or 0x100, scrolling on, busy 3; phase 1: the
//      scene's frame (sub_0201F110) until x rests -- 0 or 0x100 on a
//      512-wide picture (flags & 1), 0 or 0x80 otherwise -- then piece
//      8 wanted and 10 not at x 0, the other way at the far rest; mode
//      3, busy 0.

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_state.h"
#include "aa_anim.h"
#include "aa_element.h"
#include "aa_render.h"
#include "aa_sound.h"
#include "aa_spot.h"
#include "aa_touch.h"
#include "aa_touch_inv.h"
#include "aa_gen/aa_picture_gen.h"
#include "aa_gen/aa_xexam_gen.h"

#define XX_PAL_A         0x02F513A8u
#define XX_PAL_B         0x02F51588u
#define XX_LAYOUT        0x0Eu
#define XX_LAYOUT_LEAVE  0xF0u
#define XX_ART           0x0Du
#define XX_PRESET        0x0Cu
#define XX_BUSY_WIDE     0x36u
#define XX_BUSY_PLAIN    0x38u
#define XX_BUSY_MENU     4u
#define XX_BENCH         0x70u
#define XX_FLOOR_PLAN    0xF1u
#define XX_FLOOR_SCENE   0x77u
#define XX_LAYER_END     0x13F
#define XX_SLIDE_STEP    8
#define XX_TEXT_Y        0x86u          // the text's y in English, left put (Banner)
#define XX_LAYER_MASK    0x1FF
#define XX_START_X       0x80
#define XX_START_Y       0x60
#define XX_EASE_X        0
#define XX_EASE_Y        0x18
#define XX_STEP          3
#define XX_OBJECT_BANNER 0x44u
#define XX_OBJECT_ARROWS 0x46u
#define XX_OBJECT_TAKE   0x04u
#define XX_EFFECT_TAKE   0x37u
#define XX_CLOSE_FRAMES  10
#define XX_FLASH_FRAMES  0x29
#define XX_BANNER_DOWN   10u
#define XX_CURSOR_SPRITE 0x1Fu
#define XX_REQ_CHECK     0x1Eu
#define XX_REQ_MENU      0x22u
#define XX_MENU_MODE     6u
#define XX_PIECE_LEFT    8u
#define XX_PIECE_RIGHT   10u
#define XX_PAN_SPEED     6
#define XX_KEY_PAN       AA_KEY_L

static uint32_t PictureFlags(unsigned picture)
{
	return picture < AA_PICTURES ? aa_picture_flags[picture] : 0u;
}

// sub_020373DC(block, object): the answer banner's entrance, and its
// leave from phase 10. Answers 1 the frame the banner is up. The text
// box follows it (its y 0x86 - count for English, placed by
// sub_020243F0); the banner's objects are drawn by the object pass.
//
// **The port makes neither object** (DIFFERENCES.md, "The evidence
// examine is in the view"): 0x44 is "Select area via Touch Screen" and
// 0x46 its two arrows bobbing toward the touch screen, which on one
// screen point at nothing (the user, perf21: "an erroneous prompt
// pointing nowhere"). The count runs as the DS's, so the timing is
// kept; the box stays where it is rather than rising over a gap.
#define XX_TOUCH_PROMPT 0

static int Banner(AaCtx *ctx, AaGlobals *g, unsigned object)
{
	AaObject *obj;
	int up = 0;

	if (g->touch->banner_phase < 11) {
		if (g->touch->banner_phase < 10) {
			if (g->touch->banner_phase == 0) {
				if (XX_TOUCH_PROMPT)
					AaAnim_Object(g, object, 0);
				g->touch->banner_count = 0;
				g->touch->banner_phase++;
			} else if (g->touch->banner_phase == 1 || g->touch->banner_phase == 2) {
				if (g->touch->banner_count > 0x17) {
					g->touch->banner_count = 0x18;
					if (XX_TOUCH_PROMPT && g->touch->banner_phase == 1)
						AaAnim_Object(g, XX_OBJECT_ARROWS, 0);
					g->touch->banner_phase++;
					up = 1;
				} else {
					g->touch->banner_count++;
				}
			}
		} else {
			g->touch->banner_count = 0;
			if ((obj = AaAnim_Find(g, object)) != 0)
				AaAnim_Remove(obj);
			if ((obj = AaAnim_Find(g, XX_OBJECT_ARROWS)) != 0)
				AaAnim_Remove(obj);
		}
	} else if (g->touch->banner_phase == 0x14) {
		g->touch->banner_count = 0;
	}
	if ((obj = AaAnim_Find(g, XX_OBJECT_ARROWS)) != 0 && g->touch->banner_phase != 0x14)
		obj->y = (int16_t) (0x78 - g->touch->banner_count);
	if ((obj = AaAnim_Find(g, object)) != 0)
		obj->y = (int16_t) (0x78 - g->touch->banner_count);
	g->display->text_scroll_y = XX_TOUCH_PROMPT ? (uint16_t) g->touch->banner_count : 0u;
	// The DS also raises the text's own y, to 0x86 - count (English;
	// 0x94 otherwise): its text is sprites over the box's BG layer. The
	// port's text canvas already takes the layer's offset, so it stays at
	// 0x86 -- as the choice's banner does (src/aa_fx.c, BANNER_RISE) --
	// or the prompt rose twice as far as its box, over the name tag.
	ctx->text_y = XX_TEXT_Y;
	AaPort_TextPlace((unsigned) ctx->margin, ctx->text_y);
	return up;
}

static void ShowPicture(AaGlobals *g, unsigned picture)
{
	(void) g;
	AaPort_PictureNow(picture);
	AaScene_PictureShow(g, picture);
}

// sub_020290EC(0x1F, 1), then the sprite put at the spot checked less
// 0x10 (0x0204EF8C, and 0x0204F31C after the go-to): the mark is **made** here when
// it is not up -- after the go-to, which frees the script's sprites,
// always. The port only moved one that was there, and opcode 39 never
// made it (2026-10-26), so no mark showed.
static void CursorSprite(AaCtx *ctx, AaGlobals *g)
{
	AaSprite *sp = AaVm_SpriteShow(ctx, g, XX_CURSOR_SPRITE);

	if (!sp)
		return;
	sp->attr1 = (uint16_t) ((sp->attr1 & 0xFE00u) | ((unsigned) (g->ex_x - 0x10) & 0x1FFu));
	sp->attr0 = (uint16_t) ((sp->attr0 & 0xFF00u) | ((unsigned) (g->ex_y - 0x10) & 0xFFu));
	AaPort_ScriptSprite(sp->oam, sp->attr0, sp->attr1, sp->attr2);
}

static int Wide(const AaTouch *t)
{
	return (t->pieces.flags[XX_PIECE_LEFT] & 1) || (t->pieces.flags[XX_PIECE_RIGHT] & 1);
}

static void Mode0(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	(void) g;
	AaPort_Transfer(XX_PAL_A, 0x120, 0x80, 3);
	AaPort_Transfer(XX_PAL_B, 0xE0, 0x20, 3);
	memset(&s->slot[0], 0, sizeof s->slot[0]);
	s->flag21 = 1;
	s->cursor_x = XX_START_X;
	s->cursor_y = XX_START_Y;
	t->ex.held = 0;                 /* sub_0205359C */
	t->ex.dragging = 0;
	t->ex.x = 0x200;
	t->ex.y = 0x200;
	t->ex.dx = 0;
	t->ex.dy = 0;
	// The DS hides the line (and clears the box below) while the bench
	// slides away and the picture slides up, until mode 1's end. The
	// port shows neither slide (XX_TOUCH_PROMPT), so the prompt only
	// blinked out for those frames and came back (the user, perf24):
	// it stays.
	if (XX_TOUCH_PROMPT)
		ctx->window_shown = 0;
	/* the text box's tilemap rows (0x020D1C54 + 0x380, 0x140 words) cleared */
	t->mode[d] = 1;
	t->phase[d] = 0;
}

static void Mode1(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	AaDisplay *disp = g->display;
	uint32_t flags;

	(void) s;
	switch (t->phase[d]) {
	case 0:
		t->picture = g->scene->picture;
		AaFrame_Fade2Start(g, 2, 1, 2, 9);  /* sub_02017AA8: the second screen's fade out */
		t->phase[d]++;
		break;
	case 1:
		if (g->fade2_kind != 0)         /* 0x02050050: the second screen's fade done */
			break;
		t->byte_698 = 0;
		AaPort_TouchArt(XX_ART);
		AaTouch_Layout(t, XX_LAYOUT);
		AaInv_LayoutPans(g, XX_LAYOUT);
		flags = PictureFlags(t->picture);
		t->busy_byte = (flags & 3u) ? XX_BUSY_WIDE : XX_BUSY_PLAIN;
		AaPort_DisplayPreset(XX_PRESET);
		disp->flags |= AA_DF_LAYER_2;
		disp->layer2_x = 0;
		disp->layer2_y = 0;
		/* the second screen's layers, palettes and picture map: not ported */
		// The desaturated bench is the DS top screen's ground under the
		// picture sliding up; the port's one view keeps the examined
		// picture, and showing the bench put a frame of a grey Phoenix
		// between the prompt and the plan (the user, perf21).
		if (XX_TOUCH_PROMPT)
			ShowPicture(g, XX_BENCH);
		t->phase[d]++;
		break;
	case 2:
		/* display +0xA4: 0x800 off, 0x400 off, 0x200 on (the second screen's) */
		t->byte_698 = 0;
		AaPort_PictureNow(t->picture);
		AaInvest_RoomDetail(g, t->picture);       /* sub_0205D77C(picture, 0) */
		AaScene_PictureShow(g, t->picture);
		AaFrame_Fade2Start(g, 1, 1, 0, 9);  /* sub_02017AA8 */
		ctx->sprite_dy = (int16_t) (ctx->sprite_dy + XX_SLIDE_STEP);
		t->phase[d]++;
		break;
	case 3:
		ctx->sprite_dy = (int16_t) (ctx->sprite_dy + XX_SLIDE_STEP);
		disp->layer2_y = (uint16_t) ((disp->layer2_y - XX_SLIDE_STEP) & XX_LAYER_MASK);
		if ((int16_t) disp->layer2_y > XX_LAYER_END)
			return;
		disp->flags &= ~AA_DF_LAYER_2;
		disp->layer2_y = XX_LAYER_END;
		t->mode[d] = 2;
		t->phase[d] = 0;
		ctx->window_shown = 1;
		ctx->sprite_dy = (int16_t) (ctx->sprite_dy - XX_SLIDE_STEP);
		AaPort_NameTag(0, 0);                   /* sub_0201AB50 */
		AaPort_NameTag(ctx->speaker, g->tag_side);      /* sub_0201ABB0 */
		g->touch->banner_phase = 0;
		break;
	default:
		break;
	}
}

static void Mode2(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	int dx, dy;

	switch (t->phase[d]) {
	case 0:
		if (!Banner(ctx, g, XX_OBJECT_BANNER))
			return;
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			return;
		s->flag21 = 0;
		g->ex_x = XX_EASE_X;
		g->ex_y = XX_EASE_Y;
		t->phase[d]++;
		break;
	case 1:
		dx = XX_START_X - g->ex_x;
		dy = XX_START_Y - g->ex_y;
		g->ex_x = (int16_t) (g->ex_x + dx / 3);
		g->ex_y = (int16_t) (g->ex_y + dy / 3);
		if (g->ex_x - XX_START_X > -8 && g->ex_x - XX_START_X < 8)
			g->ex_x = XX_START_X;
		if (g->ex_y - XX_START_Y > -6 && g->ex_y - XX_START_Y < 6)
			g->ex_y = XX_START_Y;
		if (g->ex_x == XX_START_X && g->ex_y == XX_START_Y)
			t->phase[d]++;
		break;
	case 2:
		t->busy_word = 0;
		t->request = 0;
		AaInv_FreeElements(g, s);
		t->mode[d] = 3;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

static int16_t Ease(int16_t at, int16_t to)
{
	int d = to - at;

	if (d > -5 && d < 5)
		return to;
	return (int16_t) (at + d / 4);
}

static void Mode3(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s,
                  unsigned d, const AaPad *pad)
{
	int wide = Wide(t);
	int x, y;

	(void) ctx;
	/* the pen on the picture puts the point under it: none here */
	if (pad->held & AA_KEY_LEFT)
		s->cursor_x = (int16_t) (s->cursor_x - XX_STEP);
	if (pad->held & AA_KEY_RIGHT)
		s->cursor_x = (int16_t) (s->cursor_x + XX_STEP);
	if (pad->held & AA_KEY_UP)
		s->cursor_y = (int16_t) (s->cursor_y - XX_STEP);
	if (pad->held & AA_KEY_DOWN)
		s->cursor_y = (int16_t) (s->cursor_y + XX_STEP);
	x = s->cursor_x;
	y = s->cursor_y;
	if (x < 0x51 || x > 0xAF) {
		if (y < 0x10)
			y = 0x10;
	} else if (y < 0x20) {
		y = 0x20;
	}
	if (wide) {
		if (x < 0x61 || x > 0x9F) {
			if (y > 0xA9)
				y = 0xA9;
		} else if (y > 0xA2) {
			y = 0xA2;
		}
	} else if (y > 0xA9) {
		y = 0xA9;
	}
	if (y < 0x20 && x > 0x58) {
		if (x < 0xB1)
			x = 0xB1;
	} else if (x < 8) {
		x = 8;
	}
	if (y < 0x20 && x < 0xA8) {
		if (x > 0x50)
			x = 0x50;
	} else if (x > 0xF9) {
		x = 0xF9;
	}
	s->cursor_x = (int16_t) x;
	s->cursor_y = (int16_t) y;
	g->ex_x = Ease(g->ex_x, s->cursor_x);
	g->ex_y = Ease(g->ex_y, s->cursor_y);
	if (t->request == 0) {
		if ((pad->pressed & XX_KEY_PAN) && (PictureFlags(g->scene->picture) & 3u)) {
			t->mode[d] = 7;
			t->phase[d] = 0;
		}
		return;
	}
	AaInv_FreeElements(g, s);
	t->busy_word = 3;
	if (t->request == XX_REQ_CHECK) {
		t->mode[d] = 4;
		t->phase[d] = 0;
	} else if (t->request == XX_REQ_MENU) {
		t->mode[d] = XX_MENU_MODE;
		t->phase[d] = 0;
		t->state_b3[d] = 0;
		AaTouch_Push(t, AA_TS_MENU);
	}
}

static void Mode4(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	switch (t->phase[d]) {
	case 0:
		s->flag21 = 1;
		s->byte1f = XX_CLOSE_FRAMES;
		s->slot[1].x = (int16_t) (g->ex_x / 10);
		s->slot[1].y = (int16_t) (g->ex_y / 10);
		s->slot[2].x = (int16_t) ((g->ex_x - 0x100) / 10);
		s->slot[2].y = (int16_t) ((g->ex_y - 0xC0) / 10);
		s->slot[3].x = 0;
		s->slot[3].y = 0;
		s->word8c = 0x100;
		s->word8e = 0xC0;
		AaAnim_Object(g, XX_OBJECT_TAKE, 0);
		AaSound_Effect(XX_EFFECT_TAKE);
		ctx->window_shown = 0;
		/* the text box's tilemap rows cleared */
		g->touch->banner_phase = XX_BANNER_DOWN;
		Banner(ctx, g, XX_OBJECT_BANNER);
		t->phase[d]++;
		break;
	case 1:
		if (s->byte1f == 0) {
			s->slot[3].x = (int16_t) (g->ex_x - 8);
			s->slot[3].y = (int16_t) (g->ex_y - 8);
			s->word8c = (int16_t) (g->ex_x + 8);
			s->word8e = (int16_t) (g->ex_y + 8);
			AaFrame_Fade2Start(g, 3, 1, 8, 0x1F);  /* sub_02017AA8: the second screen's flash */
			s->byte1f = XX_FLASH_FRAMES;
			t->phase[d]++;
		} else {
			s->slot[3].x = (int16_t) (s->slot[3].x + s->slot[1].x);
			s->slot[3].y = (int16_t) (s->slot[3].y + s->slot[1].y);
			s->word8c = (int16_t) (s->word8c + s->slot[2].x);
			s->word8e = (int16_t) (s->word8e + s->slot[2].y);
			s->byte1f--;
		}
		/* the closing box drawn (sub_0204312C): by nothing here */
		break;
	case 2:
		if (s->byte1f == 0) {
			t->mode[d] = 5;
			t->phase[d] = 0;
		} else {
			s->byte1f--;
		}
		/* the four corner sprites (sub_02043970): by nothing here */
		break;
	default:
		break;
	}
}

static void Answer(AaCtx *ctx, AaGlobals *g)
{
	const AaXexamRow *row;
	AaSpot quad;
	AaScene *scene = g->scene;
	int x, y, w = 0x10, h = 0x10, i;
	unsigned message;

	x = scene->scroll_x + g->ex_x - 8;
	if (scene->picture == XX_FLOOR_SCENE)
		x = scene->scroll_x + g->ex_x + 0x78;
	y = scene->scroll_y + g->ex_y - 8;
	if (x < 0) {
		w = 8 - x;
		x = 0;
	}
	if (y < 0) {
		h = 8 - y;
		y = 0;
	}
	row = &aa_xexam_rows[g->ui_byte9 < AA_XEXAM_ROWS ? g->ui_byte9 : 0];
	memset(&quad, 0, sizeof quad);
	for (i = 0; i < 4; ++i) {
		quad.x[i] = row->ax[i];
		quad.y[i] = row->ay[i];
	}
	if (AaSpot_BoxIn(&quad, x, y, w, h)) {
		message = row->hit_a;
	} else {
		for (i = 0; i < 4; ++i) {
			quad.x[i] = row->bx[i];
			quad.y[i] = row->by[i];
		}
		message = AaSpot_BoxIn(&quad, x, y, w, h) ? row->hit_b : row->miss;
	}
	AaVm_GoTo(ctx, g, message);
}

static void Mode5(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s, unsigned d)
{
	AaDisplay *disp = g->display;

	switch (t->phase[d]) {
	case 0:
		disp->flags |= AA_DF_LAYER_2;
		/* +0xA4: 0x200 on, 0x800 off */
		ctx->sprite_dy = (int16_t) (ctx->sprite_dy - 2 * XX_SLIDE_STEP);
		/* sub_020290EC(0x1F, 1): the cursor sprite shown (opcode 39's worker) */
		CursorSprite(ctx, g);
		if (g->scene->picture == XX_FLOOR_SCENE && g->scene->scroll_x != 0) {
			ShowPicture(g, XX_FLOOR_PLAN);
			/* the touch screen's map of it built and uploaded */
			t->phase[d] = 3;
		} else {
			t->phase[d]++;
		}
		break;
	case 1:
		s->word8e = (int16_t) (s->word8e - XX_SLIDE_STEP);
		ctx->sprite_dy = (int16_t) (ctx->sprite_dy - XX_SLIDE_STEP);
		disp->layer2_y = (uint16_t) ((disp->layer2_y + XX_SLIDE_STEP) & XX_LAYER_MASK);
		/* the second screen's copy (+0x62) climbs the same way and ends
		   this phase past 0xBF: 24 frames from 0, as the way in */
		s->word78++;
		if (s->word78 >= 24) {
			s->word78 = 0;
			ctx->sprite_dy = 0;
			t->phase[d]++;
		}
		break;
	case 2:
		AaPort_DisplayPreset(1);        /* sub_020186B4 */
		disp->flags &= ~AA_DF_LAYER_2;
		/* +0xA4: 0x200 off, 0x800 on; +0x9C/+0x9E 0x946 / 0x1F04 */
		disp->layer2_y = 0;
		AaPort_TouchVram(0);
		AaPort_TouchVram(0x0D);
		t->byte_698 = 1;
		if (g->scene->picture == XX_FLOOR_PLAN) {
			ShowPicture(g, XX_FLOOR_PLAN);
		} else {
			AaPort_PictureNow(t->picture);
			AaInvest_RoomDetail(g, t->picture);
			AaScene_PictureShow(g, t->picture);
		}
		Answer(ctx, g);
		g->script_on = 1;
		CursorSprite(ctx, g);
		AaFrame_Fade2Start(g, 1, 1, 1, 8);  /* sub_02017AA8: the second screen fades in */
		AaTouch_Pop(t);
		break;
	case 3:
		/* display +6: the BG control word 0x460B */
		ShowPicture(g, XX_FLOOR_PLAN);
		/* sub_0201B41C(0xFF, 0x60, 0x11): a palette */
		t->phase[d]++;
		break;
	case 4:
		/* display +6: 0x4617 */
		ShowPicture(g, XX_BENCH);
		t->phase[d] = 1;
		break;
	default:
		break;
	}
}

static void Mode6(AaGlobals *g, AaTouch *t, unsigned d)
{
	if (t->phase[d] == 0) {
		AaTouch_Layout(t, XX_LAYOUT);
		AaInv_LayoutPans(g, XX_LAYOUT);
		t->busy_byte = XX_BUSY_MENU;
		t->phase[d]++;
	} else if (t->phase[d] == 1 && AaPiece_Cleared(&t->pieces)) {
		AaPort_TouchArt(XX_ART);
		t->mode[d] = 3;
		t->phase[d] = 0;
	}
}

static void Mode7(AaGlobals *g, AaTouch *t, unsigned d)
{
	AaScene *scene = g->scene;
	int x = scene->scroll_x, far;

	if (t->phase[d] == 0) {
		scene->scrolling = 1;
		if (x == 0)
			scene->scroll_dx = XX_PAN_SPEED;
		else if (x == 0x80 || x == 0x100)
			scene->scroll_dx = -XX_PAN_SPEED;
		t->busy_word = 3;
		t->phase[d]++;
		return;
	}
	if (t->phase[d] != 1)
		return;
	AaFrame_Scroll(g);                      /* sub_0201F110 */
	far = (PictureFlags(scene->picture) & 1u) ? 0x100 : 0x80;
	x = scene->scroll_x;
	if (x != 0 && x != far)
		return;
	AaPiece_Bits(&t->pieces, XX_PIECE_LEFT, 1, x == 0);
	AaPiece_Bits(&t->pieces, XX_PIECE_RIGHT, 1, x != 0);
	t->mode[d] = 3;
	t->phase[d] = 0;
	t->busy_word = 0;
}

void AaTouch_State0E(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	AaTouchScreen *s = AaTouch_Screen(t);

	switch (t->mode[d]) {
	case 0: Mode0(ctx, g, t, s, d); break;
	case 1: Mode1(ctx, g, t, s, d); break;
	case 2: Mode2(ctx, g, t, s, d); break;
	case 3: Mode3(ctx, g, t, s, d, pad); break;
	case 4: Mode4(ctx, g, t, s, d); break;
	case 5: Mode5(ctx, g, t, s, d); break;
	case 6: Mode6(g, t, d); break;
	case 7: Mode7(g, t, d); break;
	default:
		g->state_trap = 1;
		break;
	}
	// The touch screen's cursor (sub_020432FC) is drawn while slot 0 is
	// shown (flag21 clear): the Loopy's is the Examine cursor's
	// (platform/lp_cursor.c), at the eased point. **It was never asked
	// for** until perf22: the screen took the pad and C checked the
	// point, with nothing on screen to say where it was (the user,
	// perf21, case 2's plan: "no visible cursor").
	if (t->state[t->depth] == AA_TS_XEXAM)
		AaPort_ExamineCursor(g->ex_x, g->ex_y, 0, !AaTouch_Screen(t)->flag21);
}
