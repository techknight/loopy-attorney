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

// sub_0205AF68.
void AaFx_Run(AaCtx *ctx, AaGlobals *g)
{
	switch (ctx->mode_arg) {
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
		AaPort_BoxClear();              // window's map cleared, the script runs again
		ctx->run_state = 0;
		ctx->byte39b = 2;
		ctx->byte399 = 0;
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
	default:
		ctx->trap_op = AA_TRAP_MODE;
		break;
	}
}
