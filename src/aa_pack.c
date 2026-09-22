// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The asset pack's index, and unpacking one asset out of it.
//
// The generated index is included here and nowhere else (src/aa_pack.h).
//

#include "aa_pack.h"
#include "aa_inflate.h"

#include "aa_pack_gen.h"

unsigned AaPack_PaletteBase(void)
{
	return AA_PACK_PAL_BASE;
}

unsigned AaPack_MaxRaw(void)
{
	return AA_PACK_MAX_RAW;
}

unsigned AaPack_PictureCount(void)
{
	return AA_PACK_PICTURES;
}

int AaPack_PictureInfo(unsigned picture, AaPackInfo *out)
{
	const AaPackPicture *p;

	if (picture >= AA_PACK_PICTURES)
		return 0;
	p = &aa_pack_pictures[picture];
	if (!p->packed)
		return 0;
	out->raw = p->raw;
	out->width = p->width;
	out->height = p->height;
	out->bpp = p->bpp;
	out->colours = p->colours;
	return 1;
}

int AaPack_Picture(unsigned picture, uint8_t *dst, unsigned cap)
{
	const AaPackPicture *p;

	if (picture >= AA_PACK_PICTURES)
		return AA_INFLATE_ERR_DATA;
	p = &aa_pack_pictures[picture];
	if (!p->packed)
		return AA_INFLATE_ERR_DATA;
	if (cap < p->raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[p->at], p->packed, dst, cap);
}
