// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// LZSS decoder for the cartridge's asset store (tools/sh_lz.py is the
// encoder and the reference decoder).
//
//   flag byte: 8 tokens, MSB first; 1 = literal byte, 0 = match
//   match:     dddddddd dddd llll -> distance d+1 (1..4096), length l+3 (3..18)
//
// The raw length is the caller's to know. Runs from work RAM: a scene
// load unpacks 60-80 KB, and the cartridge's two wait states would
// triple the cost of the loop (lp_platform.h, LP_RAMFUNC).
//

#include <stdint.h>

#include "lp_platform.h"
#include "lp_lz.h"

LP_RAMFUNC
void LP_LzDecode(uint8_t *dst, const uint8_t *src, uint32_t raw_len)
{
	uint8_t *end = dst + raw_len;
	unsigned flags = 0;
	unsigned nbits = 0;

	while (dst < end) {
		if (nbits == 0) {
			flags = *src++;
			nbits = 8;
		}
		if (flags & 0x80) {
			*dst++ = *src++;
		} else {
			unsigned b0 = *src++;
			unsigned b1 = *src++;
			unsigned dist = ((b0 << 4) | (b1 >> 4)) + 1;
			unsigned len = (b1 & 15) + 3;
			const uint8_t *s = dst - dist;

			// Byte by byte, forwards: a match may overlap its own
			// output (distance 1 is a run).
			while (len--)
				*dst++ = *s++;
		}
		flags <<= 1;
		--nbits;
	}
}
