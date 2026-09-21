// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Decoder for the cartridge's asset store: raw DEFLATE (RFC 1951), no zlib
// or gzip wrapper.
//
// The game's art and script do not fit the Loopy's 4 MB cartridge window
// under a plain LZ (tools/aa_census.py has the numbers); LZ77 with Huffman
// coding does. Standard DEFLATE is used rather than a format of our own so
// that the build tools can pack with Python's zlib and nothing else.
//
// An asset is unpacked whole into work RAM, so the output buffer is the
// window: a match may reach back as far as the format allows (32768 bytes)
// and there is no separate window to keep. Nothing is allocated; the Huffman
// tables are static (about 3.3 KB), so the decoder is not re-entrant -- it
// is called from the main loop only.
//

#ifndef __AA_INFLATE_H__
#define __AA_INFLATE_H__

#include <stdint.h>

#define AA_INFLATE_ERR_INPUT  (-1)   // the stream ends before its last block does
#define AA_INFLATE_ERR_OUTPUT (-2)   // the data does not fit dst_cap
#define AA_INFLATE_ERR_DATA   (-3)   // not a valid DEFLATE stream

// Unpacks src[0..src_len) into dst. Returns the number of bytes written, or
// one of the errors above (dst may then hold a partial result).
int aa_inflate(const uint8_t *src, unsigned src_len, uint8_t *dst,
               unsigned dst_cap);

#endif
