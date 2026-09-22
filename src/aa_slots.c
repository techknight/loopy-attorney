// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The four-slot layout Move and Talk share (src\aa_slots.h).

#include "aa_slots.h"

// The sixteen records' y, as the ROM has them: four groups of four,
// indexed by `count - 1`, and only the first `count` of each group is
// filled -- the rest are zero in the ROM and unreachable, because the
// caller never asks for an item past the count.
//
// **Transcribed from the table rather than computed.** The spacing is
// nearly regular -- 0x50, then +/-0x1C, then +/-0x28, then 0x20 apart --
// and a formula that fitted three groups and missed the fourth would be
// the sort of tidy-looking wrong this project keeps finding. Sixteen
// numbers are cheaper than a rule with an exception.
static const uint8_t slot_y[AA_SLOTS_MAX][AA_SLOTS_MAX] = {
	{ 0x50, 0x00, 0x00, 0x00 },
	{ 0x34, 0x6C, 0x00, 0x00 },
	{ 0x28, 0x50, 0x78, 0x00 },
	{ 0x20, 0x40, 0x60, 0x80 },
};

int AaSlots_Rect(unsigned x, unsigned count, unsigned item,
                 int16_t *rx, int16_t *ry, int16_t *rw, int16_t *rh)
{
	if (count == 0 || count > AA_SLOTS_MAX || item >= count)
		return 0;
	*rx = (int16_t) (x + AA_SLOT_X_BIAS);
	*ry = (int16_t) slot_y[count - 1][item];
	*rw = AA_SLOT_W;
	*rh = AA_SLOT_H;
	return 1;
}
