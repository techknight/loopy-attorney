// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The sticker printer, through the boot BIOS (the port's own; DIFFERENCES.md,
// "Stickers").
//
// The print window is fixed by the BIOS: 256 dots wide by 241 lines, one byte
// per pixel at a 256-byte stride, resolved through a 256-entry RGB555
// palette. Only the first 224 lines reach the sticker.
//

#ifndef __LP_PRINT_H__
#define __LP_PRINT_H__

#include <stdint.h>

#define LP_PRINT_W 256
#define LP_PRINT_H 241
#define LP_PRINT_SHOWN 224              // the lines the sticker carries

// Result codes from the BIOS.
enum {
	LP_PRINT_OK        = 0,
	LP_PRINT_FAILED    = 1,
	LP_PRINT_NO_SEAL   = 2,
	LP_PRINT_CANCELLED = 3,
	LP_PRINT_JAM       = 4,
	LP_PRINT_HOT       = 5,
};

// bios_getSealType(): 0 = no cassette, 1 = the standard XS-11 (and what the
// XS-14 four-up reports), 3 = the XS-31 VHS spine cassette.
#define LP_SEAL_NONE 0
#define LP_SEAL_VHS  3
int LP_PrintSealType(void);

// Print one LP_PRINT_W x LP_PRINT_H buffer of palette indices with
// `palette` (256 RGB555 entries), both in work RAM. Blocks for the whole
// print -- seconds on hardware.
//
// The print disturbs the controller scan, the timer and the VDP's mode;
// all three are set up again before this returns, and the next present
// sends the pages, palette and sprites again.
int LP_PrintSticker(const uint8_t *pixels, uint16_t *palette);

#endif
