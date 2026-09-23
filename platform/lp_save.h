// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Battery-backed save RAM.
//

#ifndef __LP_SAVE_H__
#define __LP_SAVE_H__

#include <stdint.h>

// Fixed block offsets within SRAM: one block, the port's save record
// (platform/lp_port.c: the part, the progress and the places a
// section-end save keeps; notes\docs\save.md, decision D24).
#define LP_SAVE_OFF_RECORD 0x0000

// Returns 0 (dst untouched) unless a block of exactly this length was
// previously written at this offset.
int LP_SaveRead(uint32_t offset, void *dst, uint16_t len);
void LP_SaveWrite(uint32_t offset, const void *src, uint16_t len);

#endif
