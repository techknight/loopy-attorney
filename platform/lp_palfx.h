// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The original's CRAM colour-offset ramp, "AutoColRamOffsetSet"
// (registration sub_06027990, task 0x06027AF8):
// a per-channel 5-bit offset added to every entry of a CRAM
// bank with clamping (sub_06027844), stepped in 6.10 fixed point from
// `from` to `to` over `frames` V-blanks. The game tints the stage
// picture with it during play (the table 0x060671BE, sh_tint) and
// ramps the tint away as the reveal on a clear.
//
// The port keeps the ramp's arithmetic and applies the offsets to the
// photograph's entries of the merged palette.
//

#ifndef LP_PALFX_H
#define LP_PALFX_H

#include <stdint.h>

typedef struct {
	uint8_t active;
	uint16_t counter;       // +0x0E, frames run
	int16_t frames_max;     // +0x10: the ramp ends when counter reaches it
	int16_t frames[3];      // +0x16..+0x1A per channel
	int16_t cur[3];         // +0x1C..+0x20, 6.10 with the +0x200 bias
	int16_t step[3];        // +0x22..+0x26 per frame
} lp_colramp_t;

// sub_06027990(offset, count, frames, frames_g, frames_b, from, to):
// frames_g/frames_b of -1 mean `frames`.
void LP_ColRampStart(lp_colramp_t *r, int frames, int frames_g, int frames_b,
                     const int8_t from[3], const int8_t to[3]);

// The task's frame: advances the ramp and writes the offsets to apply
// (cur >> 10 per channel). Returns 0 once the ramp has ended (the task
// kills itself; the last offsets stay applied).
int LP_ColRampFrame(lp_colramp_t *r, int off[3]);

// sub_06027844's per-entry arithmetic on one Loopy RGB555 colour.
uint16_t LP_ColOffset(uint16_t rgb555, int dr, int dg, int db);

#endif
