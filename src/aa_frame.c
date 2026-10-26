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
#include "aa_anim.h"                    // the character's flags, for the dim
#include "aa_gen/aa_picture_gen.h"     // the scene table's flags, for the pan

// sub_0201A1C0. The multiply is a signed 16 x 16 in the original and the
// high byte is read back signed, but only the low 8 bits of each are kept.
unsigned AaFrame_Random(AaGlobals *g)
{
	unsigned state = g->rng;

	g->rng_draws++;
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
// The offsets a shake keeps (AaGlobals.layers_saved), copied out as one
// starts with none running: sub_02029C50 (0x02029C6C-0x02029CB8) and every
// other starter of one (the cue, 0x020225E4; the present, 0x02031694; the
// verdict's slam, 0x0202DD70; the effects' sub-commands, 0x0205B550...).
void AaFrame_ShakeBegin(AaGlobals *g)
{
	const AaDisplay *d = g->display;

	if (g->flags1 & AA_GF1_SHAKING)
		return;
	g->layers_saved[0] = d->layer1_x;
	g->layers_saved[1] = d->layer1_y;
	g->layers_saved[2] = d->layer2_x;
	g->layers_saved[3] = d->layer2_y;
	g->layers_saved[4] = 0;
	g->layers_saved[5] = d->text_scroll_y;
	g->layers_saved[6] = 0;
	g->layers_saved[7] = 0;
	AaPort_ShakeBegin();
}

// sub_020193A8's and the count's end (0x020193E4-0x02019484,
// 0x0201969C-0x0201973C): all of them back as they were.
static void ShakeRestore(AaGlobals *g)
{
	AaDisplay *d = g->display;

	d->layer1_x = g->layers_saved[0];
	d->layer1_y = g->layers_saved[1];
	d->layer2_x = g->layers_saved[2];
	d->layer2_y = g->layers_saved[3];
	d->text_scroll_y = g->layers_saved[5];
}

void AaFrame_Shake(AaGlobals *g)
{
	AaDisplay *d = g->display;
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
	// 0x02019554-0x02019634: every frame of it the offsets are written
	// from those kept, so whatever else moves them -- the box's slide,
	// layer 2's x, the drift's y -- stands still until the shake ends and
	// then snaps back. Under picture 0x42 layer 1's x is not written, and
	// the speed lines run on. The jitter the DS adds to each the port
	// draws as one offset of the whole view (DIFFERENCES, the shake), so
	// the fields take the kept values alone. Not written until
	// 2026-10-26: the layers went on moving through a shake.
	d->layer1_y = g->layers_saved[1];
	if (g->scene->picture != 0x42)
		d->layer1_x = g->layers_saved[0];
	d->layer2_x = g->layers_saved[2];
	d->layer2_y = g->layers_saved[3];
	d->text_scroll_y = g->layers_saved[5];
	if (g->shake_frames != 0 && --g->shake_frames == 0) {
		g->flags1 &= ~AA_GF1_SHAKING;
		g->shake_dx = 0;
		g->shake_dy = 0;
		ShakeRestore(g);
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
	// The context's **second** word's three strip bits
	// (0x02017EC4-0x02017EE4). Until 2026-10-26 this cleared the first
	// word's 0x80, 0x200 and 0x1000 -- opcode 3E/3F's armed and due bits
	// among them, so a slide ending under an armed 3F disarmed it.
	ctx->flags4 &= ~(AA_CF4_STRIP_FADED | AA_CF4_STRIP_BLACK | AA_CF4_STRIP_WHITE);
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
	ShakeRestore(g);
	AaPort_ShakeEnd();
}

// What sub_02017ADC leaves in the blend registers when a fade in ends, and
// in the counter when a fade out does.
#define BLEND_CONTROL_IDLE 0x1D42u
#define BLEND_ALPHA_IDLE   0x071Fu
#define COUNTER_FADED_OUT  0xFFFFu
// The character object's flag 0x400: set as the banner dims it (kinds 3
// and 7, 0x020170B0), cleared as it comes up again (kind 4, 0x0201716C).
// Nothing the port draws reads it.
#define OF_BANNER_DIMMED   0x00000400u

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

// sub_0201C288: the channels widened to eight bits, the luminance weighed
// 0x132 : 0x259 : 0x75 (of 0x400), a sepia of it at 0x31, 0x2C and 0x26
// (>> 17, held to 0xFF), and the two mixed `level` : 31 - level, >> 8.
void AaFrame_Sepia(unsigned rgb[3], unsigned level)
{
	static const unsigned tint[3] = { 0x31u, 0x2Cu, 0x26u };
	uint32_t y;
	unsigned i;

	if (level > 0x1Fu)
		level = 0x1Fu;          /* 0x0201C300 */
	y = (uint32_t) (rgb[0] << 3) * 0x132u + (uint32_t) (rgb[1] << 3) * 0x259u
	    + (uint32_t) (rgb[2] << 3) * 0x75u;
	for (i = 0; i < 3; ++i) {
		uint32_t s = y * tint[i] >> 17;

		if (s > 0xFFu)
			s = 0xFFu;
		rgb[i] = (unsigned) (((rgb[i] << 3) * (0x1Fu - level) + s * level) >> 8) & 0x1Fu;
	}
}

// The second screen's fade -----------------------------------------------
//
// The DS fades its touch screen apart from the top, and much of the game
// waits for it (globals + 0x4E back to 0) before going on. The port has
// no second screen to show it on, but keeps its count, so those waits
// last as long as the DS's. sub_02017AA8 starts it -- kind, period,
// step, layers, the counter 0, the level (display + 0xA0) left as it is:
// the title's reset, the boot and every message's start put it at 0, the
// episode select at 0x10.
void AaFrame_Fade2Start(AaGlobals *g, unsigned kind, unsigned period, unsigned step,
                        unsigned layers)
{
	g->fade2_layers = (uint16_t) layers;
	g->fade2_kind = (uint16_t) kind;
	g->fade2_period = (uint8_t) period;
	g->fade2_step = (uint8_t) step;
	g->fade2_counter = 0;
}

// sub_02017818, every frame (the main loop's tail, 0x02000F14): kinds 1
// and 3 step the level down to 0 (from black, from white), 2 and 4 up to
// 0x10 (to black, to white), a step every `period` frames, five bits;
// a step of 0 ends it at once. The blend control words it writes
// (+0x9C, +0x9E) are the touch screen's own and are not kept.
void AaFrame_Fade2(AaGlobals *g)
{
	AaDisplay *d = g->display;
	unsigned kind = g->fade2_kind;
	int up = kind == 2 || kind == 4;

	if (kind < 1 || kind > 4)
		return;
	if (++g->fade2_counter >= g->fade2_period) {
		g->fade2_counter = 0;
		d->brightness2 = (uint16_t) (up ? d->brightness2 + g->fade2_step
		                                : d->brightness2 - g->fade2_step);
	}
	d->brightness2 &= 0x1Fu;
	if (d->brightness2 != (up ? 0x10u : 0u) && g->fade2_step != 0)
		return;
	d->brightness2 = up ? 0x10u : 0u;
	g->fade2_kind = 0;
}

// The palette effect machine, sub_02016F04: kinds 4 and 8 -------------
//
// The answer banner darkens the scene as it rises by calling AaPort_Dim
// once a frame itself (src/aa_fx.c), and puts it back by **starting this
// machine** -- sub_02016E5C(4, 1, 1, 3), which is kind 4, a level every
// frame, from level 1, in sub_0201C088's mode 3.
//
// Kind 4 and kind 8 share one body in the original. Once a frame:
//
//     counter += 1
//     if counter >= period:
//         counter = 0;  level -= 1
//         the picture's palette re-dimmed at the new level
//         (kind 4 only, and only while the character is live) the
//             character object's flag 0x400 cleared and its palette
//             re-dimmed
//         (pictures 3, 4 and 5 only) the fixed sixteen re-dimmed
//     if level == 0: the machine stops
//
// and because sub_0201C088 returns a colour untouched at level 0, the last
// step is what puts the scene back. Kinds 3 and 7 are the same counting
// up to 0x20; 1, 2 and 5 upward walk the mosaic register or fix the mode,
// and 9 to 12 drive a routine of their own.
//
// **Only kind 4 is ever started.** All three calls of sub_02016E5C in the
// ARM9 pass 4, and all three are below 0x02068000 -- the two in game state
// 8's area and the banner's tear-down. So the others set the trap rather
// than being written from a reading nothing exercises.
void AaFrame_PaletteFx(AaGlobals *g)
{
	unsigned what = 0;

	switch (g->palfx_kind) {
	case 0:
		return;
	case 4:
	case 8:
		break;
	default:
		// Not ported, and stopped rather than stepped wrongly: the
		// kind is kept so a bring-up ROM can name it, the way
		// `state_trap` names a game state.
		g->palfx_trap = (uint8_t) g->palfx_kind;
		g->palfx_kind = 0;
		return;
	}
	if (++g->palfx_counter < g->palfx_period)
		return;
	g->palfx_counter = 0;
	if (g->palfx_level)
		g->palfx_level--;

	// The same three targets AaPort_Dim names, under the same tests.
	what |= AA_DIM_PICTURE;
	// The bit cleared is the **character object's** 0x400 (0x0201716C:
	// [0x020D2C54 + 0x54], the pool's object 1, its flags word), not the
	// display's layer bit of the same value: read as the display's, the
	// banner's tear-down turned BG2 off -- the gavel's picture or
	// opcode 46's overlay -- under a live character (the routine review,
	// 2026-10-26).
	if (g->palfx_kind == 4 &&
	    (g->character->flags & (AA_OF_LIVE | 0x01000000u))) {
		g->character->flags &= ~OF_BANNER_DIMMED;
		what |= AA_DIM_CHARACTER;
	}
	if (g->scene->picture >= 3 && g->scene->picture <= 5)
		what |= AA_DIM_EXTRA;
	AaPort_Dim(g->palfx_level, what);

	if (g->palfx_level == 0)
		g->palfx_kind = 0;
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

// =========================================================================
// The tail of sub_0201F110, the scene's own frame: the pan.
//
// Only while +0x16 says the picture scrolls. The direction bit at +0x22
// says which way the next pan may go -- 0x10 left, 0x20 right, 0x40 up,
// 0x80 down -- and a step the wrong way ends the pan on the spot. The
// view moves by +0x24 (or +0x25) a frame; past its far rest the end
// routine snaps it there, takes the overshoot out of the step (so +0x24
// reads -4 after a pan that ended at -2: pan_probe.lua), turns the bit
// round and clears +0x16. The objects are carried by the negative of the
// step (sub_02021968, sub_020235C4). The tile ring the DS streams
// (+0x18, +0x1A, +0x26, +0x27) is the renderer's and has no port: the
// platform draws the whole picture at (+0x1C, +0x1E).
//
// A picture with scene-table bit 25 (0x4A and 0x4B, case 3's opening,
// set up by sub_0201E360 as two whole layers) moves instead: BG2's
// horizontal offset (display +0x10) steps +1 a frame for 0x4A and -1
// for 0x4B, masked to nine bits, and the scene's +0x1E counts up, BG3's
// vertical offset (display +0x16) following as 8 + count / 40 (the
// 0x66666667 multiply, rounded toward zero). The platform slides the
// grass by the first and views the picture at the second (decision
// D31; platform/lp_layer2.c, lp_game.c).
//
// **Picture 0x42 with +0x15 bit 1** (0x0201F614-0x0201F63C) is the
// close-ups' speed lines: BG3's horizontal offset (display +0x14) goes on
// by +0x24 -- 14 a frame for Phoenix, -14 for Edgeworth, from opcode 46
// -- masked to nine bits, over a map that holds the picture twice, so
// the lines run on without an end until opcode 1F stops them. The
// platform draws the picture at that offset (platform/lp_game.c).
void AaFrame_Scroll(AaGlobals *g)
{
	AaScene *scene = g->scene;
	unsigned pic = scene->picture & 0x7FFFu;
	uint32_t flags = pic < AA_PICTURES ? aa_picture_flags[pic] : 0;
	int dx = scene->scroll_dx, dy = scene->scroll_dy;

	if (!scene->scrolling)
		return;
	if (flags & 0x02000000u) {             // the two layers' drift (above)
		int count;

		g->display->layer2_x = (uint16_t) ((g->display->layer2_x
		                                    + (pic == 0x4Au ? 1 : -1)) & 0x1FFu);
		scene->scroll_y = (int16_t) (scene->scroll_y + 1);
		count = scene->scroll_y;
		g->display->layer1_y = (uint16_t) (8 + count / 40);   // toward zero, as the multiply
		return;
	}
	if ((scene->flags15 & 2u) && pic == 0x42u) {
		g->display->layer1_x = (uint16_t) ((g->display->layer1_x + dx) & 0x1FFu);
		return;
	}

	if (scene->flags22 & 0x10u) {           // the next pan goes left
		if (dx > 0) {
			scene->scrolling = 0;
			return;
		}
		scene->scroll_x = (int16_t) (scene->scroll_x + dx);
		if (scene->scroll_x < 0) {      // 0x0202062C: the left end
			scene->scroll_dx = (int8_t) (dx - scene->scroll_x);
			scene->scroll_x = 0;
			scene->scrolling = 0;
			scene->flags22 = (uint16_t) ((scene->flags22 & ~0x10u) | 0x20u);
		}
		AaAnim_Shift(g, -dx, 0);
	} else if (scene->flags22 & 0x20u) {    // right
		int rest = (flags & 1u) ? AA_SCROLL_REST_X : AA_SCROLL_REST_X / 2;

		if (dx < 0) {
			scene->scrolling = 0;
			return;
		}
		scene->scroll_x = (int16_t) (scene->scroll_x + dx);
		if (scene->scroll_x > rest) {   // 0x020201F0: the right end
			scene->scroll_dx = (int8_t) (dx - (scene->scroll_x - rest));
			scene->scroll_x = (int16_t) rest;
			scene->scrolling = 0;
			scene->flags22 = (uint16_t) ((scene->flags22 & ~0x20u) | 0x10u);
		}
		AaAnim_Shift(g, -dx, 0);
	} else if (scene->flags22 & 0x40u) {    // up
		if (dy > 0) {
			scene->scrolling = 0;
			return;
		}
		scene->scroll_y = (int16_t) (scene->scroll_y + dy);
		if (scene->scroll_y < 1) {      // 0x0201FE90: the top
			scene->scroll_dy = (int8_t) (dy - scene->scroll_y);
			scene->scroll_y = 0;
			scene->scrolling = 0;
			scene->flags22 = (uint16_t) ((scene->flags22 & ~0x40u) | 0x80u);
		}
		AaAnim_Shift(g, 0, -dy);
	} else if (scene->flags22 & 0x80u) {    // down
		int rest = (flags & 4u) ? AA_SCROLL_REST_Y : 0x90;

		if (dy < 0) {
			scene->scrolling = 0;
			return;
		}
		scene->scroll_y = (int16_t) (scene->scroll_y + dy);
		if (scene->scroll_y > rest) {   // 0x0201FC60: the bottom
			scene->scroll_dy = (int8_t) (dy - (scene->scroll_y - rest));
			scene->scroll_y = (int16_t) rest;
			scene->scrolling = 0;
			scene->flags22 = (uint16_t) ((scene->flags22 & ~0x80u) | 0x40u);
		}
		AaAnim_Shift(g, 0, -dy);
	}
}
