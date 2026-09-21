// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Selftest of the interpreter's loop (src/aa_vm.c). The token streams are
// made up, not the game's.

#include <string.h>

#include "aa_vm.h"
#include "aa_text_gen.h"

#include "check.h"
#include "port.h"

#define G(n) ((uint16_t) (0x80 + (n)))

static const AaPad idle = { 0, 0 };

static void Start(AaCtx *ctx, AaGlobals *g, const uint16_t *tokens)
{
	memset(ctx, 0, sizeof *ctx);
	memset(g, 0, sizeof *g);
	ctx->pc = ctx->msg = tokens;
	ctx->message = 0x81;
	ctx->margin = 9;
	ctx->speed = 3;
	ctx->blip_hold = 2;
	g->section = 1;
	Port_Reset();
}

// Frames until the script pointer reaches `stop` (or a trap, or 1000).
static unsigned RunTo(AaCtx *ctx, AaGlobals *g, const AaPad *pad, const uint16_t *stop)
{
	unsigned frames = 0;

	while (ctx->pc != stop && !ctx->trap_op && frames < 1000) {
		AaVm_Run(ctx, g, pad);
		++frames;
	}
	return frames;
}

static void test_flags(void)
{
	AaGlobals g;
	unsigned group;

	memset(&g, 0, sizeof g);
	for (group = 0; group < AA_FLAG_GROUPS; ++group) {
		unsigned top = (group == 0) ? 255 : (group == 1) ? 31 : (group == 2) ? 383 : 159;

		CHECK(!AaGlobals_Flag(&g, group, top));
		AaGlobals_FlagSet(&g, group, top, 1);
		AaGlobals_FlagSet(&g, group, 0, 1);
		CHECK(AaGlobals_Flag(&g, group, top) && AaGlobals_Flag(&g, group, 0));
		CHECK(!AaGlobals_Flag(&g, group, 1));
		AaGlobals_FlagSet(&g, group, top, 0);
		CHECK(!AaGlobals_Flag(&g, group, top) && AaGlobals_Flag(&g, group, 0));
	}
	// Group 1 is the word handlers also set bits in directly.
	CHECK(g.flags1 == 1);
}

static void test_opcodes(void)
{
	// colour 2, speed 1, flag 0x25 of group 2 set, blips off, centring 1,
	// voice 2, then a trap on an opcode that is not ported.
	static const uint16_t s[] = {
		0x03, 2, 0x0B, 1, 0x10, 0x8000 | (2 << 8) | 0x25, 0x42, 0, 0x5D, 1,
		0x30, 2, 0x0F, 0x1234, 0x56, 0x6B, 7, 8, 9, 0x26, 1, 0x00, 0x7F,
	};
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, s);
	ctx.blip_hold = 2;
	CHECK(RunTo(&ctx, &g, &idle, s + sizeof s / sizeof s[0]) == 1);
	CHECK(ctx.colour == 2 && ctx.speed == 1 && ctx.centre == 1);
	CHECK(AaGlobals_Flag(&g, 2, 0x25) && !AaGlobals_Flag(&g, 0, 0x25));
	CHECK(ctx.flags2 & AA_CF2_NO_BLIPS);
	CHECK(ctx.voice == 2 && ctx.blip_hold == 0);
	CHECK(ctx.word58 == 0x1234 && ctx.byte5a == 0x56);
	CHECK(ctx.word8a == 7 && ctx.word8c == 8 && ctx.word8e == 9);
	CHECK(g.flags1 & AA_GF1_BIT4);
	CHECK(ctx.trap_op == 0x7F + 1);         // stopped at it, stepping over nothing
	CHECK(ctx.pc == s + sizeof s / sizeof s[0] - 1);
	CHECK(ctx.mode == 0x63);                // the state function's one-time reset

	// Speed 0xFF means 3; a centring argument above 2 changes nothing.
	{
		static const uint16_t t[] = { 0x0B, 0xFF, 0x5D, 2, 0x5D, 9, 0x7F };

		Start(&ctx, &g, t);
		ctx.speed = 9;
		RunTo(&ctx, &g, &idle, t + 6);
		CHECK(ctx.speed == 3 && ctx.centre == 2);
	}
}

static void test_delay(void)
{
	static const uint16_t s[] = { 0x0C, 5, 0x00, 0x0C, 1, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	// A delay of n: loaded on the first frame, counted down on the next n;
	// the script goes on in the frame the counter reaches zero.
	Start(&ctx, &g, s);
	CHECK(RunTo(&ctx, &g, &idle, s + 5) == 6 + 1);  // 5 + the second delay's 1
	CHECK(ctx.trap_op == 0x7F + 1);

	// Fast-forward cuts a delay short only when text follows it and a glyph
	// has been typed since the last opcode change.
	{
		static const uint16_t t[] = { G(1), 0x0C, 60, G(2), 0x7F };
		static const AaPad hold_b = { AA_KEY_B, 0 };

		Start(&ctx, &g, t);
		ctx.flags = AA_CF_SKIP_OK;
		CHECK(RunTo(&ctx, &g, &hold_b, t + 4) == 1);
		Start(&ctx, &g, t);
		CHECK(RunTo(&ctx, &g, &hold_b, t + 4) > 60);    // not allowed: full wait
	}
}

static void test_new_line(void)
{
	static const uint16_t s[] = { G(1), G(2), 0x01, G(3), 0x7F };
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, s);
	ctx.speed = 1;
	RunTo(&ctx, &g, &idle, s + 4);
	CHECK(port_trace.glyphs == 3);
	CHECK(port_trace.glyph[1].line == 0 && port_trace.glyph[1].pen_x > 0);
	CHECK(port_trace.glyph[2].line == 1 && port_trace.glyph[2].pen_x == 0);
	CHECK(ctx.line == 1 && ctx.column == 1);
}

static void test_gates(void)
{
	static const uint16_t s[] = { 0x12, (2 << 8) | 1, 1, 0x1F, 0x03, 1, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	// The fade opcode returns 0, but the loop stops at the next token while
	// the fade runs, unless the context may run through fades.
	Start(&ctx, &g, s);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(g.fade_kind == 2 && g.fade_period == 1 && g.fade_step == 1 &&
	      g.fade_layers == 0x1F && g.fade_counter == 0);
	CHECK(ctx.pc == s + 4 && ctx.colour == 0);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s + 4);
	g.fade_kind = 0;                        // the frame's fade step finished it
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.colour == 1);

	Start(&ctx, &g, s);
	ctx.flags = AA_CF_RUN_IN_FADE;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.colour == 1 && g.fade_kind == 2);

	// The other gates: the run state, the mode nibble, the halt byte.
	Start(&ctx, &g, s);
	ctx.run_state = 1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s);
	ctx.run_state = 4;
	ctx.mode_hi = 0x01;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s);
	ctx.mode_hi = 0;
	ctx.halt = 3;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s);

	// The fifth case's state function is not ported: a trap, not a guess.
	Start(&ctx, &g, s);
	ctx.mode_index = 4;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.trap_op == AA_TRAP_MODE && ctx.pc == s);
}

void test_vm(void)
{
	test_flags();
	test_opcodes();
	test_delay();
	test_new_line();
	test_gates();
}
