// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// AutoColRamOffsetSet, transcribed.
//

#include "lp_palfx.h"

// sub_06027990: the record's fields. The steps are ((to - from) << 10) /
// frames per channel (sub_06052168, a signed 32-bit division), computed
// before the +0x200 bias goes onto the current values.
void LP_ColRampStart(lp_colramp_t *r, int frames, int frames_g, int frames_b,
                     const int8_t from[3], const int8_t to[3])
{
	int i, mx;

	if (frames_g == -1)
		frames_g = frames;
	if (frames_b == -1)
		frames_b = frames;
	mx = frames_g > frames ? frames_g : frames;
	if (frames_b > mx)
		mx = frames_b;
	r->active = 1;
	r->counter = 0;
	r->frames_max = (int16_t) mx;
	r->frames[0] = (int16_t) frames;
	r->frames[1] = (int16_t) frames_g;
	r->frames[2] = (int16_t) frames_b;
	for (i = 0; i < 3; ++i) {
		int f = r->frames[i];

		r->cur[i] = (int16_t) (from[i] << 10);
		r->step[i] = (int16_t) (f ? ((to[i] << 10) - (from[i] << 10)) / f : 0);
		r->cur[i] = (int16_t) (r->cur[i] + 0x200);
	}
}

// 0x06027AF8: counter++, each channel steps while counter <= its frame
// count, the offsets are cur >> 10 (arithmetic), and the task ends when
// counter == frames_max.
int LP_ColRampFrame(lp_colramp_t *r, int off[3])
{
	int i;

	if (!r->active)
		return 0;
	r->counter++;
	for (i = 0; i < 3; ++i)
		if ((int) r->counter <= r->frames[i])
			r->cur[i] = (int16_t) (r->cur[i] + r->step[i]);
	for (i = 0; i < 3; ++i)
		off[i] = r->cur[i] >> 10;
	if (r->counter == (uint16_t) r->frames_max)
		r->active = 0;
	return 1;
}

// sub_06027844: 5-bit channels plus the offset, clamped to 0..31. The
// Loopy's RGB555 has red in the high bits (include/loopy/macros.h),
// the Saturn's blue; the arithmetic is per channel either way.
uint16_t LP_ColOffset(uint16_t c, int dr, int dg, int db)
{
	int r = ((c >> 10) & 0x1F) + dr;
	int g = ((c >> 5) & 0x1F) + dg;
	int b = (c & 0x1F) + db;

	if (r < 0) r = 0; else if (r > 31) r = 31;
	if (g < 0) g = 0; else if (g > 31) g = 31;
	if (b < 0) b = 0; else if (b > 31) b = 31;
	return (uint16_t) ((r << 10) | (g << 5) | b);
}
