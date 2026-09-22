// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Entry point and the platform boundary.
//
// The hardware-free core (src/) will run the game; this file brings the
// backend up and runs the frame loop. For now it is a bring-up ROM: a test
// card that marks out the 256x192 game view and the 32-line status strip
// under it (src/aa_screen.h), a grey ramp and colour bars that prove BM0 and
// the palette path, overscan rulers on all four edges, a row of boxes in the
// strip for the pad's twelve buttons, and Start plays a note through the
// sound driver -- which proves the SCI1 transmitter, the ITU1 tick and the
// vector table in one go.
//

#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_video.h"

#include "lps.h"

#include "aa_screen.h"
#include "lp_text.h"

void LP_SoundInit(void);
int LP_SoundUp(void);
#ifdef LP_BENCH_INFLATE
void LP_BenchInflate(void);
#endif

// Palette: 0 black; 1..15 a grey ramp; 16.. solid colours.
#define C_DARK   16
#define C_HELD   17
#define C_FRAME  18
#define C_STRIP  19
#define C_GRID   20
#define C_BAR0   24	// eight colour bars, C_BAR0..C_BAR0+7

#ifdef LP_SCENE_text
// SCENE=text: the game's own font on the Loopy, drawn through the same
// AaPort_Glyph the core calls.
//
// The glyph numbering is the script's, not ASCII (tools/aa_script.py):
// 0..9 are the digits, 0x0A..0x23 'A'..'Z', 0x24..0x3D 'a'..'z', and
// 0xFF is the space. So this maps a C string onto the game's glyphs
// rather than inventing a font of its own.
#define GLYPH_SPACE 0xFF

// Declared with the rest of the port interface in src/aa_vm.h; spelled
// out here so a bring-up ROM does not pull the core's header in.
void AaPort_Glyph(unsigned glyph, unsigned pen_x, unsigned line,
                  unsigned colour, unsigned centre_mode);
void AaPort_TextClear(void);
void AaPort_TextPlace(unsigned margin, unsigned y);

static unsigned GlyphOf(char c)
{
	if (c >= '0' && c <= '9')
		return (unsigned) (c - '0');
	if (c >= 'A' && c <= 'Z')
		return 0x0Au + (unsigned) (c - 'A');
	if (c >= 'a' && c <= 'z')
		return 0x24u + (unsigned) (c - 'a');
	return GLYPH_SPACE;
}

// Draw a line the way the core's text path does: a glyph at the pen, then
// the pen moved on by the original's own advance.
static void TextLine(const char *s, unsigned line, unsigned colour)
{
	unsigned pen = 0;

	for (; *s; ++s) {
		unsigned g = GlyphOf(*s);

		AaPort_Glyph(g, pen, line, colour, 0);
		pen += LP_TextAdvance(g);
	}
}
#endif

static void FbBox(int x, int y, int w, int h, uint8_t c)
{
	uint8_t *fb = LP_Fb();
	int r;

	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > LP_FB_W) w = LP_FB_W - x;
	if (y + h > LP_FB_H) h = LP_FB_H - y;
	if (w <= 0 || h <= 0)
		return;
	for (r = 0; r < h; ++r)
		memset(fb + (y + r) * LP_FB_W + x, c, (size_t) w);
	LP_FbTouch(x, y, w, h);
}

static void FbFrame(int x, int y, int w, int h, uint8_t c)
{
	FbBox(x, y, w, 1, c);
	FbBox(x, y + h - 1, w, 1, c);
	FbBox(x, y, 1, h, c);
	FbBox(x + w - 1, y, 1, h, c);
}

int main(void)
{
	static const uint16_t pad_bits[12] = {
		GAMEPAD_BTN_UP, GAMEPAD_BTN_DOWN, GAMEPAD_BTN_LEFT, GAMEPAD_BTN_RIGHT,
		GAMEPAD_BTN_A, GAMEPAD_BTN_B, GAMEPAD_BTN_C, GAMEPAD_BTN_D,
		GAMEPAD_BTN_LTRIG, GAMEPAD_BTN_RTRIG, GAMEPAD_BTN_START,
		GAMEPAD_BTN_DETECT
	};
	// The bars: white, yellow, cyan, green, magenta, red, blue, black.
	static const uint16_t bars[8] = {
		RGB555(31, 31, 31), RGB555(31, 31, 0), RGB555(0, 31, 31),
		RGB555(0, 31, 0), RGB555(31, 0, 31), RGB555(31, 0, 0),
		RGB555(0, 0, 31), RGB555(0, 0, 0)
	};
	unsigned note_left = 0;
	unsigned i;

	LP_TRACE(1);
	LP_VideoInit();
	LP_TRACE(2);
	LP_InputInit();
	LP_SoundInit();
	LP_ClockInit();
	LP_TRACE(3);

#ifdef LP_BENCH_INFLATE
	LP_BenchInflate();          // does not return
#endif

	for (i = 1; i < 16; ++i)
		LP_PalSet(i, RGB555(i * 2, i * 2, i * 2));
	LP_PalSet(C_DARK, RGB555(4, 4, 10));
	LP_PalSet(C_HELD, RGB555(4, 28, 8));
	LP_PalSet(C_FRAME, RGB555(31, 31, 31));
	LP_PalSet(C_STRIP, RGB555(2, 6, 14));
	LP_PalSet(C_GRID, RGB555(8, 8, 8));
	for (i = 0; i < 8; ++i)
		LP_PalSet(C_BAR0 + i, bars[i]);

#ifdef LP_SCENE_text
	// The font's ink lands on colour number 3 + 3c of the text palette
	// (docs\text.md), so those are the entries a text ROM has to make
	// legible; the grey ramp above leaves 3 nearly black.
	LP_PalSet(3, RGB555(31, 31, 31));
	LP_PalSet(6, RGB555(31, 28, 8));
#endif

	if (LP_SoundUp())
		LPS_Program(0, 0);

	for (;;) {
		uint16_t held = LP_PadHeld();
		uint16_t edges = LP_PadEdges();
		int x, y;

		LP_FbClear();

#ifdef LP_SCENE_text
		// The font, at the place and pitch the original uses: the
		// canvas at (9, 134), three lines sixteen pixels apart
		// (docs\text.md). Colour 0 is ink 3; colour 1 is ink 6.
		AaPort_TextClear();
		AaPort_TextPlace(9, 0x86);
		TextLine("Loopy Attorney", 0, 0);
		TextLine("the game font, 1 bit", 1, 0);
		TextLine("0123456789 colour 1", 2, 1);
		FbFrame(AA_VIEW_X, AA_VIEW_Y, AA_VIEW_W, AA_VIEW_H, C_FRAME);
		FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_STRIP);
		LP_TextBlit();
		LP_VideoPresent();
		continue;
#endif

		// The view: a 32 px grid, the ramp, the bars, and a frame on
		// its outermost pixels.
		for (x = 32; x < AA_VIEW_W; x += 32)
			FbBox(x, AA_VIEW_Y, 1, AA_VIEW_H, C_GRID);
		for (y = 32; y < AA_VIEW_H; y += 32)
			FbBox(AA_VIEW_X, AA_VIEW_Y + y, AA_VIEW_W, 1, C_GRID);
		for (x = 0; x < 16; ++x)
			FbBox(x * 16, 32, 16, 32, (uint8_t) x);
		for (x = 0; x < 8; ++x)
			FbBox(x * 32, 96, 32, 64, (uint8_t) (C_BAR0 + x));
		FbFrame(AA_VIEW_X, AA_VIEW_Y, AA_VIEW_W, AA_VIEW_H, C_FRAME);

		// The strip: its own colour and frame, and the pad's twelve
		// boxes, lit while held.
		FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_STRIP);
		FbFrame(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_FRAME);
		for (i = 0; i < 12; ++i)
			FbBox(22 + (int) i * 18, AA_STRIP_Y + 9, 14, 14,
			      (held & pad_bits[i]) ? C_HELD : C_DARK);

		// Overscan rulers, drawn last so nothing covers them: eight ticks
		// from each edge of the screen, 4 px apart (0, 4, ... 28 px in),
		// each longer than the one outside it, so the first one a
		// television shows says how much it hides. Top and bottom ticks
		// start at x = 96; the side ones hang from y = 66, in the clear
		// band between the ramp and the bars.
		for (i = 0; i < 8; ++i) {
			int d = (int) i * 4;

			FbBox(96, d, 8 + (int) i * 8, 1, C_FRAME);
			FbBox(96, LP_FB_H - 1 - d, 8 + (int) i * 8, 1, C_FRAME);
			FbBox(d, 66, 1, 6 + (int) i * 3, C_FRAME);
			FbBox(LP_FB_W - 1 - d, 66, 1, 6 + (int) i * 3, C_FRAME);
		}

		// Start: one note, held ten frames.
		if ((edges & GAMEPAD_BTN_START) && LP_SoundUp()) {
			if (note_left)
				LPS_NoteOff(0, 60);
			LPS_NoteOn(0, 60);
			note_left = 10;
		}
		if (note_left && --note_left == 0)
			LPS_NoteOff(0, 60);

		LP_VideoPresent();
	}
}
