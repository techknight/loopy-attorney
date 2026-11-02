// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The cartridge's asset pack: what is in it, and getting one out.
//
// tools/aa_pack_gen.py writes the pack and its index; this is the only
// thing that includes the index, exactly as src/aa_script_data.c is the
// only thing that includes the script (the rule matters more here: the
// pack is over a megabyte).
//
// A picture comes out of the pack **ready for BM0**: plain rows, no tiles,
// and its palette -- already in the Loopy's own colour order, as
// big-endian halfwords -- immediately after the pixels. The pixels-first
// order is deliberate: unpacking at the head of a backdrop buffer leaves
// the image exactly where the bitmap wants it, and nothing has to move
// 48 KB after a scene change.
//
// Palette indices below AA_PACK_PAL_BASE belong to the text layer and the
// cast's banks -- 80 since decision D15 widened the banks to four, 64
// before it, and the generator emits whichever it used. No 8bpp
// background in cases 1-4 uses one -- measured over all of them, and the
// generator refuses a picture that would -- so the port's text bank costs
// the picture nothing (notes\docs\render.md).
//

#ifndef __AA_PACK_H__
#define __AA_PACK_H__

#include <stdint.h>

typedef struct AaPackInfo {
	uint32_t raw;                   // pixels + palette, unpacked
	uint16_t width;
	uint16_t height;
	uint16_t colours;               // palette entries: 16 or 256
	uint8_t bpp;                    // 4 or 8
} AaPackInfo;

// The first palette index a picture may use; below it is the text layer's.
unsigned AaPack_PaletteBase(void);

// The largest asset in the pack, unpacked: what a buffer has to hold.
unsigned AaPack_MaxRaw(void);

// How many picture IDs there are (the game's own numbering, holes and
// all). A bring-up ROM walks these and asks AaPack_PictureInfo which of
// them the pack actually carries.
unsigned AaPack_PictureCount(void);

// -> 1 when the pack carries this picture, filling `out`; 0 when it does
// not. A picture can be absent because the port has no place for it yet
// (the 512x192 and 256x384 ones), which is a trap at the call site rather
// than something to draw around.
int AaPack_PictureInfo(unsigned picture, AaPackInfo *out);

// Unpack picture `picture` into dst[0..cap). Returns the bytes written or
// one of src/aa_inflate.h's negative errors (AA_INFLATE_ERR_DATA when the
// pack does not carry it).
int AaPack_Picture(unsigned picture, uint8_t *dst, unsigned cap);

// -- the fixed pieces -------------------------------------------------------
//
// Art the game loads by address rather than through a table. The gavel's
// **burst** is the first: a full-screen 16-colour flash, baked flat the
// way a picture is -- pixels first, palette last -- so it unpacks the same
// way. Which palette bank its colours go in is the platform's
// (platform/lp_anim.c, LP_AnimLayer2Bank).

unsigned AaPack_GavelRaw(void);
int AaPack_Gavel(uint8_t *dst, unsigned cap);

// Opcode 46's two overlays, baked like a picture and loaded like one:
// they **replace** the background layer rather than going over it.
unsigned AaPack_Overlays(void);
int AaPack_OverlayInfo(unsigned which, AaPackInfo *out);
int AaPack_Overlay(unsigned which, uint8_t *dst, unsigned cap);

// The investigation's scene-detail pastes (sub_0205D9BC over the ten
// records at 0x020C05B4; tools/aa_pack_paste.py): a block that goes
// into a room's picture at (x, y), w x h, one byte a pixel in that
// picture's own cartridge indices. Looked up by the DS record number,
// which is what AaPort_ScenePaste carries; 0 when the port has no copy.
typedef struct AaPackPasteInfo {
	unsigned picture;
	unsigned x, y, w, h;
	unsigned raw;
} AaPackPasteInfo;
int AaPack_PasteInfo(unsigned record, AaPackPasteInfo *out);
int AaPack_Paste(unsigned record, uint8_t *dst, unsigned cap);
unsigned AaPack_PasteMaxRaw(void);

// -- the court record's items -------------------------------------------
//
// Three blocks an item, each baked flat the way a picture is and each
// with **its own** palette after the pixels: the icon's from its own
// record, and two fixed ones for the name and the detail, which is what
// makes the title orange rather than grey (notes\docs\gfx_formats.md).
//
// The name and the detail carry the item's text **as art**. The game has
// no text table for them, so neither has the port.

#define AA_ITEM_ICON   0u       // 64 x 64
#define AA_ITEM_NAME   1u       // 128 x 16, the title
#define AA_ITEM_DETAIL 2u       // 128 x 64, the type and where it came from

// 1 when the pack carries this item number.
int AaPack_ItemHas(unsigned item);
// The largest block, unpacked: what one buffer has to hold.
unsigned AaPack_ItemMaxRaw(void);
// Unpack one of an item's three blocks. Same returns as AaPack_Picture.
int AaPack_ItemBlock(unsigned item, unsigned which, uint8_t *dst, unsigned cap);
// How big that block is, in pixels.
void AaPack_ItemShape(unsigned which, unsigned *w, unsigned *h);

// -- the court record's panel -------------------------------------------
//
// The frame behind an item's three blocks: a brown surround with a
// 64 x 64 window on the left for the icon and a wide one on the right
// for the name and the detail. Assembled at build time from the ARM9's
// map at 0x020A6D38 and /data.bin's 35 tiles at 0x01A817F4, flat 4bpp
// with its palette after the pixels like every other picture here.
//
// **Index 0 is transparent**, so the windows are holes and the three
// blocks show through them.

// The closing card (game state 11): 8bpp, AA_PACK_CARD_W x _H, its
// palette after the pixels, as AaPack_Picture lays a picture out.
int AaPack_ClosingCardInfo(AaPackInfo *out);
int AaPack_ClosingCard(uint8_t *dst, unsigned cap);
// The courtroom's slide strip, in place: a 0x20-byte palette (the
// Loopy's words; tools/aa_pack_gen.py re-writes the DS's) then 24
// rows of 81 4bpp tiles, 648 x 192 (AA_PACK_STRIP_COLS, _ROWS).
const uint8_t *AaPack_SlideStrip(void);
#define AA_STRIP_COLS 81u
#define AA_STRIP_ROWS 24u
// The episode select's case banners, in place: their sixteen colours
// (the Loopy's words, big-endian), episode 0-3's runs (a byte a run: the
// colour in the low nibble, the length less one in the high, a row of
// the box at a time; 0 past the four), and the box in the 192 x 64 plate.
const uint8_t *AaPack_BannerPalette(void);
const uint8_t *AaPack_Banner(unsigned episode);
void AaPack_BannerBox(int *x, int *y, unsigned *w, unsigned *h);
unsigned AaPack_RecordPanelRaw(void);
unsigned AaPack_RecordPanelWidth(void);
unsigned AaPack_RecordPanelHeight(void);
// Where it goes: the BG layer it sits on is scrolled eight pixels, which
// is what lines its left window up with the icon's (x, 24).
int AaPack_RecordPanelX(void);
int AaPack_RecordPanel(uint8_t *dst, unsigned cap);

// -- the record's two marks (sub_0202E910) ------------------------------
//
// Four 16x16 sprites in one flat 4bpp picture, their shared palette 3
// after the pixels. AA_PACK_MARK_BANG and _QUERY are the two the record
// puts at either end of itself; _LEFT and _RIGHT are the white triangles
// uploaded beside them, which have no caller yet.
//
// Index 0 is transparent, as everywhere else here.

unsigned AaPack_RecordMarks(void);
unsigned AaPack_RecordMarkSide(void);
unsigned AaPack_RecordMarksRaw(void);
// All four at once, because they are one picture.
int AaPack_RecordMark(uint8_t *dst, unsigned cap);
// Where a mark starts inside that picture. 0 is the left-hand one and 1
// the right; which piece each is stays in src/aa_pack.c with the rest of
// the generated names.
// 0 the "!", 1 the "?", 2 and 3 the white triangles the list's
// page arrows are drawn with.
unsigned AaPack_RecordMarkOffset(unsigned which);

// -- the verdict's word (game state 9) ----------------------------------
//
// "Guilty" is six letters and "NotGuilty" nine, and the nine share the
// six -- nine distinct pieces in all, flat 4bpp like everything else
// here, 64 tall and 64 or 32 wide.
//
// **A letter zooms.** After its own delay its scale runs `scale0` to
// `scale1` -- 0x200 to 0x100, two to one in 8.8 -- over
// AaPack_VerdictSteps() steps, while its x and y stay put. The delays
// are ten frames apart, so the word lands a letter at a time.
//
// The palettes are the confetti's four; the letters draw in **palette
// 0** of them, which is white.

// The letters themselves, and their timings, are in
// src/aa_gen/aa_verdict_gen.h -- the **core** reads those, the way it
// reads the game-over messages, because they are timing and geometry
// rather than art. What is here is only what draws.
unsigned AaPack_VerdictPalettes(void);
const uint16_t *AaPack_VerdictPalette(unsigned which);
// One letter's picture. Same returns as AaPack_Picture.
int AaPack_VerdictPiece(unsigned piece, uint8_t *dst, unsigned cap);
void AaPack_VerdictPieceShape(unsigned piece, unsigned *w, unsigned *h);
unsigned AaPack_VerdictMaxRaw(void);

// -- the choice screen's answers ----------------------------------------
//
// Decision D13: the DS puts the answers on the touch screen and points at
// them with two arrows off the bottom edge of the top screen; the port
// puts them in the view above the bar and does not draw the arrows.
//
// Each answer is a flat 256 x 32 image at 4 bits a pixel, low nibble the
// left pixel -- the same form platform/lp_layer2.c draws the gavel's
// burst from -- with the answer's **words drawn into it**. There is no
// text for them anywhere else in the game, so the port has none either.
// Index 0 is transparent.
//
// All of them share one palette and one shape, both measured over the
// 284 blocks cases 1-4 reach (tools/aa_pack_gen.py), so neither travels
// per block.

// The choice the script is in, by section and message, or -1 for none:
// the same lookup sub_0203A7DC does, on the same two numbers. A choice
// is referred to by that index afterwards, because the row's type lives
// in the generated header and nothing but aa_pack.c may include it.
int AaPack_ChoiceFind(unsigned section, unsigned message);
// How many answers it offers: 2 or 3.
unsigned AaPack_ChoiceAnswers(int choice);
// One answer's image, 0x1000 bytes. Same returns as AaPack_Picture.
int AaPack_ChoiceBlock(int choice, unsigned n, uint8_t *dst, unsigned cap);
// -- the investigation's menu labels ------------------------------------
//
// The Talk screen's topic labels and the Move screen's place labels:
// **the same 128 x 32 4bpp container at two bases**, de-duplicated by
// pixels because the game repeats words -- 124 topics share 104 images.
//
// Each menu carries **five** palettes, the way the answers do, and for
// the same reason: 0 plain, **1 the selected one**. These screens mark
// a selection by swapping the palette, not by drawing a cursor.
#define AA_LABEL_PAL_PLAIN 0u
#define AA_LABEL_PAL_ON    1u

// One label into `dst`, which must hold AA_PACK_LABEL_RAW. A number the
// port does not carry answers AA_INFLATE_ERR_DATA rather than a blank:
// cases 1-4 reach 124 of the 188 topics and 21 of the 28 places (the
// script's opcode 33 names seventeen, the room tables' exits four more:
// tools/aa_census.py, move_places), and a
// screen asking for another has gone somewhere the census said it could
// not.
int AaPack_TalkLabel(unsigned topic, uint8_t *dst, unsigned cap);
int AaPack_MoveLabel(unsigned place, uint8_t *dst, unsigned cap);
const uint16_t *AaPack_TalkPalette(unsigned which);
const uint16_t *AaPack_MovePalette(unsigned which);
unsigned AaPack_TalkLabels(void);
unsigned AaPack_MoveLabels(void);
// The n'th number a menu carries, for a bring-up ROM that wants real
// labels without a scene to get them from. -1 past the end.
int AaPack_TalkLabelNumber(unsigned n);
int AaPack_MoveLabelNumber(unsigned n);
// What was actually baked, so a backend that declares the shape for
// itself can check rather than assume.
unsigned AaPack_LabelWidth(void);
unsigned AaPack_LabelHeight(void);
unsigned AaPack_LabelRaw(void);

// **The Move screen's thumbnails**, 128 x 128, the DS's only 8-bit art
// in the menus and the one asset reduction in them: taken to sixteen
// colours by median cut, decision D10 signed off 2026-09-21
// (DIFFERENCES.md, Cartridge). Twenty-three of them -- the twenty-one places
// cases 1-4 reach plus the screen's three story-dependent swaps.
//
// **A palette each**, unlike the labels, because each is quantised on
// its own pixels: sixteen colours chosen for one room are wrong for the
// next. `dst` must hold AA_PACK_THUMB_RAW.
//
// The three fixed thumbnails (thumb1d/e/f) are **not** here: they are
// the TV static a place not yet visited shows, format 3, four bits in
// plain rows, and tools/aa_static_gen.py carries them unpacked, drawn
// straight from the cartridge (platform/lp_menu.c).
int AaPack_Thumb(unsigned place, uint8_t *dst, unsigned cap,
                 const uint16_t **palette);
unsigned AaPack_Thumbs(void);

// Where answer `n` of a choice of `answers` sits in the view, or -1.
int AaPack_ChoiceY(unsigned answers, unsigned n);
// **The five palettes every answer shares**, as Loopy words. They are
// the plate's states, identical in all 284 blocks: 0 plain, **1 gold --
// the one the selection is on** -- 2 faded, 3 dark, 4 grey. So the
// original marks the chosen answer by swapping its palette, not by
// drawing a cursor on it.
#define AA_CHOICE_PAL_PLAIN 0u
#define AA_CHOICE_PAL_ON    1u
const uint16_t *AaPack_ChoicePalette(unsigned which);
unsigned AaPack_ChoicePalettes(void);
// The size of one answer's image, and what a buffer has to hold.
unsigned AaPack_ChoiceWidth(void);
unsigned AaPack_ChoiceHeight(void);
unsigned AaPack_ChoiceRaw(void);

// -- sprite pairs -----------------------------------------------------------
//
// A pair is two blobs (notes\docs\anim.md): the **graphics** (palettes and
// 4bpp tiles, some run-length packed) and the **animations** (frame records
// and layouts). The animation blob is carried big-endian, because the core
// reads it through a struct pointer; the graphics blob is byte-identical to
// the DS's, because the only thing that reads it is the port's own drawing.

typedef struct AaPackPairInfo {
	uint32_t gfx;                   // unpacked bytes
	uint32_t anim;
} AaPackPairInfo;

// The biggest of each, for a cache that has to declare its arena.
unsigned AaPack_PairMaxGfx(void);
unsigned AaPack_PairMaxAnim(void);
unsigned AaPack_PairCount(void);

// -> 1 and fills `out` when the pack carries this pair, 0 when it does not.
int AaPack_PairInfo(unsigned pair, AaPackPairInfo *out);

// Unpack a pair's two blobs. Same returns as AaPack_Picture.
int AaPack_PairGfx(unsigned pair, uint8_t *dst, unsigned cap);
int AaPack_PairAnim(unsigned pair, uint8_t *dst, unsigned cap);

// -- the DS's sprite sizes --------------------------------------------------
//
// A layout piece's top four bits index this. Four of the sixteen are not
// sizes; those come back with a width of 0.
void AaPack_Shape(unsigned shape, unsigned *w, unsigned *h, unsigned *bytes);

#endif
