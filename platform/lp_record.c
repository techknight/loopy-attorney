// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The court record's screen.**
//
// Decision D12 (answered by the user 2026-09-22): the record takes the
// **whole view** and the scene comes back after it, which is what the
// original does with its own screen -- `state7_sub2` is four
// instructions that put the interrupted game state back
// (notes\docs\frame.md).
//
// ## Nothing here is designed
//
// The layout is the original's, down to the pixel, and it came out of the
// OAM `src/aa_state.c` has carried since the pop-up was ported
// (`AaScreen_Sprites`) read against the loader `sub_02030A3C`:
//
//   | block  | sprite entries | tile        | at              | size    |
//   |--------|----------------|-------------|-----------------|---------|
//   | icon   | 51             | 0x30 = 0x1800 | (x, 24)       | 64 x 64 |
//   | name   | 43..46         | 0x60 = 0x3000 | (96 + x, 24)  | 128 x 16|
//   | detail | 41..42         | 0x40 = 0x2000 | (96 + x, 40)  | 128 x 64|
//
// Every tile number resolves to the address the loader uploads to, at the
// **128-byte** OBJ boundary this screen uses (`DISPCNT` bits 20-21 are 2
// -- the same fact that found the advance arrow). `x` is `rec->x`, the
// slide, so the whole panel arrives together.
//
// ## The palettes
//
// Three, and they are not alike: the icon's own, a fixed one for the
// detail and a fixed one for the name whose three colours draw the title
// **orange**. The pack bakes each block with its own
// (tools/aa_pack_gen.py), and they land in the background's range --
// which is free, because the record is over the whole view and there is
// no background under it.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_state.h"
#include "aa_vm.h"
#include "aa_screen.h"

#include "lp_fade.h"
#include "lp_record.h"
#include "lp_video.h"

// Where each block goes, from the OAM above.
#define ICON_X    0
#define ICON_Y    24
#define PANEL_X   96
#define NAME_Y    24
#define DETAIL_Y  40

// One buffer a block, 4bpp, with the palette after the pixels as every
// asset in the pack has it. 64x64 + 128x16 + 128x64 at half a byte a
// pixel is 7,168, plus three palettes.
#define ICON_BYTES   (64 * 64 / 2 + 32)
#define NAME_BYTES   (128 * 16 / 2 + 32)
#define DETAIL_BYTES (128 * 64 / 2 + 32)

static uint8_t icon[ICON_BYTES];
static uint8_t name[NAME_BYTES];
static uint8_t detail[DETAIL_BYTES];

// **The panel behind them**: 272 x 96 at 4bpp, plus its sixteen colours.
// Unpacked once, because it never changes -- 296 bytes of DEFLATE, the
// smallest thing in the pack, because it is mostly flat fill.
#define PANEL_BYTES  (272 * 96 / 2 + 32)
static uint8_t panel[PANEL_BYTES];
static int panel_have;
// Its own bank, after the three the blocks use. They all sit in the
// background's range, which is free precisely because no background is
// showing while the record has the view.
#define PANEL_BANK   3u

static unsigned loaded_item = 0xFFFFu;
static int have;
static unsigned loads;
static int last_result;

unsigned LP_RecordLoads(void) { return loads; }
int LP_RecordLastResult(void) { return last_result; }
unsigned LP_RecordItem(void) { return loaded_item; }

// The three banks the blocks' colours go in, at the background's base --
// which is free while the record has the view.
static unsigned BankOf(unsigned which)
{
	return AaPack_PaletteBase() + which * 16u;
}

static void Palette(const uint8_t *block, unsigned pixels, unsigned which)
{
	const uint8_t *pal = block + pixels / 2;
	unsigned base = BankOf(which);
	unsigned i;

	for (i = 0; i < 16u; ++i)
		LP_PalSetFaded(base + i,
		               (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]));
}

// sub_02030A3C(item): an item's own art, which state 7's sub-state 6 and
// game state 8's pop-up both ask for.
void AaPort_ItemArt(unsigned item)
{
	uint8_t *bufs[3];
	unsigned caps[3];
	unsigned which;

	bufs[0] = icon;   caps[0] = ICON_BYTES;
	bufs[1] = name;   caps[1] = NAME_BYTES;
	bufs[2] = detail; caps[2] = DETAIL_BYTES;

	// The panel comes once and stays: nothing about it depends on the
	// item.
	if (!panel_have) {
		if (AaPack_RecordPanel(panel, PANEL_BYTES) >= 0) {
			panel_have = 1;
			Palette(panel, AaPack_RecordPanelWidth()
			               * AaPack_RecordPanelHeight(), PANEL_BANK);
		}
	}
	have = 0;
	if (!AaPack_ItemHas(item)) {
		last_result = AA_INFLATE_ERR_DATA;
		return;
	}
	for (which = 0; which < 3u; ++which) {
		last_result = AaPack_ItemBlock(item, which, bufs[which],
		                               caps[which]);
		if (last_result < 0)
			return;
	}
	loaded_item = item;
	loads++;
	have = 1;
	for (which = 0; which < 3u; ++which) {
		unsigned w, h;

		AaPack_ItemShape(which, &w, &h);
		Palette(bufs[which], w * h, which);
	}
}

// One 4bpp block into the frame, colour 0 transparent, lifted into its
// own bank.
static void Blit(const uint8_t *block, unsigned w, unsigned h,
                 int x0, int y0, unsigned which)
{
	uint8_t *fb = LP_Fb();
	unsigned base = BankOf(which);
	unsigned y;

	for (y = 0; y < h; ++y) {
		const uint8_t *src = &block[y * (w / 2)];
		int yy = y0 + (int) y;
		unsigned x;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		for (x = 0; x < w; x += 2) {
			uint8_t b = *src++;
			int xx = x0 + (int) x;

			if ((b & 15u) && xx >= 0 && xx < LP_FB_W)
				fb[yy * LP_FB_W + xx] = (uint8_t) (base + (b & 15u));
			if ((b >> 4) && xx + 1 >= 0 && xx + 1 < LP_FB_W)
				fb[yy * LP_FB_W + xx + 1] =
				        (uint8_t) (base + (b >> 4));
		}
	}
}

// **The record's two marks** (sub_02030C68, through AaPort_ScreenMark).
//
// The original writes OAM 34 and 35 and lets the hardware draw them; the
// port composites, so the core says where they go and whether they are
// wanted, and this holds that until the frame is drawn. All four
// sprites arrive in one picture -- the two the record uses and the two
// white triangles beside them -- because that is how sub_0202E910
// uploads them.
// The shape is spelled out here the way the blocks' is, and checked
// against the pack at run time rather than trusted: four 16x16 sprites
// and sixteen colours is 544 bytes.
#define MARK_SIDE   16u
#define MARK_PIXELS (MARK_SIDE * MARK_SIDE)
#define MARK_COUNT  4u
#define MARK_BYTES  (MARK_COUNT * MARK_PIXELS / 2 + 32)
#define MARK_BANK   4u                  // after the three blocks and the panel

static uint8_t marks[MARK_BYTES];
static int marks_have;
static int mark_shown[2];
static int mark_x[2], mark_y[2];

void AaPort_ScreenMark(unsigned which, int shown, int x, int y)
{
	if (which >= 2u)
		return;
	mark_shown[which] = shown;
	mark_x[which] = x;
	mark_y[which] = y;
	if (shown && !marks_have
	    && AaPack_RecordMarksRaw() == MARK_BYTES
	    && AaPack_RecordMarkSide() == MARK_SIDE
	    && AaPack_RecordMark(marks, MARK_BYTES) >= 0) {
		marks_have = 1;
		Palette(marks, MARK_COUNT * MARK_PIXELS, MARK_BANK);
	}
}

// The screen, once a frame while game state 7 has it. `rec->x` is the
// slide the original rides the panel in on.
void LP_RecordDraw(const AaScreen *rec)
{
	const uint8_t *blocks[3];
	unsigned which, w, h, bottom = 0;
	int x;

	if (!rec || !have)
		return;

	// **The view is the record's while it is up**, which is what D12
	// settled and what the original does with its own screen. Filling it
	// first is not tidiness: the three blocks' palettes land in the
	// background's range, which is only free *because* no background is
	// showing. Leaving the backdrop under them painted the office in the
	// record's sixteen colours -- `screenshots\m5-record-clash.png`.
	//
	// **And the panel goes on top of the fill**, under the blocks. It is
	// three pieces of the original put back together at build time --
	// the ARM9's map at 0x020A6D38, /data.bin's 35 tiles at 0x01A817F4
	// and the palette sub_02030D60 sends to slot 0x11 -- and its two
	// windows are index 0, so the fill shows through them and the icon,
	// the name and the detail land in the holes.
	//
	// (It was read as animation object 4 for a while. That is "Take
	// That!", and this comment said so for one wrong afternoon.)
	//
	// LP_RECORD_FILL is the fill's palette index, 0 (black) in a real
	// build: a capture switch, because two attempts at moving this fill
	// could not say whether it had run or what covered it, and one run
	// with it set to 3 answered both.
#ifndef LP_RECORD_FILL
#define LP_RECORD_FILL 0
#endif
	memset(LP_Fb(), LP_RECORD_FILL, (size_t) LP_FB_W * AA_VIEW_H);
	LP_FbTouch(0, 0, LP_FB_W, AA_VIEW_H);

	// `rec->x` is the slide the original rides the panel in on, so the
	// panel takes it too and the whole thing arrives together.
	x = (int) (int16_t) rec->x;
	if (panel_have)
		Blit(panel, AaPack_RecordPanelWidth(),
		     AaPack_RecordPanelHeight(),
		     AaPack_RecordPanelX() + x, 0, PANEL_BANK);

	blocks[0] = icon;
	blocks[1] = name;
	blocks[2] = detail;
	for (which = 0; which < 3u; ++which) {
		int bx = (which == AA_ITEM_ICON ? ICON_X : PANEL_X) + x;
		int by = which == AA_ITEM_DETAIL ? DETAIL_Y
		       : (which == AA_ITEM_NAME ? NAME_Y : ICON_Y);

		AaPack_ItemShape(which, &w, &h);
		Blit(blocks[which], w, h, bx, by, which);
		if ((unsigned) by + h > bottom)
			bottom = (unsigned) by + h;
	}
	// The two marks last, over everything, the way the original's OAM
	// 34 and 35 sit above the item's blocks. They do not take `rec->x`:
	// sub_02030C68 writes their x as a constant, 0 and 0xE0, so they
	// stay put while the panel slides.
	if (marks_have) {
		unsigned m;

		for (m = 0; m < 2u; ++m) {
			if (!mark_shown[m])
				continue;
			Blit(&marks[AaPack_RecordMarkOffset(m)], MARK_SIDE,
			     MARK_SIDE, mark_x[m], mark_y[m], MARK_BANK);
			if ((unsigned) mark_y[m] + MARK_SIDE > bottom)
				bottom = (unsigned) mark_y[m] + MARK_SIDE;
		}
	}
	LP_FbTouch(0, ICON_Y, LP_FB_W, (int) bottom - ICON_Y);
}
