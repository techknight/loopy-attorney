// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The scene's background on the Loopy: AaPort_Background, for real.
//
// The reading behind this is notes\docs\render.md, and it comes to three
// things:
//
//   * the background goes in **BM0**, the 8bpp bitmap, because a BG cell
//     carries a two-bit palette slot -- 64 colours for a whole tile layer
//     -- and the game's backgrounds are 256-colour pictures;
//   * it is the framebuffer's **backdrop**, the image LP_FbClear()
//     restores, because everything else in a frame (characters, text,
//     sprites) composites over it and has to be able to undraw itself;
//   * palette indices **32 and up** are the picture's, 0..31 the text
//     layer's. That is not a compromise the port invented: no 8bpp
//     background in cases 1-4 uses an index below 32 (measured over all
//     54 of them; tools/aa_pack_gen.py refuses one that would).
//
// A 4bpp picture is carried 4bpp -- widening it in the pack would cost
// 24 KB a picture the size budget does not have -- and widened here, into
// the same buffer it was unpacked into. The unpack is placed at the
// buffer's **tail** so the widening walks forward out of the source it is
// overwriting: writing dst[2i] while reading src[i] is safe when the
// source starts past the middle, and the picture's own 4bpp data does
// exactly that (24,576 source bytes in a 57,344-byte buffer).
//
// **The wide pictures** -- five 512 x 192 and six 256 x 384 in cases 1-4
// (notes\docs\gfx_formats.md) -- unpack into the same buffer, which is
// sized for them, and are shown through a window the clear restores
// from (LP_FbBackdropView): the scene's scroll, which the core steps as
// the DS does (AaFrame_Scroll), is where that window sits. A pan is a
// whole-surface restore every frame, a row at a time by DMA; what that
// costs on the console is in docs/perf.md.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_screen.h"
#include "aa_gen/aa_slide_gen.h"
#include "aa_vm.h"
#include "lp_layer2.h"
#include "aa_inflate.h"
#include "aa_render.h"
#include "aa_save.h"

#include "lp_anim.h"
#include "lp_clock.h"
#include "lp_fade.h"
#include "lp_platform.h"
#include "lp_port.h"
#include "lp_scene.h"
#include "lp_strip.h"
#include "lp_trace.h"
#include "lp_video.h"

// A "Loading..." word before long unpacks: a mock-up to look at on the
// console, 0 (off) in every build unless given, e.g. -DLP_LOADING_HINT=
// 40000 for every full-screen picture.
#ifndef LP_LOADING_HINT
#define LP_LOADING_HINT 0
#endif

// The image LP_FbClear() restores. A picture is 256x192 and the screen
// 256x224, so the last 32 rows -- the status strip's -- stay 0, which is
// transparent in BM0 and shows the VDP's backdrop colour. The wide ones
// are 512x192 or 256x384 at 8 bits with a 512-byte palette after the
// pixels, which is what sizes the buffer.
#define BACKDROP_WIDE_W 512u
#define BACKDROP_WIDE_H 384u
#define BACKDROP_BYTES  (BACKDROP_WIDE_W * (BACKDROP_WIDE_H / 2u) + 512u)
static uint8_t backdrop[BACKDROP_BYTES] __attribute__((aligned(4)));
static unsigned backdrop_w = LP_FB_W, backdrop_h = LP_FB_H;
static int view_x, view_y;

static unsigned last_picture = 0xFFFFu;
static int last_result;
static uint32_t last_ms;
static unsigned loads;

unsigned LP_SceneLoads(void) { return loads; }
int LP_SceneLastResult(void) { return last_result; }
uint32_t LP_SceneLastMS(void) { return last_ms; }
unsigned LP_ScenePicture(void) { return last_picture; }

// **The top screen under a question** (AaPort_MenuScreen, src/aa_save.h):
// state 10's sub-state 1 puts the DS's display to its defaults and hides
// every object, and the question goes up on the other screen. The port
// types the question in its one box, so everything under the box goes:
// the backdrop black, and the objects, layer 2 and the overlays not
// drawn (platform/lp_game.c) until a picture is shown again -- the next
// part's, the title's logo, or the scene's own after No.
static int menu_blank;

int LP_MenuBlank(void) { return menu_blank; }

void AaPort_MenuScreen(unsigned on)
{
	menu_blank = on != 0;
	if (!menu_blank)
		return;
	if (on == AA_MENU_SCREEN_KEEP) {
		// No fade came first: the backdrop (the picture, or the logo)
		// stays, and with the blank set nothing is drawn over it.
		LP_FbTouchAll();
		return;
	}
	LP_FbBackdrop(0);
	LP_AnimBackdropChanged();
	LP_Layer2Drop();
	last_picture = 0xFFFFu;
	LP_FbTouchAll();
	LP_FbClear();
}
const uint8_t *LP_SceneBackdrop(void) { return backdrop; }

// The shake (opcode 27), which the core has already worked out for this
// frame: `shake_dx` and `shake_dy`, up to 1, 3 or 7 pixels by the size.
//
// **Both halves are free**: the bitmap layer's scroll registers move the
// displayed page by whole rows and columns at the flip, so nothing is
// drawn twice and no pixel moves (the port's ring layer scrolls its
// columns the same way, platform/lp_video.c). The page wraps: the rows
// and columns pushed off one edge come round at the other for the frames
// of a shake (DIFFERENCES.md).
//
// **Up and down only, by choice**: the user judged the DS's sideways
// jitter worse on the console (perf54). LP_SHAKE_SIDEWAYS=1 keeps it.
#ifndef LP_SHAKE_SIDEWAYS
#define LP_SHAKE_SIDEWAYS 0
#endif
void LP_SceneShake(int dx, int dy)
{
	LP_FbDisplayShift(LP_SHAKE_SIDEWAYS ? dx : 0, dy);
}

// The palette sits immediately after the pixels, in the Loopy's own colour
// order and the SH-1's byte order (tools/aa_pack_gen.py), so this is a
// plain read.
// **And it is kept**: the court record borrows the whole background
// range while it has the view (platform/lp_record.c), so when it leaves
// the picture's colours have to go in again, and the buffer's copy is
// gone by then (the tail is cleared after the pixels).
static uint16_t scene_pal[256];
// The level LP_SceneLogoLevel put the picture's colours at, or none.
#define LOGO_LEVEL_NONE 0xFFu
static uint8_t scene_level = LOGO_LEVEL_NONE;
static unsigned scene_colours, scene_base;

// The first palette entry above the picture's own colours: what a
// screen drawn *over* the scene may use without touching it.
unsigned LP_ScenePaletteEnd(void) { return scene_base + scene_colours; }
unsigned LP_ScenePaletteBase(void) { return scene_base; }

static void Palette(const uint8_t *at, unsigned colours, unsigned base)
{
	const uint16_t *pal = (const uint16_t *) (const void *) at;
	unsigned i;

	// Since D11 a picture's palette is exactly its own colours, however
	// many it has, and they start at `base`: the generator re-indexed
	// the pixels to match (tools/aa_pack_gen.py). Everything below is
	// the text layer's and the cast's.
	if (colours > 256u)
		colours = 256u;
	for (i = 0; i < colours; ++i) {
		scene_pal[i] = pal[i];
		LP_PalSetFaded(base + i, pal[i]);
	}
	scene_colours = colours;
	scene_base = base;
	scene_level = LOGO_LEVEL_NONE;
}

// A colour of the picture's, at the logo's level if one is set.
static uint16_t SceneColour(unsigned i)
{
	unsigned rgb[3];
	uint16_t c = scene_pal[i];

	if (scene_level == LOGO_LEVEL_NONE)
		return c;
	rgb[0] = (c >> 10) & 0x1Fu;
	rgb[1] = (c >> 5) & 0x1Fu;
	rgb[2] = c & 0x1Fu;
	AaFrame_Sepia(rgb, scene_level);
	return (uint16_t) (rgb[0] << 10 | rgb[1] << 5 | rgb[2]);
}

void LP_SceneRepalette(void)
{
	unsigned i;

	for (i = 0; i < scene_colours; ++i)
		LP_PalSetFaded(scene_base + i, SceneColour(i));
}

// The closing card's logo through sub_0201C288 (AaPort_LogoLevel): from
// the colours it was loaded with, as the DS converts its kept copy
// (0x020EBDC0) each time. The level stays with the picture until the next.
void LP_SceneLogoLevel(unsigned level)
{
	scene_level = (uint8_t) level;
	LP_SceneRepalette();
}

// A 4bpp byte's two pixels as one halfword, the low nibble (the left
// pixel, the order the DS packs them and tools/aa_gfx.py unpacks them)
// in the high byte, as the big-endian SH-1 stores it; each lifted into
// the picture's own palette bank. Built for the bank in use (WidenTable)
// so the widening is a load and a store a byte, not two stores and the
// arithmetic; in .bss, so in work RAM.
static uint16_t widen_pair[256];
static unsigned widen_base = ~0u;

static void WidenTable(unsigned base)
{
	unsigned v;

	if (base == widen_base)
		return;
	widen_base = base;
	for (v = 0; v < 256u; ++v)
		widen_pair[v] = (uint16_t) (((base + (v & 15u)) & 0xFFu) << 8
		                            | ((base + (v >> 4)) & 0xFFu));}

// 4bpp rows -> one byte a pixel, through widen_pair (built by the
// caller). dst is 2-aligned (the backdrop is 4-aligned).
LP_RAMLEAF static void Widen(uint8_t *dst, const uint8_t *src, unsigned pixels)
{
	uint16_t *d = (uint16_t *) (void *) dst;
	const uint16_t *pair = widen_pair;
	unsigned n;

	for (n = pixels / 2u; n; --n)
		*d++ = pair[*src++];
}

#ifdef LP_DIRTYTEST
// DIRTYTEST=1: a widened pixel against the byte-at-a-time formula the
// table replaced -- the low nibble the left pixel, lifted by the base.
static int WidenedWrong(const uint8_t *dst, unsigned v, unsigned base, int mirror)
{
	uint8_t lo = (uint8_t) (base + (v & 15u)), hi = (uint8_t) (base + (v >> 4));

	return mirror ? dst[1] != lo || dst[0] != hi : dst[0] != lo || dst[1] != hi;
}
#endif

// **The overlay is not loaded here**, and the first version of it was.
// op_46 does turn the background module's own layer on -- but that module
// uses *two* layers, and an overlay takes only the upper one. It goes
// through platform/lp_layer2.c with the gavel's burst, which shares it.
static void LoadBackdrop(unsigned picture, int keep_layer2)
{
	AaPackInfo info;
	unsigned base = AaPack_PaletteBase();
	unsigned pixels;
	uint32_t began;
	int n;

	picture &= 0x7FFFu;             // opcodes 1B and 55 carry a flag in bit 15
	menu_blank = 0;
	if (!AaPack_PictureInfo(picture, &info)) {
		last_picture = picture;
		last_result = AA_INFLATE_ERR_DATA;
		LP_PortTrap(LP_TRAP_BACKGROUND);
		return;
	}

#if LP_LOADING_HINT
	// A mock-up, off by default: before an unpack of at least
	// LP_LOADING_HINT bytes, "Loading..." on the strip, presented once,
	// so the frame that stands still while the picture unpacks says why
	// (platform/lp_strip.c; not the DS's).
	if (info.raw >= (unsigned) LP_LOADING_HINT) {
		LP_StripLoading();
		LP_VideoPresent();
	}
#endif
	began = LP_ClockMS();
	pixels = (unsigned) info.width * info.height;
	if (info.bpp == 8) {
		n = AaPack_Picture(picture, backdrop, sizeof backdrop);
	} else {
		// Unpacked at the tail, widened forward into the head.
		unsigned tail = (unsigned) sizeof backdrop - info.raw;

		n = AaPack_Picture(picture, backdrop + tail,
		                   (unsigned) sizeof backdrop - tail);
		if (n >= 0) {
			Palette(backdrop + tail + pixels / 2, info.colours, base);
			WidenTable(base);
			Widen(backdrop, backdrop + tail, pixels);
#ifdef LP_DIRTYTEST
			if (pixels <= tail) {   // the source is still there to compare
				unsigned i;

				for (i = 0; i < pixels; i += 2u)
					if (WidenedWrong(backdrop + i, backdrop[tail + i / 2u], base, 0)) {
						LP_FbDirtyFail();
						break;
					}
			}
#endif
		}
	}
	if (n >= 0 && info.bpp == 8)
		Palette(backdrop + pixels, info.colours, base);
	if (n >= 0 && pixels < sizeof backdrop)
		memset(backdrop + pixels, 0, sizeof backdrop - pixels);

	last_ms = LP_ClockMS() - began;
#ifdef LP_LOADTRACE
	LP_TraceMark('B', picture, last_ms);
#endif
	last_picture = picture;
	last_result = n;
	if (n < 0) {
		LP_PortTrap(LP_TRAP_BACKGROUND);
		return;
	}
	loads++;
	backdrop_w = info.width;
	backdrop_h = info.height;
	if (backdrop_w > LP_FB_W || backdrop_h > LP_FB_H) {
		view_x = view_y = -1;   // so the first LP_SceneScroll places it
		LP_FbBackdropView(backdrop, backdrop_w, backdrop_h, 0, 0);
	} else {
		LP_FbBackdrop(backdrop);
	}
	// **The same pointer every time**, because the picture is unpacked
	// into the same buffer -- so lp_video cannot tell the image changed
	// and the next clear would be a partial one, leaving whatever was on
	// the screen where nothing declared itself. It showed up the moment
	// the character stopped declaring itself: the judge in a black box
	// the size of his own bounding rectangle
	// (`screenshots\m4-under_2.png`).
	LP_FbTouchAll();
	// Every pixel moved, so whatever the object draw was keeping under
	// the character is not what is there now.
	LP_AnimBackdropChanged();
	if (!keep_layer2)
		LP_Layer2Drop();        // BG2 is the picture's now (lp_layer2.c)
	// The picture's own colours went in through LP_PalSetFaded above, so
	// the fade's snapshot already holds them and the screen already has
	// them scaled by whatever is running -- which is what a scene
	// arriving during a fade out needs, and what the wholesale resync
	// that used to stand here could not do once the banner's dim existed
	// (it would have snapshotted the dimmed cast and compounded it).
}

// The closing card (game state 11, sub_02026EA0): the pack's one
// picture outside the table, into the backdrop the way a picture goes.
void LP_SceneCard(void)
{
	AaPackInfo info;
	unsigned pixels, base = AaPack_PaletteBase();
	int n;

	menu_blank = 0;
	AaPack_ClosingCardInfo(&info);
	pixels = (unsigned) info.width * info.height;
	n = AaPack_ClosingCard(backdrop, sizeof backdrop);
	last_result = n;
	last_picture = 0xFFFEu;                 // not a table picture
	if (n < 0) {
		LP_PortTrap(LP_TRAP_BACKGROUND);
		return;
	}
	Palette(backdrop + pixels, info.colours, base);
	if (pixels < sizeof backdrop)
		memset(backdrop + pixels, 0, sizeof backdrop - pixels);
	loads++;
	backdrop_w = info.width;
	backdrop_h = info.height;
	LP_FbBackdrop(backdrop);
	LP_FbTouchAll();
	LP_AnimBackdropChanged();
}

// 0xFFF is "no picture" for opcode 1B as it is for the scene set-up's
// show (below): the backdrop goes black. Case 1's captions ask for it
// (message 0x82's {1B 0FFF}), and it used to be looked up in the pack
// and counted as a missing picture, leaving the last scene up.
// **An overlay kept through the load** (opcode 46's +0x15 bit 2): the DS's
// loader queues the overlay's tiles and palette again and leaves its map
// alone (0x0201D4F8-0x0201D530), where every other load gives BG2 to the
// picture. Asked for by the caller, once.
static int keep_next;

void LP_SceneKeepLayer2(int keep)
{
	keep_next = keep != 0;
}

void AaPort_Background(unsigned picture)
{
	int keep = keep_next;

	keep_next = 0;
	if ((picture & 0x7FFFu) == 0xFFFu) {
		LP_FbBackdrop(0);
		LP_AnimBackdropChanged();
		LP_Layer2Drop();
		last_picture = 0xFFFFu;
		return;
	}
	LoadBackdrop(picture, keep);
}

// sub_0201EC30(picture): the room's picture, loaded. The mirror bit the
// script's IDs carry (bit 15) is the view's start and the core's
// business (AaScene_SetPicture); the pixels are the same.
void AaPort_PictureNow(unsigned picture)
{
	LoadBackdrop(picture, 0);
}

// The same, with the screen's picture kept up until the show: the
// backdrop is the only buffer, so AaPort_PictureShow, which loads a
// picture other than the last, does the unpack.
void AaPort_PictureLater(unsigned picture)
{
	(void) picture;
}

// -- the court record's loan --------------------------------------------
//
// **The record's art is a backdrop while it has the view** (D12): the
// DS's touch screen, a courthouse picture with the record's furniture on
// it, composed once into this buffer so a frame draws only what changes
// (platform/lp_record.c). The room's picture is gone while it is, and is
// loaded again when the record goes -- the RAM has not got a second
// 48 KB, and the Check already reloads the room the same way.
static int lent;
static unsigned lent_loads;

uint8_t *LP_SceneLend(void)
{
	lent = 1;
	return backdrop;
}

unsigned LP_SceneLendSize(void) { return (unsigned) sizeof backdrop; }

// The composed image is in: the surface restores from it from now on.
void LP_SceneLendShow(void)
{
	backdrop_w = LP_FB_W;
	backdrop_h = LP_FB_H;
	LP_FbBackdrop(backdrop);
	LP_FbTouchAll();
	LP_AnimBackdropChanged();
	lent_loads = loads;
}

int LP_SceneLent(void) { return lent; }

// Still the record's art: no picture has been loaded over it since (the
// Check loads its own).
int LP_SceneLentCurrent(void) { return lent && lent_loads == loads; }

// The room back, as it was: its picture (the overlay on layer 2 left up),
// the view placed by the next LP_SceneScroll. `picture` is the scene's;
// its details are the caller's to paste again (AaInvest_RoomDetail).
void LP_SceneGiveBack(unsigned picture)
{
	if (!lent)
		return;
	lent = 0;
	if ((picture & 0x7FFFu) == 0xFFFu || last_picture == 0xFFFFu) {
		LP_FbBackdrop(0);
		LP_FbTouchAll();
		LP_AnimBackdropChanged();
		return;
	}
	LoadBackdrop(picture, 1);
}

// sub_0201E164(picture): shown. 0xFFF is "no picture" -- the scene's
// set-up and the investigation's [0] show one and then that, and the
// script's first opcode brings the real one back -- so the backdrop
// goes black. Anything else the port has loaded already, unless it is
// asked for a different picture than the last load.
void AaPort_PictureShow(unsigned word)
{
	unsigned picture = word & 0x7FFFu;

	if (picture == 0xFFFu) {
		LP_FbBackdrop(0);
		LP_AnimBackdropChanged();
		last_picture = 0xFFFFu;
		return;
	}
	if (picture != last_picture)
		LoadBackdrop(picture, 0);
}

// sub_0205D9BC(record, 1, mode): a story detail pasted into the room's
// picture -- the block's pixels over the backdrop at its own rectangle,
// which the pack carries already in the picture's colours. The mode's
// stride and depth bits are the DS's tile buffer's; the port's backdrop
// is flat, so only the rectangle matters, and the paste is for the
// picture the record names: any other loaded picture means the reading
// of AaInvest_RoomDetail's table is wrong, and it is counted, not drawn.
static uint8_t paste_buf[2048];

void AaPort_ScenePaste(unsigned overlay, unsigned mode)
{
	AaPackPasteInfo info;
	unsigned y;

	(void) mode;
	if (lent)
		return;                 // pasted again when the room comes back
	if (!AaPack_PasteInfo(overlay, &info) || info.raw > sizeof paste_buf
	    || info.picture != last_picture) {
		LP_PortTrap(LP_TRAP_BACKGROUND);
		return;
	}
	if (AaPack_Paste(overlay, paste_buf, sizeof paste_buf) < 0) {
		LP_PortTrap(LP_TRAP_BACKGROUND);
		return;
	}
	for (y = 0; y < info.h && info.y + y < backdrop_h; ++y)
		memcpy(backdrop + (info.y + y) * backdrop_w + info.x,
		       paste_buf + y * info.w,
		       info.x + info.w <= backdrop_w ? info.w : backdrop_w - info.x);
	LP_FbTouchAll();
	LP_AnimBackdropChanged();
}

void LP_SceneScroll(int x, int y)
{
	if (lent)
		return;                 // the record's art is the backdrop, placed whole
	if (backdrop_w <= LP_FB_W && backdrop_h <= LP_FB_H)
		return;                 // a picture the view holds whole
	if (x < 0)
		x = 0;
	if (y < 0)
		y = 0;
	if ((unsigned) x + LP_FB_W > backdrop_w)
		x = (int) (backdrop_w - LP_FB_W);
	// Against the **view's** height: the framebuffer has the strip
	// under the view, and clamping against its 224 put a tall picture's
	// bottom rest 32 rows too high (case 1's opening statue,
	// 2026-09-24). The rows under the view read past the picture and
	// come out black, and the strip is drawn over them anyway.
	if (backdrop_h > AA_VIEW_H && (unsigned) y + AA_VIEW_H > backdrop_h)
		y = (int) (backdrop_h - AA_VIEW_H);
	if (x == view_x && y == view_y)
		return;
	view_x = x;
	view_y = y;
	LP_FbBackdropView(backdrop, backdrop_w, backdrop_h, (unsigned) x, (unsigned) y);
	LP_AnimBackdropChanged();
}

// -- the courtroom's slide strip ----------------------------------------
//
// Under a character slide (opcode 1A, AaSlide), the scene's own frame
// sub_0201F110 replaces the background with a window of the 648 x 192
// strip the pack carries as the DS has it, its tiles raw and its
// palette in the Loopy's words (tools/aa_pack_gen.py): on every even
// counter it takes a **course position** c from a table by the slide's
// kind and counter / 2 -- table A for kinds 0-1, 0x82 - table B for
// kinds 2-3, 0x82 - table A for kinds 4-5 (src/aa_gen/aa_slide_gen.h)
// -- sends the strip's palette to the picture's slot, and streams 32
// columns of tiles to the picture layer: for c under 0x31 the strip's
// columns c on; for c from 0x31 to 0x50 the columns c to 80 and then,
// after them, the columns from 0x82 - c on; for c from 0x51 up the
// columns from 0x82 - c on (notes\docs\frame.md, 2026-09-24).
//
// **And then it rewrites the layer's map** (0x0201F47C-0x0201F5D0), which
// is what makes that a pan and not a jumble: the tiles past the strip's
// right end are mapped in reverse order with the horizontal flip
// (`0x2400`, palette 2 and H-flip; `0x2000` for the rest). So the strip is
// a panorama twice its width -- the 81 columns, then their mirror image
// -- and c is the view's left edge on it: screen column k shows column
// c + k while that is under 81, and column 161 - (c + k), mirrored, from
// there on. Read without the map, kinds 2-5 (0x82 - table) ran the view
// backwards across the strip while the characters walked the other way:
// the pan from the witness to the prosecution scrolled towards the
// defence.
//
// The port widens that window into the backdrop each time the position
// moves, the whole 256 x 192 of it, and the picture that was there is
// gone as it is on the DS (the script loads the next one after the
// slide). The palette it sends is the strip's own, unless the script
// context in use (sub_020250CC) has bit 10 of its **second** word set
// (+4, AA_CF4_*), when all sixteen go black, or bit 9, when each colour
// goes through sub_0201C088(c, 0x20, 0) -- which clamps its level at
// 0x1F and so leaves nothing of it: black as well -- or, failing both,
// bit 12, when all sixteen go white. Only the fifth case sets them.
static int strip_running, strip_column = -1;

// The strip's column for screen column k at position c, and whether it is
// drawn mirrored. Past 161 there is nothing (c never goes past 0x82).
static unsigned StripSource(unsigned c, unsigned k, int *mirror)
{
	unsigned p = c + k;

	*mirror = p >= AA_STRIP_COLS;
	if (!*mirror)
		return p;
	return p < 2u * AA_STRIP_COLS ? 2u * AA_STRIP_COLS - 1u - p : AA_STRIP_COLS;
}

// A pair of pixels the other way round, for a mirrored tile.
#define SWAP_PAIR(p) ((((p) & 0xFFu) << 8) | ((p) >> 8))

// The view at course position c: 32 columns of 24 tile rows from the
// strip's tiles, each tile 8 rows of 4 bytes, into the backdrop (256
// wide). A tile row is one longword read from the cartridge (the pack
// puts the strip on a longword) and two longword stores through
// widen_pair; a mirrored tile takes its four pairs in reverse, each
// swapped.
LP_RAMLEAF static void SlideWiden(uint8_t *out, const uint8_t *tiles, unsigned c)
{
	const uint16_t *pair = widen_pair;
	unsigned k, row, y;

	for (k = 0; k < 32u; ++k) {
		int mirror;
		unsigned col = StripSource(c, k, &mirror);

		if (col >= AA_STRIP_COLS)
			continue;
		for (row = 0; row < AA_STRIP_ROWS; ++row) {
			const uint32_t *src = (const uint32_t *) (const void *)
				(tiles + (row * AA_STRIP_COLS + col) * 32u);
			uint32_t *dst = (uint32_t *) (void *)
				(out + row * 8u * LP_FB_W + k * 8u);

			for (y = 0; y < 8u; ++y, dst += LP_FB_W / 4u) {
				uint32_t v = src[y];
				uint32_t p0 = pair[v >> 24], p1 = pair[(v >> 16) & 0xFFu];
				uint32_t p2 = pair[(v >> 8) & 0xFFu], p3 = pair[v & 0xFFu];

				if (!mirror) {
					dst[0] = p0 << 16 | p1;
					dst[1] = p2 << 16 | p3;
				} else {
					dst[0] = SWAP_PAIR(p3) << 16 | SWAP_PAIR(p2);
					dst[1] = SWAP_PAIR(p1) << 16 | SWAP_PAIR(p0);
				}
			}
		}
	}
}

#ifdef LP_DIRTYTEST
// DIRTYTEST=1: every pixel SlideWiden wrote against the strip's own
// bytes, placed as the byte-at-a-time loop before it placed them.
static int SlideWrong(const uint8_t *tiles, unsigned c, unsigned base)
{
	unsigned k, row, y, b;

	for (k = 0; k < 32u; ++k) {
		int mirror;
		unsigned col = StripSource(c, k, &mirror);

		if (col >= AA_STRIP_COLS)
			continue;
		for (row = 0; row < AA_STRIP_ROWS; ++row) {
			const uint8_t *tile = tiles + (row * AA_STRIP_COLS + col) * 32u;

			for (y = 0; y < 8u; ++y)
				for (b = 0; b < 4u; ++b) {
					unsigned x = mirror ? 6u - b * 2u : b * 2u;

					if (WidenedWrong(backdrop + (row * 8u + y) * LP_FB_W + k * 8u + x,
					                 tile[y * 4u + b], base, mirror))
						return 1;
				}
		}
	}
	return 0;
}
#endif

void LP_SceneSlideFrame(const AaCtx *ctx, const AaGlobals *g)
{
	const AaSlide *slide = g->slide;
	const uint8_t *strip = AaPack_SlideStrip();
	unsigned base = AaPack_PaletteBase();
	unsigned kind, c, k;

	if (slide->running == 0) {
		strip_running = 0;
		strip_column = -1;
		return;
	}
	strip_running = 1;
	if (slide->counter < 0 || slide->counter >= AA_SLIDE_STEPS || (slide->counter & 1))
		return;
	kind = slide->kind;
	if (kind >= 6u)
		return;
	if (kind < 2u)
		c = aa_slide_column[0][slide->counter / 2];
	else if (kind < 4u)
		c = 0x82u - aa_slide_column[1][slide->counter / 2];
	else
		c = 0x82u - aa_slide_column[0][slide->counter / 2];
	if ((int) c == strip_column)
		return;
	strip_column = (int) c;
	// The context's second word (0x0201F208: `ldr r1, [r7, #4]`), which
	// only the fifth case sets; the port read the first until 2026-10-26,
	// whose bits 9 and 10 are opcode 3E's and 40's -- a slide under an
	// armed 3E went black.
	if (ctx->flags4 & (AA_CF4_STRIP_BLACK | AA_CF4_STRIP_FADED)) {
		for (k = 0; k < 16u; ++k) {
			scene_pal[k] = 0;
			LP_PalSetFaded(base + k, 0);
		}
	} else if (ctx->flags4 & AA_CF4_STRIP_WHITE) {
		// 0x0201F2C0: bit 12 turns all sixteen white (0xFFFF there,
		// the Loopy's 0x7FFF here).
		for (k = 0; k < 16u; ++k) {
			scene_pal[k] = 0x7FFFu;
			LP_PalSetFaded(base + k, 0x7FFFu);
		}
	} else {
		Palette(strip, 16, base);
	}
	WidenTable(base);
	SlideWiden(backdrop, strip + 0x20u, c);
#ifdef LP_DIRTYTEST
	if (SlideWrong(strip + 0x20u, c, base))
		LP_FbDirtyFail();
#endif
	backdrop_w = LP_FB_W;
	backdrop_h = AA_VIEW_H;
	last_picture = 0xFFFDu;                 // the strip, not a table picture
	LP_FbBackdrop(backdrop);
	LP_FbTouchAll();
	LP_AnimBackdropChanged();
	LP_Layer2Drop();
}

int LP_SceneSliding(void) { return strip_running; }
