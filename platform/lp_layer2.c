// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The layer-2 picture**: whatever the game puts on the layer above the
// background. Two things ever do -- the gavel's burst (sub-commands 11
// and 13, 203 uses in cases 1-4) and opcode 46's two overlays -- and they
// are the same layer, which is why they are one file.
//
// ## How that was settled, because it was got wrong first
//
// `sub_0205D5C0` loads the gavel's tiles to **`0x0210B000`**, and
// `sub_0201E360` -- the background module's own set-up -- uploads one of
// its **two** full-screen tile sets from that very buffer through slot
// `0x14`. The other goes through `0x15`. So:
//
//     slot 0x14  <->  BG2  <->  AA_DF_LAYER_2 (0x400)
//     slot 0x15  <->  BG3  <->  AA_DF_LAYER_1 (0x800)
//
// and the DS draws a background across **both**, with BG2 the half the
// gavel and the overlays take over. `Op1F` says the same thing in the
// other direction: "the layer the gavel uses goes off and the one below
// it on".
//
// `op_46` then reads exactly as the gavel does -- BG2 on, 16 colours,
// scroll 0,0 -- with one extra: **bit 5 of its argument turns BG3 off**
// as well, which is the only time the layer below is taken away.
//
// **The first version of the overlay replaced the backdrop**, on the
// reading that op_46 turned "the background module's own layer" on. It
// does, but that layer is one of two, and what shows through an
// overlay's transparent middle is the other one. The rendered art said
// so before the hardware could: both overlays have a hole across the
// figure (`screenshots\ref-ds-overlay-0.png`), and a picture meant to
// replace a background does not have a hole in it.
//
// ## What the port does
//
// The port composites the whole background into BM0 as one backdrop --
// both DS layers' worth -- so a layer-2 picture goes **over** it with
// colour 0 transparent, which is how every other surface here
// composites. Where the DS shows BG3 through the hole, the port shows
// its backdrop, which is the same picture and more of it.
//
// When AA_DF_LAYER_1 is clear -- op_46's bit 5 -- the DS has nothing
// behind, so the port fills the transparent parts with black rather than
// showing a background the original has just taken away.
//
// The gavel's burst is the exception: the DS adds it to the scene, and
// the port draws it on a checkerboard so the scene shows through it
// (DIFFERENCES.md, the user's choice).
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_render.h"
#include "aa_vm.h"
#include "aa_gen/aa_game_over_gen.h"

#include "lp_anim.h"
#include "lp_fade.h"
#include "lp_layer2.h"
#include "lp_platform.h"
#include "lp_port.h"
#include "lp_video.h"
#include "lp_trace.h"
#include "lp_clock.h"
#include "aa_screen.h"

#define W 256
#define H 192

// 4bpp, so half a byte a pixel, with the palette after the pixels as
// every other asset in the pack has it.
static uint8_t picture[W * H / 2 + 32] __attribute__((aligned(4)));
static int loaded;
static int gavel;                       // the picture is the gavel's burst
// Case 3's opening grass (AaPort_DriftLayer): the picture slides by
// layer2_x, and only its rows with something in them are drawn.
static int drift, drift_y0, drift_y1;
// Its opaque pixels as runs, made once at the load: three bytes a run
// (the picture column it starts at, its length less one, its colour)
// and each row's first run. The grass is a tenth opaque -- 9,985 pixels
// in 1,043 runs over its 155 rows -- so a frame fills the runs rather
// than testing 39,680 pixels (the user found the slide chunky, perf25).
// The runs are written over the picture's own pixels as they are read
// (work RAM has no 3 KB to spare): a run's three bytes stay behind the
// 128 of the row being read, and the palette at the tail is untouched.
#define drift_run picture
static uint16_t drift_row[H + 1u];
#define DRIFT_OVERLAY 2u               // the pack's third (AA_PACK_OVERLAY_DRIFT)
static unsigned loads;
static int last_result;
static int shown;

unsigned LP_Layer2Loads(void) { return loads; }
int LP_Layer2LastResult(void) { return last_result; }
int LP_Layer2Loaded(void) { return loaded; }

// The sixteen colours go in at `base`, through the fade, so a picture
// that arrives during one is lit like the scene it is over.
static void Palette(unsigned base)
{
	const uint8_t *pal = picture + W * H / 2;
	unsigned i;

	for (i = 0; i < 16u; ++i)
		LP_PalSetFaded(base + i,
		               (uint16_t) ((pal[2 * i] << 8) | pal[2 * i + 1]));
}

// sub_0205D5C0. The display flags are the core's; this only has the
// picture ready for the frame the blow lands on -- 22 frames later, which
// is why the unpack's 55 ms on LoopyMSE has never been the problem.
void AaPort_GavelLoad(void)
{
	drift = 0;
	last_result = AaPack_Gavel(picture, (unsigned) sizeof picture);
	loaded = last_result >= 0;
	gavel = loaded;
	if (!loaded)
		return;
	loads++;
	LP_AnimLayer2Bank(1);
	Palette(LP_AnimLayer2Base());
}

// Sub-commands 0F and 12: the layer emptied. The core clears
// AA_DF_LAYER_2 around this and LP_Layer2Draw draws nothing without it,
// so all this does is let go of the picture.
void AaPort_GavelClear(void)
{
	loaded = 0;
	gavel = 0;
	drift = 0;
	LP_AnimLayer2Bank(0);
}

// **A picture load takes the layer down too.** BG2 is the background
// module's own layer as much as the gavel's (sub_0201E360 builds its
// map there and the loader writes the picture's tiles through it,
// notes\docs\render.md), so on the DS the burst lasts until the next
// picture arrives -- which is how case 1's opening gavel goes: sub-
// command 0x11 leaves the layer on, blended, and {1B 0008} forty frames
// later replaces it. Nothing in the script clears it (no 0x0F, no 47),
// and the port kept drawing it over the whole trial (2026-09-24).
// Its colours again, into the bank it holds, when the court record has
// had the objects' banks (platform/lp_record.c).
void LP_Layer2Repalette(void)
{
	if (loaded)
		Palette(LP_AnimLayer2Base());
}

void LP_Layer2Drop(void)
{
	loaded = 0;
	gavel = 0;
	drift = 0;
	LP_AnimLayer2Bank(0);
}

// Opcode 46: one of two fixed overlays, by bit 0 of its argument. Same
// layer, same palette bank, same draw -- the core has already set
// AA_DF_LAYER_2 and, on bit 5, cleared AA_DF_LAYER_1.
void AaPort_Overlay(unsigned which)
{
	drift = 0;
	gavel = 0;
	last_result = AaPack_Overlay(which, picture, (unsigned) sizeof picture);
	loaded = last_result >= 0;
	if (!loaded) {
		LP_PortTrap(LP_TRAP_EFFECT);
		return;
	}
	loads++;
	LP_AnimLayer2Bank(1);
	Palette(LP_AnimLayer2Base());
}

// **sub_0201E360's layer** (decision D31): case 3's opening grass,
// BG2 over the moon's picture, a 64-wide map with the picture in
// columns 1-32 and blank either side, which the frame's scroll slides
// a pixel a frame round its 512 columns (src/aa_frame.c). The pack
// carries it as overlay 2; it goes on this layer's bank like the
// others, with colour 0 transparent.
// One run of the grass closed: picture columns x0 up to x1, colour v.
// 0 when the runs would overtake the row being read (see drift_run).
static inline __attribute__((always_inline)) int RunClose(unsigned *n, unsigned y,
                                                          unsigned x0, unsigned x1,
                                                          unsigned v)
{
	if (*n * 3u + 3u > y * (W / 2u))
		return 0;
	drift_run[*n * 3u] = (uint8_t) x0;
	drift_run[*n * 3u + 1u] = (uint8_t) (x1 - x0 - 1u);
	drift_run[*n * 3u + 2u] = (uint8_t) v;
	(*n)++;
	if ((int) y < drift_y0)
		drift_y0 = (int) y;
	drift_y1 = (int) y + 1;
	return 1;
}

// The grass's runs from its pixels, in work RAM: from the cartridge,
// a pixel at a time, this held the view for a third of a second as each
// of case 3's two pictures came up (LoopyMSE, LOADTRACE). ~0 when the
// runs would overtake the row being read.
LP_RAMLEAF static unsigned DriftScan(void)
{
	unsigned y, n = 0;
	int fail = 0;

	// A byte at a time, and four empty bytes -- eight empty pixels -- at
	// a time outside a run: the grass is a tenth ink, and testing every
	// pixel from the cartridge held the view for a third of a second as
	// each of the two pictures came up (LoopyMSE, LOADTRACE).
	for (y = 0; y < H; ++y) {
		const uint8_t *src = picture + y * (W / 2u);
		const uint32_t *quad = (const uint32_t *) (const void *) src;
		unsigned b, run_v = 0, run_x = 0;
		int ok = 1;

		drift_row[y] = (uint16_t) n;
		for (b = 0; b < W / 2u && ok; ++b) {
			unsigned byte, k;

			if (!run_v && !(b & 3u) && !quad[b >> 2]) {
				b += 3u;
				continue;
			}
			byte = src[b];
			for (k = 0; k < 2u && ok; ++k) {
				unsigned x = b * 2u + k, v = k ? byte >> 4 : byte & 15u;

				if (v == run_v)
					continue;
				if (run_v)
					ok = RunClose(&n, y, run_x, x, run_v);
				run_v = v;
				run_x = x;
			}
		}
		if (ok && run_v)
			ok = RunClose(&n, y, run_x, W, run_v);
		if (!ok)
			fail = 1;
	}
	return fail ? ~0u : n;
}

void AaPort_DriftLayer(void)
{
	unsigned y, n;
#ifdef LP_LOADTRACE
	uint32_t t0 = LP_ClockMS(), t1;
#endif

	gavel = 0;
	last_result = AaPack_Overlay(DRIFT_OVERLAY, picture,
	                            (unsigned) sizeof picture);
#ifdef LP_LOADTRACE
	t1 = LP_ClockMS();
#endif
	loaded = last_result >= 0;
	drift = loaded;
	if (!loaded) {
		LP_PortTrap(LP_TRAP_EFFECT);
		return;
	}
	drift_y0 = H;
	drift_y1 = 0;
	n = DriftScan();
	if (n == ~0u) {                 // more runs than the grass has
		LP_PortTrap(LP_TRAP_EFFECT);
		n = 0;
	}
	drift_row[H] = (uint16_t) n;
	loads++;
	LP_AnimLayer2Bank(1);
	Palette(LP_AnimLayer2Base());
#ifdef LP_LOADTRACE
	// 'D': the grass's unpack and its runs, in ms, and the runs' count.
	LP_TraceMark('D', (t1 - t0) << 16 | (LP_ClockMS() - t1), n);
#endif
}

// The grass at BG2's offset: screen column x shows map column
// (x + hofs) & 511, which is picture column that - 8 inside 8..263
// and nothing elsewhere -- so picture column c lands on screen column
// (c + 8 - hofs) & 511, a run whole or split by the map's wrap. Drawn
// every frame over its rows (it moves every frame), declared, so the
// next clear puts the moon back.
LP_RAMLEAF static void DriftDraw(unsigned hofs, unsigned base)
{
	uint8_t *fb = LP_Fb();
	unsigned shift = (8u - hofs) & 0x1FFu;
	int y;

	for (y = drift_y0; y < drift_y1; ++y) {
		uint8_t *dst = fb + y * LP_FB_W;
		unsigned r = drift_row[y], r1 = drift_row[y + 1];

		for (; r < r1; ++r) {
			const uint8_t *run = &drift_run[r * 3u];
			unsigned x0 = (run[0] + shift) & 0x1FFu, x1 = x0 + run[1] + 1u, x, e;
			uint8_t v = (uint8_t) (base + run[2]);

			if (x0 < W) {
				e = x1 < W ? x1 : W;
				for (x = x0; x < e; ++x)
					dst[x] = v;
			}
			if (x1 > 0x200u) {              // the part past the wrap
				e = x1 - 0x200u;
				if (e > W)
					e = W;
				for (x = 0; x < e; ++x)
					dst[x] = v;
			}
		}
	}
	if (drift_y1 > drift_y0)
		LP_FbTouch(0, drift_y0, W, drift_y1 - drift_y0);
}

// Game state 2's doors (state_02, 0x02036410; aa_render.h): the third
// thing on BG2, and a map rather than a picture on the DS -- tiles from
// slot 0x14 at 0x1000 in palette 1, the right door the left one's cells
// with bit 10, the flip. The layer is scrolled 8 pixels (the state's
// +0x10), so map column k is the screen's column k - 1: the left door's
// cells 1 .. n are its map columns 16 - n .. 15 at x 0 .. 8n, the right
// door's 33 - n .. 32 its columns 15 down, mirrored, at x 256 - 8n. What
// the doors leave is the cleared map, drawn as nothing: the backdrop
// shows there, as through an overlay's hole.
static void DoorTile(unsigned tile, int sx, int sy, int mirror)
{
	const uint8_t *src = &aa_game_over_tiles[tile * 32u];
	unsigned y, i;

	for (y = 0; y < 8u; ++y) {
		uint8_t *dst = &picture[(unsigned) (sy + (int) y) * (W / 2) + (unsigned) sx / 2u];

		for (i = 0; i < 4u; ++i) {
			unsigned b = mirror ? src[y * 4u + 3u - i] : src[y * 4u + i];

			dst[i] = (uint8_t) (mirror ? (b >> 4 | (b & 15u) << 4) : b);
		}
	}
}

void AaPort_GameOverDoors(unsigned columns)
{
	unsigned n = columns > AA_GAME_OVER_COLS ? AA_GAME_OVER_COLS : columns;
	unsigned r, s, i;

	memset(picture, 0, W * H / 2);
	for (r = 0; r < 2u * AA_GAME_OVER_ROWS; ++r) {
		const uint8_t *row = &aa_game_over_map[(r % AA_GAME_OVER_ROWS) * AA_GAME_OVER_COLS];

		// Screen column s from each edge: the same map column, the
		// right one flipped.
		for (s = 0; s < n; ++s) {
			unsigned tile = row[AA_GAME_OVER_COLS - n + s];

			DoorTile(tile, (int) (s * 8u), (int) (r * 8u), 0);
			DoorTile(tile, (int) (W - 8u - s * 8u), (int) (r * 8u), 1);
		}
	}
	for (i = 0; i < 16u; ++i) {
		picture[W * H / 2 + 2u * i] = (uint8_t) (aa_game_over_pal[i] >> 8);
		picture[W * H / 2 + 2u * i + 1u] = (uint8_t) aa_game_over_pal[i];
	}
	last_result = 0;
	loaded = 1;
	loads++;                        // a new picture: drawn whole
	LP_AnimLayer2Bank(1);
	Palette(LP_AnimLayer2Base());
}

// Over the backdrop, under the dialogue box, once a frame while the core
// says the layer is on.
// The layer's pixels over [x0, x1) x [y0, y1): colour 0 is the layer
// below when there is one, and black when bit 5 of opcode 46 took it
// away. From work RAM: the whole view is 49,152 pixels.
LP_RAMLEAF static void Blit(unsigned base, int below, int x0, int y0, int x1,
                            int y1)
{
	uint8_t *fb = LP_Fb();
	int y;

	for (y = y0; y < y1; ++y) {
		const uint8_t *src = &picture[y * (W / 2)];
		uint8_t *dst = &fb[y * LP_FB_W];
		int x;

		if (!((x0 | x1) & 1)) {
			// Whole pairs: a pixel pair at a time, and a pair with
			// nothing in it passed over in one test when the layer
			// below shows through (the close-ups' speed lines, where
			// this runs over the whole view every frame).
			const uint8_t *s = src + (x0 >> 1), *e = src + (x1 >> 1);
			uint8_t *d = dst + x0;

			for (; s < e; ++s, d += 2) {
				unsigned b = *s;

				if (!b) {
					if (!below)
						d[0] = d[1] = 0;
					continue;
				}
				if (b & 15u)
					d[0] = (uint8_t) (base + (b & 15u));
				else if (!below)
					d[0] = 0;
				if (b >> 4)
					d[1] = (uint8_t) (base + (b >> 4));
				else if (!below)
					d[1] = 0;
			}
			continue;
		}
		for (x = x0; x < x1; ++x) {
			unsigned b = src[x >> 1];
			unsigned v = (x & 1) ? b >> 4 : b & 15u;

			if (v)
				dst[x] = (uint8_t) (base + v);
			else if (!below)
				dst[x] = 0;
		}
	}
}

// **The gavel's burst on a checkerboard.** The DS adds it to the scene
// (GAVEL_BLEND 0x1946 / 0x0F18, src/aa_fx.c), so the scene shows through
// every spoke. Indexed pixels cannot be added; the port draws each spoke
// on every other pixel, (x + y) even, and leaves the rest to the scene,
// which a television blends into a see-through spoke. The teal, colour
// 0, is the layer's transparent colour as on the DS. The parity is the
// screen's, so a stretch drawn again matches the rest.
LP_RAMLEAF static void BlitChecker(unsigned base, int x0, int y0, int x1, int y1)
{
	uint8_t *fb = LP_Fb();
	int y;

	x0 &= ~1;                               // whole pairs: the pair's other
	x1 = (x1 + 1) & ~1;                     // pixel is the scene's
	for (y = y0; y < y1; ++y) {
		const uint8_t *s = &picture[y * (W / 2) + (x0 >> 1)];
		const uint8_t *e = &picture[y * (W / 2) + (x1 >> 1)];
		uint8_t *d = &fb[y * LP_FB_W + x0];

		if (y & 1) {                    // the pair's right pixel
			for (; s < e; ++s, d += 2)
				if (*s >> 4)
					d[1] = (uint8_t) (base + (*s >> 4));
		} else {                        // its left
			for (; s < e; ++s, d += 2)
				if (*s & 15u)
					d[0] = (uint8_t) (base + (*s & 15u));
		}
	}
}

// The gavel's burst on its checkerboard; the overlays and the grass whole.
static void Draw(unsigned base, int below, int x0, int y0, int x1, int y1)
{
	if (gavel)
		BlitChecker(base, x0, y0, x1, y1);
	else
		Blit(base, below, x0, y0, x1, y1);
}

// **Held**, as the character's other layers are (platform/lp_anim.c): the
// burst is one still picture, and drawn and declared every frame it cost
// the whole view's restore, draw and blit every frame of the gavel --
// 144 ms a frame on LoopyMSE. Drawn once without a touch, marked for
// both pages and guarded; where something under it is drawn again, it
// is put back there alone. Its marks leave the layers under it alone
// (their pixels under it do not show), or each would draw itself again
// over it and it over them, every frame. A different picture, or the
// layer below turned on or off, is drawn the old way for a frame: the
// old one declared whole, so the next clear takes it away.
static int held, held_below;
static unsigned held_loads, held_base;
static uint32_t held_gen;
#define UNDER_LAYERS LP_GUARDS_BELOW_LAYER2

static void LetGo(void)
{
	if (!held)
		return;
	held = 0;
	LP_FbGuardDrop(LP_GUARD_LAYER2);
}

void LP_Layer2Draw(const AaDisplay *d)
{
	unsigned base = LP_AnimLayer2Base();
	int below = d && (d->flags & AA_DF_LAYER_1);
	int gx, gy, gw, gh;

	if (!d || !(d->flags & AA_DF_LAYER_2) || !loaded) {
		LetGo();
		if (shown) {
			// It was up last frame and is not now, so the whole
			// view has to come back from the backdrop.
			LP_FbTouch(0, 0, W, H);
			shown = 0;
		}
		return;
	}
	if (drift) {
		LetGo();
		DriftDraw(d->layer2_x, base);
		shown = 1;
		return;
	}
	if (held && held_gen == LP_FbGen() && held_loads == loads
	    && held_below == below && held_base == base) {
		int dirty = LP_FbGuardDirty(LP_GUARD_LAYER2, &gx, &gy, &gw, &gh);

		if (dirty == 0)
			return;                 // on the screen as it was
		if (dirty == 1) {
			Draw(base, below, gx, gy, gx + gw, gy + gh);
			LP_FbBackdropMarkSkip(UNDER_LAYERS, gx, gy, gw, gh);
			LP_FbGuardArm(LP_GUARD_LAYER2, 0, 0, W, H);
			return;
		}
	}
	if ((held && held_gen == LP_FbGen()) || !LP_FbBackdropPlain()) {
		// Changed in place, or no backdrop to hold it against.
		LetGo();
		Draw(base, below, 0, 0, W, H);
		LP_FbTouch(0, 0, W, H);
		shown = 1;
		return;
	}
	Draw(base, below, 0, 0, W, H);
	LP_FbBackdropMarkSkip(UNDER_LAYERS, 0, 0, W, H);
	LP_FbGuardArm(LP_GUARD_LAYER2, 0, 0, W, H);
	held = 1;
	held_gen = LP_FbGen();
	held_loads = loads;
	held_below = below;
	held_base = base;
	shown = 1;
}
