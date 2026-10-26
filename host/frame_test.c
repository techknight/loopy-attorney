// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Selftest of the frame's upkeep (src/aa_frame.c): the random numbers, the
// screen fade's steps, the shake.

#include <string.h>

#include "aa_vm.h"

#include "check.h"
#include "port.h"

static AaDisplay display;
static AaScene scene;

static void Fresh(AaGlobals *g)
{
	memset(g, 0, sizeof *g);
	memset(&display, 0, sizeof display);
	memset(&scene, 0, sizeof scene);
	g->display = &display;
	g->scene = &scene;
	Port_Reset();
}

static void test_random(void)
{
	AaGlobals g;

	// Worked by hand from the routine: hi = (state * 3) >> 8, lo += hi.
	Fresh(&g);
	g.rng = 0x0100;
	CHECK(AaFrame_Random(&g) == 0x03 && g.rng == 0x0303);
	CHECK(AaFrame_Random(&g) == 0x0C && g.rng == 0x090C);
	CHECK(AaFrame_Random(&g) == 0x27 && g.rng == 0x1B27);
	// A state below 0x56 has no high byte to add: it never moves.
	g.rng = 0x0055;
	CHECK(AaFrame_Random(&g) == 0x55 && g.rng == 0x0055);
	// The original's seed is clear of them: 0x0D37 * 3 = 0x27A5.
	g.rng = AA_RNG_SEED;
	CHECK(AaFrame_Random(&g) == 0x5E && g.rng == 0x275E);
	g.rng = 0x0056;
	CHECK(AaFrame_Random(&g) == 0x57 && g.rng == 0x0157);
}

static unsigned FadeFrames(AaGlobals *g)
{
	unsigned frames = 0;

	while (g->fade_kind != 0 && frames < 1000) {
		AaFrame_Fade(g);
		++frames;
	}
	return frames;
}

static void Ask(AaGlobals *g, unsigned kind, unsigned period, unsigned step)
{
	g->fade_layers = 0x1F;
	g->fade_kind = (uint16_t) kind;
	g->fade_period = (uint8_t) period;
	g->fade_step = (uint8_t) step;
	g->fade_counter = 0;
}

static void test_fade(void)
{
	static const unsigned flash[] = { 24, 16, 8, 0 };
	AaGlobals g;
	unsigned i;

	// To black: 16 levels at one a frame, two frames, four frames.
	Fresh(&g);
	Ask(&g, 2, 1, 1);
	CHECK(FadeFrames(&g) == 16 && display.brightness == 16);
	CHECK(display.blend_control == (0x1F | 0xC0) && g.fade_counter == 0xFFFF);
	Ask(&g, 1, 2, 1);
	CHECK(FadeFrames(&g) == 32 && display.brightness == 0);
	CHECK(display.blend_control == 0x1D42 && display.blend_alpha == 0x071F);
	Ask(&g, 2, 4, 1);
	CHECK(FadeFrames(&g) == 64);

	// The white flash: a fade in from white by 8s, started at 0, wraps in
	// five bits to 24 (shown as full white), 16, 8, 0.
	Fresh(&g);
	Ask(&g, 3, 1, 8);
	for (i = 0; i < 4; ++i) {
		CHECK(g.fade_kind == 3);
		AaFrame_Fade(&g);
		CHECK(display.brightness == flash[i]);
		if (i < 3)
			CHECK(display.blend_control == (0x1F | 0xA0));
	}
	CHECK(g.fade_kind == 0 && display.blend_control == 0x1D42);

	// To white by 8s at two frames a step; a step of 0 ends at once at the
	// far end; kind 5 is a single step.
	Fresh(&g);
	Ask(&g, 4, 2, 8);
	CHECK(FadeFrames(&g) == 4 && display.brightness == 16);
	Fresh(&g);
	Ask(&g, 4, 1, 0);
	CHECK(FadeFrames(&g) == 1 && display.brightness == 16);
	display.brightness = 9;
	Ask(&g, 3, 1, 0);
	CHECK(FadeFrames(&g) == 1 && display.brightness == 0);
	Fresh(&g);
	Ask(&g, 5, 1, 6);
	CHECK(FadeFrames(&g) == 1 && display.brightness == 6 && g.fade_counter == 0xFFFF);

	// No fade asked for: nothing moves.
	Fresh(&g);
	display.brightness = 5;
	AaFrame_Fade(&g);
	CHECK(display.brightness == 5 && display.blend_control == 0);
}

static void test_shake(void)
{
	static const int limit[3] = { 1, 3, 7 };
	AaGlobals g;
	unsigned size, i;

	for (size = 0; size < 3; ++size) {
		int seen_neg = 0, seen_pos = 0;

		Fresh(&g);
		g.rng = 0x1234;
		g.flags1 = AA_GF1_SHAKING;
		g.shake_size = (uint8_t) size;
		g.shake_frames = 200;
		for (i = 0; i < 199; ++i) {
			AaFrame_Shake(&g);
			CHECK(g.shake_dx >= -limit[size] && g.shake_dx <= limit[size]);
			CHECK(g.shake_dy >= -limit[size] && g.shake_dy <= limit[size]);
			seen_neg |= g.shake_dx < 0 || g.shake_dy < 0;
			seen_pos |= g.shake_dx > 0 || g.shake_dy > 0;
		}
		CHECK(seen_neg && seen_pos && (g.flags1 & AA_GF1_SHAKING));
		// The last frame ends it: offsets zeroed, the layers put back.
		AaFrame_Shake(&g);
		CHECK(!(g.flags1 & AA_GF1_SHAKING) && g.shake_dx == 0 && g.shake_dy == 0);
		CHECK(port_trace.shake_ends == 1);
	}

	// Two draws a frame, x first; not shaking: none.
	Fresh(&g);
	g.rng = 0x0100;
	AaFrame_Shake(&g);
	CHECK(g.rng == 0x0100);
	g.flags1 = AA_GF1_SHAKING;
	g.shake_size = 2;
	g.shake_frames = 5;
	AaFrame_Shake(&g);
	CHECK(g.rng == 0x090C && g.shake_dx == 3 && g.shake_dy == -4);  // 0x03; 0x0C: -(12 & 7)

	// With picture 0x42 on screen the shake is vertical only.
	Fresh(&g);
	g.rng = 0x0100;
	g.flags1 = AA_GF1_SHAKING;
	g.shake_size = 2;
	g.shake_frames = 5;
	scene.picture = 0x42;
	AaFrame_Shake(&g);
	CHECK(g.shake_dx == 0 && g.shake_dy == -4);

	// The layers stand still through a shake (0x02019554-0x02019634):
	// the offsets kept as it starts are written back every frame, and put
	// back at its end -- the box's slide and layer 2 moved meanwhile do
	// not show. Under 0x42 layer 1's x is not written: the speed lines
	// run on, and the end puts it back too.
	Fresh(&g);
	display.layer1_x = 0x10;
	display.layer2_x = 0x20;
	display.text_scroll_y = 0;
	AaFrame_ShakeBegin(&g);
	g.flags1 = AA_GF1_SHAKING;
	g.shake_size = 1;
	g.shake_frames = 3;
	display.layer2_x = 0x30;
	display.text_scroll_y = 0x40;
	AaFrame_Shake(&g);
	CHECK(display.layer2_x == 0x20 && display.text_scroll_y == 0);
	scene.picture = 0x42;
	display.layer1_x = 0x18;
	AaFrame_Shake(&g);
	CHECK(display.layer1_x == 0x18 && display.layer2_x == 0x20);
	display.layer2_x = 0x50;
	AaFrame_Shake(&g);                      // the third frame: over
	CHECK(!(g.flags1 & AA_GF1_SHAKING));
	CHECK(display.layer1_x == 0x10 && display.layer2_x == 0x20 && display.text_scroll_y == 0);
	// A shake started while one runs keeps the first one's offsets.
	g.flags1 = AA_GF1_SHAKING;
	display.layer2_x = 0x60;
	AaFrame_ShakeBegin(&g);
	CHECK(g.layers_saved[2] == 0x20);
}

// sub_0201C288, worked by hand from the listing: white is 248 in eight
// bits, its luminance 248 << 10; the sepia 94, 85, 73 (>> 17 of 0x31,
// 0x2C, 0x26 times it); and the mix >> 8.
static void test_sepia(void)
{
	unsigned c[3];

	c[0] = c[1] = c[2] = 31;
	AaFrame_Sepia(c, 0);
	CHECK(c[0] == 30 && c[1] == 30 && c[2] == 30);        // 248 * 31 >> 8
	c[0] = c[1] = c[2] = 31;
	AaFrame_Sepia(c, 0x20);                                 // held to 0x1F
	CHECK(c[0] == 11 && c[1] == 10 && c[2] == 8);
	c[0] = c[1] = c[2] = 31;
	AaFrame_Sepia(c, 0x10);
	CHECK(c[0] == 20 && c[1] == 19 && c[2] == 19);
	c[0] = 31; c[1] = 0; c[2] = 0;
	AaFrame_Sepia(c, 0x1F);
	CHECK(c[0] == 3 && c[1] == 3 && c[2] == 2);
	c[0] = c[1] = c[2] = 0;
	AaFrame_Sepia(c, 0x1F);
	CHECK(c[0] == 0 && c[1] == 0 && c[2] == 0);
}

void test_frame(void)
{
	test_random();
	test_fade();
	test_shake();
	test_sepia();
}
