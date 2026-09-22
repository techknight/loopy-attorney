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
	// **The panel behind all this is animation object 4** -- pair 164, a
	// full 256 x 192 -- created by state 7's sub-state 7, which
	// `src/aa_state.c` now transcribes. It is *not* an interface
	// transfer, which is what this comment used to say. The object pass
	// draws it **before** this runs, so this fill wipes it, and it is
	// still black here.
	//
	// Moving the fill before the object pass does not work on its own:
	// tried twice, and both times the record's blocks came up over the
	// courtroom instead of over black
	// (`screenshots\m5-record-panel2_8.png`,
	// `m5-record-panel3_5.png`). Whatever puts the backdrop back is not
	// only `LP_FbClear()` at the top of the frame and not only the
	// save-under, and the next attempt should read the frame's restore
	// path end to end before changing anything -- not patch a third
	// time.
	// LP_RECORD_FILL is the fill's palette index, 0 (black) in a real
	// build: a capture switch, because two attempts at moving this fill
	// could not say whether it had run or what covered it, and one run
	// with it set to 3 answered both.
#ifndef LP_RECORD_FILL
#define LP_RECORD_FILL 0
#endif
	memset(LP_Fb(), LP_RECORD_FILL, (size_t) LP_FB_W * AA_VIEW_H);
	LP_FbTouch(0, 0, LP_FB_W, AA_VIEW_H);

	blocks[0] = icon;
	blocks[1] = name;
	blocks[2] = detail;
	x = (int) (int16_t) rec->x;
	for (which = 0; which < 3u; ++which) {
		int bx = (which == AA_ITEM_ICON ? ICON_X : PANEL_X) + x;
		int by = which == AA_ITEM_DETAIL ? DETAIL_Y
		       : (which == AA_ITEM_NAME ? NAME_Y : ICON_Y);

		AaPack_ItemShape(which, &w, &h);
		Blit(blocks[which], w, h, bx, by, which);
		if ((unsigned) by + h > bottom)
			bottom = (unsigned) by + h;
	}
	LP_FbTouch(0, ICON_Y, LP_FB_W, (int) bottom - ICON_Y);
}
