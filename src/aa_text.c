// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The glyph path of the script interpreter: typing speed, fast-forward, the
// blip rule, the pen, and the look-ahead that centres a line. Transcribed
// from the English paths of sub_020249E8, sub_020245B8 and sub_02024874
// (USA ROM); the Japanese paths are not ported (DIFFERENCES.md, "English
// only"). The tables come from the user's ROM (tools/aa_text_gen.py).

#include "aa_vm.h"
#include "aa_sound.h"
#define AA_TEXT_GEN_DEFINE     /* the tables' one definition */
#include "aa_text_gen.h"

// The effects sub_020249E8 plays for the three blip voices.
#define EFFECT_BLIP_LOW   0x2Du
#define EFFECT_BLIP_HIGH  0x2Eu
#define EFFECT_BLIP_TYPE  0x44u

#define ADVANCE_DEFAULT   14u           // glyphs past the advance table

// sub_020249E8, 0x02024B58-0x02024B84 and the table look-up after it.
unsigned AaText_Delay(const AaCtx *ctx)
{
	unsigned delay = ctx->speed;

	if (!(ctx->flags & AA_CF_FIXED_SPEED) && (ctx->flags & AA_CF_SKIP_OK) &&
	    (ctx->flags & AA_CF_SKIPPING))
		delay = 0;
	if (delay < AA_TEXT_SPEEDS)
		delay = aa_text_speed[delay];
	return delay;
}

// sub_02024874. The look-ahead steps over opcodes with the game's own
// argument-count table, which is not every handler's true length; the
// original's centring depends on that, so it is kept.
void AaText_CentreLine(AaCtx *ctx)
{
	const uint16_t *p = ctx->pc;
	int16_t width = 0;

	for (;;) {
		unsigned t = *p;

		if (t < 0x80) {
			if (t == 0x01 || t == 0x02 || t == 0x07 || t == 0x08 || t == 0x09 ||
			    t == 0x0A || t == 0x0D || t == 0x15 || t == 0x2A || t == 0x2D ||
			    t == 0x2E || t == 0x45) {
				int16_t room = (int16_t) ((0x100 - width) - ctx->margin * 2);

				ctx->pen_x = (uint16_t) ((room < 0) ? 0 : room / 2);
				return;
			}
			p += aa_text_scan_args[t];
		} else {
			unsigned glyph = (t - 0x80) & 0xFFFFu;

			width = (int16_t) (width + ((glyph < AA_TEXT_ADVANCES)
			                            ? aa_text_advance[glyph] : ADVANCE_DEFAULT));
		}
		++p;
	}
}

// sub_020245B8, without the pixels: those are the host's (AaPort_Glyph).
static void Draw(AaCtx *ctx)
{
	unsigned glyph = ctx->token;

	if (ctx->column >= AA_LINE_GLYPHS)
		return;
	AaPort_Glyph(glyph, ctx->pen_x, ctx->line, ctx->colour, ctx->centre & 2);
	ctx->pen_x = (uint16_t) (ctx->pen_x + ((glyph < AA_TEXT_ADVANCES)
	                                       ? aa_text_advance[glyph] : ADVANCE_DEFAULT));
	if (ctx->centre & 2) {
		ctx->dirty_lines |= 2;
		return;
	}
	ctx->dirty_lines = (uint8_t) (ctx->dirty_lines | (1u << (ctx->line & 0xFF)));
	if (ctx->line == 1)
		ctx->dirty_lines |= 4;          // a 16-line glyph reaches the third tile row
}

// sub_020249E8 from 0x02024B0C to the loop's end at 0x02024D34.
int AaText_Glyph(AaCtx *ctx, const AaGlobals *g, const AaPad *pad)
{
	unsigned delay;

	if ((ctx->mode_hi & 0xF0) >> 4 != 1 && (ctx->flags & AA_CF_SKIP_OK) &&
	    ((pad->held & AA_KEY_B) || (pad->pressed & AA_KEY_A)))
		ctx->flags |= AA_CF_SKIPPING;
	if (!(ctx->flags & AA_CF_FIXED_SPEED) &&
	    !((ctx->flags & AA_CF_SKIP_OK) && (ctx->flags & AA_CF_SKIPPING)))
		ctx->flags &= ~AA_CF_SKIPPING;
	delay = AaText_Delay(ctx);

	ctx->flags |= AA_CF_GLYPH_SEEN;
	ctx->wait++;
	if (ctx->wait < delay)
		return 1;
	ctx->wait = 0;
	ctx->token = (uint16_t) (ctx->token - 0x80);
	if (ctx->column == 0 && (ctx->centre & 1))
		AaText_CentreLine(ctx);
	Draw(ctx);
	ctx->column++;
	ctx->pc++;

	if ((ctx->message != 0x80 || g->section != 0) && ctx->token != AA_GLYPH_SPACE &&
	    delay != 0) {
		int play = 1;

		if (ctx->blip_hold != 0 && (delay < 2 || ctx->blip_hold > 1)) {
			ctx->blip_hold--;
			play = 0;
		}
		if (play) {
			ctx->blip_hold = 2;
			if (!(ctx->flags2 & AA_CF2_NO_BLIPS))
				AaSound_Effect(ctx->voice == 2 ? EFFECT_BLIP_TYPE :
				              ctx->voice == 1 ? EFFECT_BLIP_HIGH : EFFECT_BLIP_LOW);
		}
	}
	return delay != 0;
}
