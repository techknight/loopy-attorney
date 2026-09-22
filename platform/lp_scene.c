// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The scene's background on the Loopy: AaPort_Background, for real.
//
// The reading behind this is notes\docs\render.md, and it comes to three
// things:
//
//   * the background goes in **BM0**, the 8bpp bitmap, because a BG cell
//     carries a two-bit palette slot -- 64 colours for a whole tile layer
//     -- and the game's backgrounds are 256-colour pictures;
//   * it is the framebuffer's **backdrop**, the image LP_FbClear()
//     restores, because everything else in a frame (characters, text,
//     sprites) composites over it and has to be able to undraw itself;
//   * palette indices **32 and up** are the picture's, 0..31 the text
//     layer's. That is not a compromise the port invented: no 8bpp
//     background in cases 1-4 uses an index below 32 (measured over all
//     54 of them; tools/aa_pack_gen.py refuses one that would).
//
// A 4bpp picture is carried 4bpp -- widening it in the pack would cost
// 24 KB a picture the size budget does not have -- and widened here, into
// the same buffer it was unpacked into. The unpack is placed at the
// buffer's **tail** so the widening walks forward out of the source it is
// overwriting: writing dst[2i] while reading src[i] is safe when the
// source starts past the middle, and the picture's own 4bpp data does
// exactly that (24,576 source bytes in a 57,344-byte buffer).
//
// What is NOT here: the wide pictures. Eleven of the set are 512x192 or
// 256x384 (notes\docs\gfx_formats.md, settled 2026-09-21), they need a
// scroll the port has not designed and a buffer it does not have, and
// the pack leaves them out -- so this traps on one rather than drawing
// something that is not the game.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_render.h"

#include "lp_anim.h"
#include "lp_clock.h"
#include "lp_fade.h"
#include "lp_port.h"
#include "lp_scene.h"
#include "lp_video.h"

// The image LP_FbClear() restores. The picture is 256x192 and the screen
// 256x224, so the last 32 rows -- the status strip's -- stay 0, which is
// transparent in BM0 and shows the VDP's backdrop colour.
static uint8_t backdrop[LP_FB_W * LP_FB_H];

static unsigned last_picture = 0xFFFFu;
static int last_result;
static uint32_t last_ms;
static unsigned loads;

unsigned LP_SceneLoads(void) { return loads; }
int LP_SceneLastResult(void) { return last_result; }
uint32_t LP_SceneLastMS(void) { return last_ms; }
unsigned LP_ScenePicture(void) { return last_picture; }
const uint8_t *LP_SceneBackdrop(void) { return backdrop; }

// The shake (opcode 27), which the core has already worked out for this
// frame: `shake_dx` and `shake_dy`, up to 1, 3 or 7 pixels by the size.
//
// **The vertical half is free** -- the Loopy's bitmap has a display shift
// register, so nothing is drawn twice and no pixel moves. The horizontal
// half has no register behind it: the only way to shift the bitmap
// sideways is `LP_FbBackdropScroll`, which restores the whole 57,344-byte
// surface every frame (about 25 ms on the console) and would cost more
// than the shake is worth. So **the port's shake is vertical**, and
// DIFFERENCES.md says so.
void LP_SceneShake(int dx, int dy)
{
	(void) dx;
	LP_FbDisplayShift(dy);
}

// The palette sits immediately after the pixels, in the Loopy's own colour
// order and the SH-1's byte order (tools/aa_pack_gen.py), so this is a
// plain read.
static void Palette(const uint8_t *at, unsigned colours, unsigned base)
{
	const uint16_t *pal = (const uint16_t *) (const void *) at;
	unsigned i;

	// Since D11 a picture's palette is exactly its own colours, however
	// many it has, and they start at `base`: the generator re-indexed
	// the pixels to match (tools/aa_pack_gen.py). Everything below is
	// the text layer's and the cast's.
	for (i = 0; i < colours; ++i)
		LP_PalSetFaded(base + i, pal[i]);
}

// 4bpp rows -> one byte a pixel, low nibble first (the order the DS packs
// them and tools/aa_gfx.py unpacks them), each pixel lifted into the
// picture's own palette bank.
static void Widen(uint8_t *dst, const uint8_t *src, unsigned pixels,
                  unsigned base)
{
	unsigned i;

	for (i = 0; i < pixels; i += 2) {
		uint8_t b = *src++;

		dst[i] = (uint8_t) (base + (b & 15u));
		dst[i + 1] = (uint8_t) (base + (b >> 4));
	}
}

// Whichever table the caller named.
static int Unpack(unsigned which, int overlay, uint8_t *dst, unsigned cap)
{
	return overlay ? AaPack_Overlay(which, dst, cap)
	               : AaPack_Picture(which, dst, cap);
}

// One loader for both, because an overlay **is** a background: op_46
// turns the background module's own layer on for it (notes\docs\render.md
// on the slot table, and the reading in tools/aa_pack_gen.py). All that
// differs is where the bytes come from, so `overlay` picks the table and
// everything below is shared.
static void LoadBackdrop(unsigned picture, int overlay)
{
	AaPackInfo info;
	unsigned base = AaPack_PaletteBase();
	unsigned pixels;
	uint32_t began;
	int n;

	picture &= 0x7FFFu;             // opcodes 1B and 55 carry a flag in bit 15
	if (!(overlay ? AaPack_OverlayInfo(picture, &info)
	              : AaPack_PictureInfo(picture, &info))) {
		last_picture = picture;
		last_result = AA_INFLATE_ERR_DATA;
		LP_PortTrap(overlay ? LP_TRAP_EFFECT : LP_TRAP_BACKGROUND);
		return;
	}

	began = LP_ClockMS();
	pixels = (unsigned) info.width * info.height;
	if (info.bpp == 8) {
		n = Unpack(picture, overlay, backdrop, sizeof backdrop);
	} else {
		// Unpacked at the tail, widened forward into the head.
		unsigned tail = (unsigned) sizeof backdrop - info.raw;

		n = Unpack(picture, overlay, backdrop + tail,
		           (unsigned) sizeof backdrop - tail);
		if (n >= 0) {
			Palette(backdrop + tail + pixels / 2, info.colours, base);
			Widen(backdrop, backdrop + tail, pixels, base);
		}
	}
	if (n >= 0 && info.bpp == 8)
		Palette(backdrop + pixels, info.colours, base);
	if (n >= 0 && pixels < sizeof backdrop)
		memset(backdrop + pixels, 0, sizeof backdrop - pixels);

	last_ms = LP_ClockMS() - began;
	last_picture = picture;
	last_result = n;
	if (n < 0) {
		LP_PortTrap(overlay ? LP_TRAP_EFFECT : LP_TRAP_BACKGROUND);
		return;
	}
	loads++;
	LP_FbBackdrop(backdrop);
	// **The same pointer every time**, because the picture is unpacked
	// into the same buffer -- so lp_video cannot tell the image changed
	// and the next clear would be a partial one, leaving whatever was on
	// the screen where nothing declared itself. It showed up the moment
	// the character stopped declaring itself: the judge in a black box
	// the size of his own bounding rectangle
	// (`screenshots\m4-under_2.png`).
	LP_FbTouchAll();
	// Every pixel moved, so whatever the object draw was keeping under
	// the character is not what is there now.
	LP_AnimBackdropChanged();
	// The picture's own colours went in through LP_PalSetFaded above, so
	// the fade's snapshot already holds them and the screen already has
	// them scaled by whatever is running -- which is what a scene
	// arriving during a fade out needs, and what the wholesale resync
	// that used to stand here could not do once the banner's dim existed
	// (it would have snapshotted the dimmed cast and compounded it).
}

void AaPort_Background(unsigned picture)
{
	LoadBackdrop(picture, 0);
}

// Opcode 46: one of two fixed overlays, by bit 0 of its argument. The
// scene's own scroll (+/-14, which src/aa_vm.c's Op46 sets) moves it, the
// same way it moves a wide background.
void AaPort_Overlay(unsigned which)
{
	LoadBackdrop(which, 1);
}
