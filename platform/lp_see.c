// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The see-through dialogue box: a palette swap part-way down the screen
// (IRQ0), armed by platform/lp_video.c in each blank.

#include <stdint.h>

#include "loopy.h"

#include "lp_platform.h"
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
// the box, and back as it reaches the box's bottom edge. The box's top and
// bottom edge rows are its own solid art (entries 0-15), so the 240 words
// can go in while those rows are drawn. The seen-through colours are made
// once a palette change, not once a frame.
#define SEE_FIRST 16u                   // the text's and the box's bank stay
#define SEE_HCMP 0x101u                 // the line's last pixel: into its blank

static uint16_t pal_see[0x100];
static volatile uint8_t see_state;      // 0: the swap is next, 1: the restore
static volatile uint16_t see_top, see_bottom;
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

// IRQ0, twice a field while the box is see-through: at the line before
// the box, the seen-through entries; at the line before its bottom edge,
// the plain ones again.
__attribute__((interrupt_handler)) LP_RAMFUNC void LP_SeeISR(void)
{
	const uint16_t *src = see_state ? shadow : pal_see;
	volatile uint16_t *dst = VDP.PALETTE;
	unsigned i;

	for (i = SEE_FIRST; i < 0x100u; i += 4u) {
		dst[i] = src[i];
		dst[i + 1u] = src[i + 1u];
		dst[i + 2u] = src[i + 2u];
		dst[i + 3u] = src[i + 3u];
	}
	if (see_state) {
		see_state = 0;
		VDP.IRQ0_VCMP = see_top;
	} else {
		see_state = 1;
		VDP.IRQ0_VCMP = see_bottom;
	}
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
		if (see_stale)
			SeeMake();
		see_state = 0;
		see_top = (uint16_t) (see_want - 1);
		see_bottom = (uint16_t) (see_want + 56 - 1);
		VDP.IRQ0_HCMP = SEE_HCMP;
		VDP.IRQ0_VCMP = see_top;
		if (!see_was)
			VDP.IRQ0_NMI_CTRL = IRQ0_ENABLE | IRQ0_VCMP_ENABLE;
		see_was = 1;
		return;
	}
	if (see_was) {
		VDP.IRQ0_NMI_CTRL = 0;
		if (see_state && !palette_written)
			for (i = SEE_FIRST; i < 0x100u; ++i)
				VDP.PALETTE[i] = pal_shadow[i];
		see_state = 0;
		see_was = 0;
	}
}
