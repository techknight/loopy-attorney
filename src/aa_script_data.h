// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The packed script in the cartridge (src/aa_script_data.c).
//
// Buffer sizes are compile-time on this machine, so a caller wanting the
// resident section and one other needs AA_SCRIPT_RESIDENT_RAW and
// AA_SCRIPT_MAX_RAW from aa_script_gen.h -- the only two numbers out of
// that half-megabyte header anyone else should need.

#ifndef __AA_SCRIPT_DATA_H__
#define __AA_SCRIPT_DATA_H__

#include <stdint.h>

// Sections 0..n-1 are cases 1-4.
unsigned AaScript_Sections(void);

// How much room section `section` wants unpacked, or 0 if there is no
// such section.
unsigned AaScript_RawSize(unsigned section);

// Unpack a section. Returns the bytes written, or an AA_INFLATE_ERR_*.
int AaScript_Unpack(unsigned section, uint8_t *dst, unsigned cap);

#endif
