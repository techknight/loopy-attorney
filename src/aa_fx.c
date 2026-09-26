// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The DS version's added script command. Opcode 69 (in aa_vm.c) names a
// sub-command; the per-run state function sub_020679BC, in mode 0x62, runs
// it through sub_0205AF68, a switch of small step machines, once a frame
// until it says it is done. Opcode 6B's three arguments are its parameters.
// Transcribed from the USA ROM's ARM9.
//
// Only the sub-commands cases 1-4 use are here; any other sets the trap.

#include "aa_vm.h"
#include "aa_anim.h"
#include "aa_sound.h"

// The eight words at +0x74, as sub_0205AF68 uses them.
#define STEP    0                       // +0x74
#define COUNT   1                       // +0x76
#define WORD_80 6                       // +0x80
#define WORD_82 7                       // +0x82

// What the gavel leaves in the blend registers: the picture's layer over
// the rest, at weights 0x18 (the hardware takes it as 16) and 0x0F.
#define GAVEL_BLEND_CONTROL 0x1946u
#define GAVEL_BLEND_ALPHA   0x0F18u

#define EFFECT_GAVEL        0x3Au
#define EFFECT_GAVEL_OTHER  0x6Fu       // when opcode 6B's first argument is not 0

// sub_02025360: the machine is idle again.
static void Idle(AaCtx *ctx)
{
	unsigned i;

	for (i = 0; i < 8; ++i)
		ctx->mode_words[i] = 0;
	ctx->mode = 0x63;
}

// The end of a sub-command the script waits for: over the opcode's three
// words. The original then leaves a constant in +0x82.
static void Finish(AaCtx *ctx, unsigned word82)
{
	ctx->pc += 3;
	Idle(ctx);
	ctx->mode_words[WORD_82] = (uint16_t) word82;
}

// A blow of the gavel: its effect and a 10-frame shake of size 1, started as
// opcode 27 starts one.
static void GavelBlow(AaCtx *ctx, AaGlobals *g)
{
	AaSound_Effect(ctx->word8a == 0 ? EFFECT_GAVEL : EFFECT_GAVEL_OTHER);
	if (!(g->flags1 & AA_GF1_SHAKING))
		AaPort_ShakeBegin();
	g->shake_frames = 10;
	g->flags1 |= AA_GF1_SHAKING;
	g->shake_size = 1;
}

// The gavel's first step (11 and 13): display control 8, then sub_0205D5C0,
// which ends any shake, hides the layer and loads the gavel's picture in it.
static void GavelBegin(AaCtx *ctx, AaGlobals *g)
{
	AaFrame_ShakeStop(g);
	g->display->flags &= ~AA_DF_LAYER_2;
	AaPort_GavelLoad();
	ctx->mode_words[STEP] = 1;
	ctx->mode_words[COUNT] = 0;
}

// The first blow, 0x16 frames in: the layer comes on, blended.
static int GavelFirstBlow(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;

	if (++ctx->mode_words[COUNT] < 0x16)
		return 0;
	GavelBlow(ctx, g);
	g->scene->flags |= AA_SF_BIT2;
	d->flags |= AA_DF_LAYER_2;
	d->blend_control = GAVEL_BLEND_CONTROL;
	d->blend_alpha = GAVEL_BLEND_ALPHA;
	return 1;
}

// 11: the gavel, one blow.
static void Gavel(AaCtx *ctx, AaGlobals *g)
{
	switch (ctx->mode_words[STEP]) {
	case 0:
		GavelBegin(ctx, g);
		break;
	case 1:
		if (!GavelFirstBlow(ctx, g))
			break;
		ctx->mode_hi &= 0xF0;
		Finish(ctx, 0xFFFE);
		break;
	default:
		break;
	}
}

// 13: the gavel, three blows, at frames 0x16, 0x2C and 0x43; the layer is
// hidden from 0x20 and from 0x36 until the next blow.
static void GavelThrice(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;
	static const uint16_t until[6] = { 0, 0, 0x20, 0x2C, 0x36, 0x43 };
	unsigned step = ctx->mode_words[STEP];

	switch (step) {
	case 0:
		GavelBegin(ctx, g);
		break;
	case 1:
		if (GavelFirstBlow(ctx, g))
			ctx->mode_words[STEP] = 2;
		break;
	case 2:
	case 4:
		if (++ctx->mode_words[COUNT] < until[step])
			break;
		d->flags &= ~AA_DF_LAYER_2;
		ctx->mode_words[STEP]++;
		break;
	case 3:
	case 5:
		if (++ctx->mode_words[COUNT] < until[step])
			break;
		d->flags |= AA_DF_LAYER_2;
		GavelBlow(ctx, g);
		if (step == 3) {
			ctx->mode_words[STEP] = 4;
			break;
		}
		ctx->mode_hi = 0;               // the whole byte, where 11 keeps the high nibble
		Finish(ctx, 0xFFFE);
		break;
	default:
		break;
	}
}

// 0F, after the gavel: its picture's weight runs down for 24 frames, then the
// screen fades to black by the screen fade's own period, step and counter
// (opcode 6B's first two arguments), and the hammer and block go.
static void GavelAway(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;

	switch (ctx->mode_words[STEP]) {
	case 0:
		d->blend_alpha = GAVEL_BLEND_ALPHA;
		ctx->mode_words[COUNT] = 0;
		ctx->mode_words[STEP] = 1;
		g->fade_period = (uint8_t) ctx->word8a;
		g->fade_step = (uint8_t) ctx->word8c;
		ctx->word8a = 1;
		break;
	case 1:
		ctx->mode_words[COUNT]++;
		if (ctx->mode_words[COUNT] <= ctx->word8a * 0x18u) {
			d->blend_alpha = (uint16_t) (GAVEL_BLEND_ALPHA -
			                             ctx->mode_words[COUNT] / ctx->word8a);
			break;
		}
		d->flags &= ~AA_DF_LAYER_2;
		g->scene->flags &= (uint8_t) ~AA_SF_BIT2;
		AaPort_GavelClear();
		d->blend_alpha = 0x071F;
		d->blend_control = (uint16_t) ((d->blend_control & ~4u) | 0x400u);
		ctx->mode_words[STEP] = 2;
		break;
	case 2:
		d->blend_control = 0xDF;
		g->fade_counter++;
		if (g->fade_counter >= g->fade_period) {
			g->fade_counter = 0;
			d->brightness = (uint16_t) (d->brightness + g->fade_step);
		}
		d->brightness &= 0x1F;
		if (d->brightness != 0x10 && g->fade_step != 0)
			break;
		d->brightness = 0x10;
		g->fade_counter = 0xFFFF;
		AaAnim_Remove(AaAnim_Find(g, 0x95));
		AaAnim_Remove(AaAnim_Find(g, 0x96));
		ctx->mode_hi &= 0xF0;
		Finish(ctx, 0);
		break;
	default:
		break;
	}
}

// The answer banner's objects, by animation ID.
#define BANNER_ANSWER   0x45u           // "Select your answer"
#define BANNER_AREA     0x44u           // "Select area via Touch Screen"
#define BANNER_ARROWS   0x46u           // the arrows pointing down at the touch screen
#define TEXT_Y          0x86u           // the text's y in English (0x94 in Japanese)

// **How far the dialogue box and its text rise while the banner comes
// up** -- decisions D13 and D14, and the port's one-screen deviation here
// (DIFFERENCES.md, Screen).
//
// The DS raises them **24** lines, which is exactly the height of the bar
// sliding up out of the bottom edge into lines 168-192; the answers are
// on the touch screen and nothing else needs the room. The port has one
// view and has to fit the box, two or three 32-line answers and the bar
// into 192 lines -- 64 + 96 + 24 = 184 -- so the box goes to the top of
// the view and the answers have the middle (tools/aa_pack_gen.py's
// CHOICE_Y).
//
// **The box goes with it, which D14 is** (ref-ds-touch-03.png: the DS
// keeps the box up through a choice, nameplate and both lines of the
// question inside it). The box is drawn at 128 + dy from this register
// (platform/lp_window.c), so 120 puts its top at 8 and its foot at 71,
// just above the first answer.
//
// **And the register is the only mover.** The DS raises the text's own y
// by the same 24 as the layer, because there the box is the BG layer and
// the text is sprites; the port's canvas already takes the layer's offset
// while the box is up, so moving `text_y` as well would move the question
// twice -- which is what put its first line off the top of the view in
// screenshots\m5-choice-d13_3.png. The text keeps its 6-line place inside
// the box by doing nothing: 0x86 + -120 = 14, against a box top of 8.
//
// It still takes the bar's own 24 frames, so the rise is five lines a
// frame where the DS's is one; the bar, the dimming and every other
// number in this routine are the original's untouched.
#define BANNER_RISE     120u            // 128 - 120 = 8: the box's top
#define BANNER_FRAMES   0x18u

// Opcode 6B's second argument names the banner; 5 is by language (English).
static unsigned BannerId(const AaCtx *ctx)
{
	static const uint8_t id[6] = { BANNER_ANSWER, BANNER_ANSWER, 0x47, 0x4E, 0x4F, BANNER_AREA };

	return ctx->word8c < 6 ? id[ctx->word8c] : 0;
}

// 65 with 0xFF: the banner is taken down. No script asks; the go-to does.
static void BannerDown(AaCtx *ctx, AaGlobals *g)
{
	static const uint8_t ids[6] = { 0x44, 0x45, 0x46, 0x47, 0x4E, 0x4F };
	AaDisplay *d = g->display;
	unsigned i;

	if (g->scene->picture != 0xFFF && ctx->word8c != 4) {
		g->palfx_kind = 4;              // sub_02016E5C(4, 1, 1, 3): the palettes back,
		g->palfx_period = 1;            // one level in one frame
		g->palfx_level = 1;
		g->palfx_mode = 3;
		g->palfx_counter = 0;
	}
	g->character->flags &= ~AA_OF_PAUSED;   // sub_020229C4(0xFF)
	ctx->text_y = TEXT_Y;
	d->text_scroll_y = 0;
	for (i = 0; i < sizeof ids; ++i)
		AaAnim_Remove(AaAnim_Find(g, ids[i]));
	d->flags |= AA_DF_WINDOW;
	g->flags23c &= ~1u;
	Idle(ctx);
}

// 65: the answer banner. The text window and its text rise 24 lines in 24
// frames with the banner under them while the scene darkens; then the arrows.
static void Banner(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;
	AaObject *banner;
	unsigned what = 0, level;

	if (ctx->word8a != 0) {
		if (ctx->word8a == 0xFF)
			BannerDown(ctx, g);
		return;
	}
	switch (ctx->word8e) {
	case 0:
		g->flags23c |= 1;
		if (g->flags1 & AA_GF1_SHAKING) {       // ended where it stands
			g->flags1 &= ~AA_GF1_SHAKING;
			AaPort_ShakeEnd();
			g->shake_dx = 0;
			g->shake_dy = 0;
		}
		d->flags &= ~AA_DF_WINDOW;
		if (g->character->flags & (AA_OF_LIVE | 0x01000000u)) {   // sub_02022A30(0xFF):
			AaAnim_Set(g->character, g->anim_idle, 1);         // idle, and held still
			g->character->flags |= AA_OF_PAUSED;
		}
		ctx->mode_words[STEP] = 0;
		if (BannerId(ctx))
			AaAnim_Object(g, BannerId(ctx), 0);
		ctx->word8e++;
		break;
	case 1:
		if (++ctx->mode_words[STEP] > 0x17) {
			ctx->mode_words[STEP] = 0x18;
			// **The arrows are not created** (D13,
			// DIFFERENCES.md). On the DS object 0x46 is two 16x16
			// arrows at the ends of the bar, bobbing down and
			// clipping off the bottom edge to send the eye to the
			// touch screen. The port's answers are in the same
			// view, so they would point at something already in
			// front of the player -- and, drawn, they cost the
			// bar its palette bank, which is how the first
			// capture showed them: two white arrows in the
			// corners and no bar at all.
			ctx->word8e++;
		}
		break;
	case 2:
		ctx->mode_words[STEP] = 0;
		ctx->mode_words[COUNT] = 0;
		ctx->mode_hi &= 0xF0;
		Finish(ctx, 0xFFFC);
		return;
	default:
		break;
	}
	d->text_scroll_y = (uint16_t) (ctx->mode_words[STEP] *
	                               BANNER_RISE / BANNER_FRAMES);
	ctx->text_y = TEXT_Y;
	AaPort_TextPlace((unsigned) ctx->margin, ctx->text_y);    // sub_020244D0
	banner = BannerId(ctx) ? AaAnim_Find(g, BannerId(ctx)) : 0;
	if (banner)
		banner->y = (int16_t) (0x78 - ctx->mode_words[STEP]);
	level = ctx->mode_words[STEP] > 0x12 ? 0x12 : ctx->mode_words[STEP];
	ctx->mode_words[COUNT] = (uint16_t) level;
	if (g->scene->picture != 0xFFF && ctx->word8c != 4)
		what |= AA_DIM_PICTURE;
	if (g->character->flags & (AA_OF_LIVE | 0x01000000u))
		what |= AA_DIM_CHARACTER;
	if (g->scene->picture >= 3 && g->scene->picture <= 5)
		what |= AA_DIM_EXTRA;
	else if (g->scene->picture == 0xFFF && g->state != 4 &&
	         (g->character->flags & 0x30000000u) == 0x30000000u &&
	         (g->character->character & 0xFF) != 0)
		what |= AA_DIM_EXTRA;
	AaPort_Dim(level, what);
}

// sub_02024FA4's tail.
void AaFx_GoTo(AaCtx *ctx, AaGlobals *g)
{
	if (ctx->mode_words[WORD_82] != 0xFFFC)
		return;
	ctx->mode_arg = 0x65;
	ctx->word8a = 0xFF;
	AaFx_Run(ctx, g);
	ctx->mode_words[WORD_82] = 0;
}

// sub_0205AF68.
void AaFx_Run(AaCtx *ctx, AaGlobals *g)
{
	switch (ctx->mode_arg) {
	case 0x0F:
		GavelAway(ctx, g);
		break;
	case 0x65:
		Banner(ctx, g);
		break;
	case 0x11:
		Gavel(ctx, g);
		break;
	case 0x13:
		GavelThrice(ctx, g);
		break;
	case 0x20:                              // leaves its argument in +0x80
		Idle(ctx);
		ctx->mode_words[WORD_80] = ctx->word8a;
		ctx->mode_words[WORD_82] = 0xFFFF;
		break;
	case 0x3A:                              // does not go idle: it runs every frame
		if (ctx->word8a == 1)
			g->flags1 |= AA_GF1_BIT11;
		else
			g->flags1 &= ~AA_GF1_BIT11;
		break;
	case 0x43:                              // undoes opcodes 13 / 14: rows 2-11 of the
		AaPort_BoxClear();              // window's map cleared, the icon's sprite
		AaPort_HideSprite(51);          // hidden, and the script runs again
		// The port keeps the icon window apart from the box and the OAM
		// (platform/lp_icon.c), so the same two things are said to it:
		// the 0x140 map words from +0x40 are the icon's frame, and
		// entry 51 is the icon. Without these the statue stayed in the
		// corner until the next {13} (the user, on the console).
		AaPort_IconBoxClear();
		AaPort_IconShown(0);
		ctx->run_state = 0;
		ctx->icon_phase = 2;
		ctx->icon_level = 0;
		Idle(ctx);
		break;
	case 0x71:                              // the second screen's picture, by a number 0..5
		if (ctx->word8a > 5) {          // the original reads a register it never set
			ctx->trap_op = AA_TRAP_MODE;
			break;
		}
		AaPort_SecondPicture(ctx->word8a < 5 ? 0x94u + ctx->word8a : 0xFFFu);
		if (ctx->word8a != 0)
			g->touch->byte6ec = 0;
		Idle(ctx);
		break;
	case 0x72:                              // the second screen's fade, out (kind 2)
	case 0x73:                              // and in (kind 1): sub_02017AA8
		g->fade2_layers = ctx->word8e;
		g->fade2_kind = (ctx->mode_arg == 0x72) ? 2 : 1;
		g->fade2_period = (uint8_t) ctx->word8a;
		g->fade2_step = (uint8_t) ctx->word8c;
		g->fade2_counter = 0;
		Idle(ctx);
		break;
	case 0x74:
		g->byte23a = (uint8_t) ctx->word8a;
		Idle(ctx);
		break;
	case 0x66:                              // a background at once, by +0x8A
		if (ctx->word8a == 1) {
			AaPort_PictureBlock();
			AaPort_PictureShow(0x8000);
		} else if (ctx->word8a == 3) {
			AaPort_PictureNow(0x0C);
			AaPort_PictureShow(0x800C);
		} else if (ctx->word8a == 5) {
			AaPort_PictureNow(0x48);
			AaPort_PictureShow(0x48);
		}
		Idle(ctx);
		break;
	default:
		ctx->trap_op = AA_TRAP_MODE;
		break;
	}
}
