// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The court record's screens on the Loopy.**
//
// Decision D12 (answered by the user 2026-09-22): the record takes the
// **whole view** and the scene comes back after it. On the DS the scene
// stays on the top screen and the record is the touch screen's
// (`ref-ds-inv-record.png`, `ref-ds-investigation-0C.png`); the Loopy
// has one screen, so the touch screen's contents go where the scene
// was, at the touch screen's own coordinates -- it is 192 lines tall,
// the same as the view.
//
// Two screens, told apart by the touch machine's kind
// (src/aa_touch_record.c):
//
//   * **the list** (state 0B): the item's name bar, the eight-slot grid
//     of icons at the rectangles of 0x020B12E4 -- (34, 62) (82, 62)
//     (130, 62) (178, 62) and the row below at 110, 44 square -- the
//     cursor frame round the slot the cursor is on, and the two page
//     arrows when the list has more than one page. The tab's own word
//     and the plates are the strip's (platform/lp_strip.c);
//   * **the detail** (state 0C): the item's icon, name and detail text
//     over the panel, which is the layout the port has drawn since M5
//     (below).
//
// ## Nothing here is designed
//
// The detail's layout came out of the OAM `src/aa_state.c` has carried
// since the pop-up was ported (`AaScreen_Sprites`) read against the
// loader `sub_02030A3C`:
//
//   | block  | sprite entries | tile        | at              | size    |
//   |--------|----------------|-------------|-----------------|---------|
//   | icon   | 51             | 0x30 = 0x1800 | (x, 24)       | 64 x 64 |
//   | name   | 43..46         | 0x60 = 0x3000 | (96 + x, 24)  | 128 x 16|
//   | detail | 41..42         | 0x40 = 0x2000 | (96 + x, 40)  | 128 x 64|
//
// The list's grid is the element table's, to the pixel, and its icons
// are the same 64 x 64 blocks the DS textures its 44-square slots with
// (sub_02084090: the icon's texture on a quad the slot's size), scaled
// the same way -- nearest, at load. The name bar's block is the one the
// DS textures the bar with (sub_02084298). What is **not** drawn is the
// touch screen's own furniture: the wooden shelf, the tab plates and
// the bar's frame (the `sai_11` / `sai_13` texture sets, VRAM mode 9),
// which is art the port has not unpacked; the slots sit on the fill.
//
// ## The palettes
//
// The whole background range is free while the record is up (no scene
// shows), and the two screens lay it out differently:
//
//   * the list: eight banks for the eight slots, one for the name, one
//     for the arrows, and the last bank for the cursor frame's sprites;
//   * the detail: the panel, the icon, the name, the detail and the two
//     marks, as before.
//
// Switching screens reloads them, which is what the DS does with its
// textures at the same moments.
//
#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_state.h"
#include "aa_vm.h"
#include "aa_screen.h"
#include "aa_touch.h"
#include "aa_list.h"

#include "lp_anim.h"
#include "lp_cursor.h"
#include "lp_fade.h"
#include "lp_platform.h"
#include "lp_record.h"
#include "lp_scene.h"
#include "lp_video.h"
#include "lp_mouse.h"

// Where each of the detail's blocks goes, from the OAM above: at the
// pop-up record's x plus these. **That x rests at 8**, not 0 --
// sub_0201B378(1, 0xC) starts it at 0x110 and 22 steps of 12 bring it to
// 8 (ref-ds-popup-30.png, the icon at 8..72) -- and the panel's windows
// are there, at 8..72 and 104..232 with the panel at its own -8. Drawn
// from 0 the blocks sat 8 left of their windows with a black bar beside
// each (the user, on the console, 2026-09-26).
#define REST_X    8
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
#define ICON_SIDE    64u
#define NAME_W       128u
#define NAME_H       16u

static uint8_t icon[ICON_BYTES];
static uint8_t name[NAME_BYTES];
static uint8_t detail[DETAIL_BYTES];

// **The panel behind them**: 272 x 96 at 4bpp, plus its sixteen colours.
// Unpacked once, because it never changes -- 296 bytes of DEFLATE, the
// smallest thing in the pack, because it is mostly flat fill.
#define PANEL_BYTES  (272 * 96 / 2 + 32)
static uint8_t panel[PANEL_BYTES];
static int panel_have;

// The panel's buffer, lent to a screen that is up while the record
// cannot be (the verdict's letters, platform/lp_sprite.c): the panel is
// unpacked again the next time the record wants it. 13 KB the RAM has
// not got twice.
uint8_t *LP_RecordBorrow(unsigned *size)
{
	panel_have = 0;
	*size = PANEL_BYTES;
	return panel;
}

// The detail's banks, at the background's base.
#define PANEL_BANK   3u
#define MARK_BANK    4u                 // after the three blocks and the panel

// **The list's banks**: the eight slots first, then the name, then the
// arrows; the frame's sprites take the last bank of the palette.
#define GRID_SLOTS   8u
#define GRID_BANK0   0u
#define LIST_NAME_BANK 8u
#define LIST_MARK_BANK 9u
#define FRAME_BANK   15u                // absolute: 240..255

// The grid, from the element table at 0x020B12E4 (src/aa_list.h).
#define GRID_X0      34
#define GRID_Y0      62
#define GRID_STEP    48
#define GRID_SIDE    44u
// The name bar: the DS centres the 128-wide block on the bar, whose
// rest is x 0xC0 in its own units; on the view it is centred.
#define LIST_NAME_X  ((LP_FB_W - (int) NAME_W) / 2)
#define LIST_NAME_Y  36
// The page arrows' elements are (0, 0x28) and (0xEC, 0x28), 0x14 x 0x40
// (sub_02084A1C); the sprites sit in their middles.
#define ARROW_LEFT_X  2
#define ARROW_RIGHT_X 238
#define ARROW_Y       64

static unsigned loaded_item = 0xFFFFu;
static int have;
static unsigned loads;
static int last_result;

// The slots' icons, scaled to their squares at load and kept as
// palette indices with the bank already in, 0 transparent.
static uint8_t grid_px[GRID_SLOTS][GRID_SIDE * GRID_SIDE];
static uint8_t grid_item[GRID_SLOTS];
static unsigned grid_count;
static uint32_t grid_key = 0xFFFFFFFFu;         // (tab, row, count, first item)
static uint8_t scratch[ICON_BYTES];

// Which screen's palettes are loaded: 0 none, 1 the list's, 2 the
// detail's; and for which item.
static unsigned pal_mode;
static unsigned pal_item = 0xFFFFu;
// And after which scene load: a picture loaded since (the Check's room
// coming back, which lands after the frame's draw) puts the scene's
// colours over the record's banks, so they go in again.
static unsigned pal_scene_loads;

// **Laid again after any scene load** (the Check's room reload lands
// after the frame's draw), and every frame besides: eighty entries is
// nothing, and the DS's textures carry their palettes with them every
// frame too. It does not cure the second of room-coloured panel after
// the Check (notes\todo.md: the fill entry is rewritten by the
// backdrop loader's own palette loop in those frames while the load
// count stands still, which is not yet understood).
static int PalettesStale(unsigned mode)
{
	return pal_mode != mode || pal_item != loaded_item
	       || pal_scene_loads != LP_SceneLoads() || 1;
}

unsigned LP_RecordLoads(void) { return loads; }
unsigned LP_RecordPalState(void) { return (pal_mode << 8) | (pal_scene_loads & 0xFFu); }
int LP_RecordLastResult(void) { return last_result; }
unsigned LP_RecordItem(void) { return loaded_item; }

static unsigned BankAt(unsigned bank)
{
	return AaPack_PaletteBase() + bank * LP_PAL_BANK_SIZE;
}

static void Palette(const uint8_t *block, unsigned pixels, unsigned bank)
{
	const uint8_t *pal = block + pixels / 2;
	unsigned base = BankAt(bank);
	unsigned i;

	for (i = 0; i < 16u; ++i)
		LP_PalSetFaded(base + i,
		               (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]));
}

// sub_02030A3C(item): an item's own art, which game state 8's pop-up
// asks for and the record's screens ask for as the cursor moves
// (sub_02083868 loads the same three as textures).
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
	if (!panel_have && AaPack_RecordPanel(panel, PANEL_BYTES) >= 0)
		panel_have = 1;
	if (item == loaded_item && have)
		return;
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
	pal_item = 0xFFFFu;             // the palettes follow at the next draw
}

// The detail's palettes: the three blocks, the panel, the marks.
static void DetailPalettes(void)
{
	unsigned which;

	for (which = 0; which < 3u; ++which) {
		unsigned w, h;

		AaPack_ItemShape(which, &w, &h);
		Palette(which == 0 ? icon : (which == 1 ? name : detail), w * h, which);
	}
	if (panel_have)
		Palette(panel, AaPack_RecordPanelWidth() * AaPack_RecordPanelHeight(),
		        PANEL_BANK);
}

// One 4bpp block into the frame, colour 0 transparent, each index through
// `lut` to the palette entry it lands on: its own bank's, or the pop-up's
// shared one (PopupMerge).
//
// The record draws its panel and blocks every frame -- 26 K pixels on the
// detail -- so this runs from work RAM, and a row wholly on the surface
// is drawn without testing each pixel's x.
LP_RAMLEAF static void RecordPaint(const uint8_t *block, unsigned w, unsigned h,
                                   int x0, int y0, const uint8_t *lut)
{
	uint8_t *fb = LP_Fb();
	unsigned y;
	int inside = x0 >= 0 && x0 + (int) w <= LP_FB_W;

	if (x0 >= LP_FB_W || x0 + (int) w <= 0)
		return;                 // wholly off the side: the pop-up's way out
	for (y = 0; y < h; ++y) {
		const uint8_t *src = &block[y * (w / 2)];
		int yy = y0 + (int) y;
		unsigned x;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		if (inside) {
			uint8_t *dst = fb + (unsigned) yy * LP_FB_W + (unsigned) x0;

			for (x = 0; x < w; x += 2, dst += 2) {
				unsigned b = *src++;

				if (b & 15u)
					dst[0] = lut[b & 15u];
				if (b >> 4)
					dst[1] = lut[b >> 4];
			}
			continue;
		}
		for (x = 0; x < w; x += 2) {
			uint8_t b = *src++;
			int xx = x0 + (int) x;

			if ((b & 15u) && xx >= 0 && xx < LP_FB_W)
				fb[yy * LP_FB_W + xx] = lut[b & 15u];
			if ((b >> 4) && xx + 1 >= 0 && xx + 1 < LP_FB_W)
				fb[yy * LP_FB_W + xx + 1] = lut[b >> 4];
		}
	}
}

// The ordinary case: a block in its own bank.
static void RecordBlit(const uint8_t *block, unsigned w, unsigned h,
                       int x0, int y0, unsigned bank)
{
	uint8_t lut[16];
	unsigned base = BankAt(bank), i;

	for (i = 0; i < 16u; ++i)
		lut[i] = (uint8_t) (base + i);
	RecordPaint(block, w, h, x0, y0, lut);
}

// **The record's four marks** (sub_02030C68 and the page arrows,
// through AaPort_ScreenMark and the list's own draw).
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

static uint8_t marks[MARK_BYTES];
static int marks_have;
static int mark_shown[2];
static int mark_x[2], mark_y[2];

static int MarksLoad(void)
{
	if (marks_have)
		return 1;
	if (AaPack_RecordMarksRaw() == MARK_BYTES
	    && AaPack_RecordMarkSide() == MARK_SIDE
	    && AaPack_RecordMark(marks, MARK_BYTES) >= 0)
		marks_have = 1;
	return marks_have;
}

// 0 the "!", 1 the "?", 2 and 3 the triangles (AaPack_RecordMarkOffset).
static const uint8_t *MarkSprite(unsigned which)
{
	return &marks[AaPack_RecordMarkOffset(which)];
}
#define MARK_LEFT  2u
#define MARK_RIGHT 3u

void AaPort_ScreenMark(unsigned which, int shown, int x, int y)
{
	if (which >= 2u)
		return;
	mark_shown[which] = shown;
	mark_x[which] = x;
	mark_y[which] = y;
	if (shown)
		MarksLoad();
}

// -- the list's grid -----------------------------------------------------

// The eight icons of the page the cursor is on, each unpacked, given a
// bank and scaled 64 to 44 by nearest sampling. Done when the page
// changes -- the DS loads the page's textures at the same moments
// (0x0208455C, 0x02084480, 0x02083B4C).
//
// **The tray on show is not always the tab.** sub_020928E0 draws the tab's
// own tray while the turn counter (+0xDF6, c->slide) is below 0x5A and
// the other one past it, turning in; edge-on at 0x5A exactly, neither.
// The entry holds the tab at profiles while the evidence tray turns in,
// so keyed on the tab alone the grid showed the profiles under
// "Attorney's Badge" (the user, on the console, 2026-09-26).
#define TRAY_EDGE 0x5Au

static int TrayShown(const AaListCursor *c)
{
	return c->slide > TRAY_EDGE ? !c->profiles : c->profiles;
}

// Each slot's sixteen colours as its icon carried them, so the palette
// refresh every frame (PalettesStale) puts them back without unpacking
// the eight icons again -- which it did, every frame, and cost the
// console about a quarter of a second a frame on the list.
static uint8_t grid_pal[GRID_SLOTS][32];

static void GridRepalette(void)
{
	unsigned i, k;

	for (i = 0; i < grid_count; ++i)
		for (k = 0; k < 16u; ++k)
			LP_PalSetFaded(BankAt(GRID_BANK0 + i) + k,
			               (uint16_t) ((grid_pal[i][2 * k] << 8) | grid_pal[i][2 * k + 1]));
}

static void GridLoad(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	const AaListCursor *c = &t->cursor;
	int shown = TrayShown(c);
	const uint8_t *list = shown ? g->screen->profile : g->screen->evidence;
	unsigned count = shown ? g->screen->profile_count : g->screen->evidence_count;
	unsigned row = shown ? c->profile_row : c->row;
	unsigned first = row * AA_LIST_ACROSS;
	unsigned n = count > first ? count - first : 0u;
	uint32_t key;
	unsigned i;

	if (n > GRID_SLOTS)
		n = GRID_SLOTS;
	key = ((uint32_t) shown << 24) | ((uint32_t) row << 16) | ((uint32_t) n << 8)
	      | (n ? list[first] : 0xFFu);
	if (key == grid_key)
		return;
	grid_key = key;
	grid_count = 0;
	for (i = 0; i < n; ++i) {
		unsigned item = list[first + i];
		unsigned y;

		grid_item[i] = (uint8_t) item;
		if (item >= AA_RECORD_SLOTS * 4u || !AaPack_ItemHas(item)
		    || AaPack_ItemBlock(item, AA_ITEM_ICON, scratch, sizeof scratch) < 0) {
			memset(grid_px[i], 0, sizeof grid_px[i]);
			continue;
		}
		Palette(scratch, ICON_SIDE * ICON_SIDE, GRID_BANK0 + i);
		memcpy(grid_pal[i], scratch + ICON_SIDE * ICON_SIDE / 2, sizeof grid_pal[i]);
		for (y = 0; y < GRID_SIDE; ++y) {
			unsigned sy = y * ICON_SIDE / GRID_SIDE;
			const uint8_t *src = &scratch[sy * (ICON_SIDE / 2)];
			uint8_t *dst = &grid_px[i][y * GRID_SIDE];
			unsigned x;

			for (x = 0; x < GRID_SIDE; ++x) {
				unsigned sx = x * ICON_SIDE / GRID_SIDE;
				unsigned v = (src[sx >> 1] >> ((sx & 1u) * 4u)) & 15u;

				dst[x] = (uint8_t) (v ? BankAt(GRID_BANK0 + i) + v : 0u);
			}
		}
	}
	grid_count = n;
}

static void GridDraw(void)
{
	uint8_t *fb = LP_Fb();
	unsigned i, y;

	for (i = 0; i < grid_count; ++i) {
		int x0 = GRID_X0 + (int) (i & 3u) * GRID_STEP;
		int y0 = GRID_Y0 + (int) (i >> 2) * GRID_STEP;

		for (y = 0; y < GRID_SIDE; ++y) {
			const uint8_t *src = &grid_px[i][y * GRID_SIDE];
			uint8_t *dst = &fb[(y0 + (int) y) * LP_FB_W + x0];
			unsigned x;

			for (x = 0; x < GRID_SIDE; ++x)
				if (src[x])
					dst[x] = src[x];
		}
	}
}

// -- the two screens ------------------------------------------------------

int LP_RecordUp(const AaGlobals *g)
{
	return g && g->touch && AaRecord_ScreenUp(g);
}

static unsigned Kind(const AaGlobals *g)
{
	const AaTouch *t = g->touch;

	return t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
}

// The fill's palette index. **Not 0**: index 0 is transparent to the
// text layer beneath the bitmap, and the last message's glyphs showed
// through the record (`m6-record_46.png`, "...!" under the badge). The
// frame bank's entry 0 is unused by the frame's art, so it is the
// record's opaque black. LP_RECORD_FILL overrides it for a capture that
// needs to see where the fill went.
#define FILL_INDEX (FRAME_BANK * LP_PAL_BANK_SIZE)
#ifndef LP_RECORD_FILL
#define LP_RECORD_FILL FILL_INDEX
#endif

static void ListDraw(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	const AaListCursor *c = &t->cursor;
	unsigned last = TrayShown(c) ? c->profile_last_row : c->last_row;

	if (PalettesStale(1u)) {
		GridRepalette();
		if (have)
			Palette(name, NAME_W * NAME_H, LIST_NAME_BANK);
		if (MarksLoad())
			Palette(marks, MARK_COUNT * MARK_PIXELS, LIST_MARK_BANK);
		pal_mode = 1u;
		pal_item = loaded_item;
		pal_scene_loads = LP_SceneLoads();
	}
	GridLoad(g);
	if (have)
		RecordBlit(name, NAME_W, NAME_H, LIST_NAME_X, LIST_NAME_Y, LIST_NAME_BANK);
	if (c->slide != TRAY_EDGE)      // edge-on: sub_020928E0 draws no tray
		GridDraw();
	// The page arrows, when there is a page to turn to (sub_02084A1C
	// takes their elements only then).
	if (last != 0 && marks_have) {
		RecordBlit(MarkSprite(MARK_LEFT), MARK_SIDE, MARK_SIDE,
		     ARROW_LEFT_X, ARROW_Y, LIST_MARK_BANK);
		RecordBlit(MarkSprite(MARK_RIGHT), MARK_SIDE, MARK_SIDE,
		     ARROW_RIGHT_X, ARROW_Y, LIST_MARK_BANK);
	}
}

static void DetailDraw(const AaGlobals *g)
{
	const uint8_t *blocks[3];
	unsigned which, w, h;

	(void) g;
	if (!have)
		return;
	if (PalettesStale(2u)) {
		DetailPalettes();
		if (MarksLoad())
			Palette(marks, MARK_COUNT * MARK_PIXELS, MARK_BANK);
		pal_mode = 2u;
		pal_item = loaded_item;
		pal_scene_loads = LP_SceneLoads();
	}
	// **The panel goes on top of the fill**, under the blocks. It is
	// three pieces of the original put back together at build time --
	// the ARM9's map at 0x020A6D38, /data.bin's 35 tiles at 0x01A817F4
	// and the palette sub_02030D60 sends to slot 0x11 -- and its two
	// windows are index 0, so the fill shows through them and the icon,
	// the name and the detail land in the holes.
	if (panel_have)
		RecordBlit(panel, AaPack_RecordPanelWidth(), AaPack_RecordPanelHeight(),
		     AaPack_RecordPanelX(), 0, PANEL_BANK);
	blocks[0] = icon;
	blocks[1] = name;
	blocks[2] = detail;
	for (which = 0; which < 3u; ++which) {
		int bx = (which == AA_ITEM_ICON ? ICON_X : PANEL_X) + REST_X;
		int by = which == AA_ITEM_DETAIL ? DETAIL_Y
		       : (which == AA_ITEM_NAME ? NAME_Y : ICON_Y);

		AaPack_ItemShape(which, &w, &h);
		RecordBlit(blocks[which], w, h, bx, by, which);
	}
	// The two marks last, over everything, the way the original's OAM
	// 34 and 35 sit above the item's blocks (sub_02030C68 writes their x
	// as a constant, 0 and 0xE0).
	if (marks_have) {
		unsigned m;

		for (m = 0; m < 2u; ++m)
			if (mark_shown[m])
				RecordBlit(MarkSprite(m), MARK_SIDE, MARK_SIDE, mark_x[m], mark_y[m],
				     MARK_BANK);
	}
}

// -- the pop-up ---------------------------------------------------------
//
// ref-ds-popup-07.png / -12.png (2026-09-23): on the DS the "added to
// the Court Record" pop-up is the item's panel -- the very panel and
// blocks the detail draws -- sliding in from the right across the **top
// screen**, over the scene, to rest at x 8, while the text box says
// what was added and the touch screen shows the record's list with the
// item's slot blinking (the forced show), which any key ends. Here the
// top screen is the view, so the panel is drawn as the DS draws it, at
// the x the core slides (`rec->x`, from 0x110 down twelve a frame, and
// on out to the left fourteen a frame when the key comes); the list
// under it is not drawn, since its one function is the key.
//
// Its palettes: the scene is showing, so the background range is the
// picture's. **Two of the objects' banks** hold them when the item's
// colours allow (PopupMerge): the icon in one, and the panel, the name and
// the detail in the other, whose colours between them fit sixteen. The
// objects keep the other two, and the picture keeps every colour of its
// own. Until 2026-09-26 four banks went at the top of the palette
// (192..255), which a picture of 176 colours reaches: the judge's
// backdrop lost its last colours for the pop-up's frames (the user, on
// the console). An item whose colours do not fit falls back to that
// (DIFFERENCES.md).
#define POPUP_BANKS  4u
// The first bank: right above the picture's own colours when the four
// fit there, else the top of the palette.
static unsigned PopupBank0(void)
{
	unsigned base = AaPack_PaletteBase();
	unsigned top = (256u - POPUP_BANKS * LP_PAL_BANK_SIZE - base) / LP_PAL_BANK_SIZE;
	unsigned end = LP_ScenePaletteEnd();
	unsigned bank = end > base ? (end - base + LP_PAL_BANK_SIZE - 1u) / LP_PAL_BANK_SIZE : 0u;

	return bank < top ? bank : top;
}
#define POPUP_BANK0  PopupBank0()
#define POPUP_X_WRAP 0x200              // rec->x is nine bits wide
#define POPUP_MODE   3u

// An OAM x: nine bits, signed.
static int Wrap9(int v)
{
	return ((v & 0x1FF) ^ 0x100) - 0x100;
}

int LP_PopupUp(const AaGlobals *g)
{
	return g && g->state == 8 && g->sub_state != 0;
}

// -- the pop-up's shared bank --

static unsigned merge_item = 0xFFFFu;   // the item PopupMerge last ran for
static int merge_ok;
static uint8_t merge_lut[3][16];        // name, detail, panel: index -> slot
static uint16_t merge_pal[16];
static int popup_held;                  // two of the objects' banks are the pop-up's

static uint16_t BlockColour(const uint8_t *block, unsigned pixels, unsigned i)
{
	const uint8_t *pal = block + pixels / 2;

	return (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]);
}

// Which of its sixteen indices a block draws with. A byte array rather
// than a mask: `1 << v` is a libgcc call a pixel on the SH-1.
static void Seen(const uint8_t *block, unsigned pixels, uint8_t *seen)
{
	unsigned i;

	memset(seen, 0, 16);
	for (i = 0; i < pixels / 2; ++i) {
		seen[block[i] & 15u] = 1;
		seen[block[i] >> 4] = 1;
	}
}

// The panel's colours, then each colour the name and the detail draw with
// that is not among them in a slot the panel does not draw with: one bank
// for the three, and the indices each block's pixels go through. Once an
// item.
static int PopupMerge(void)
{
	unsigned pw = AaPack_RecordPanelWidth() * AaPack_RecordPanelHeight();
	const uint8_t *blocks[2];
	uint8_t seen[16], taken[16];
	unsigned b, i, k, w, h;

	if (!panel_have)
		return 0;
	if (merge_item == loaded_item)
		return merge_ok;
	merge_item = loaded_item;
	merge_ok = 0;
	blocks[0] = name;
	blocks[1] = detail;
	Seen(panel, pw, taken);
	taken[0] = 1;
	for (i = 0; i < 16u; ++i) {
		merge_pal[i] = BlockColour(panel, pw, i);
		merge_lut[2][i] = (uint8_t) i;
	}
	for (b = 0; b < 2u; ++b) {
		AaPack_ItemShape(b == 0 ? AA_ITEM_NAME : AA_ITEM_DETAIL, &w, &h);
		Seen(blocks[b], w * h, seen);
		for (i = 1; i < 16u; ++i) {
			uint16_t c;

			if (!seen[i])
				continue;
			c = BlockColour(blocks[b], w * h, i);
			for (k = 1; k < 16u && !(taken[k] && merge_pal[k] == c); ++k)
				;
			if (k == 16u) {
				for (k = 1; k < 16u && taken[k]; ++k)
					;
				if (k == 16u)
					return 0;
				taken[k] = 1;
				merge_pal[k] = c;
			}
			merge_lut[b][i] = (uint8_t) k;
		}
	}
	merge_ok = 1;
	return 1;
}

void LP_PopupBanks(const AaGlobals *g)
{
	int want = 0;

	if (LP_PopupUp(g)) {
		AaPort_ItemArt(g->popup_item);
		want = have && PopupMerge();
	}
	if (want) {
		LP_AnimReserveBanks(2);         // again each frame: the icon window lets go of its own
		popup_held = 1;
	} else if (popup_held) {
		popup_held = 0;
		LP_AnimReserveBanks(0);
	}
}

int LP_RecordView(const AaGlobals *g)
{
	return LP_RecordUp(g) && !LP_PopupUp(g) && !AaRecord_CheckUp(g);
}

void LP_PopupDraw(const AaGlobals *g)
{
	const uint8_t *blocks[3];
	uint8_t lut[4][16];
	unsigned which, w, h, i;
	int x = (int) (g->screen->x & (POPUP_X_WRAP - 1));
	int px = x;

	if (!LP_PopupUp(g))
		return;
	AaPort_ItemArt(g->popup_item);
	if (!have)
		return;
	// **Each sprite wraps on its own** (sub_0203093C): its attr1 is its
	// own base plus rec->x, nine bits, so on the way out (kind 3, x from
	// 8 down fourteen a frame to park at 8 - 266 = 0xFE) a block reads
	// as negative while its base plus x is past 0x100. And the icon at
	// x 0xFE is written at 0x140, off the screen. Reading one x for the
	// lot, the parked icon came back in at the right (the user, on the
	// console). The panel is BG2 on the DS, moved through the tilemap's
	// ring rather than an x, so it is unwrapped by the direction: gone
	// to the left once kind 3 has taken x below the rest.
	if (g->screen->slide == 3 && px > REST_X)
		px -= POPUP_X_WRAP;
	blocks[0] = icon;
	blocks[1] = name;
	blocks[2] = detail;
	// Each block's (and last the panel's) indices to palette entries.
	if (popup_held && merge_ok && merge_item == loaded_item) {
		unsigned base = LP_AnimReservedBase();

		AaPack_ItemShape(AA_ITEM_ICON, &w, &h);
		for (i = 1; i < 16u; ++i) {
			LP_PalSetFaded(base + i, BlockColour(icon, w * h, i));
			LP_PalSetFaded(base + LP_PAL_BANK_SIZE + i, merge_pal[i]);
		}
		for (i = 0; i < 16u; ++i) {
			lut[0][i] = (uint8_t) (base + i);
			for (which = 1; which < 4u; ++which)
				lut[which][i] = (uint8_t) (base + LP_PAL_BANK_SIZE
				                           + merge_lut[which - 1u][i]);
		}
	} else {
		for (which = 0; which < 4u; ++which) {
			unsigned at = BankAt(POPUP_BANK0 + which);

			if (which < 3u) {
				AaPack_ItemShape(which, &w, &h);
				Palette(blocks[which], w * h, POPUP_BANK0 + which);
			} else if (panel_have)
				Palette(panel, AaPack_RecordPanelWidth()
				               * AaPack_RecordPanelHeight(),
				        POPUP_BANK0 + 3u);
			for (i = 0; i < 16u; ++i)
				lut[which][i] = (uint8_t) (at + i);
		}
	}
	if (panel_have)
		// The panel is a background on the DS, not moved by the
		// record's x: at rest (x = 8) its windows have to be where the
		// blocks are, so it goes REST_X to the left of them.
		RecordPaint(panel, AaPack_RecordPanelWidth(), AaPack_RecordPanelHeight(),
		            AaPack_RecordPanelX() + px - REST_X, 0, lut[3]);
	for (which = 0; which < 3u; ++which) {
		int bx = which == AA_ITEM_ICON ? Wrap9(x == 0xFE ? 0x140 : ICON_X + x)
		                               : Wrap9(PANEL_X + x);
		int by = which == AA_ITEM_DETAIL ? DETAIL_Y
		       : (which == AA_ITEM_NAME ? NAME_Y : ICON_Y);

		AaPack_ItemShape(which, &w, &h);
		RecordPaint(blocks[which], w, h, bx, by, lut[which]);
	}
	// The whole surface declared dirty: a band the height of the panel
	// left copies of it behind as it slid out (m6-popup-sheet.png, the
	// first run), and the pop-up is up for a hundred frames at most.
	LP_FbTouchAll();
	pal_mode = POPUP_MODE;          // the record's own screens lay theirs afresh
}

void LP_RecordDraw(const AaGlobals *g)
{
	if (!LP_RecordUp(g))
		return;
	// **The Check**: its picture was loaded as the scene's backdrop
	// (AaPort_PictureNow), so the view is that backdrop and nothing
	// drawn on it this frame -- the cast belongs to the room, not to a
	// report page. The record's own palettes go in again afterwards.
	if (AaRecord_CheckUp(g)) {
		LP_FbRestoreView();
		LP_FbTouch(0, 0, LP_FB_W, AA_VIEW_H);
		pal_mode = 0;
		return;
	}
	// **The view is the record's while it is up**, which is what D12
	// settled. Filling it first is not tidiness: the screens' palettes
	// land in the background's range, which is only free *because* no
	// background is showing. Leaving the backdrop under them painted
	// the office in the record's sixteen colours --
	// `screenshots\m5-record-clash.png`.
	LP_PalSetFaded(FILL_INDEX, 0);
	memset(LP_Fb(), LP_RECORD_FILL, (size_t) LP_FB_W * AA_VIEW_H);
	LP_FbTouch(0, 0, LP_FB_W, AA_VIEW_H);
	if (Kind(g) == AA_TS_RECORD)
		ListDraw(g);
	else
		DetailDraw(g);
}

// The cursor frame: sprites, so it is decided after the menus have had
// their say (LP_MenuSync hides the frame when no menu is up). The list
// keeps the frame's rectangle in its record (+0x3E, +0x40): the slot's
// while it waits, easing away as the detail opens (mode 7) and to the
// middle as the record leaves to present (mode 9).
void LP_RecordSync(const AaGlobals *g)
{
	const AaTouch *t;
	const AaTouchScreen *s;
	unsigned d;

	if (!LP_RecordUp(g))
		return;
	t = g->touch;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0;
	s = &t->scr[d];
	// sub_020928E0 draws the frame's four corners only while +0x3B is 0:
	// it is 1 through the entry, the page turns, the tab flip and the
	// leaving, and blinks for the forced show.
	//
	// **And not while it travels** (the user, 2026-09-26): on the DS the
	// frame eases from the slot to the detail as an item opens (mode 7),
	// back to the slot from there (mode 8) and to the middle as the
	// record leaves to present (mode 9) -- on the touch screen, where it
	// reads as the record's own motion. Over the whole view it read as
	// the cursor dancing across the screen, so here it goes the moment an
	// item is chosen and comes back only once the list waits again with
	// the frame on its slot (DIFFERENCES.md).
	if (Kind(g) == AA_TS_RECORD && s->byte3b == 0
	    && t->mode[d] != 7 && t->mode[d] != 8 && t->mode[d] != 9
	    && grid_count != 0 && !LP_PopupUp(g))
		LP_FrameShow(s->word3e, s->word40, (int) GRID_SIDE, (int) GRID_SIDE,
		             FRAME_BANK);
	else
		LP_FrameHide();
}

// The screen has gone: the next time it comes up its palettes are laid
// out afresh, whichever screen it is.
void LP_RecordAway(void)
{
	if (pal_mode != 0) {
		// The scene's colours back in the range the record borrowed --
		// `m6-record_30.png` is the office in the record's palette
		// without this.
		LP_SceneRepalette();
		pal_mode = 0;
		grid_key = 0xFFFFFFFFu;
	}
}

// **The mouse** (decision D1). On the list, each item's slot: a first
// click moves the cursor to it, a click on the item the cursor is on
// opens it (A). The page arrows, when there is a page to turn to (their
// elements, 0x14 x 0x40 at (0, 0x28) and (0xEC, 0x28)): the cursor to
// the page's first or last slot, then one step past it.
void LP_RecordTargets(const AaGlobals *g, unsigned list)
{
	const AaTouch *t;
	const AaListCursor *c;
	unsigned d, i, last;

	if (!LP_RecordUp(g) || Kind(g) != AA_TS_RECORD || AaRecord_CheckUp(g))
		return;
	t = g->touch;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (t->mode[d] != 2 || grid_count == 0)
		return;
	for (i = 0; i < grid_count; ++i)
		LP_MouseTarget(GRID_X0 + (int) (i & 3u) * GRID_STEP,
		               GRID_Y0 + (int) (i >> 2) * GRID_STEP,
		               (int) GRID_SIDE, (int) GRID_SIDE, AA_MT_CHOOSE_OR, list, i, AA_KEY_A);
	c = &t->cursor;
	last = c->profiles ? c->profile_last_row : c->last_row;
	if (last != 0) {
		LP_MouseTarget(0, 0x28, 0x14, 0x40, AA_MT_CHOOSE, list, 0, AA_KEY_LEFT);
		LP_MouseTarget(0xEC, 0x28, 0x14, 0x40, AA_MT_CHOOSE, list, grid_count - 1u,
		               AA_KEY_RIGHT);
	}
}
