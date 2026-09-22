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

// -- the fixed pieces ---------------------------------------------------

unsigned AaPack_GavelRaw(void) { return AA_PACK_GAVEL_RAW; }
unsigned AaPack_GavelBase(void) { return AA_PACK_GAVEL_BASE; }

int AaPack_Gavel(uint8_t *dst, unsigned cap)
{
	if (cap < AA_PACK_GAVEL_RAW)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[AA_PACK_GAVEL_AT], AA_PACK_GAVEL_PACKED,
	                  dst, cap);
}

unsigned AaPack_Overlays(void) { return AA_PACK_OVERLAYS; }

int AaPack_OverlayInfo(unsigned which, AaPackInfo *out)
{
	const AaPackPicture *p;

	if (which >= AA_PACK_OVERLAYS)
		return 0;
	p = &aa_pack_overlay[which];
	out->raw = p->raw;
	out->width = p->width;
	out->height = p->height;
	out->colours = p->colours;
	out->bpp = p->bpp;
	return 1;
}

int AaPack_Overlay(unsigned which, uint8_t *dst, unsigned cap)
{
	const AaPackPicture *p;

	if (which >= AA_PACK_OVERLAYS)
		return AA_INFLATE_ERR_DATA;
	p = &aa_pack_overlay[which];
	if (cap < p->raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[p->at], p->packed, dst, cap);
}

// -- the court record's items -------------------------------------------

// The rows are sorted by item number, so this is a binary search.
static const AaPackItem *ItemRow(unsigned item)
{
	unsigned lo = 0, hi = AA_PACK_ITEMS;

	while (lo < hi) {
		unsigned mid = (lo + hi) / 2;

		if (aa_pack_item[mid].item == item)
			return &aa_pack_item[mid];
		if (aa_pack_item[mid].item < item)
			lo = mid + 1;
		else
			hi = mid;
	}
	return 0;
}

int AaPack_ItemHas(unsigned item)
{
	return ItemRow(item) != 0;
}

unsigned AaPack_ItemMaxRaw(void)
{
	unsigned i, most = 0;

	for (i = 0; i < AA_PACK_ITEM_BLOCKS; ++i)
		if (aa_pack_item_block[i].raw > most)
			most = aa_pack_item_block[i].raw;
	return most;
}

int AaPack_ItemBlock(unsigned item, unsigned which, uint8_t *dst, unsigned cap)
{
	const AaPackItem *row = ItemRow(item);
	const AaPackItemBlock *b;
	unsigned n;

	if (!row || which > 2u)
		return AA_INFLATE_ERR_DATA;
	n = which == 0 ? row->icon : (which == 1 ? row->name : row->detail);
	if (n >= AA_PACK_ITEM_BLOCKS)
		return AA_INFLATE_ERR_DATA;
	b = &aa_pack_item_block[n];
	if (cap < b->raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[b->at], b->packed, dst, cap);
}

void AaPack_ItemShape(unsigned which, unsigned *w, unsigned *h)
{
	switch (which) {
	case AA_ITEM_ICON:
		*w = AA_PACK_ITEM_ICON_W;
		*h = AA_PACK_ITEM_ICON_H;
		break;
	case AA_ITEM_NAME:
		*w = AA_PACK_ITEM_NAME_W;
		*h = AA_PACK_ITEM_NAME_H;
		break;
	default:
		*w = AA_PACK_ITEM_DET_W;
		*h = AA_PACK_ITEM_DET_H;
		break;
	}
}

unsigned AaPack_PairMaxGfx(void)
{
	return AA_PACK_PAIR_MAX_GFX;
}

unsigned AaPack_PairMaxAnim(void)
{
	return AA_PACK_PAIR_MAX_ANIM;
}

unsigned AaPack_PairCount(void)
{
	return AA_PACK_PAIRS;
}

int AaPack_PairInfo(unsigned pair, AaPackPairInfo *out)
{
	const AaPackPair *p;

	if (pair >= AA_PACK_PAIRS)
		return 0;
	p = &aa_pack_pair[pair];
	if (!p->gfx_packed)
		return 0;
	out->gfx = p->gfx_raw;
	out->anim = p->anim_raw;
	return 1;
}

int AaPack_PairGfx(unsigned pair, uint8_t *dst, unsigned cap)
{
	const AaPackPair *p;

	if (pair >= AA_PACK_PAIRS || !aa_pack_pair[pair].gfx_packed)
		return AA_INFLATE_ERR_DATA;
	p = &aa_pack_pair[pair];
	if (cap < p->gfx_raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[p->gfx_at], p->gfx_packed, dst, cap);
}

int AaPack_PairAnim(unsigned pair, uint8_t *dst, unsigned cap)
{
	const AaPackPair *p;

	if (pair >= AA_PACK_PAIRS || !aa_pack_pair[pair].anim_packed)
		return AA_INFLATE_ERR_DATA;
	p = &aa_pack_pair[pair];
	if (cap < p->anim_raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[p->anim_at], p->anim_packed, dst, cap);
}

void AaPack_Shape(unsigned shape, unsigned *w, unsigned *h, unsigned *bytes)
{
	const AaPackShape *s = &aa_pack_shape[shape & 15u];

	*w = s->width;
	*h = s->height;
	*bytes = s->bytes;
}
