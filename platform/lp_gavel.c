// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The gavel's burst: the full-screen flash that goes over the scene when
// the judge's gavel lands (sub-commands 11 and 13, 203 uses in cases 1-4).
//
// It is not a gavel. `sub_0205D5C0` builds a **radial burst** -- teal
// behind, spokes of grey and white radiating from the centre
// (`screenshots\ref-ds-gavel-art.png`, rendered out of the ROM before a
// line of this was written) -- and the DS shows it over the scene while
// `AA_DF_LAYER_2` is set, fading it out by running the blend's weight
// down (src/aa_fx.c, GavelAway).
//
// ## What the DS does, and what this does instead
//
// `GAVEL_BLEND_CONTROL 0x1946` is first target BG1 and BG2, **alpha**,
// second target BG0, BG3 and OBJ; `GAVEL_BLEND_ALPHA 0x0F18` is EVA 0x18
// (the hardware takes it as 16) and EVB 0x0F. So the DS shows
//
//     the burst * 16/16  +  the scene * 15/16,  clamped
//
// -- an **additive flash**, with the light spokes clipping to white and
// the scene showing through the teal.
//
// A compositing port cannot add two indexed pixels: the sum is not an
// index, and the table that would turn it into one is 256 x 16 entries
// rebuilt at every scene change, which is hundreds of thousands of
// nearest-colour searches on an SH-1. So the port draws the burst as a
// **masked overlay** -- the spokes over the scene, the burst's own colour
// 0 left transparent -- which is how every other surface here composites,
// and fades it by scaling its sixteen palette entries as the blend's
// weight comes down. `DIFFERENCES.md` carries the entry.
//
// ## The palette, and what it costs
//
// Sixteen colours, in the **last of the cast's three banks** (D11,
// platform/lp_anim.h). A blow is a full-screen flash over a scene with at
// most a character and its objects up, and platform/lp_anim.c already
// counts an object that goes without a bank rather than drawing it in
// somebody else's colours -- so borrowing the bank degrades in a way that
// is visible in the strip rather than wrong on the screen.
//
// ## The RAM, and why this could not be written until now
//
// The burst is 24,576 bytes unpacked and has to stay there while it is on
// screen, because `LP_FbClear()` puts the backdrop back under anything
// that declared a touch. Until the script's two section buffers came down
// -- 272,462 bytes, 56% of this ROM's RAM (src/aa_script_data.c) -- there
// was nowhere to put it.
//
// Timing was never the problem: `GavelBegin` loads the art at step 0 and
// the first blow is at frame 0x16, which is 366 ms, and this unpacks in
// about 55 on LoopyMSE and 95-115 on the console. The original gives
// itself the same 22 frames for the same reason.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_vm.h"

#include "lp_fade.h"
#include "lp_gavel.h"
#include "lp_video.h"
#include "aa_screen.h"

#define W 256
#define H 192

// 4bpp, so half a byte a pixel. The palette follows the pixels, as it does
// in every other asset the pack carries.
static uint8_t burst[W * H / 2 + 32];
static int loaded;
static unsigned loads;
static int last_result;
static int shown;                       // drawn into the frame right now

unsigned LP_GavelLoads(void) { return loads; }
int LP_GavelLastResult(void) { return last_result; }
int LP_GavelLoaded(void) { return loaded; }

// sub_0205D5C0. The display flags are the core's; all this does is have
// the picture ready for the frame the blow lands on.
void AaPort_GavelLoad(void)
{
	unsigned base = AaPack_GavelBase();
	const uint8_t *pal;
	unsigned i;

	last_result = AaPack_Gavel(burst, (unsigned) sizeof burst);
	loaded = last_result >= 0;
	if (!loaded)
		return;
	loads++;
	// The palette sits just past the pixels, already in the Loopy's
	// colour order as big-endian halfwords -- and it goes in through the
	// fade, so a burst that lands during one is lit like the scene it is
	// flashing over (platform/lp_fade.c).
	pal = burst + W * H / 2;
	for (i = 0; i < 16u; ++i)
		LP_PalSetFaded(base + i,
		               (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]));
}

// Sub-commands 0F and 12: the layer emptied. The core clears
// AA_DF_LAYER_2 around this, and LP_GavelDraw draws nothing without it,
// so all this does is let go of the picture.
void AaPort_GavelClear(void)
{
	loaded = 0;
}

// Over the scene, under the dialogue box, once a frame while the core says
// the layer is on. Colour 0 is the burst's own background and is left
// transparent, which is the deviation the header describes.
void LP_GavelDraw(const AaDisplay *d)
{
	uint8_t *fb = LP_Fb();
	unsigned base = AaPack_GavelBase();
	unsigned y;

	if (!d || !(d->flags & AA_DF_LAYER_2) || !loaded) {
		if (shown) {
			// It was up last frame and is not now: the whole view
			// has to come back from the backdrop.
			LP_FbTouch(0, 0, W, H);
			shown = 0;
		}
		return;
	}
	for (y = 0; y < H; ++y) {
		const uint8_t *src = &burst[y * (W / 2)];
		uint8_t *dst = &fb[y * LP_FB_W];
		unsigned x;

		for (x = 0; x < W; x += 2) {
			uint8_t b = *src++;

			if (b & 15u)
				dst[x] = (uint8_t) (base + (b & 15u));
			if (b >> 4)
				dst[x + 1] = (uint8_t) (base + (b >> 4));
		}
	}
	LP_FbTouch(0, 0, W, H);
	shown = 1;
}
