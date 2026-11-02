// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The asset pack's index, and unpacking one asset out of it.
//
// The generated index is included here and nowhere else (src/aa_pack.h).
//

#include <stddef.h>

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

// -- the scene-detail pastes ----------------------------------------------

static const AaPackPaste *PasteRow(unsigned record)
{
	unsigned i;

	for (i = 0; i < AA_PACK_PASTES; ++i)
		if (aa_pack_paste[i].record == record)
			return &aa_pack_paste[i];
	return 0;
}

int AaPack_PasteInfo(unsigned record, AaPackPasteInfo *out)
{
	const AaPackPaste *p = PasteRow(record);

	if (!p)
		return 0;
	out->picture = p->picture;
	out->x = p->x;
	out->y = p->y;
	out->w = p->w;
	out->h = p->h;
	out->raw = p->raw;
	return 1;
}

int AaPack_Paste(unsigned record, uint8_t *dst, unsigned cap)
{
	const AaPackPaste *p = PasteRow(record);

	if (!p)
		return AA_INFLATE_ERR_DATA;
	if (cap < p->raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[p->at], p->packed, dst, cap);
}

unsigned AaPack_PasteMaxRaw(void) { return AA_PACK_PASTE_MAX_RAW; }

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

// -- the closing card ---------------------------------------------------

int AaPack_ClosingCardInfo(AaPackInfo *out)
{
	out->raw = AA_PACK_CARD_RAW;
	out->width = AA_PACK_CARD_W;
	out->height = AA_PACK_CARD_H;
	out->colours = AA_PACK_CARD_COLOURS;
	out->bpp = 8;
	return 1;
}

int AaPack_ClosingCard(uint8_t *dst, unsigned cap)
{
	if (cap < AA_PACK_CARD_RAW)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[AA_PACK_CARD_AT], AA_PACK_CARD_PACKED, dst, cap);
}

// -- the courtroom's slide strip ----------------------------------------

// platform/lp_scene.c reads the strip's tile rows a longword at a time.
#if AA_PACK_STRIP_AT % 4u
#error "the slide strip is not on a longword in the pack (tools/aa_pack_gen.py)"
#endif

const uint8_t *AaPack_SlideStrip(void)
{
	return &aa_pack[AA_PACK_STRIP_AT];
}

// -- the episode select's case banners -----------------------------------

const uint8_t *AaPack_BannerPalette(void)
{
	return &aa_pack[AA_PACK_BANNER_AT];
}

const uint8_t *AaPack_Banner(unsigned episode)
{
	if (episode >= 4u)
		return 0;
	return &aa_pack[AA_PACK_BANNER_AT + aa_pack_banner_at[episode]];
}

void AaPack_BannerBox(int *x, int *y, unsigned *w, unsigned *h)
{
	*x = AA_PACK_BANNER_X;
	*y = AA_PACK_BANNER_Y;
	*w = AA_PACK_BANNER_W;
	*h = AA_PACK_BANNER_H;
}

// -- the court record's panel -------------------------------------------

unsigned AaPack_RecordPanelRaw(void) { return AA_PACK_RECORD_PANEL_RAW; }
unsigned AaPack_RecordPanelWidth(void) { return AA_PACK_RECORD_PANEL_W; }
unsigned AaPack_RecordPanelHeight(void) { return AA_PACK_RECORD_PANEL_H; }
int AaPack_RecordPanelX(void) { return AA_PACK_RECORD_PANEL_X; }

int AaPack_RecordPanel(uint8_t *dst, unsigned cap)
{
	if (cap < AA_PACK_RECORD_PANEL_RAW)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[AA_PACK_RECORD_PANEL_AT],
	                  AA_PACK_RECORD_PANEL_PACKED, dst, cap);
}

// -- the record's two marks (sub_0202E910) ------------------------------

unsigned AaPack_RecordMarks(void) { return AA_PACK_RECORD_MARKS; }
unsigned AaPack_RecordMarkSide(void) { return AA_PACK_RECORD_MARK_SIDE; }
unsigned AaPack_RecordMarksRaw(void) { return AA_PACK_RECORD_MARK_RAW; }

int AaPack_RecordMark(uint8_t *dst, unsigned cap)
{
	if (cap < AA_PACK_RECORD_MARK_RAW)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[AA_PACK_RECORD_MARK_AT],
	                  AA_PACK_RECORD_MARK_PACKED, dst, cap);
}

unsigned AaPack_RecordMarkOffset(unsigned which)
{
	static const unsigned piece[4] = {
		AA_PACK_MARK_BANG, AA_PACK_MARK_QUERY, AA_PACK_MARK_LEFT, AA_PACK_MARK_RIGHT
	};

	return piece[which & 3u] * AA_PACK_RECORD_MARK_SIDE * AA_PACK_RECORD_MARK_SIDE / 2u;
}

// -- the verdict's word (game state 9) ----------------------------------

unsigned AaPack_VerdictPalettes(void) { return AA_PACK_VERDICT_PALS; }

const uint16_t *AaPack_VerdictPalette(unsigned which)
{
	if (which >= AA_PACK_VERDICT_PALS)
		which = 0;
	return aa_pack_verdict_pal[which];
}

int AaPack_VerdictPiece(unsigned piece, uint8_t *dst, unsigned cap)
{
	const AaPackVerdictPiece *p;

	if (piece >= AA_PACK_VERDICT_PIECES)
		return AA_INFLATE_ERR_DATA;
	p = &aa_pack_verdict_piece[piece];
	if (cap < p->raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[p->at], p->packed, dst, cap);
}

void AaPack_VerdictPieceShape(unsigned piece, unsigned *w, unsigned *h)
{
	const AaPackVerdictPiece *p;

	if (piece >= AA_PACK_VERDICT_PIECES) {
		*w = 0;
		*h = 0;
		return;
	}
	p = &aa_pack_verdict_piece[piece];
	*w = p->width;
	*h = p->height;
}

unsigned AaPack_VerdictMaxRaw(void)
{
	unsigned i, most = 0;

	for (i = 0; i < AA_PACK_VERDICT_PIECES; ++i)
		if (aa_pack_verdict_piece[i].raw > most)
			most = aa_pack_verdict_piece[i].raw;
	return most;
}

// -- the choice screen's answers (D13) ----------------------------------
//
// The rows are sorted by section and then message, the two numbers
// sub_0203A7DC looks a choice up by, so this is a binary search over the
// pair. The original walks all 200 records linearly; the port has 163 and
// does it once when a choice opens, so either would do.

int AaPack_ChoiceFind(unsigned section, unsigned message)
{
	unsigned lo = 0, hi = AA_PACK_CHOICES;

	while (lo < hi) {
		unsigned mid = (lo + hi) / 2;
		const AaPackChoice *c = &aa_pack_choice[mid];

		if (c->section == section && c->message == message)
			return (int) mid;
		if (c->section < section ||
		    (c->section == section && c->message < message))
			lo = mid + 1;
		else
			hi = mid;
	}
	return -1;
}

unsigned AaPack_ChoiceAnswers(int choice)
{
	if (choice < 0 || (unsigned) choice >= AA_PACK_CHOICES)
		return 0;
	return aa_pack_choice[choice].answers;
}

int AaPack_ChoiceBlock(int choice, unsigned n, uint8_t *dst, unsigned cap)
{
	const AaPackChoice *c;
	const AaPackChoiceBlock *b;
	unsigned which;

	if (choice < 0 || (unsigned) choice >= AA_PACK_CHOICES)
		return AA_INFLATE_ERR_DATA;
	c = &aa_pack_choice[choice];
	if (n >= c->answers)
		return AA_INFLATE_ERR_DATA;
	which = c->block[n];
	if (which >= AA_PACK_CHOICE_BLOCKS)
		return AA_INFLATE_ERR_DATA;
	b = &aa_pack_choice_block[which];
	if (cap < b->raw)
		return AA_INFLATE_ERR_OUTPUT;
	return aa_inflate(&aa_pack[b->at], b->packed, dst, cap);
}

// -- the investigation's menu labels ------------------------------------
//
// One shape, two menus. The lookup is a search of the number index, the
// way AaPack_ChoiceFind searches its own: the tables are sorted and
// small (124 topics, 17 places), and a screen asks once when it opens.

static int LabelBlock(const AaPackLabelOf *of, unsigned labels,
                      const AaPackLabel *blocks, unsigned nblocks,
                      unsigned number, uint8_t *dst, unsigned cap)
{
	unsigned i;

	if (cap < AA_PACK_LABEL_RAW)
		return AA_INFLATE_ERR_OUTPUT;
	for (i = 0; i < labels; ++i) {
		if (of[i].number != number)
			continue;
		if (of[i].block >= nblocks)
			return AA_INFLATE_ERR_DATA;
		return aa_inflate(&aa_pack[blocks[of[i].block].at],
		                  blocks[of[i].block].packed, dst, cap);
	}
	// **A number the port does not carry is an error, not a blank.**
	// Cases 1-4 reach 124 of the 188 topics and 17 of the 28 places,
	// and a screen asking for one of the others has gone somewhere the
	// census said it could not.
	return AA_INFLATE_ERR_DATA;
}

int AaPack_TalkLabel(unsigned topic, uint8_t *dst, unsigned cap)
{
	return LabelBlock(aa_pack_talk_of, AA_PACK_TALK_LABELS,
	                  aa_pack_talk_block, AA_PACK_TALK_BLOCKS,
	                  topic, dst, cap);
}

int AaPack_MoveLabel(unsigned place, uint8_t *dst, unsigned cap)
{
	return LabelBlock(aa_pack_move_of, AA_PACK_MOVE_LABELS,
	                  aa_pack_move_block, AA_PACK_MOVE_BLOCKS,
	                  place, dst, cap);
}

const uint16_t *AaPack_TalkPalette(unsigned which)
{
	return aa_pack_talk_pal[which < AA_PACK_TALK_PALS ? which : 0u];
}

const uint16_t *AaPack_MovePalette(unsigned which)
{
	return aa_pack_move_pal[which < AA_PACK_MOVE_PALS ? which : 0u];
}

unsigned AaPack_TalkLabels(void) { return AA_PACK_TALK_LABELS; }
unsigned AaPack_MoveLabels(void) { return AA_PACK_MOVE_LABELS; }
// The n'th number a menu carries, for a bring-up ROM that wants real
// labels without a scene to get them from. -1 past the end.
int AaPack_TalkLabelNumber(unsigned n)
{
	return n < AA_PACK_TALK_LABELS ? (int) aa_pack_talk_of[n].number : -1;
}

int AaPack_MoveLabelNumber(unsigned n)
{
	return n < AA_PACK_MOVE_LABELS ? (int) aa_pack_move_of[n].number : -1;
}

unsigned AaPack_LabelWidth(void) { return AA_PACK_LABEL_W; }
unsigned AaPack_LabelHeight(void) { return AA_PACK_LABEL_H; }
unsigned AaPack_LabelRaw(void) { return AA_PACK_LABEL_RAW; }

// The thumbnails keep a palette each, so the caller needs both and the
// block index is the way to the palette as well.
int AaPack_Thumb(unsigned place, uint8_t *dst, unsigned cap,
                 const uint16_t **palette)
{
	unsigned i;

	if (cap < AA_PACK_THUMB_RAW)
		return AA_INFLATE_ERR_OUTPUT;
	for (i = 0; i < AA_PACK_THUMBS; ++i) {
		const AaPackLabel *b;

		if (aa_pack_thumb_of[i].number != place)
			continue;
		if (aa_pack_thumb_of[i].block >= AA_PACK_THUMB_BLOCKS)
			return AA_INFLATE_ERR_DATA;
		b = &aa_pack_thumb_block[aa_pack_thumb_of[i].block];
		if (palette)
			*palette = aa_pack_thumb_pal[aa_pack_thumb_of[i].block];
		return aa_inflate(&aa_pack[b->at], b->packed, dst, cap);
	}
	return AA_INFLATE_ERR_DATA;
}

unsigned AaPack_Thumbs(void) { return AA_PACK_THUMBS; }

int AaPack_ChoiceY(unsigned answers, unsigned n)
{
	static const uint8_t two[2] = AA_PACK_CHOICE_Y2;
	static const uint8_t three[3] = AA_PACK_CHOICE_Y3;

	if (answers == 2u && n < 2u)
		return two[n];
	if (answers == 3u && n < 3u)
		return three[n];
	return -1;
}

const uint16_t *AaPack_ChoicePalette(unsigned which)
{
	if (which >= AA_PACK_CHOICE_PALS)
		which = AA_PACK_CHOICE_PAL_PLAIN;
	return aa_pack_choice_pal[which];
}

unsigned AaPack_ChoicePalettes(void) { return AA_PACK_CHOICE_PALS; }

unsigned AaPack_ChoiceWidth(void) { return AA_PACK_CHOICE_W; }
unsigned AaPack_ChoiceHeight(void) { return AA_PACK_CHOICE_H; }
unsigned AaPack_ChoiceRaw(void) { return AA_PACK_CHOICE_RAW; }

void AaPack_Shape(unsigned shape, unsigned *w, unsigned *h, unsigned *bytes)
{
	const AaPackShape *s = &aa_pack_shape[shape & 15u];

	*w = s->width;
	*h = s->height;
	*bytes = s->bytes;
}
