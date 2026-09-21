// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// LZSS decoder for the cartridge's asset store (platform/lp_lz.c).
//

#ifndef __LP_LZ_H__
#define __LP_LZ_H__

#include <stdint.h>

// A compressed blob as the extractor emits it (src/aa_gen/).
typedef struct {
	uint32_t raw_len;
	uint32_t packed_len;
	const uint8_t *data;
} lp_lz_t;

// Unpack `raw_len` bytes of `src` into `dst`. dst must hold raw_len bytes
// and must not overlap src.
void LP_LzDecode(uint8_t *dst, const uint8_t *src, uint32_t raw_len);

static inline void LP_LzUnpack(uint8_t *dst, const lp_lz_t *blob)
{
	LP_LzDecode(dst, blob->data, blob->raw_len);
}

#endif
