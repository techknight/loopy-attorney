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
//   * **the list** (state 0B): the item's name on its bar, the eight-slot
//     grid of icons in the rectangles of 0x020B12E4 -- (34, 62) (82, 62)
//     (130, 62) (178, 62) and the row below at 110, 44 square -- the
//     cursor frame round the slot the cursor is on, and the two page
//     arrows when the list has more than one page;
//   * **the detail** (state 0C): the item's icon, name and note in the
//     DS's touch-screen layout, and its long description on the desk.
//
// Both on the DS's touch screen itself -- its courthouse picture and the
// record's furniture, composed into the backdrop once a screen (below,
// "the DS's touch screen under the record"). The keys are the strip's
// (platform/lp_strip.c); the plates in the view are the DS's pictures of
// them. The pop-up (game state 8) is the DS's top screen, and draws the
// same three blocks on the panel the top screen has.
//
// ## Nothing here is designed
//
// The pop-up's layout came out of the OAM `src/aa_state.c` has carried
// since it was ported (`AaScreen_Sprites`) read against the loader
// `sub_02030A3C`:
//
//   | block  | sprite entries | tile        | at              | size    |
//   |--------|----------------|-------------|-----------------|---------|
//   | icon   | 51             | 0x30 = 0x1800 | (x, 24)       | 64 x 64 |
//   | name   | 43..46         | 0x60 = 0x3000 | (96 + x, 24)  | 128 x 16|
//   | detail | 41..42         | 0x40 = 0x2000 | (96 + x, 40)  | 128 x 64|
//
// The list's grid is the element table's, to the pixel, and its icons
// are the same 64 x 64 blocks the DS textures its slots with
// (sub_02084090), scaled nearest at load to the 40 square the DS shows.
// The name's block is the one the DS textures the bar with
// (sub_02084298).
//
// ## The palettes
//
// The whole background range is free while the record is up (no scene
// shows), and the two screens lay it out differently:
//
//   * the list: eight banks for the eight slots, one for the arrows, and
//     the last bank for the cursor frame's sprites; the name bank holds
//     one of the art's (the name's colours ride in its spare entries);
//   * the detail: the icon, the name, the note, and the description's
//     white.
//
// The art's own banks are the objects' (16..79) and the name bank.
//
// Switching screens reloads them, which is what the DS does with its
// textures at the same moments.
//
#include <stdint.h>
#include <string.h>

#include "aa_element.h"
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

#include "lp_strip.h"
#include "lp_text.h"

#include "aa_gen/aa_record_art_gen.h"
#include "aa_gen/aa_desc_gen.h"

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

// The grid, from the element table at 0x020B12E4 (src/aa_list.h); the
// icons are 40 square, 2 in from each slot's corner (the DS's shelf
// shows its slot frames round them).
#define GRID_X0      34
#define GRID_Y0      62
#define GRID_STEP    48
#define GRID_SIDE    44u
#define GRID_ICON    40u
#define GRID_INSET   2
// The name on the bar: sub_020928E0 puts the 128-wide block at
// s24 + (s28 - 128) / 2, s26 + 2 of the list's block -- (64, 38) at the
// list's rest, (98, 40) at the detail's.
#define LIST_NAME_X  64
#define LIST_NAME_Y  38
// The page arrows over the side bars: texture records 0x19 and 0x1D at
// (0 + wobble, 96) and (240 - wobble, 96), the wobble 0, 1, 2, 3, 2, 1 a
// step every three frames (0x020C9F44).
#define ARROW_LEFT_X  0
#define ARROW_RIGHT_X 240
#define ARROW_Y       96
#define DET_ARROW_Y   64              // the detail's bars: y 0x28, 0x40 tall
// The detail's content on the DS's touch screen (0C): the icon in its
// frame (0x020CA194), the name on the panel's bar, the note on its green
// (0x020CA1C4, 50 rows of the 64 showing).
#define DET_ICON_X   21
#define DET_ICON_Y   40
#define DET_NAME_X   98
#define DET_NAME_Y   40
#define DET_NOTE_X   96
#define DET_NOTE_Y   56
#define DET_NOTE_H   50u

static unsigned loaded_item = 0xFFFFu;
static int have;
static unsigned loads;
static int last_result;

// The slots' icons, scaled to their squares at load and kept as
// palette indices with the bank already in, 0 transparent.
static uint8_t grid_px[GRID_SLOTS][GRID_ICON * GRID_ICON];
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
// the Check (the fill entry is rewritten by the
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
	LP_FbTouch(x0, y0, (int) w, (int) h);   // the art under it is the backdrop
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
		for (y = 0; y < GRID_ICON; ++y) {
			unsigned sy = y * ICON_SIDE / GRID_ICON;
			const uint8_t *src = &scratch[sy * (ICON_SIDE / 2)];
			uint8_t *dst = &grid_px[i][y * GRID_ICON];
			unsigned x;

			for (x = 0; x < GRID_ICON; ++x) {
				unsigned sx = x * ICON_SIDE / GRID_ICON;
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
		int x0 = GRID_X0 + GRID_INSET + (int) (i & 3u) * GRID_STEP;
		int y0 = GRID_Y0 + GRID_INSET + (int) (i >> 2) * GRID_STEP;

		for (y = 0; y < GRID_ICON; ++y) {
			const uint8_t *src = &grid_px[i][y * GRID_ICON];
			uint8_t *dst = &fb[(y0 + (int) y) * LP_FB_W + x0];
			unsigned x;

			for (x = 0; x < GRID_ICON; ++x)
				if (src[x])
					dst[x] = src[x];
		}
		LP_FbTouch(x0, y0, (int) GRID_ICON, (int) GRID_ICON);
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

// -- the DS's touch screen under the record -------------------------------
//
// **The record's art** (the user, 2026-09-26: "it's just a black screen
// behind the items"): the courthouse picture sub_0203ADD0 leaves under
// both record screens, with the stripes its mode 0xD lays over it, and
// the record's furniture -- the list's shelf, name bar and side bars, the
// detail's band, rails, desk and frames, the title, the plates and the
// light grey frame round them -- in the DS's own layout, from the ROM by
// tools/aa_record_art.py. A variant (list or detail, Evidence or
// Profiles, with Check, with Present) is composed once into the scene's
// backdrop buffer, which the record borrows while it has the view
// (LP_SceneLend; the room comes back after it), so a frame draws only
// what changes on it: the icons, the name, the arrows.
//
// The stripes are the port's on the backdrop only (the DS lays them over
// its 3D layer too): every line y % 4 == 2 in a twin of the backdrop's
// bank, each colour four steps lighter (the DS's is 3.5).
//
// The art's banks: the objects' four -- nothing of the scene is drawn
// under the record (platform/lp_game.c) -- and the list's name bank for
// the furniture bank with entries to spare, where the list's name puts
// its colours.
#define ART_NONE 0xFFu

static void Seen(const uint8_t *block, unsigned pixels, uint8_t *seen);
static uint16_t BlockColour(const uint8_t *block, unsigned pixels, unsigned i);

static unsigned art_variant = ART_NONE;
static const uint8_t *art_pix;          // the unpacked pieces, in the loan's scratch
static const uint8_t *desc_txt;         // and the descriptions after them

static unsigned ArtBase(unsigned b)
{
	unsigned k, n = 0;

	if (b == AA_RECART_NAME_BANK)
		return BankAt(LIST_NAME_BANK);
	for (k = 0; k < b; ++k)
		if (k != AA_RECART_NAME_BANK)
			n++;
	return LP_PAL_BANK_FIRST + n * LP_PAL_BANK_SIZE;
}

static void ArtPalettes(void)
{
	unsigned b, i;

	for (b = 0; b < AA_RECART_BANKS; ++b)
		for (i = 1; i < 16u; ++i)
			LP_PalSetFaded(ArtBase(b) + i, aa_recart_bank[b][i]);
}

// One window of a piece: repeated where the window is larger, cropped
// where smaller, flipped; clipped to the view. No modulo and no variable
// shift: both are libgcc calls on the SH-1.
static void ArtPlace(uint8_t *fb, const AaRecArtPlace *p)
{
	const AaRecArtPiece *pc = &aa_recart_piece[p->piece];
	const uint8_t *src = art_pix + pc->off;
	unsigned rb = (pc->w + 1u) / 2u;
	unsigned base = ArtBase(2u + pc->bank);
	unsigned i, j, ii, jj = 0;

	for (j = 0; j < p->h; ++j) {
		int y = p->y + (int) j;
		unsigned sj = (p->flip & 2u) ? pc->h - 1u - jj : jj;
		const uint8_t *row = src + sj * rb;

		if (++jj == pc->h)
			jj = 0;
		if (y < 0 || y >= AA_VIEW_H)
			continue;
		for (i = 0, ii = 0; i < p->w; ++i) {
			int x = p->x + (int) i;
			unsigned si = (p->flip & 1u) ? pc->w - 1u - ii : ii;
			unsigned b = row[si >> 1];
			unsigned v = (si & 1u) ? b >> 4 : b & 15u;

			if (++ii == pc->w)
				ii = 0;
			if (v && x >= 0 && x < LP_FB_W)
				fb[y * LP_FB_W + x] = (uint8_t) (base + v);
		}
	}
}

// A piece the frame draws, at (x, y) its own size.
static void ArtPiece(unsigned piece, int x, int y)
{
	AaRecArtPlace p;

	p.x = (int16_t) x;
	p.y = (int16_t) y;
	p.w = aa_recart_piece[piece].w;
	p.h = aa_recart_piece[piece].h;
	p.piece = (uint8_t) piece;
	p.flip = 0;
	ArtPlace(LP_Fb(), &p);
	LP_FbTouch(x, y, p.w, p.h);
}

// **A new variant keeps the pieces and the descriptions**: they stay
// unpacked in the loan's scratch, after the view, and only the backdrop
// is unpacked again -- into the view's own second half, and widened
// forward in place (byte k of the packed rows lands at 2k and 2k + 1,
// never past k's own place in the second half, so nothing is read after
// it is written). The entry turns the tab at the tray's middle, which
// is a new variant, and unpacking all three again there held the entry
// for most of half a second on the console (the user, perf9).
static void ArtCompose(unsigned v, int fresh)
{
	unsigned view = LP_FB_W * LP_FB_H;
	unsigned shown = LP_FB_W * AA_VIEW_H;
	uint8_t *buf = LP_SceneLend();
	uint8_t *tail = buf + view;
	uint8_t *packed = buf + shown - AA_RECART_BACKDROP_RAW;
	unsigned cap = LP_SceneLendSize() - view;
	unsigned y, k;

	art_variant = v;
	if (fresh || !art_pix) {
		art_pix = 0;
		desc_txt = 0;
		if (aa_inflate(aa_recart_pieces_z, (unsigned) sizeof aa_recart_pieces_z,
		               tail, cap) == (int) AA_RECART_PIECES_RAW) {
			unsigned at = (AA_RECART_PIECES_RAW + 3u) & ~3u;

			art_pix = tail;
			// The descriptions after the pieces, for the detail's desk.
			if (at + AA_DESC_RAW <= cap
			    && aa_inflate(aa_desc_z, (unsigned) sizeof aa_desc_z, tail + at,
			                  cap - at) == (int) AA_DESC_RAW)
				desc_txt = tail + at;
		}
	}
	// The backdrop, widened into the view: the stripe lines through the
	// twin bank.
	if (aa_inflate(aa_recart_backdrop_z, (unsigned) sizeof aa_recart_backdrop_z,
	               packed, AA_RECART_BACKDROP_RAW) != (int) AA_RECART_BACKDROP_RAW) {
		memset(buf, 0, view);
		LP_SceneLendShow();
		return;
	}
	for (y = 0; y < AA_VIEW_H; ++y) {
		const uint8_t *s = packed + y * (LP_FB_W / 2u);
		uint8_t *d = buf + y * LP_FB_W;
		unsigned base = (y & 3u) == 2u ? ArtBase(1) : ArtBase(0);
		unsigned x;

		for (x = 0; x < LP_FB_W; x += 2u) {
			unsigned b = *s++;

			d[x] = (uint8_t) (base + (b & 15u));
			d[x + 1u] = (uint8_t) (base + (b >> 4));
		}
	}
	memset(buf + shown, 0, view - shown);
	// Then the pieces, which stay in the scratch for the arrows.
	if (art_pix)
		for (k = 0; k < AA_RECART_SEGS_PER; ++k) {
			unsigned s = aa_recart_variant[v][k], i;

			if (s == 0xFFu)
				break;
			for (i = 0; i < aa_recart_segment[s][1]; ++i)
				ArtPlace(buf, &aa_recart_place[aa_recart_segment[s][0] + i]);
		}
	LP_SceneLendShow();
}

// **Composed before the frame's second clear**, not in the draw: the
// draw comes after it, so the frame the art was composed in went out
// with the room still in the framebuffer and the record's colours
// already laid -- the room in the record's palette, held there while
// the entry composed again (the user, perf9). Here the clear that
// follows puts the art in the view the same frame.
static unsigned ArtVariant(const AaGlobals *g);

void LP_RecordPrepare(const AaGlobals *g)
{
	unsigned v;

	if (!LP_RecordView(g))
		return;
	v = ArtVariant(g);
	if (!LP_SceneLentCurrent()) {
		ArtCompose(v, 1);
		pal_mode = 0;                   // and every palette laid again
	} else if (v != art_variant) {
		ArtCompose(v, 0);
		pal_mode = 0;
	}
}

// **The item's description on the desk** (sub_0208E2CC:
// sub_020420C8(0, 0x71, 0x7000, ...)): two or three lines in the
// dialogue's font, white, the pen from x 18 with each glyph at the pen
// rounded down to even, lines 16 apart from y 0x71 -- the way the DS's
// baked texture has them (tools/aa_desc_gen.py reads it back and checks
// the port's font redraws it bit for bit). Not while the detail leaves
// (its mode 5).
#define DESC_X      0
#define DESC_Y      0x71
#define DESC_W      256
#define DESC_H      48
#define DESC_BANK   5u                  // a detail bank nothing else uses
#define DESC_INK    (BankAt(DESC_BANK) + 1u)
#define DESC_WHITE  0x7FFFu

static void DescDraw(unsigned item)
{
	const uint8_t *p;
	int pen = AA_DESC_PEN0, y = DESC_Y;

	if (!desc_txt || item >= AA_DESC_ITEMS || aa_desc_at[item] == 0xFFFFu)
		return;
	for (p = desc_txt + aa_desc_at[item]; *p != AA_DESC_END; ++p) {
		unsigned c = *p;

		if (c == AA_DESC_LINE) {
			pen = AA_DESC_PEN0;
			y += AA_DESC_PITCH;
		} else if (c == AA_DESC_NARROW) {
			pen += AA_DESC_NARROW_W;
		} else if (c < AA_DESC_CODES) {
			unsigned glyph = aa_desc_glyph[c];

			LP_StripGlyph(glyph, pen & ~1, y, DESC_INK);
			pen += (int) LP_TextAdvance(glyph);
		}
	}
	LP_FbTouch(DESC_X, DESC_Y, DESC_W, DESC_H);
}

// Which variant the screen wants: detail << 3 | profiles << 2 | check
// << 1 | present (tools/aa_record_art.py, variant_index). The list's tab
// is the tray on show, which turns at the flip's middle.
static unsigned ArtVariant(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned detail = Kind(g) == AA_TS_DETAIL;
	unsigned profiles = detail ? t->cursor.profiles != 0 : TrayShown(&t->cursor) != 0;
	unsigned check = detail && AaRecord_HasCheck(g);
	unsigned present = t->by_present || g->state_b3 == 1 || g->state_b3 == 2;
	unsigned mode = t->mode[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
	static unsigned last_present;

	// The game word is rewritten before the list's plates drop
	// (0x020957E4, mode 9's present), so for the leave the art would turn
	// to the other set, the Profiles plate up on the emptied record (the
	// user, perf21): the last set shown stays until the list is gone, as
	// the strip's row does (platform/lp_strip.c).
	if (Kind(g) == AA_TS_RECORD && (mode == 3 || mode == 9))
		present = last_present;
	else
		last_present = present;
	return detail << 3 | profiles << 2 | check << 1 | present;
}

// The list's name through the name bank's spare entries: each colour
// the block draws with, in the order it first meets them.
static uint8_t name_lut[16];

static void NameColours(void)
{
	unsigned base = ArtBase(AA_RECART_NAME_BANK);
	unsigned next = AA_RECART_FREE_SLOT, i;
	uint8_t seen[16];

	memset(name_lut, 0, sizeof name_lut);
	if (!have)
		return;
	Seen(name, NAME_W * NAME_H, seen);
	for (i = 1; i < 16u; ++i) {
		if (!seen[i])
			continue;
		if (next > 15u)
			next = 15u;             // more than the spare entries: the last shared
		LP_PalSetFaded(base + next, BlockColour(name, NAME_W * NAME_H, i));
		name_lut[i] = (uint8_t) (base + next);
		next++;
	}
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

// Whether the list's cursor frame is up: sub_020928E0 draws it only
// while +0x3B is 0 (1 through the entry, the page turns, the tab flip
// and the leaving), and the port not while it travels (DIFFERENCES.md).
#define LIST_FRAME_S 10         // 0x02094068: the quarters' spacing on the list

static int FrameWanted(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0;
	const AaTouchScreen *s = &t->scr[d];

	return Kind(g) == AA_TS_RECORD && s->byte3b == 0
	       && t->mode[d] != 7 && t->mode[d] != 8 && t->mode[d] != 9
	       && grid_count != 0 && !LP_PopupUp(g);
}

static void ListDraw(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	const AaListCursor *c = &t->cursor;
	unsigned mode = t->mode[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
	unsigned last = c->profiles ? c->profile_last_row : c->last_row;

	if (PalettesStale(1u)) {
		GridRepalette();
		ArtPalettes();
		NameColours();          // after: they share the name bank
		pal_mode = 1u;
		pal_item = loaded_item;
		pal_scene_loads = LP_SceneLoads();
	}
	GridLoad(g);
	// The name bar is empty through a page turn (mode 4, 0x02092D0C).
	if (have && mode != 4) {
		RecordPaint(name, NAME_W, NAME_H, LIST_NAME_X, LIST_NAME_Y, name_lut);
		LP_FbTouch(LIST_NAME_X, LIST_NAME_Y, (int) NAME_W, (int) NAME_H);
	}
	if (c->slide != TRAY_EDGE)      // edge-on: sub_020928E0 draws no tray
		GridDraw();
	if (FrameWanted(g) && art_pix) {
		// **The cursor frame is the record's own art**: sub_020928E0
		// (0x020932D8-0x0209348C) draws sai_13's four 34-square
		// quarters (records 0x23-0x26) at (X, Y), (X + S, Y),
		// (X, Y + S) and (X + S, Y + S), with S = 10 for the list
		// (0x02094068): a light grey bevel two pixels wide flush round
		// the slot's 44 square. The port drew the menus' orange corners
		// there, ten pixels narrower (the user, perf11: "doesn't quite
		// fill the grey squares").
		const AaTouch *t = g->touch;
		const AaTouchScreen *s = &t->scr[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
		int x = s->word3e, y = s->word40;

		ArtPiece(AA_RECART_P_CORNER_TL, x, y);
		ArtPiece(AA_RECART_P_CORNER_TR, x + LIST_FRAME_S, y);
		ArtPiece(AA_RECART_P_CORNER_BL, x, y + LIST_FRAME_S);
		ArtPiece(AA_RECART_P_CORNER_BR, x + LIST_FRAME_S, y + LIST_FRAME_S);
	}
	// The page arrows, when the tab has a page to turn to (0x020930F0),
	// wobbling out and back -- only at rest, modes 2 and 10
	// (0x02093160); the entry, a turn, the flip and the leave draw the
	// side bars bare.
	if (last != 0 && (mode == 2 || mode == 10) && art_pix) {
		static const uint8_t wobble[6] = { 0, 1, 2, 3, 2, 1 };
		int w = wobble[(g->frames / 3u) % 6u];

		ArtPiece(AA_RECART_P_ARROW_L, ARROW_LEFT_X + w, ARROW_Y);
		ArtPiece(AA_RECART_P_ARROW_R, ARROW_RIGHT_X - w, ARROW_Y);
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
		ArtPalettes();
		LP_PalSetFaded(DESC_INK, DESC_WHITE);
		pal_mode = 2u;
		pal_item = loaded_item;
		pal_scene_loads = LP_SceneLoads();
	}
	// **The DS's touch-screen detail** (0C): the icon in its frame, the
	// name on the panel's bar, the note on its green -- the same three
	// blocks the DS textures there. (The pop-up's panel, which the port
	// drew here before the art, is the top screen's; the two marks,
	// OAM 34 and 35, are the top screen's too.)
	blocks[0] = icon;
	blocks[1] = name;
	blocks[2] = detail;
	for (which = 0; which < 3u; ++which) {
		int bx = which == AA_ITEM_ICON ? DET_ICON_X
		       : (which == AA_ITEM_NAME ? DET_NAME_X : DET_NOTE_X);
		int by = which == AA_ITEM_ICON ? DET_ICON_Y
		       : (which == AA_ITEM_NAME ? DET_NAME_Y : DET_NOTE_Y);

		AaPack_ItemShape(which, &w, &h);
		if (which == AA_ITEM_DETAIL && h > DET_NOTE_H)
			h = DET_NOTE_H;
		RecordBlit(blocks[which], w, h, bx, by, which);
	}
	{
		const AaTouch *t = g->touch;
		unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
		const AaTouchScreen *s = &t->scr[d];
		unsigned count = t->cursor.profiles ? g->screen->profile_count
		                                    : g->screen->evidence_count;

		// The description once the other tab's word is home (word2a 0,
		// 0x0208FC48), and not while the detail leaves.
		if (t->mode[d] != 5 && s->word2a == 0)
			DescDraw(loaded_item);
		// The detail's own page arrows on its side bars, at rest with
		// more than one item (0x0208FD24): sub_02083448 / sub_02083204 at
		// x -(+0x24) and 0xF0 + (+0x24), the arrow at y 0x28 + 0x40 / 2 - 8.
		if (t->mode[d] == 1 && count > 1u && art_pix) {
			static const uint8_t wobble[6] = { 0, 1, 2, 3, 2, 1 };
			int w = wobble[(g->frames / 3u) % 6u];

			ArtPiece(AA_RECART_P_ARROW_L, -s->cursor_x + w, DET_ARROW_Y);
			ArtPiece(AA_RECART_P_ARROW_R, ARROW_RIGHT_X + s->cursor_x - w, DET_ARROW_Y);
		}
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

// The scene's load count the Check's view was last put back for.
static unsigned check_loads;
static int check_shown;

void LP_RecordDraw(const AaGlobals *g)
{
	if (!LP_RecordUp(g))
		return;
	// **The Check**: its picture was loaded as the scene's backdrop
	// (AaPort_PictureNow), so the view is that backdrop and nothing
	// drawn on it -- the cast belongs to the room, not to a report page.
	// The record's own palettes go in again afterwards. **Put back once
	// for each picture, not every frame**: nothing else draws in the view
	// under a Check (lp_game.c's scene_hidden) but the page arrow, which
	// declares itself, and the whole view restored and sent twice a frame
	// was most of a Check's frame on the console -- and its fades are the
	// palette's alone.
	if (AaRecord_CheckUp(g)) {
		if (!check_shown || check_loads != LP_SceneLoads()) {
			LP_FbRestoreView();
			LP_FbTouch(0, 0, LP_FB_W, AA_VIEW_H);
			check_loads = LP_SceneLoads();
			check_shown = 1;
		}
		pal_mode = 0;
		return;
	}
	check_shown = 0;
	// **The view is the record's while it is up**, which is what D12
	// settled: the DS's touch screen under it is the backdrop, composed
	// when the screen changes (above). The screens' palettes land in the
	// background's range, which is only free *because* no picture is
	// showing -- the room's is loaded again when the record goes.
	LP_RecordPrepare(g);            // composed already, as a rule
	if (Kind(g) == AA_TS_RECORD)
		ListDraw(g);
	else
		DetailDraw(g);
}

// The menus' cursor frame (sprites, platform/lp_cursor.c) after the menus
// have had their say: the record has its own (ListDraw), so the sprites'
// is kept down while it is up and as it goes.
static int framed;                     // the record was up last frame

void LP_RecordSync(const AaGlobals *g)
{
	// The frame is the list's art now (ListDraw), not the menus' sprite
	// corners: those stay down while the record is up, and are put down
	// once as it goes -- presenting takes the record away with the frame
	// still wanted, and no menu was up to hide it, so it stayed over the
	// court (the user, perf11: the blackout record, the Thinker).
	if (LP_RecordUp(g) || framed)
		LP_FrameHide();
	framed = LP_RecordUp(g);
}

// The screen has gone: the next time it comes up its palettes are laid
// out afresh, whichever screen it is.
void LP_RecordAway(void)
{
	check_shown = 0;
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
// elements, 0x18 x 0x60 at (0, 0x38) and (0xE8, 0x38)): the cursor to
// the page's first or last slot, then one step past it.
//
// **And on both screens, the plates in the view** (the user, perf43: the
// arrows and the "graphical" buttons did nothing): Back, the other tab's,
// Present and Check, each over its element's rectangle while it is at
// rest, pressing the keys its row names (src/aa_element.c, AaPiece_Hit);
// and the detail's arrows on its side bars (0x28, 0x40 tall), Left and
// Right, while they are drawn. Registered before the slots, which lie
// apart from them anyway.
static const uint8_t plate_pieces[] = { 2, 7, 0x14, 0x16, 0x0C };

int LP_RecordPrintable(const AaGlobals *g, int *x, int *y, int *w, int *h)
{
	const AaTouch *t;
	unsigned d, iw, ih;

	if (!have || !LP_RecordUp(g) || AaRecord_CheckUp(g) || LP_PopupUp(g)
	    || Kind(g) != AA_TS_DETAIL)
		return 0;
	t = g->touch;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (t->mode[d] != 1)
		return 0;
	AaPack_ItemShape(AA_ITEM_ICON, &iw, &ih);
	*x = DET_ICON_X;
	*y = DET_ICON_Y;
	*w = (int) iw;
	*h = (int) ih;
	return 1;
}

static void PlateTargets(const AaTouch *t)
{
	unsigned i;

	for (i = 0; i < sizeof plate_pieces; ++i) {
		int x, y, w, h;
		unsigned keys;

		if (AaPiece_Hit(t, plate_pieces[i], &x, &y, &w, &h, &keys) && keys)
			LP_MouseTarget(x, y, w, h, AA_MT_KEY, 0, 0, keys & (0u - keys));
	}
}

void LP_RecordTargets(const AaGlobals *g, unsigned list)
{
	const AaTouch *t;
	const AaListCursor *c;
	unsigned d, i, last;

	if (!LP_RecordUp(g))
		return;
	if (AaRecord_CheckUp(g)) {
		// A paged Check turns on a tap anywhere on its picture: the
		// element sub_020905B8's phase 2 takes is (0, 8), 0xFF x 0xA0
		// (src/aa_touch_record.c, DetailCheck).
		if (AaRecord_CheckPaged(g))
			LP_MouseTarget(0, 8, 0xFF, 0xA0, AA_MT_KEY, 0, 0, AA_KEY_A);
		return;
	}
	t = g->touch;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (Kind(g) == AA_TS_DETAIL) {
		unsigned count = t->cursor.profiles ? g->screen->profile_count
		                                    : g->screen->evidence_count;

		if (t->mode[d] != 1)
			return;
		PlateTargets(t);
		if (count > 1u) {
			LP_MouseTarget(0, 0x28, 0x18, 0x40, AA_MT_KEY, 0, 0, AA_KEY_LEFT);
			LP_MouseTarget(0xE8, 0x28, 0x18, 0x40, AA_MT_KEY, 0, 0, AA_KEY_RIGHT);
		}
		return;
	}
	if (Kind(g) != AA_TS_RECORD || t->mode[d] != 2)
		return;
	PlateTargets(t);
	if (grid_count == 0)
		return;
	// A slot and the arrows are taps, as the DS's pen makes them
	// (AaRecord_TapSlot, AaRecord_TapArrow; platform/lp_game.c hands
	// them over): walked to by keys, a slot on the page's second row
	// was out of reach, Right off the top row turning the page (the
	// user, perf44).
	for (i = 0; i < grid_count; ++i)
		LP_MouseTarget(GRID_X0 + (int) (i & 3u) * GRID_STEP,
		               GRID_Y0 + (int) (i >> 2) * GRID_STEP,
		               (int) GRID_SIDE, (int) GRID_SIDE, AA_MT_TAP_OR, list, i, AA_KEY_A);
	c = &t->cursor;
	last = c->profiles ? c->profile_last_row : c->last_row;
	if (last != 0) {
		// The list's arrows are 0x020B1264's: the side bars' full
		// height (0x38-0x97), not the detail's shorter pair.
		LP_MouseTarget(0, 0x38, 0x18, 0x60, AA_MT_TAP_OR, list, LP_RECORD_TAP_BACK, 0);
		LP_MouseTarget(0xE8, 0x38, 0x18, 0x60, AA_MT_TAP_OR, list, LP_RECORD_TAP_ON, 0);
	}
}

void LP_RecordTap(AaGlobals *g, unsigned tap)
{
	const AaTouch *t;
	unsigned d;

	if (!tap || !LP_RecordUp(g) || Kind(g) != AA_TS_RECORD)
		return;
	t = g->touch;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (t->mode[d] != 2)
		return;
	if (tap - 1u == LP_RECORD_TAP_BACK || tap - 1u == LP_RECORD_TAP_ON)
		AaRecord_TapArrow(g, tap - 1u == LP_RECORD_TAP_ON);
	else if (tap - 1u < grid_count)
		AaRecord_TapSlot(g, tap - 1u);
}
