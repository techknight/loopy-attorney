// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Selftest of the glyph path (src/aa_text.c). The token streams here are made
// up, not the game's, and every expectation that depends on the game's tables
// is computed from them (src/aa_gen/aa_text_gen.h), so nothing of the ROM's
// is written into this file.

#include <string.h>

#include "aa_vm.h"
#include "aa_text_gen.h"

#include "check.h"
#include "port.h"

#define G(n) ((uint16_t) (0x80 + (n)))  // the token of glyph n
#define OP_NEWLINE 0x01

static const AaGlobals globals = { .section = 1 };       // no fade; not section 0
static const AaPad idle = { 0, 0 };

// A context as sub_02024D58 leaves it (the fields the glyph path reads).
static void Start(AaCtx *ctx, const uint16_t *tokens)
{
	memset(ctx, 0, sizeof *ctx);
	ctx->pc = ctx->msg = tokens;
	ctx->message = 0x81;
	ctx->margin = 9;
	ctx->speed = 3;
	ctx->blip_hold = 2;
	Port_Reset();
}

// Run frames until `glyphs` glyphs have been typed; -> frames taken.
static unsigned Type(AaCtx *ctx, const AaPad *pad, unsigned glyphs)
{
	unsigned frames = 0;
	int at_opcode = 0;

	while (ctx->column < glyphs && !at_opcode && frames < 10000) {
		++frames;
		for (;;) {
			ctx->prev_token = ctx->token;
			ctx->token = *ctx->pc;
			// (The glyph path leaves the glyph's number in token, so
			// the opcode test has to be made here, on the raw token.)
			at_opcode = ctx->token < 0x80;
			if (at_opcode || ctx->column >= glyphs)
				break;
			if (AaText_Glyph(ctx, &globals, pad))
				break;
		}
	}
	return frames;
}

static unsigned Advance(unsigned glyph)
{
	return glyph < AA_TEXT_ADVANCES ? aa_text_advance[glyph] : 14;
}

static void test_speed_and_blips(void)
{
	static const uint16_t line[] = { G(1), G(2), G(3), G(4), G(5), G(6), OP_NEWLINE };
	AaCtx ctx;
	unsigned speed;

	for (speed = 1; speed < AA_TEXT_SPEEDS; ++speed) {
		unsigned delay = aa_text_speed[speed];
		unsigned want_blips;

		Start(&ctx, line);
		ctx.speed = (uint8_t) speed;
		CHECK(AaText_Delay(&ctx) == delay);
		if (delay == 0)
			continue;
		CHECK(Type(&ctx, &idle, 6) == 6 * delay);
		CHECK(port_trace.glyphs == 6);
		// From a hold-off of 2: every third glyph at one frame a glyph,
		// every second at any slower speed.
		want_blips = (delay < 2) ? 2 : 3;
		CHECK(port_trace.effects == want_blips);
		CHECK(port_trace.effect[0] == 0x2D);
	}

	// The voices.
	Start(&ctx, line);
	ctx.voice = 1;
	Type(&ctx, &idle, 6);
	CHECK(port_trace.effects > 0 && port_trace.effect[0] == 0x2E);
	Start(&ctx, line);
	ctx.voice = 2;
	Type(&ctx, &idle, 6);
	CHECK(port_trace.effects > 0 && port_trace.effect[0] == 0x44);

	// Blips switched off; message 0x80 of section 0 never blips.
	Start(&ctx, line);
	ctx.flags2 = AA_CF2_NO_BLIPS;
	Type(&ctx, &idle, 6);
	CHECK(port_trace.effects == 0 && port_trace.glyphs == 6);
	{
		static const AaGlobals resident = { .section = 0 };
		unsigned i;

		Start(&ctx, line);
		ctx.message = 0x80;
		for (i = 0; i < 100 && ctx.column < 6; ++i) {
			ctx.token = *ctx.pc;
			AaText_Glyph(&ctx, &resident, &idle);
		}
		CHECK(ctx.column == 6 && port_trace.effects == 0);
	}
}

static void test_space(void)
{
	static const uint16_t line[] = { G(AA_GLYPH_SPACE), G(AA_GLYPH_SPACE), G(1), G(2),
	                                 OP_NEWLINE };
	AaCtx ctx;

	// Spaces take their time but neither blip nor wear the hold-off down.
	Start(&ctx, line);
	CHECK(Type(&ctx, &idle, 4) == 4 * aa_text_speed[3]);
	CHECK(port_trace.glyphs == 4);
	CHECK(port_trace.effects == (aa_text_speed[3] < 2 ? 0u : 1u));
	CHECK(port_trace.glyph[2].pen_x == 2 * Advance(AA_GLYPH_SPACE));
}

static void test_fast_forward(void)
{
	static const uint16_t line[] = { G(1), G(2), G(3), G(4), OP_NEWLINE };
	static const AaPad hold_b = { AA_KEY_B, 0 };
	static const AaPad press_a = { 0, AA_KEY_A };
	AaCtx ctx;

	// Not allowed (the message has not been read before): B does nothing.
	Start(&ctx, line);
	CHECK(Type(&ctx, &hold_b, 4) == 4 * aa_text_speed[3]);
	CHECK(!(ctx.flags & AA_CF_SKIPPING));

	// Allowed: the whole line in one frame, and silently.
	Start(&ctx, line);
	ctx.flags = AA_CF_SKIP_OK;
	CHECK(Type(&ctx, &hold_b, 4) == 1);
	CHECK(port_trace.glyphs == 4 && port_trace.effects == 0);
	CHECK(ctx.flags & AA_CF_SKIPPING);
	Start(&ctx, line);
	ctx.flags = AA_CF_SKIP_OK;
	CHECK(Type(&ctx, &press_a, 4) == 1);

	// Let go and the flag drops with the next glyph.
	Start(&ctx, line);
	ctx.flags = AA_CF_SKIP_OK | AA_CF_SKIPPING;
	ctx.token = *ctx.pc;
	AaText_Glyph(&ctx, &globals, &hold_b);
	CHECK(ctx.flags & AA_CF_SKIPPING);

	// Fixed-speed text ignores it; so does a context whose mode nibble is 1.
	Start(&ctx, line);
	ctx.flags = AA_CF_SKIP_OK | AA_CF_FIXED_SPEED;
	CHECK(Type(&ctx, &hold_b, 4) == 4 * aa_text_speed[3]);
	Start(&ctx, line);
	ctx.flags = AA_CF_SKIP_OK;
	ctx.mode_hi = 0x10;
	CHECK(Type(&ctx, &hold_b, 4) == 4 * aa_text_speed[3]);
}

static void test_pen(void)
{
	uint16_t line[AA_LINE_GLYPHS + 4];
	AaCtx ctx;
	unsigned i, x = 0;

	for (i = 0; i < AA_LINE_GLYPHS + 3; ++i)
		line[i] = G(10 + (i % 7));
	line[i] = OP_NEWLINE;

	Start(&ctx, line);
	ctx.speed = 1;
	Type(&ctx, &idle, AA_LINE_GLYPHS + 3);
	// The column counts on, but nothing past the 32nd glyph is drawn and the
	// pen stays where the 32nd left it.
	CHECK(ctx.column == AA_LINE_GLYPHS + 3);
	CHECK(port_trace.glyphs == AA_LINE_GLYPHS);
	for (i = 0; i < AA_LINE_GLYPHS; ++i) {
		CHECK(port_trace.glyph[i].pen_x == x);
		x += Advance(10 + (i % 7));
	}
	CHECK(ctx.pen_x == x);

	// A glyph past the advance table moves the pen 14.
	{
		static const uint16_t wide[] = { G(0x279), G(1), OP_NEWLINE };

		Start(&ctx, wide);
		Type(&ctx, &idle, 2);
		CHECK(port_trace.glyph[1].pen_x == 14);
	}
}

static void test_centre(void)
{
	uint16_t line[16 + 0x10];
	AaCtx ctx;
	unsigned n = 0, i, width;

	// Three glyphs, an opcode the look-ahead steps over by the game's own
	// count, one more glyph, then the newline that ends the scan.
	line[n++] = G(20);
	line[n++] = G(21);
	line[n++] = G(22);
	line[n++] = 0x03;
	for (i = 0; i < aa_text_scan_args[0x03] && i < 0x10; ++i)
		line[n++] = 0x0300;
	line[n++] = G(23);
	line[n++] = OP_NEWLINE;
	width = Advance(20) + Advance(21) + Advance(22) + Advance(23);

	Start(&ctx, line);
	AaText_CentreLine(&ctx);
	CHECK(ctx.pen_x == (0x100 - width - 2 * 9) / 2);
	CHECK(ctx.pc == line);                  // the look-ahead moves nothing

	// Wider than the room: the pen starts at the left edge.
	Start(&ctx, line);
	ctx.margin = 0x7F;
	AaText_CentreLine(&ctx);
	CHECK(ctx.pen_x == 0);

	// The glyph path centres at the start of a line when the mode asks.
	Start(&ctx, line);
	ctx.centre = 1;
	Type(&ctx, &idle, 1);
	CHECK(port_trace.glyph[0].pen_x == (0x100 - width - 2 * 9) / 2);
}

void test_text(void)
{
	test_speed_and_blips();
	test_space();
	test_fast_forward();
	test_pen();
	test_centre();
}
