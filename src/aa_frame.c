// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the original does once a frame besides the script and the game
// state: the screen fade (sub_02017ADC), the shake (the head of
// sub_02019490) and the random numbers the shake draws (sub_0201A1C0).
// USA ROM.
//
// The order of a frame is the original's (its top-level loop at
// 0x02000E40): the script, then the shake and the game state, then the fade.

#include "aa_vm.h"

// sub_0201A1C0. The multiply is a signed 16 x 16 in the original and the
// high byte is read back signed, but only the low 8 bits of each are kept.
unsigned AaFrame_Random(AaGlobals *g)
{
	unsigned state = g->rng;
	unsigned hi = ((state * 3u) >> 8) & 0xFFu;
	unsigned lo = (state + hi) & 0xFFu;

	g->rng = (uint16_t) (hi << 8 | lo);
	return lo;
}

static int8_t ShakeOffset(AaGlobals *g, unsigned mask)
{
	unsigned r = AaFrame_Random(g) & 0xFu;
	int offset = (int) (r & mask);

	return (int8_t) (r < 8 ? offset : -offset);
}

// The head of sub_02019490. The offsets are for the host to add to the
// layers' remembered positions: background and the layer over it (x + dx,
// y + dy); the next layer (x + dy, y + dx: sic); the text layer x - dx,
// y + dy, except x + dx while picture 0x1E is shown.
void AaFrame_Shake(AaGlobals *g)
{
	unsigned mask;

	if (!(g->flags1 & AA_GF1_SHAKING)) {
		g->shake_dx = 0;
		g->shake_dy = 0;
		return;
	}
	mask = (g->shake_size == 0) ? 1 : (g->shake_size == 2) ? 7 : 3;
	g->shake_dx = ShakeOffset(g, mask);     // x first, then y
	g->shake_dy = ShakeOffset(g, mask);
	if (g->scene->picture == 0x42)
		g->shake_dx = 0;
	if (g->shake_frames != 0 && --g->shake_frames == 0) {
		g->flags1 &= ~AA_GF1_SHAKING;
		g->shake_dx = 0;
		g->shake_dy = 0;
		AaPort_ShakeEnd();
	}
}

// sub_0202FC88: one frame of the box's growth or shrinking. The level runs
// 0 to 8 and back; the icon's sprite appears once the box is full.
static void IconStep(AaCtx *ctx)
{
	if (ctx->icon_phase > 2)
		AaPort_IconBoxClear();
	switch (ctx->icon_phase) {
	case 1:
		AaPort_IconBox(ctx->icon_level, ctx->icon_style & 1);
		break;
	case 3: case 4:
		AaPort_IconBox(ctx->icon_level, 0);
		break;
	case 5: case 6:
		AaPort_IconBox(ctx->icon_level, 1);
		break;
	default:
		break;
	}
	// The original counts a byte up and acts unless it wrapped to zero, then
	// zeroes it: with nothing else writing it, every frame is a step.
	if ((uint8_t) (ctx->icon_tick + 1) == 0) {
		ctx->icon_tick++;
		return;
	}
	ctx->icon_tick = 0;
	if (ctx->icon_phase != 4 && ctx->icon_phase != 6) {
		if (ctx->icon_level < 8)
			ctx->icon_level++;
		else
			ctx->icon_phase = 1;
		return;
	}
	if (ctx->icon_level < 1)
		ctx->icon_phase = 2;
	else
		ctx->icon_level--;
}

// sub_02030290. The second context's is not ported (no second screen).
void AaFrame_IconWindow(AaCtx *ctx, AaGlobals *g)
{
	switch (ctx->run_state) {
	case 1:
		AaPort_IconShown(0);
		ctx->icon_phase = (ctx->icon_style == 0) ? 4 : 6;
		ctx->run_state = 2;
		/* fall through */
	case 2:
		IconStep(ctx);
		if (ctx->icon_phase != 2)
			return;
		AaPort_IconCorners();
		ctx->run_state = 0;
		return;
	case 3:
		AaPort_IconLoad(ctx->icon_item, ctx->icon_style == 0 ? 0 : 1);
		ctx->icon_phase = (ctx->icon_style == 0) ? 3 : 5;
		AaPort_IconShown(0);
		ctx->run_state = 4;
		/* fall through */
	case 4:
		if (g->state == 10) {           // that state puts it away itself
			ctx->run_state = 6;
			return;
		}
		IconStep(ctx);
		if (ctx->icon_phase == 1)
			AaPort_IconShown(1);
		return;
	case 5:
		AaPort_IconLoad(ctx->icon_item, ctx->icon_style == 0 ? 0 : 1);
		AaPort_IconShown(1);
		ctx->run_state = 4;
		return;
	case 6:
		if (g->state != 10)
			ctx->run_state = 5;
		return;
	default:
		return;
	}
}

// sub_02017E88, the tail of sub_02019490.
void AaFrame_SlideStep(AaCtx *ctx, AaGlobals *g)
{
	AaSlide *slide = g->slide;

	if (slide->running == 0)
		return;
	if ((slide->running & 1) == 0) {
		slide->counter++;
		if (slide->counter < slide->limit)
			return;
	} else {
		slide->counter--;
		if (slide->counter >= 0)
			return;
	}
	slide->running = 0;
	ctx->flags &= ~(AA_CF_BITS79 | AA_CF_BIT12);
}

// sub_020193A8.
void AaFrame_ShakeStop(AaGlobals *g)
{
	if (!(g->flags1 & AA_GF1_SHAKING))
		return;
	g->flags1 &= ~AA_GF1_SHAKING;
	g->shake_frames = 0;
	g->shake_dx = 0;
	g->shake_dy = 0;
	AaPort_ShakeEnd();
}

// What sub_02017ADC leaves in the blend registers when a fade in ends, and
// in the counter when a fade out does.
#define BLEND_CONTROL_IDLE 0x1D42u
#define BLEND_ALPHA_IDLE   0x071Fu
#define COUNTER_FADED_OUT  0xFFFFu

// One step of a fade in (kinds 1, 3) or out (2, 4). The end tests are
// equalities on the 5-bit value, as in the original: the white flash (kind
// 3, step 8, from 0) runs 24, 16, 8, 0 and depends on it.
static void FadeStep(AaGlobals *g, int out)
{
	AaDisplay *d = g->display;

	g->fade_counter++;
	if (g->fade_counter >= g->fade_period) {
		g->fade_counter = 0;
		d->brightness = (uint16_t) (out ? d->brightness + g->fade_step
		                                : d->brightness - g->fade_step);
	}
	d->brightness &= 0x1F;
	if (out) {
		if (d->brightness == 0x10 || g->fade_step == 0) {
			d->brightness = 0x10;
			g->fade_kind = 0;
			g->fade_counter = COUNTER_FADED_OUT;
		}
	} else if (d->brightness == 0 || g->fade_step == 0) {
		d->brightness = 0;
		d->blend_control = BLEND_CONTROL_IDLE;
		d->blend_alpha = BLEND_ALPHA_IDLE;
		g->fade_kind = 0;
	}
}

// sub_02017ADC's switch. The routine also clears, and under one condition
// forces, a display window around the switch; what that condition means has
// not been traced, so that part is not ported.
void AaFrame_Fade(AaGlobals *g)
{
	AaDisplay *d = g->display;

	switch (g->fade_kind) {
	case 1: case 2:                         // from and to black
		d->blend_control = (uint16_t) (g->fade_layers | 0xC0);
		FadeStep(g, g->fade_kind == 2);
		break;
	case 3: case 4:                         // from and to white
		d->blend_control = (uint16_t) (g->fade_layers | 0xA0);
		FadeStep(g, g->fade_kind == 4);
		break;
	case 5:                                 // one step towards white
		d->blend_control = (uint16_t) (g->fade_layers | 0xA0);
		d->brightness = (uint16_t) ((d->brightness + g->fade_step) & 0x1F);
		g->fade_kind = 0;
		g->fade_counter = COUNTER_FADED_OUT;
		break;
	default:
		break;
	}
}

// sub_0201C4B0. The "put away" kinds have a second branch in the original
// that tests the window-shown byte just after zeroing it: it never runs.
void AaFrame_WindowStart(AaCtx *ctx, AaGlobals *g, unsigned kind)
{
	AaDisplay *d = g->display;

	g->script_on = 0;
	ctx->window_shown = 0;
	if (kind == 3 || kind == 5) {
		ctx->halt = AA_HALT_SLIDE_IN;
		d->flags |= AA_DF_TEXT_LAYER;
		d->text_scroll_y = AA_WINDOW_AWAY;
		AaPort_NameTag(0, 0);
		g->ui_bytec = 3;
	} else if (kind == 4 || kind == 6) {
		d->text_scroll_y = AA_WINDOW_AWAY;
		d->flags &= ~AA_DF_TEXT_LAYER;
		ctx->halt = AA_HALT_PUT_AWAY;
	}
}

// sub_0201C5EC: four lines a frame, in the hardware's nine bits.
void AaFrame_Window(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;

	if (ctx->halt == AA_HALT_SLIDE_IN || ctx->halt == 5) {
		d->text_scroll_y = (uint16_t) ((d->text_scroll_y + 4) & 0x1FF);
		if (d->text_scroll_y >= AA_WINDOW_AWAY)
			return;
		g->script_on = 1;
		ctx->window_shown = 1;
		d->text_scroll_y = 0;
		ctx->halt = 0;
	} else if (ctx->halt == AA_HALT_SLIDE_OUT || ctx->halt == 6) {
		d->text_scroll_y = (uint16_t) ((d->text_scroll_y - 4) & 0x1FF);
		if (d->text_scroll_y > AA_WINDOW_AWAY)
			return;
		d->text_scroll_y = AA_WINDOW_AWAY;
		d->flags &= ~AA_DF_TEXT_LAYER;
		ctx->halt = AA_HALT_PUT_AWAY;
	}
}
