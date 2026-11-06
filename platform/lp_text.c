// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The text canvas on the Loopy: the game's font, drawn the way the
// original draws it.
//
// The original keeps a 256-wide 8-bit canvas at 0x020DCD80 and shows it
// through 24 sprites -- 3 rows of 8, 32 x 16 pixels each, placed at
// (+0x44, +0x46), which is (9, 134) with the English defaults
// (docs\text.md, sub_020244D0). So the canvas is **256 x 48**.
//
// **The port cannot show it as sprites.** The Loopy draws at most 128
// sprite pixels on a scanline (measured on real hardware,
// LoopyPuzzleBobble/docs/perf.md pass 11), and a line of dialogue is 256
// wide -- double the budget on every scanline it covers. The canvas is
// composited instead, which is what docs\render.md settles and why this
// file owns a surface rather than an OAM list.
//
// The font is **one bit a pixel** (tools/aa_font_gen.py proves it: every
// nibble of all 273 glyphs is 0 or 3, and it fails the build if one is
// not), 16 x 16, 16 rows of two bytes, most significant bit leftmost.
//
// Colour: the original turns every non-zero nibble `n` into `n + 3c` for
// text colour `c`, and the only non-zero nibble is 3, so ink is colour
// number 3, 6, 9 or 12 of the text palette (docs\text.md).
//

#include <stdint.h>
#include <string.h>

#include "lp_platform.h"
#include "lp_text.h"
#include "lp_video.h"
#include "aa_screen.h"
#define AA_FONT_GEN_DEFINE     /* the font's one definition */
#include "aa_font_gen.h"
#include "aa_text_gen.h"

// The canvas, exactly the original's geometry.
#define CANVAS_W 256
#define CANVAS_H 48

static uint8_t canvas[CANVAS_W * CANVAS_H] __attribute__((aligned(4)));
// Which of the canvas's three 16-row lines may hold ink (bit n, line n):
// a glyph sets its line's bit, a clear takes them off, a restore sets all.
// LP_TextBlit passes over the rest without reading them -- it read the
// whole 12 KB every frame, about 3.5 ms on the console by tools/lp_cost.py
// with no text on the screen at all.
static unsigned line_ink;
static unsigned glyphs_drawn, clears, dropped, painted, last_glyph, last_ink;
// Sampled at the end of a VM step, so a readout drawn afterwards
// through the same path cannot be mistaken for the game's own ink.
static unsigned vm_painted, vm_glyphs, vm_last;
// Glyph calls and ink made *inside* a VM step, by difference, so a
// readout drawn through the same path afterwards cannot be counted
// as the game's. Four earlier instruments measured themselves.
static unsigned step_glyphs0, step_paint0, vm_calls, vm_ink, vm_seen_glyph;
static unsigned canvas_x = 9;           // +0x44, the English default
static unsigned canvas_y = 0x86;        // +0x46, so the text starts at y 134

// Glyphs below AA_FONT_GLYPHS - 1 are indexed directly; the one kanji
// cases 1-4 use sits last rather than leaving a 634-entry hole.
static const uint8_t *GlyphBits(unsigned glyph)
{
	if (glyph < AA_FONT_GLYPHS - 1u)
		return aa_font_bits[glyph];
	if (glyph == AA_FONT_KANJI)
		return aa_font_bits[AA_FONT_GLYPHS - 1];
	return 0;
}

// sub_0202424C: clear the text canvas.
void AaPort_TextClear(void)
{
	clears++;
	memset(canvas, 0, sizeof canvas);
	line_ink = 0;
}

// sub_020243F0: where the canvas is shown from. The original moves its 24
// sprites; the port moves the blit.
void AaPort_TextPlace(unsigned margin, unsigned y)
{
	canvas_x = margin;
	canvas_y = y;
}

// sub_020245B8: draw a glyph at (pen_x, line) in colour 0..3.
//
// Line pitch is 16 in English (y = line * 16); centre mode 2 draws at
// y = 16 whatever the line (docs\text.md). Pixels at x >= 256 are
// dropped, and a glyph whose column is >= 32 is not drawn at all -- both
// the original's rules, kept so a line that overruns looks the same.
void AaPort_Glyph(unsigned glyph, unsigned pen_x, unsigned line,
                  unsigned colour, unsigned centre_mode)
{
	const uint8_t *bits = GlyphBits(glyph);
	unsigned ink = 3u + 3u * colour;
	unsigned y0 = (centre_mode == 2u) ? 16u : line * 16u;
	unsigned row;

	glyphs_drawn++;
	last_glyph = glyph;
	last_ink = ink;

	// "A glyph whose column is >= 32 is not drawn at all" -- a column is
	// eight pixels, so that is pen_x >= 256, the canvas's width.
	if (!bits || pen_x >= CANVAS_W) {
		dropped++;
		return;
	}
	if (y0 + AA_FONT_H > CANVAS_H) {
		dropped++;
		return;
	}
	// y0 is 0, 16 or 32 (above), and AA_FONT_H at most 16.
	line_ink |= y0 == 0u ? 1u : y0 == 16u ? 2u : 4u;

	for (row = 0; row < AA_FONT_H; ++row) {
		uint8_t *dst = &canvas[(y0 + row) * CANVAS_W];
		unsigned half;

		for (half = 0; half < 2u; ++half) {
			unsigned b = bits[row * 2u + half];
			unsigned i;

			// The bit walks up one place a pixel, not `0x80 >> i`,
			// which is a libgcc call a pixel on the SH-1.
			for (i = 0; i < 8u; ++i, b <<= 1) {
				unsigned x = pen_x + half * 8u + i;

				if (x >= CANVAS_W)
					break;          // dropped, as the DS drops them
				if (b & 0x80u) {
					dst[x] = (uint8_t) ink;
					painted++;
				}
			}
		}
	}
}

unsigned LP_TextGlyphs(void) { return glyphs_drawn; }
unsigned LP_TextClears(void) { return clears; }
unsigned LP_TextDropped(void) { return dropped; }
unsigned LP_TextPainted(void) { return painted; }
unsigned LP_TextLastGlyph(void) { return last_glyph; }
unsigned LP_TextLastInk(void) { return last_ink; }

void LP_TextMark(void)
{
	vm_painted = painted;
	vm_glyphs = glyphs_drawn;
	vm_last = last_glyph;
}

void LP_TextStepBegin(void)
{
	step_glyphs0 = glyphs_drawn;
	step_paint0 = painted;
}

void LP_TextStepEnd(void)
{
	if (glyphs_drawn != step_glyphs0) {
		vm_calls += glyphs_drawn - step_glyphs0;
		vm_seen_glyph = last_glyph;
	}
	vm_ink += painted - step_paint0;
}

unsigned LP_TextVmCalls(void) { return vm_calls; }
unsigned LP_TextVmInk(void) { return vm_ink; }
unsigned LP_TextVmSeen(void) { return vm_seen_glyph; }

unsigned LP_TextVmPainted(void) { return vm_painted; }
unsigned LP_TextVmGlyphs(void) { return vm_glyphs; }
unsigned LP_TextVmLast(void) { return vm_last; }
unsigned LP_TextWhereY(void) { return canvas_y; }

// Clear one 16-pixel line of the canvas. A caller that redraws a line
// every frame -- a readout, say -- needs this rather than TextClear,
// which would take the other two lines with it.
void LP_TextClearLine(unsigned line)
{
	unsigned y0 = line * 16u;

	if (y0 + 16u > CANVAS_H)
		return;
	memset(&canvas[y0 * CANVAS_W], 0, 16u * CANVAS_W);
	line_ink &= ~(line == 0u ? 1u : line == 1u ? 2u : 4u);
}

// Composite the canvas into the frame. Index 0 is transparent, so the
// background shows through exactly where the font leaves holes -- which
// is what the DS gets from drawing the canvas on its own layer.
// The text layer's scroll, in screen rows, which the window's slide moves
// (platform/lp_window.c works it out from the display record). On the DS
// the box and the text are **one layer** and one scroll register carries
// both; here they are two writers, so the offset has to be handed over --
// without it the text sits above the box mid-slide, which
// `screenshots\m4-advance_4.png` caught.
static int canvas_dy;

void LP_TextScroll(int dy)
{
	canvas_dy = dy;
}

// Every frame, so it runs from work RAM and reads the canvas a longword at
// a time: most of it is empty, and an empty group of four is one test.
// Only the rectangle that took ink is declared -- the clear restores what
// was drawn, and a whole-canvas touch every frame made the next frame
// restore and resend 12 KB under a box that is redrawn anyway.
LP_RAMFUNC void LP_TextBlit(void)
{
	int top = (int) canvas_y + canvas_dy;
	unsigned row, w, r0 = CANVAS_H, r1 = 0, c0 = CANVAS_W, c1 = 0;
	uint8_t *fb = LP_Fb();

	if (top >= AA_VIEW_H || canvas_x >= (unsigned) LP_FB_W)
		return;
	w = (unsigned) LP_FB_W - canvas_x;      // the columns on the screen
	if (w > CANVAS_W)
		w = CANVAS_W;

	for (row = 0; row < CANVAS_H; ++row) {
		int yy = top + (int) row;
		const uint32_t *src;
		uint8_t *dst;
		unsigned k;

		if (!(line_ink & (row < 16u ? 1u : row < 32u ? 2u : 4u))) {
			row |= 15u;     // the rest of the line has no ink either
			continue;
		}
		if (yy < 0)
			continue;
		if (yy >= AA_VIEW_H)
			break;
		src = (const uint32_t *) (const void *) &canvas[row * CANVAS_W];
		dst = fb + (unsigned) yy * LP_FB_W + canvas_x;
		for (k = 0; k * 4u < w; ++k) {
			const uint8_t *s;
			unsigned i;

			if (!src[k])
				continue;
			s = (const uint8_t *) (const void *) &src[k];
			for (i = 0; i < 4u && k * 4u + i < w; ++i)
				if (s[i])
					dst[k * 4u + i] = s[i];
			if (row < r0)
				r0 = row;
			r1 = row;
			if (k * 4u < c0)
				c0 = k * 4u;
			if (k * 4u + 4u > c1)
				c1 = k * 4u + 4u;
		}
	}
	if (r0 <= r1)
		LP_FbTouch((int) (canvas_x + c0), top + (int) r0, (int) (c1 - c0),
		           (int) (r1 - r0 + 1u));
}

// **The text put by** at Start (AaPort_SaveState) and put back after No
// (AaPort_RestoreState): the question is typed over the box's canvas,
// and the DS restores its text tilemap from the copy it made. The canvas
// holds 0 and the ink numbers 3, 6, 9, 12 only, so two pixels go in a
// byte: 6 KB rather than 12.
static uint8_t kept[CANVAS_W * CANVAS_H / 2];
_Static_assert(sizeof kept == LP_TEXT_KEPT_BYTES, "lp_text.h's LP_TEXT_KEPT_BYTES");
static unsigned kept_x, kept_y;
static int kept_dy;

void LP_TextKeep(void)
{
	unsigned i;

	for (i = 0; i < sizeof kept; ++i)
		kept[i] = (uint8_t) ((canvas[2 * i] & 0x0Fu) | (canvas[2 * i + 1] & 0x0Fu) << 4);
	kept_x = canvas_x;
	kept_y = canvas_y;
	kept_dy = canvas_dy;
}

// The kept text as the suspended game carries it (platform/lp_game.c):
// the packed canvas, and where it sat.
uint8_t *LP_TextKeptBuffer(unsigned *size)
{
	*size = (unsigned) sizeof kept;
	return kept;
}

void LP_TextKeptWhere(unsigned *x, unsigned *y, int *dy)
{
	*x = kept_x;
	*y = kept_y;
	*dy = kept_dy;
}

void LP_TextKeptPut(unsigned x, unsigned y, int dy)
{
	kept_x = x;
	kept_y = y;
	kept_dy = dy;
}

void LP_TextRestore(void)
{
	unsigned i;

	for (i = 0; i < sizeof kept; ++i) {
		canvas[2 * i] = (uint8_t) (kept[i] & 0x0Fu);
		canvas[2 * i + 1] = (uint8_t) (kept[i] >> 4);
	}
	line_ink = 7u;
	canvas_x = kept_x;
	canvas_y = kept_y;
	canvas_dy = kept_dy;
}

// Where a glyph's pen lands next. The advance table is the original's
// (0x020B3D08, tools/aa_text_gen.py); a glyph at or above its length
// advances 14, English (docs\text.md). The space (0xFF) is in the table
// already, so it needs no case of its own.
unsigned LP_TextAdvance(unsigned glyph)
{
	if (glyph < AA_TEXT_ADVANCES)
		return aa_text_advance[glyph];
	return 14u;
}
