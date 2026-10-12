// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The see-through dialogue box: a palette swap part-way down the screen
// (IRQ0), armed by platform/lp_video.c in each blank.

#include <stdint.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_scene.h"
#include "lp_video.h"

#ifndef LP_BOX_SEE
#define LP_BOX_SEE 0
#endif

// -- the see-through box (LP_BOX_SEE) -----------------------------------------
//
// The DS blends its dialogue box with the scene under it: the box at full
// weight plus seven sixteenths of what lies below (BLDCNT 0x1D42, BLDALPHA
// 0x071F), so the plan's window, a character's hands, show dimly through.
// The Loopy cannot blend a bitmap with itself, but it can change its
// palette part-way down the screen. So while the box is up and nothing is
// drawn over it, its inside is left undrawn and the scene shows there, and
// IRQ0 swaps the palette's entries 16-255 (everything but the text's and
// the box's own bank) for their seen-through colours as the beam reaches
// the box, and back as it reaches the box's bottom edge. The seen-through
// colours are made once a palette change, not once a frame.
//
// **Only in the horizontal blanks.** A palette write while a line is
// being drawn puts snow on that line on the console (the user's CRT,
// perf28: a ring of coloured dots along the box's edges; LoopyMSE shows
// none). A blank is 84 pixel times, about 250 CPU cycles, so the words go
// a blank at a time: IRQ0 at the blank's start (HCOUNT 0x1AC, where the
// line counter has already moved to the coming line) of the box's first
// line, then on every line while the copy lasts, each writing until the
// counter says the line is about to begin. The box's top and bottom edge
// rows are its own solid art (entries 0-15), eight lines each: the copy
// is spread over those, where a half-changed palette shows nothing.
// Only the entries the scene uses go: the characters' banks (16-79) and
// the picture's colours.
#define SEE_FIRST 16u                   // the text's and the box's bank stay
#define SEE_BANKS_END 80u               // the characters' four banks end here
#define SEE_HBLANK 0x1ACu               // HCOUNT at a blank's start (NTSC)
#define SEE_HSTOP 0x1F4u                // and past this the line is too near
#define SEE_MIN 8u                      // words a line whatever the counter says

static uint16_t pal_see[0x100];
// 0: the swap is next, 1: swapping; 2: the restore is next, 3: restoring.
static volatile uint8_t see_state;
static volatile uint16_t see_top, see_bottom, see_next, see_end;
static int see_want = -1, see_was;      // the frame's box top, or -1
static unsigned see_body = 0x100u, see_body_made = 0x100u;
static uint16_t see_body_rgb;
static uint8_t see_stale = 1;
static const uint16_t *shadow;     // lp_video.c's palette shadow

void LP_VideoSee(int top, unsigned body)
{
	see_want = LP_BOX_SEE ? top : -1;
	see_body = body & 0xFFu;
}

// Box + 7/16 of the colour under it, a channel at a time, clamped.
static uint16_t SeeOne(uint16_t box, uint16_t c)
{
	unsigned r = ((box >> 10) & 31u) + ((((c >> 10) & 31u) * 7u) >> 4);
	unsigned g = ((box >> 5) & 31u) + ((((c >> 5) & 31u) * 7u) >> 4);
	unsigned b = (box & 31u) + (((c & 31u) * 7u) >> 4);

	return (uint16_t) ((r > 31u ? 31u : r) << 10 | (g > 31u ? 31u : g) << 5
	                   | (b > 31u ? 31u : b));
}

static void SeeMake(void)
{
	unsigned i;

	see_body_rgb = shadow[see_body];
	for (i = SEE_FIRST; i < 0x100u; ++i)
		pal_see[i] = SeeOne(see_body_rgb, shadow[i]);
	see_body_made = see_body;
	see_stale = 0;
}

// IRQ0 at a blank's start: the box's first line's (the swap begins), each
// line's while a copy lasts, its bottom edge's first (the restore).
__attribute__((interrupt_handler)) LP_RAMFUNC void LP_SeeISR(void)
{
	volatile uint16_t *dst = VDP.PALETTE;
	const uint16_t *src;
	unsigned i, end = see_end, n = 0;

	if (see_state == 0u || see_state == 2u) {
		see_state = (uint8_t) (see_state + 1u);
		see_next = SEE_FIRST;
		VDP.IRQ0_NMI_CTRL = IRQ0_ENABLE;        // every line, for now
	}
	src = see_state == 1u ? pal_see : shadow;
	i = see_next;
	for (;;) {
		dst[i] = src[i];
		dst[i + 1u] = src[i + 1u];
		dst[i + 2u] = src[i + 2u];
		dst[i + 3u] = src[i + 3u];
		i += 4u;
		n += 4u;
		if (i >= end)
			break;
		if (n >= SEE_MIN) {
			unsigned h = VDP.HCOUNT & 0x1FFu;

			// (0x100 is LoopyMSE's whole blank: it keeps only the
			// counter's top bit. The console's goes 0x101 to 0x1AC.)
			if ((h < SEE_HBLANK || h >= SEE_HSTOP) && h != 0x100u)
				break;
		}
	}
	see_next = (uint16_t) i;
	if (i < end)
		return;
	if (see_state == 1u) {
		see_state = 2;
		VDP.IRQ0_VCMP = see_bottom;
	} else {
		see_state = 0;
		VDP.IRQ0_VCMP = see_top;
	}
	VDP.IRQ0_NMI_CTRL = IRQ0_ENABLE | IRQ0_VCMP_ENABLE;
}

// In the blank, with the page this frame drew going up: the swap armed
// for its box, or put away -- and the plain palette back whole if a field
// ended with the seen-through one up.
void LP_SeeArm(int palette_written, const uint16_t *pal_shadow, int shaken)
{
	unsigned i;

	shadow = pal_shadow;
	if (palette_written || see_body != see_body_made
	    || pal_shadow[see_body] != see_body_rgb)
		see_stale = 1;
	// Not while the view is shaken: the box's rows move with it and the
	// swap's lines would fall in its see-through part.
	if (see_want >= 8 && !shaken) {
		unsigned end = LP_ScenePaletteEnd();

		if (see_stale)
			SeeMake();
		// A field that ended mid-copy left a mixed palette: whole again.
		if (see_state != 0u && !palette_written)
			for (i = SEE_FIRST; i < 0x100u; ++i)
				VDP.PALETTE[i] = pal_shadow[i];
		if (end < SEE_BANKS_END)
			end = SEE_BANKS_END;
		see_end = (uint16_t) (end > 0x100u ? 0x100u : (end + 3u) & ~3u);
		see_state = 0;
		see_top = (uint16_t) see_want;              // its blank is that line's
		see_bottom = (uint16_t) (see_want + 56);    // the bottom edge's first line
		VDP.IRQ0_HCMP = SEE_HBLANK;
		VDP.IRQ0_VCMP = see_top;
		VDP.IRQ0_NMI_CTRL = IRQ0_ENABLE | IRQ0_VCMP_ENABLE;
		see_was = 1;
		return;
	}
	if (see_was) {
		VDP.IRQ0_NMI_CTRL = 0;
		if (see_state != 0u && !palette_written)
			for (i = SEE_FIRST; i < 0x100u; ++i)
				VDP.PALETTE[i] = pal_shadow[i];
		see_state = 0;
		see_was = 0;
	}
}
