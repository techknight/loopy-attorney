// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The layer-2 picture**: whatever the game puts on the layer above the
// background. Two things ever do -- the gavel's burst (sub-commands 11
// and 13, 203 uses in cases 1-4) and opcode 46's two overlays -- and they
// are the same layer, which is why they are one file.
//
// ## How that was settled, because it was got wrong first
//
// `sub_0205D5C0` loads the gavel's tiles to **`0x0210B000`**, and
// `sub_0201E360` -- the background module's own set-up -- uploads one of
// its **two** full-screen tile sets from that very buffer through slot
// `0x14`. The other goes through `0x15`. So:
//
//     slot 0x14  <->  BG2  <->  AA_DF_LAYER_2 (0x400)
//     slot 0x15  <->  BG3  <->  AA_DF_LAYER_1 (0x800)
//
// and the DS draws a background across **both**, with BG2 the half the
// gavel and the overlays take over. `Op1F` says the same thing in the
// other direction: "the layer the gavel uses goes off and the one below
// it on".
//
// `op_46` then reads exactly as the gavel does -- BG2 on, 16 colours,
// scroll 0,0 -- with one extra: **bit 5 of its argument turns BG3 off**
// as well, which is the only time the layer below is taken away.
//
// **The first version of the overlay replaced the backdrop**, on the
// reading that op_46 turned "the background module's own layer" on. It
// does, but that layer is one of two, and what shows through an
// overlay's transparent middle is the other one. The rendered art said
// so before the hardware could: both overlays have a hole across the
// figure (`screenshots\ref-ds-overlay-0.png`), and a picture meant to
// replace a background does not have a hole in it.
//
// ## What the port does
//
// The port composites the whole background into BM0 as one backdrop --
// both DS layers' worth -- so a layer-2 picture goes **over** it with
// colour 0 transparent, which is how every other surface here
// composites. Where the DS shows BG3 through the hole, the port shows
// its backdrop, which is the same picture and more of it.
//
// When AA_DF_LAYER_1 is clear -- op_46's bit 5 -- the DS has nothing
// behind, so the port fills the transparent parts with black rather than
// showing a background the original has just taken away.
//
// The gavel's blend is the one deviation, and DIFFERENCES.md carries it.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_vm.h"

#include "lp_anim.h"
#include "lp_fade.h"
#include "lp_layer2.h"
#include "lp_port.h"
#include "lp_video.h"
#include "aa_screen.h"

#define W 256
#define H 192

// 4bpp, so half a byte a pixel, with the palette after the pixels as
// every other asset in the pack has it.
static uint8_t picture[W * H / 2 + 32];
static int loaded;
static unsigned loads;
static int last_result;
static int shown;

unsigned LP_Layer2Loads(void) { return loads; }
int LP_Layer2LastResult(void) { return last_result; }
int LP_Layer2Loaded(void) { return loaded; }

// The sixteen colours go in at `base`, through the fade, so a picture
// that arrives during one is lit like the scene it is over.
static void Palette(unsigned base)
{
	const uint8_t *pal = picture + W * H / 2;
	unsigned i;

	for (i = 0; i < 16u; ++i)
		LP_PalSetFaded(base + i,
		               (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]));
}

// sub_0205D5C0. The display flags are the core's; this only has the
// picture ready for the frame the blow lands on -- 22 frames later, which
// is why the unpack's 55 ms on LoopyMSE has never been the problem.
void AaPort_GavelLoad(void)
{
	last_result = AaPack_Gavel(picture, (unsigned) sizeof picture);
	loaded = last_result >= 0;
	if (!loaded)
		return;
	loads++;
	LP_AnimLayer2Bank(1);
	Palette(LP_AnimLayer2Base());
}

// Sub-commands 0F and 12: the layer emptied. The core clears
// AA_DF_LAYER_2 around this and LP_Layer2Draw draws nothing without it,
// so all this does is let go of the picture.
void AaPort_GavelClear(void)
{
	loaded = 0;
	LP_AnimLayer2Bank(0);
}

// **A picture load takes the layer down too.** BG2 is the background
// module's own layer as much as the gavel's (sub_0201E360 builds its
// map there and the loader writes the picture's tiles through it,
// notes\docs\render.md), so on the DS the burst lasts until the next
// picture arrives -- which is how case 1's opening gavel goes: sub-
// command 0x11 leaves the layer on, blended, and {1B 0008} forty frames
// later replaces it. Nothing in the script clears it (no 0x0F, no 47),
// and the port kept drawing it over the whole trial (2026-09-24).
// Its colours again, into the bank it holds, when the court record has
// had the objects' banks (platform/lp_record.c).
void LP_Layer2Repalette(void)
{
	if (loaded)
		Palette(LP_AnimLayer2Base());
}

void LP_Layer2Drop(void)
{
	loaded = 0;
	LP_AnimLayer2Bank(0);
}

// Opcode 46: one of two fixed overlays, by bit 0 of its argument. Same
// layer, same palette bank, same draw -- the core has already set
// AA_DF_LAYER_2 and, on bit 5, cleared AA_DF_LAYER_1.
void AaPort_Overlay(unsigned which)
{
	last_result = AaPack_Overlay(which, picture, (unsigned) sizeof picture);
	loaded = last_result >= 0;
	if (!loaded) {
		LP_PortTrap(LP_TRAP_EFFECT);
		return;
	}
	loads++;
	LP_AnimLayer2Bank(1);
	Palette(LP_AnimLayer2Base());
}

// Over the backdrop, under the dialogue box, once a frame while the core
// says the layer is on.
void LP_Layer2Draw(const AaDisplay *d)
{
	uint8_t *fb = LP_Fb();
	unsigned base = LP_AnimLayer2Base();
	int below = d && (d->flags & AA_DF_LAYER_1);
	unsigned y;

	if (!d || !(d->flags & AA_DF_LAYER_2) || !loaded) {
		if (shown) {
			// It was up last frame and is not now, so the whole
			// view has to come back from the backdrop.
			LP_FbTouch(0, 0, W, H);
			shown = 0;
		}
		return;
	}
	for (y = 0; y < H; ++y) {
		const uint8_t *src = &picture[y * (W / 2)];
		uint8_t *dst = &fb[y * LP_FB_W];
		unsigned x;

		for (x = 0; x < W; x += 2) {
			uint8_t b = *src++;

			if (b & 15u)
				dst[x] = (uint8_t) (base + (b & 15u));
			else if (!below)
				dst[x] = 0;
			if (b >> 4)
				dst[x + 1] = (uint8_t) (base + (b >> 4));
			else if (!below)
				dst[x + 1] = 0;
		}
	}
	LP_FbTouch(0, 0, W, H);
	shown = 1;
}
