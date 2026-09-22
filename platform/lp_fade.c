// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The screen fade.
//
// On the DS this is hardware: `sub_02017E54` sets a kind and the display
// record's **brightness** (`+0x4C`) runs 0..0x10 while `blend_control`
// says which way -- `| 0xC0` towards black, `| 0xA0` towards white
// (src/aa_frame.c, transcribed from `sub_02017ADC`). The core already
// steps all of that; nothing was missing but the part that makes the
// screen actually change.
//
// The Loopy has no master-brightness register, so the port does it in the
// palette, which is where LoopyPuzzleBobble's fades live too. Each frame:
//
//     black:  c' = c * (0x10 - brightness) / 0x10
//     white:  c' = c + (0x1F - c) * brightness / 0x10
//
// per five-bit channel, against a **snapshot** of the palette as its
// writers left it -- scaling the live palette would compound, and two
// frames in the picture would be black.
//
// The snapshot is taken when the palette is known good: whenever the
// fade is idle (every frame at brightness 0), when a fade starts, and
// when a background is loaded. What that leaves is a character or window
// palette uploaded *during* a fade, which keeps the colours it had when
// the fade began until the fade ends -- for the sixteen frames of a fade,
// over art that is on its way to black or white, and it goes right again
// the moment the fade is over.
//

#include <stdint.h>

#include "aa_vm.h"

#include "lp_fade.h"
#include "lp_video.h"

#define LEVELS 0x10u

static uint16_t base[256];
static unsigned applied;                // the level the palette carries
static unsigned resyncs, fades;

unsigned LP_FadeResyncs(void) { return resyncs; }
unsigned LP_FadeCount(void) { return fades; }
unsigned LP_FadeLevel(void) { return applied; }

void LP_FadeResync(void)
{
	unsigned i;

	for (i = 0; i < 256; ++i)
		base[i] = LP_PalGet(i);
	resyncs++;
}

// sub_02017E54(kind, ...). The core keeps the kind, the counter and the
// step; all the port needs from the call is that the palette in hand is
// the one to fade from.
void AaPort_Fade(unsigned kind, unsigned layers)
{
	(void) kind;
	(void) layers;
	LP_FadeResync();
	fades++;
}

static uint16_t Scale(uint16_t rgb, unsigned level, int white)
{
	unsigned r = (rgb >> 10) & 31u, g = (rgb >> 5) & 31u, b = rgb & 31u;

	if (white) {
		r += ((31u - r) * level) / LEVELS;
		g += ((31u - g) * level) / LEVELS;
		b += ((31u - b) * level) / LEVELS;
	} else {
		unsigned keep = LEVELS - level;

		r = (r * keep) / LEVELS;
		g = (g * keep) / LEVELS;
		b = (b * keep) / LEVELS;
	}
	return (uint16_t) ((r << 10) | (g << 5) | b);
}

void LP_FadeApply(const AaDisplay *d)
{
	unsigned level = d ? d->brightness : 0u;
	int white = d && (d->blend_control & 0xE0u) == 0xA0u;
	unsigned i;

	if (level > LEVELS)
		level = LEVELS;
	if (!level) {
		// Idle: the palette on the screen is the truth, so keep it.
		if (applied) {
			for (i = 0; i < 256; ++i)
				LP_PalSet(i, base[i]);
			applied = 0;
		}
		LP_FadeResync();
		return;
	}
	if (level == applied)
		return;                         // already on the screen
	for (i = 0; i < 256; ++i)
		LP_PalSet(i, Scale(base[i], level, white));
	applied = level;
}
