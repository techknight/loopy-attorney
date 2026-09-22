// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The cartridge's asset pack: what is in it, and getting one out.
//
// tools/aa_pack_gen.py writes the pack and its index; this is the only
// thing that includes the index, exactly as src/aa_script_data.c is the
// only thing that includes the script (the rule matters more here: the
// pack is over a megabyte).
//
// A picture comes out of the pack **ready for BM0**: plain rows, no tiles,
// and its palette -- already in the Loopy's own colour order, as
// big-endian halfwords -- immediately after the pixels. The pixels-first
// order is deliberate: unpacking at the head of a backdrop buffer leaves
// the image exactly where the bitmap wants it, and nothing has to move
// 48 KB after a scene change.
//
// Palette indices below AA_PACK_PAL_BASE (32) belong to the text layer.
// No 8bpp background in cases 1-4 uses one -- measured over all of them,
// and the generator refuses a picture that would -- so the port's text
// bank costs the picture nothing (notes\docs\render.md).
//

#ifndef __AA_PACK_H__
#define __AA_PACK_H__

#include <stdint.h>

typedef struct AaPackInfo {
	uint32_t raw;                   // pixels + palette, unpacked
	uint16_t width;
	uint16_t height;
	uint16_t colours;               // palette entries: 16 or 256
	uint8_t bpp;                    // 4 or 8
} AaPackInfo;

// The first palette index a picture may use; below it is the text layer's.
unsigned AaPack_PaletteBase(void);

// The largest asset in the pack, unpacked: what a buffer has to hold.
unsigned AaPack_MaxRaw(void);

// How many picture IDs there are (the game's own numbering, holes and
// all). A bring-up ROM walks these and asks AaPack_PictureInfo which of
// them the pack actually carries.
unsigned AaPack_PictureCount(void);

// -> 1 when the pack carries this picture, filling `out`; 0 when it does
// not. A picture can be absent because the port has no place for it yet
// (the 512x192 and 256x384 ones), which is a trap at the call site rather
// than something to draw around.
int AaPack_PictureInfo(unsigned picture, AaPackInfo *out);

// Unpack picture `picture` into dst[0..cap). Returns the bytes written or
// one of src/aa_inflate.h's negative errors (AA_INFLATE_ERR_DATA when the
// pack does not carry it).
int AaPack_Picture(unsigned picture, uint8_t *dst, unsigned cap);

#endif
