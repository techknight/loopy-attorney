// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The script interpreter: sub_020249E8's loop and the opcode handlers, in
// the order of the original's table at 0x020B3F98 (USA ROM). Each handler
// names the routine it was transcribed from. A handler reads its arguments
// from the tokens after the opcode and steps the script pointer itself, as
// the original's do; its return value is the original's: non-zero ends this
// frame's run.
//
// An opcode that is not ported yet traps (ctx->trap_op) and ends the run,
// so that nothing is ever skipped silently.

#include "aa_vm.h"

typedef int (*Handler)(AaCtx *ctx, AaGlobals *g, const AaPad *pad);

#define ARG(n) (ctx->pc[n])

// sub_0201A170.
void AaGlobals_FlagSet(AaGlobals *g, unsigned group, unsigned bit, int value)
{
	uint32_t *words = (group == 0) ? g->flags0 :
	                  (group == 1) ? &g->flags1 :
	                  (group == 2) ? g->flags2 : g->flags3;
	uint32_t mask = (uint32_t) 1 << (bit & 0x1F);

	if (value)
		words[bit >> 5] |= mask;
	else
		words[bit >> 5] &= ~mask;
}

// sub_0201A144.
int AaGlobals_Flag(const AaGlobals *g, unsigned group, unsigned bit)
{
	const uint32_t *words = (group == 0) ? g->flags0 :
	                        (group == 1) ? &g->flags1 :
	                        (group == 2) ? g->flags2 : g->flags3;

	return (words[bit >> 5] & ((uint32_t) 1 << (bit & 0x1F))) != 0;
}

// sub_02017E54: ask for a screen fade; sub_02017ADC (the frame's fade step)
// does the rest.
static void FadeStart(AaGlobals *g, unsigned kind, unsigned period, unsigned step,
                      unsigned layers)
{
	g->fade_layers = (uint16_t) layers;
	g->fade_kind = (uint16_t) kind;
	g->fade_period = (uint8_t) period;
	g->fade_step = (uint8_t) step;
	g->fade_counter = 0;
}

// sub_020249B0: called before every opcode.
static void PreOpcode(AaCtx *ctx)
{
	uint16_t op = ctx->token;

	if (ctx->last_op == op)
		return;
	if (op != 0x0C)
		ctx->flags &= ~AA_CF_GLYPH_SEEN;
	ctx->scratch_saved = ctx->scratch;
	ctx->scratch = 0;
	ctx->last_op = op;
}

// The per-run state function, table 0x020B3C1C indexed by +0x70. Entries
// 0-3 are sub_020679BC; entry 4 (sub_02068B7C) belongs to the fifth case.
static void StateFunction(AaCtx *ctx)
{
	unsigned i;

	if (ctx->mode_index > 3) {
		ctx->trap_op = AA_TRAP_MODE;
		return;
	}
	if (ctx->mode == 0x62) {                // sub_0205AF68, not ported yet
		ctx->trap_op = AA_TRAP_MODE;
		return;
	}
	if (ctx->mode != 0)
		return;
	for (i = 0; i < 8; ++i)                 // sub_02025360
		ctx->mode_words[i] = 0;
	ctx->mode = 0x63;
}

static int Unported(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->trap_op = (uint16_t) (ctx->token + 1);
	return 1;
}

// 00, 0x0202B3E0.
static int Op00(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->pc += 1;
	return 0;
}

// 01, 0x0202B3B4: new line.
static int Op01(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->column = 0;
	ctx->pen_x = 0;
	ctx->line++;
	ctx->pc += 1;
	return 0;
}

// 03, 0x0202B03C: text colour.
static int Op03(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->colour = (uint8_t) ARG(1);
	ctx->pc += 2;
	return 0;
}

// 0B, 0x0202AC48: text speed.
static int Op0B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->speed = (uint8_t) ARG(1);
	if (ctx->speed == 0xFF)
		ctx->speed = 3;
	ctx->pc += 2;
	return 0;
}

// 0C, 0x0202ABB4: delay. The counter is the low byte of the scratch word.
static int Op0C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	if ((ctx->scratch & 0xFF) == 0)
		ctx->scratch = (uint16_t) (ctx->scratch | (ARG(1) & 0xFF));
	else
		ctx->scratch = (uint16_t) (ctx->scratch - 1);
	if ((ctx->flags & AA_CF_SKIP_OK) && (ctx->flags & AA_CF_SKIPPING) &&
	    (ctx->flags & AA_CF_GLYPH_SEEN) && ARG(2) > 0x80)
		ctx->scratch &= 0xFF00;
	if ((ctx->scratch & 0xFF) == 0) {
		ctx->pc += 2;
		ctx->last_op = 0;
		return 0;
	}
	return 1;
}

// 0F, 0x0202AA98.
static int Op0F(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->word58 = ARG(1);
	ctx->byte5a = (uint8_t) ARG(2);
	ctx->pc += 3;
	return 0;
}

// 10, 0x0202AA50: set or clear a flag.
static int Op10(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);

	(void) pad;
	ctx->pc += 2;
	AaGlobals_FlagSet(g, (a & 0x7F00u) >> 8, a & 0xFFu, a >> 15);
	return 0;
}

// 12, 0x0202A978: screen fade or flash. (The second screen's context calls
// sub_02017AA8 instead; the port has no second context.)
static int Op12(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);

	(void) pad;
	FadeStart(g, a >> 8, a & 0xFFu, ARG(2) & 0xFFu, ARG(3));
	ctx->pc += 4;
	return 0;
}

// 26, 0x02029D54.
static int Op26(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(1) == 0)
		g->flags1 &= ~AA_GF1_BIT4;
	else
		g->flags1 |= AA_GF1_BIT4;
	ctx->pc += 2;
	return 0;
}

// 30, 0x02029800: blip voice.
static int Op30(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->voice = (uint8_t) ARG(1);
	if (ctx->voice == 2)
		ctx->blip_hold = 0;
	ctx->pc += 2;
	return 0;
}

// 42, 0x0202BE88: blips off (argument 0) or on.
static int Op42(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	if (ARG(1) == 0)
		ctx->flags2 |= AA_CF2_NO_BLIPS;
	else
		ctx->flags2 &= ~AA_CF2_NO_BLIPS;
	ctx->pc += 2;
	return 0;
}

// 5D, 0x0202B468: centring mode. Any other argument leaves it alone.
static int Op5D(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);

	(void) g;
	(void) pad;
	if (a <= 2)
		ctx->centre = (uint8_t) ((ctx->centre & 0xF0) | a);
	ctx->pc += 2;
	return 0;
}

// 6B, 0x0205AC4C.
static int Op6B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->word8a = ARG(1);
	ctx->word8c = ARG(2);
	ctx->word8e = ARG(3);
	ctx->pc += 4;
	return 0;
}

// The table at 0x020B3F98; a slot left empty here is an opcode not ported yet.
static const Handler handlers[0x80] = {
	[0x00] = Op00, [0x01] = Op01, [0x03] = Op03, [0x0B] = Op0B, [0x0C] = Op0C,
	[0x0F] = Op0F, [0x10] = Op10, [0x12] = Op12, [0x26] = Op26, [0x30] = Op30,
	[0x42] = Op42, [0x5D] = Op5D, [0x6B] = Op6B,
};

// sub_020249E8.
void AaVm_Run(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	if (ctx->run_state != 0 && ctx->run_state != 4)
		return;
	StateFunction(ctx);
	if (ctx->trap_op)
		return;
	if (g->fade_kind != 0 && !(ctx->flags & AA_CF_RUN_IN_FADE))
		return;
	if ((ctx->mode_hi & 0x0F) == 1)
		return;
	for (;;) {
		if (g->fade_kind != 0 && !(ctx->flags & AA_CF_RUN_IN_FADE))
			return;
		if (ctx->halt == 3)
			return;
		ctx->prev_token = ctx->token;
		ctx->token = *ctx->pc;
		if (ctx->token < 0x80) {
			Handler h = handlers[ctx->token];

			PreOpcode(ctx);
			if ((h ? h : Unported)(ctx, g, pad) != 0)
				return;
		} else if (AaText_Glyph(ctx, g, pad)) {
			return;
		}
	}
}
