// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The dialogue box.
//
// The original draws it as a **nine-patch on the script context's
// tilemap** -- `sub_0201AA98` writes one byte a cell from a table in the
// ARM9, rows 16 to 23 of 32 cells, which is y = 128..191 across the whole
// screen (`notes\docs\text.md`, and the table is in
// `tools/aa_window_gen.py`). Opcode `1C` mode 0 shows it and loads its
// palette; modes 1 and 4 clear those same map words.
//
// The port composites instead of scrolling a tilemap, so "show" and
// "clear" are a flag here and the box is laid down each frame under the
// text. Two things make that affordable:
//
//   * the box uses **four colours** -- 0 transparent, and three that fit
//     in the text layer's own bank at entries 13..15, so the window costs
//     the port no palette at all (which matters: DIFFERENCES.md,
//     "Backgrounds have 176 colours");
//   * its body is one flat tile, so six of the eight rows are a memset.
//
// **The slide** (opcode `1C` modes 2 and 3) scrolls the layer rather than
// moving anything: the display record's `text_scroll_y` runs from `0x1AF`
// to 0 in 21 frames, four lines at a time, and the box rises with it. On
// the DS the box and the text are one layer and one register carries
// both, so this hands the same offset to the text canvas
// (`LP_TextScroll`). Without that the text sat above the box whenever the
// layer was scrolled at all -- `screenshots\m4-advance_4.png`.
//

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_inflate.h"
#include "aa_pack.h"
#include "aa_screen.h"
#include "aa_settings.h"

#include "lp_fade.h"
#include "lp_platform.h"
#include "lp_text.h"
#include "lp_video.h"
#include "lp_window.h"

#include "aa_window_gen.h"
#include "aa_arrow_gen.h"
#include "aa_conti_gen.h"

static int shown;
static unsigned draws;
// **The peek** (the port's own, DIFFERENCES.md): while the player holds
// Down, the box, its tag, its arrow and its line are not drawn, and what
// they cover -- a floor plan's window, a witness's hands -- is.
static int peek, peek_offered;

// Defined with the rest of the arrow at the end of this file.
static void ArrowDraw(int dy);

// The name tag: which of the 37 the pack carries, and which side. The DS
// keeps it in the same tilemap as the box, so opcode 1C's clear takes it
// away with the box and it shows only while the box does.
static int tag_index = -1;
static int tag_right;

unsigned LP_WindowDraws(void) { return draws; }
int LP_WindowShown(void) { return shown; }
int LP_WindowTag(void) { return tag_index; }

// sub_0201ABB0(ctx, speaker, side). Speaker 0 is "no tag", and so is a
// speaker cases 1-4 never name -- the generator emits only theirs.
// The tag on show, unpacked from its stream (tools/aa_window_gen.py): one
// is ever up, so 384 bytes of RAM stand for the 14 KB the cartridge would
// otherwise carry.
static uint8_t tag_art[AA_TAG_BYTES];
static int tag_unpacked = -1;

void AaPort_NameTag(unsigned speaker, int right)
{
	// **No tag writes the box.** sub_0201ABB0 with speaker 0 calls
	// sub_0201AB50 (0x0201ABD0), which clears the map and lays the box's
	// nine-patch again (sub_0201AA98) -- so the window's slide-in
	// (sub_0201C4B0, kinds 3 and 5) brings the box back even after
	// opcode 1C's mode 1 or 4 cleared it. Without this, Examine's
	// descriptions slid in as bare text over the room (the user, perf11;
	// the phone's line has its own 1C mode 0).
	if (speaker == 0)
		shown = 1;
	tag_right = right != 0;
	tag_index = (speaker < AA_TAG_SPEAKERS && aa_tag_of[speaker] != 0xFFu)
	            ? (int) aa_tag_of[speaker] : -1;
	if (tag_index >= 0 && tag_index != tag_unpacked) {
		unsigned at = aa_tag_at[tag_index];

		if (aa_inflate(aa_tag_z + at, aa_tag_at[tag_index + 1] - at, tag_art,
		               sizeof tag_art) == (int) AA_TAG_BYTES)
			tag_unpacked = tag_index;
		else
			tag_index = -1;         // a bad stream: no tag rather than noise
	}
}

void AaPort_WindowShow(void)
{
	shown = 1;
	LP_WindowColours();
}

// The box's colours and its name tags' (entries 1-15 of the text bank,
// bar the text's four inks). Through the fade: opcode 1C shows the window
// mid-scene, and on the DS its palette lands in VRAM where the brightness
// register is already scaling everything (platform/lp_fade.c).
//
// **And at boot.** On the DS the box's colours are their own palette
// slot, there before any box is drawn; here they share the one palette,
// and the boot's grey ramp sat in them until a mode 0 loaded them. Case
// 2's opening call brings its box up without one, so started from the
// title after a power-on its box was light grey and its tag grey and
// black until the date's caption (the user, perf30).
// For LP_SANITY: a bit for each of the box's and the text's colours not
// as loaded (bit i: aa_window_colour[i]; bits 16-19: the text's inks).
unsigned LP_WindowColoursWrong(void)
{
	unsigned i, bad = 0;

	for (i = 0; i < AA_WINDOW_COLOURS; ++i)
		if (LP_FadeBase(aa_window_colour[i].at) != aa_window_colour[i].rgb)
			bad |= 1u << i;
	for (i = 0; i < 4u; ++i)
		if (LP_FadeBase(3u + 3u * i) != aa_text_palette[3u + 3u * i])
			bad |= 1u << (16u + i);
	return bad;
}

void LP_WindowColours(void)
{
	unsigned i;

	for (i = 0; i < AA_WINDOW_COLOURS; ++i)
		LP_PalSetFaded(aa_window_colour[i].at, aa_window_colour[i].rgb);
}

// The text's four inks (entries 3, 6, 9, 12: white, orange, blue,
// green), as sub_020251E8's transfer to OBJ palette 0 has them. The
// bring-up ROMs used to set four of their own here and the thoughts
// came out green and the captions red.
void LP_WindowTextPalette(void)
{
	unsigned c;

	for (c = 0; c < 4u; ++c)
		LP_PalSetFaded(3u + 3u * c, aa_text_palette[3u + 3u * c]);
}

void AaPort_WindowClear(void)
{
	shown = 0;
}

// Sub-command 43 clears `0x140` words from `+0x40` of the same map -- rows
// 2 to 11, which is the item icon's box, not this one. Nothing of the
// dialogue box changes.
void AaPort_BoxClear(void)
{
}

// Which tiles are one flat colour, so a run of them is a memset rather
// than 8 x 8 stores. The body is 30 of the 32 cells on six of the eight
// rows, so this is most of the box. Worked out once, from the data.
static uint8_t flat[AA_WINDOW_TILES];
static int flat_known;

static void Flat(void)
{
	unsigned t, i;

	for (t = 0; t < AA_WINDOW_TILES; ++t) {
		uint8_t c = aa_window_tile[t][0];

		flat[t] = c;
		for (i = 1; i < 64; ++i)
			if (aa_window_tile[t][i] != c) {
				flat[t] = 0;    // 0 also means "transparent"
				break;
			}
	}
	flat_known = 1;
}

// One 8x8 cell, a byte a pixel with 0 transparent. The box's frame is 76
// of these every frame, so they run from on-chip RAM, and a cell wholly
// on the surface -- every one the box has when it is at rest -- is
// clipped once, not a pixel at a time, and read from the cartridge four
// pixels at a time (its tiles are longword-aligned: tools/loopy.ld's
// SUBALIGN), an empty four passed over. A cartridge read leaves work
// RAM's row to the stores, which run on along the framebuffer's row
// (tools/lp_cost.py: 7.4 ms of a courtroom frame byte by byte from work
// RAM).
#define CELL_BYTE(v, i, s) do {                                   \
		unsigned b_ = ((v) >> (s)) & 0xFFu;               \
		if (b_)                                           \
			dst[i] = (uint8_t) b_;                    \
	} while (0)

LP_ONCHIP static void Cell(const uint8_t *px, int x, int y)
{
	uint8_t *fb = LP_Fb();
	unsigned row, col;

	if (x >= 0 && y >= 0 && x + 8 <= LP_FB_W && y + 8 <= LP_FB_H) {
		uint8_t *dst = fb + (unsigned) y * LP_FB_W + (unsigned) x;

		if (!((uintptr_t) px & 3u)) {
			const uint32_t *w = (const uint32_t *) (const void *) px;

			for (row = 0; row < 8; ++row, dst += LP_FB_W, w += 2) {
				uint32_t v = w[0];

				// Big-endian: the first pixel is the high byte.
				if (v) {
					CELL_BYTE(v, 0, 24);
					CELL_BYTE(v, 1, 16);
					CELL_BYTE(v, 2, 8);
					CELL_BYTE(v, 3, 0);
				}
				v = w[1];
				if (v) {
					CELL_BYTE(v, 4, 24);
					CELL_BYTE(v, 5, 16);
					CELL_BYTE(v, 6, 8);
					CELL_BYTE(v, 7, 0);
				}
			}
			return;
		}
		for (row = 0; row < 8; ++row, dst += LP_FB_W, px += 8)
			for (col = 0; col < 8; ++col)
				if (px[col])
					dst[col] = px[col];
		return;
	}
	for (row = 0; row < 8; ++row) {
		int yy = y + (int) row;
		uint8_t *dst;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		dst = fb + yy * LP_FB_W + x;
		for (col = 0; col < 8; ++col) {
			uint8_t c = px[row * 8 + col];

			if (c && x + (int) col >= 0 && x + (int) col < LP_FB_W)
				dst[col] = c;
		}
	}
}

// One 4bpp tile of a name tag, widened through the ink map as it goes.
// 48 x 16 pixels a frame is nothing, which is why the tags are carried
// 4bpp: 6 KB in the cartridge instead of 28.
LP_RAMLEAF static void Cell4(const uint8_t *raw, int x, int y)
{
	uint8_t *fb = LP_Fb();
	unsigned row, b;

	for (row = 0; row < 8; ++row) {
		int yy = y + (int) row;
		uint8_t *dst;

		if (yy < 0 || yy >= LP_FB_H || x < 0 || x + 8 > LP_FB_W)
			continue;
		dst = fb + yy * LP_FB_W + x;
		for (b = 0; b < 4; ++b) {
			unsigned v = raw[row * 4 + b];
			uint8_t c;

			c = aa_window_ink[v & 15u];
			if (c)
				dst[b * 2] = c;
			c = aa_window_ink[v >> 4];
			if (c)
				dst[b * 2 + 1] = c;
		}
	}
}

// **The case-end reveal's panel**, the dark window "A brand new Episode
// has been added." is typed on (touch 01 mode 5): the nine-patch of
// tools/aa_window_gen.py at `x`, AA_PANEL_Y, over the title's logo. The
// port had the line bare over the logo (the user, perf9).
void LP_WindowPanel(int x, int y)
{
	int r, c;
	unsigned i;

	// Its colours are the box's (the same palette block), which only
	// the box's own showing lays -- and the title never shows the box --
	// and one of its own, in a character bank nothing has at the title
	// or at the part card (picture 0x43, no character).
	for (i = 0; i < AA_WINDOW_COLOURS; ++i)
		LP_PalSetFaded(aa_window_colour[i].at, aa_window_colour[i].rgb);
	for (i = 0; i < AA_PANEL_COLOURS; ++i)
		LP_PalSetFaded(aa_panel_colour[i].at, aa_panel_colour[i].rgb);
	for (r = 0; r < AA_PANEL_ROWS; ++r) {
		unsigned row = r == 0 ? 0u : r == AA_PANEL_ROWS - 1 ? 6u : 3u;

		for (c = 0; c < AA_PANEL_COLS; ++c) {
			unsigned t = row + (c == 0 ? 0u : c == AA_PANEL_COLS - 1 ? 2u : 1u);
			int cx = x + c * 8;

			if (cx < 0 || cx + 8 > LP_FB_W)
				continue;
			Cell4(aa_panel_tile[t], cx, y + r * 8);
		}
	}
	LP_FbTouch(x, y, AA_PANEL_COLS * 8, AA_PANEL_ROWS * 8);
}

// **The Continue screen's "LOAD" panel** (conti2, tools/aa_conti_gen.py),
// the dark red box the save's details are typed on, at its place in the
// DS's texture. Its colours go in the characters' third bank, which
// nothing has at the title. The port had the details bare over the logo
// (the user, perf11).
#define CONTI_BASE (16u + 32u)

// **A run-coded box into the frame** (tools/aa_conti_gen.py's coding: a
// byte a run, the colour in the low nibble -- 0 leaves the frame -- and the
// length less one in the high, 1 to 15; 16 or more as 15 there and a
// second byte, the length less 16; `box_w` a row): `rows` rows from
// `dst`, the columns from `vis_w` on left out, the colours at `base` up.
// The LOAD and SAVE panels, the hint and the case banner. Every frame
// each is up, so a flat stretch is one run, its length clipped once and
// filled a longword at a time: the byte loop over runs of 16 at most that
// this replaced cost the panel 45 ms of the console's frame
// (tools/lp_cost.py).
static void Runs(const uint8_t *src, uint8_t *dst, int box_w, int rows, int vis_w,
                 unsigned base)
{
	for (; rows > 0; --rows, dst += LP_FB_W) {
		int x = 0;

		while (x < box_w) {
			unsigned b = *src++;
			int n = (int) (b >> 4) + 1;

			if (n == 16)
				n += *src++;
			if ((b & 15u) && x < vis_w) {
				uint8_t *p = dst + x;
				int m = x + n > vis_w ? vis_w - x : n;
				uint32_t c = base + (b & 15u);

				if (m >= 8) {
					c |= c << 8;
					c |= c << 16;
					for (; (uintptr_t) p & 3u; --m)
						*p++ = (uint8_t) c;
					for (; m >= 4; m -= 4, p += 4)
						*(uint32_t *) (void *) p = c;
				}
				for (; m > 0; --m)
					*p++ = (uint8_t) c;
			}
			x += n;
		}
	}
}

// One of the boxes (tools/aa_conti_gen.py: runs, a row at a time) at the
// texture's (left, top), its columns past the screen's right edge left
// out (the LOAD and SAVE panels slide in from there).
static void ContiPanel(const uint8_t *src, int left, int top)
{
	int x0 = left + AA_CONTI_X, w = AA_CONTI_W;
	unsigned i;

	if (x0 + w > LP_FB_W)
		w = LP_FB_W - x0;
	if (w <= 0)
		return;
	for (i = 1; i < 16u; ++i)
		LP_PalSetFaded(CONTI_BASE + i, aa_conti_palette[i]);
	Runs(src, LP_Fb() + (top + AA_CONTI_Y) * LP_FB_W + x0, AA_CONTI_W, AA_CONTI_H, w,
	     CONTI_BASE);
	LP_FbTouch(x0, top + AA_CONTI_Y, w, AA_CONTI_H);
}

void LP_WindowContinue(int x)
{
	ContiPanel(aa_conti_runs, x, 0);
}

// **The save question's "SAVE" panel** (0F's and 1C's plate 3, their own
// conti2 drawn at (x, 8): tools/aa_conti_gen.py), where the DS's touch
// screen has it, the question typed on it. The port had the question bare
// at the foot of the view, over the closing card warming back to colour
// (the user, perf42).
#define SAVE_PANEL_Y 8

void LP_WindowSavePanel(int x)
{
	ContiPanel(aa_save_runs, x, SAVE_PANEL_Y);
}

// **The episode select's case banner** (sub_0204AA94; AaTitle_Banner):
// the plate with the case's name, its box drawn from the pack's runs in
// place (tools/aa_pack_screens.py), in the panels' bank -- the select
// shows neither panel -- and cut off at the view's foot as it rises from
// below. The user asked to try it (2026-11-02); DIFFERENCES.md has had
// it left out for want of RAM to unpack it into.
void LP_WindowBanner(unsigned episode, int x, int y)
{
	const uint8_t *src = AaPack_Banner(episode);
	const uint8_t *pal = AaPack_BannerPalette();
	int bx, by, rows, top;
	unsigned bw, bh, i;

	if (!src)
		return;
	AaPack_BannerBox(&bx, &by, &bw, &bh);
	top = y + by;
	rows = (int) bh;
	if (top + rows > AA_VIEW_H)
		rows = AA_VIEW_H - top;
	if (rows <= 0)
		return;
	for (i = 1; i < 16u; ++i)
		LP_PalSetFaded(CONTI_BASE + i, (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]));
	Runs(src, LP_Fb() + top * LP_FB_W + x + bx, (int) bw, rows, (int) bw, CONTI_BASE);
	LP_FbTouch(x + bx, top, (int) bw, rows);
}

// **The save question's hint** (0F's plate 0, sai_0a, at (x, 0x9C):
// tools/aa_conti_gen.py), under the panel where the DS's touch screen
// has it, sliding in with it; its three colours in the panel's bank
// past the panel's own. The port had left it out for want of room in
// the strip (the user asked for it back, 2026-11-02).
#define SAVE_HINT_Y 0x9C

void LP_WindowSaveHint(int x)
{
	int x0 = x + AA_HINT_X, w = AA_HINT_W;
	unsigned i;

	if (x0 + w > LP_FB_W)
		w = LP_FB_W - x0;
	if (w <= 0)
		return;
	for (i = 0; i < AA_HINT_COLOURS; ++i)
		LP_PalSetFaded(CONTI_BASE + AA_HINT_FIRST + i, aa_hint_palette[i]);
	Runs(aa_hint_runs, LP_Fb() + (SAVE_HINT_Y + AA_HINT_Y) * LP_FB_W + x0, AA_HINT_W,
	     AA_HINT_H, w, CONTI_BASE);
	LP_FbTouch(x0, SAVE_HINT_Y + AA_HINT_Y, w, AA_HINT_H);
}

// A run of `n` cells of one flat colour. The box's body is most of the
// box and is filled every frame, so this runs from work RAM and fills a
// longword at a time where the row allows (cells are eight pixels, so a
// run starts on a longword whenever its column is even).
LP_RAMLEAF static void FlatRun(uint8_t c, int x, int y, unsigned n)
{
	uint8_t *fb = LP_Fb();
	unsigned row;
	int w = (int) n * 8;
	uint32_t word = (uint32_t) c * 0x01010101u;

	if (x < 0) { w += x; x = 0; }
	if (x + w > LP_FB_W) w = LP_FB_W - x;
	if (w <= 0)
		return;
	for (row = 0; row < 8; ++row) {
		int yy = y + (int) row;
		uint8_t *p;
		unsigned left;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		p = fb + (unsigned) yy * LP_FB_W + (unsigned) x;
		left = (unsigned) w;
		while (left && ((uintptr_t) p & 3u)) {
			*p++ = c;
			--left;
		}
		for (; left >= 4u; left -= 4u, p += 4)
			*(uint32_t *) (void *) p = word;
		while (left--)
			*p++ = c;
	}
}

// **The see-through body** (the port's Settings, "Text box";
// DIFFERENCES.md, "The dialogue box is opaque"): the DS adds seven
// sixteenths of the scene to its box (the blend sub_02016F04 leaves,
// 0x1D42 / 0x071F), which indexed pixels cannot do, so the box's colour
// goes on some pixels of each cell and the
// scene, drawn before the box this frame, is left on the rest -- the
// gavel's burst's way (platform/lp_layer2.c, BlitChecker), which a
// television's blur turns into a tint. Each style is a mask a row of four
// pixels, one for the even rows and one for the odd, big-endian (the
// first pixel the high byte), on the screen's own (x, y), so the pattern
// holds still while the box slides. A full mask is a fill, an empty one
// leaves the row.
static const uint32_t pattern_mask[AA_BOX_STYLES][2] = {
	{ 0xFFFFFFFFu, 0xFFFFFFFFu },           // Black: solid
	{ 0xFF00FF00u, 0x00FF00FFu },           // Checker: (x + y) even
	{ 0xFFFFFFFFu, 0xFF00FF00u },           // Dense: all but (odd, odd)
	{ 0xFFFFFFFFu, 0x00000000u },           // Lines: the even rows
};

// A run of `n` body cells in a see-through style: FlatRun's run with each
// row put through its mask, a longword at a time. The box's cells are at
// multiples of eight, so every run starts and ends on a longword.
LP_RAMLEAF static void PatternRun(uint8_t c, int x, int y, unsigned n,
                                  unsigned style)
{
	uint8_t *fb = LP_Fb();
	unsigned row;
	int w = (int) n * 8;
	uint32_t word = (uint32_t) c * 0x01010101u;
	uint32_t even = pattern_mask[style][0], odd = pattern_mask[style][1];

	if (x < 0) { w += x; x = 0; }
	if (x + w > LP_FB_W) w = LP_FB_W - x;
	if (w <= 0)
		return;
	for (row = 0; row < 8; ++row) {
		int yy = y + (int) row;
		uint32_t mask, keep, put, *p, *e;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		mask = (yy & 1) ? odd : even;
		if (!mask)
			continue;
		p = (uint32_t *) (void *) (fb + (unsigned) yy * LP_FB_W + (unsigned) x);
		e = p + (unsigned) w / 4u;
		if (mask == 0xFFFFFFFFu) {
			for (; p < e; ++p)
				*p = word;
			continue;
		}
		keep = ~mask;
		put = word & mask;
		for (; p < e; ++p)
			*p = (*p & keep) | put;
	}
}

static int ScrollDy(const AaDisplay *d);

// Whether the box is up this frame, peek or not: shown, the text layer
// on, on the screen.
int LP_WindowUp(const AaDisplay *d)
{
	return shown && d && (d->flags & AA_DF_TEXT_LAYER)
	       && AA_WINDOW_ROW0 * 8 + ScrollDy(d) < LP_FB_H;
}

void LP_WindowPeek(int offered, int on)
{
	peek_offered = offered != 0;
	peek = offered && on;
}

int LP_WindowPeeking(void)
{
	return peek;
}

int LP_WindowPeekOffered(void)
{
	return peek_offered;
}

// The band the box covers **solidly**, for a caller that can then skip
// drawing what is behind it: where LP_WindowDraw will put it this frame,
// its scroll included. 0 when the box is not up.
//
// **Risen too.** This used to answer 0 whenever the layer was scrolled,
// and a choice keeps the box risen for as long as it is up (D14) -- so
// the box was drawn over a character nobody knew it covered, dirtied the
// kept rectangle every frame, and the judge behind the answers was drawn
// again every frame and the answers with him (the user, perf9: the trial
// slow). Mid-slide it is wherever this frame's scroll puts it, which is
// where the draw below puts it too.
//
// **Up means drawn**, by LP_WindowDraw's own test: shown *and* the text
// layer on. Opcode 48's captioned line and the answer banner clear the
// layer and leave the window "shown", and with only `shown` tested here
// the characters' pieces behind the box's body were skipped while no box
// was drawn over them: witnesses cut off at the box's top edge in court
// (screenshots\m9-mousetour3_100.png).
//
// **See-through, never solid**: in any style but Black the scene shows
// through the body, so what lies behind the box is drawn -- and, the box
// touched every frame, drawn again every frame where it meets the box.
int LP_WindowSolid(const AaDisplay *d, int *top, int *bottom, int *left,
                   int *right)
{
	int dy = ScrollDy(d);

	if (!shown || !d || !(d->flags & AA_DF_TEXT_LAYER) || peek
	    || AaSettings_BoxStyle() != AA_BOX_BLACK)
		return 0;
	// **The whole box**, edges and corners too: none of its tiles has a
	// transparent pixel (tools/aa_window_gen.py's nine-patch, every cell
	// of the map non-zero), so nothing under rows 16-23 shows while it is
	// up -- the benches below it among them.
	*top = AA_WINDOW_ROW0 * 8 + dy;
	*bottom = (AA_WINDOW_ROW0 + AA_WINDOW_ROWS) * 8 + dy;
	*left = 0;
	*right = AA_WINDOW_COLS * 8;
	return 1;
}

// The layer's scroll as a screen offset. The register is nine bits and
// the slide runs it 0x1AF..0x1FF and then home, so anything at or above
// 0x100 is the layer pushed *down* by 0x200 - scroll, and anything below
// is it pulled up.
static int ScrollDy(const AaDisplay *d)
{
	unsigned s = d ? d->text_scroll_y : 0u;

	if (!s)
		return 0;
	return (s >= 0x100u) ? (int) (0x200u - s) : -(int) s;
}

// **The tag's art is held**, not drawn again every frame: drawn once
// without a touch, its rows marked for both pages, a guard over it, and
// drawn again only when it changes, moves, or something lands on it.
// It stands above the box, over the character, and drawn every frame its
// touch dirtied the character's kept rectangle -- the speaker redrawn
// every frame of every line (the user, perf9: the trial's characters
// slow). Its marks leave the character's guard alone, as the answers'
// do; what it covers of the character is under it either way. Let go,
// it is touched, so the next clear takes it away.
static int tag_held, tag_held_index, tag_held_x, tag_held_y;
static uint32_t tag_held_gen;

static void TagLetGo(void)
{
	if (!tag_held)
		return;
	tag_held = 0;
	LP_FbGuardDrop(LP_GUARD_TAG);
	LP_FbTouch(tag_held_x, tag_held_y, AA_TAG_COLS * 8, 2 * 8);
}

// Before the characters draw: a held tag whose box will not be drawn
// this frame goes now -- the backdrop put back over it and the layers
// under it told -- rather than at the next clear. Let go from
// LP_WindowDraw, at the frame's end, the tag stayed on the page one
// frame with no box under it, and the character, redrawn that frame
// for the touch, was painted over it (case 2's bellboy, "Phoe" cut by
// his tray: screenshots\route\c2_260.png).
void LP_WindowPrepare(const AaDisplay *d)
{
	const uint8_t *bg = LP_FbBackdropPlain();
	uint8_t *fb = LP_Fb();
	int r;

	if (!tag_held)
		return;
	if (shown && d && (d->flags & AA_DF_TEXT_LAYER) && !peek
	    && AA_WINDOW_ROW0 * 8 + ScrollDy(d) < LP_FB_H)
		return;                         // the box is drawn this frame
	tag_held = 0;
	LP_FbGuardDrop(LP_GUARD_TAG);
	if (!bg) {
		LP_FbTouch(tag_held_x, tag_held_y, AA_TAG_COLS * 8, 2 * 8);
		return;
	}
	for (r = 0; r < 2 * 8; ++r) {
		int y = tag_held_y + r;
		unsigned at;

		if (y < 0 || y >= LP_FB_H)
			continue;
		at = (unsigned) y * LP_FB_W + (unsigned) tag_held_x;
		LP_CopyWork(fb + at, bg + at, AA_TAG_COLS * 8);
	}
	LP_FbBackdropMark(tag_held_x, tag_held_y, AA_TAG_COLS * 8, 2 * 8);
}

// The two rows of the tag's own art at (x, y).
static void TagArt(int x, int y)
{
	unsigned t;

	for (t = 0; t < 2u * AA_TAG_COLS; ++t) {
		const uint8_t *raw = tag_art + (t < AA_TAG_COLS
		                                ? t * 32u
		                                : 0xC0u + (t - AA_TAG_COLS) * 32u);

		Cell4(raw, x + (int) (t % AA_TAG_COLS) * 8,
		      y + (int) (t / AA_TAG_COLS) * 8);
	}
}

void LP_WindowDraw(const AaDisplay *d)
{
	int dy = ScrollDy(d);
	unsigned r, c, style;
	int top;

	// The text goes with the box **while there is a box**: on the DS the
	// box is the BG layer, which this register scrolls, and the text is
	// the 24 sprites, which `sub_020244D0` places from `ctx->text_y`
	// (docs\text.md). Two movers, not one -- and the workaround of
	// handing the layer's scroll to the canvas as well exists only to
	// keep the sprites with the box when nothing else moves them
	// (opcode 1C's slide, which changes this register and not text_y).
	//
	// **When the box is not up, applying both moves the text twice.**
	// The answer banner does exactly that -- it clears the window flag
	// and then changes text_y *and* this register by the same 24 -- so
	// the question rose 48 lines and its first line went off the top of
	// the view (screenshots\m5-choice-d13_3.png). The DS reference is
	// the check: `ref-ds-touch-03.png` has the box still up during a
	// choice, risen 24, with both lines of the question inside it.
	// The test is the **box's own**, the one a few lines below: it is up
	// only when it is shown and the text layer is on. Opcode 48's
	// captioned line and the answer banner both clear that flag, and
	// neither draws a box for the text to keep up with.
	LP_TextScroll((shown && d && (d->flags & AA_DF_TEXT_LAYER)) ? dy : 0);
	// **And the layer's own flag decides whether the box is there at
	// all.** Opcode `48` moves the text somewhere of its own and clears
	// `AA_DF_TEXT_LAYER` in the same breath (src/aa_vm.c) -- a line
	// captioned on the scene, with no box behind it, which is how the
	// game shows a thought. Reading only opcode `1C`'s "shown" left the
	// box up under one of those: `screenshots\m4-scroll_4.png`, the
	// text above a box that should not have been there.
	// **The arrow shows whether or not the box does.** A line captioned
	// on the scene with no box (opcode 48) still waits for the player,
	// and the original still draws the arrow for it -- sub_02023A08 is
	// called from the wait, not from the window.
	if (!shown || !d || !(d->flags & AA_DF_TEXT_LAYER)) {
		TagLetGo();
		ArrowDraw(dy);
		return;
	}
	top = AA_WINDOW_ROW0 * 8 + dy;
	if (top >= LP_FB_H) {
		TagLetGo();
		ArrowDraw(dy);
		return;
	}
	if (peek) {                     // the box, the tag and the arrow away
		TagLetGo();
		return;
	}

	if (!flat_known)
		Flat();
	style = AaSettings_BoxStyle();
	for (r = 0; r < AA_WINDOW_ROWS; ++r) {
		int y = top + (int) r * 8;

		if (y >= LP_FB_H || y + 8 <= 0)
			continue;
		for (c = 0; c < AA_WINDOW_COLS;) {
			unsigned tile = aa_window_map[r][c];

			if (!tile) {                    // cell 0 is nothing
				++c;
				continue;
			}
			if (flat[tile]) {
				unsigned run = 1;

				while (c + run < AA_WINDOW_COLS
				       && aa_window_map[r][c + run] == tile)
					++run;
				if (style == AA_BOX_BLACK)
					FlatRun(flat[tile], (int) c * 8, y, run);
				else
					PatternRun(flat[tile], (int) c * 8, y, run, style);
				c += run;
				continue;
			}
			Cell(aa_window_tile[tile], (int) c * 8, y);
			++c;
		}
	}
	LP_FbTouch(0, top, AA_WINDOW_COLS * 8, AA_WINDOW_ROWS * 8);

	// The tag, over the box's top row where they meet -- which is the
	// order the original writes them into the map in. Two rows of six
	// tiles of art above, and the joining row inside the box's top edge.
	if (tag_index >= 0) {
		int col = tag_right ? AA_TAG_RIGHT_COL : 0;
		int tx = col * 8, ty = AA_TAG_ROW * 8 + dy;
		int gx, gy, gw, gh;

		if (tag_held && (tag_held_index != tag_index
		                 || tag_held_x != tx || tag_held_y != ty))
			TagLetGo();
		if (!LP_FbBackdropPlain()) {
			TagLetGo();
			TagArt(tx, ty);
			LP_FbTouch(tx, ty, AA_TAG_COLS * 8, 2 * 8);
		} else if (!tag_held || tag_held_gen != LP_FbGen()
		           || LP_FbGuardDirty(LP_GUARD_TAG, &gx, &gy, &gw, &gh) != 0) {
			TagArt(tx, ty);
			// The answers are drawn before the tag and it lands on
			// answer 0 whenever the box is up under a choice: marked
			// as below it, or each would dirty the other every frame.
			LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_BOX | (1u << LP_GUARD_CHOICE),
			                      tx, ty, AA_TAG_COLS * 8, 2 * 8);
			LP_FbGuardArm(LP_GUARD_TAG, tx, ty, AA_TAG_COLS * 8, 2 * 8);
			tag_held = 1;
			tag_held_index = tag_index;
			tag_held_x = tx;
			tag_held_y = ty;
			tag_held_gen = LP_FbGen();
		}
		// The joining row is inside the box's top edge, drawn with it.
		for (c = 0; c < AA_TAG_COLS; ++c) {
			unsigned tile = aa_tag_join[tag_right][c];

			if (tile < AA_WINDOW_TILES)
				Cell(aa_window_tile[tile], (col + (int) c) * 8,
				     ty + 2 * 8);
		}
		LP_FbTouch(tx, ty + 2 * 8, AA_TAG_COLS * 8, 8);
	} else
		TagLetGo();
	draws++;
	ArrowDraw(dy);
}
// The arrow alone, for a screen that hides the box but pages on the
// player (the Check's, src/aa_touch_record.c).
void LP_WindowArrow(void)
{
	ArrowDraw(0);
}

// -- the advance arrow --------------------------------------------------
//
// The little triangle that says "press A". `sub_02023A08` puts it up on
// **every frame the script is waiting**, so the port records where it
// was asked for and draws it with the box; a frame that does not ask
// simply does not draw one.
//
// Its art was the last piece of interface furniture to be found, and it
// took the OBJ tile boundary to find it: tile `0x73` is `0x3980` at the
// 128-byte spacing `DISPCNT` asks for, not `0xE60` at 32
// (tools/aa_arrow_gen.py). Every pixel is the font's own ink, so it
// costs the palette nothing -- the third thing in this file of which
// that is true, after the box and the name tags.
static int arrow_x, arrow_y, arrow_wanted;
static unsigned arrow_draws;

unsigned LP_WindowArrows(void) { return arrow_draws; }

// sub_02023A08(ctx, 0). The x already carries the bob (src/aa_vm.c) and
// the y is the text's, 0x24 below it.
void AaPort_Arrow(unsigned x, unsigned y)
{
	arrow_x = (int) x;
	arrow_y = (int) y;
	arrow_wanted = 1;
}

static void ArrowDraw(int dy)
{
	uint8_t *fb = LP_Fb();
	unsigned row;

	if (!arrow_wanted)
		return;
	arrow_wanted = 0;               // one frame, one arrow
	arrow_draws++;
	for (row = 0; row < AA_ARROW_SIZE; ++row) {
		unsigned bits = aa_arrow_bits[row];
		int yy = arrow_y + dy + (int) row;
		unsigned col;

		if (!bits || yy < 0 || yy >= LP_FB_H)
			continue;
		// The bit walks up one place a pixel, not `0x8000 >> col`,
		// which is a libgcc call a pixel on the SH-1.
		for (col = 0; col < AA_ARROW_SIZE; ++col, bits <<= 1) {
			int xx = arrow_x + (int) col;

			if (xx < 0 || xx >= LP_FB_W)
				continue;
			if (bits & 0x8000u)
				fb[yy * LP_FB_W + xx] = AA_ARROW_INK;
		}
	}
	LP_FbTouch(arrow_x, arrow_y + dy, AA_ARROW_SIZE, AA_ARROW_SIZE);
}
