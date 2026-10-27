// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The interface sprites**: what the game states draw through the main
// screen's OAM beside the characters -- the testimony's blinking marker
// (OAM 34, src/aa_trial.c), the cross-examination's arrows (34, 35), the
// verdict's confetti (57-87, src/aa_state.c), the script's own sprites
// (opcode 39, src/aa_vm.c) -- and the art they draw with, which the game
// copies into OBJ VRAM and the OBJ palette as it goes (AaPort_Transfer to
// slots 0x0F and 0x0E).
//
// The model is the DS's, read off the display control the scene set-up
// writes (0x40211F10: 1D tile mapping, 128-byte boundary) and the OAM
// words the states use: a tile number in attr2's low ten bits is an OBJ
// VRAM offset of tile * 0x80, and attr2's top four bits a 16-colour OBJ
// palette at 0x20 * n of the palette RAM. So the testimony marker's
// 0x5874 is tile 0x74 at 0x3A00, where its sheet was just put, in
// palette 5, where its palette was; the arrows' 0x3074 / 0x3075 are the
// two 16x16 frames at 0x3A00 / 0x3A80 in palette 3, the scene's; the
// confetti's 0x474 is the one tile at 0x3A00 again, in palettes 5 to 8.
//
// The port keeps no VRAM: a transfer into slot 0x0F becomes a **region**
// (destination, length, the block's bytes in the cartridge,
// src/aa_gen/aa_iface_gen.h), and a draw finds the region the tile lies
// in. A transfer into slot 0x0E keeps the sixteen colours. Nothing is
// copied.
//
// **The colours are the live palette's nearest** (DIFFERENCES.md). The
// objects' four banks are the characters' and the screens' (platform/
// lp_anim.h), and the confetti alone wants four palettes at once over a
// scene with the judge in it; so each OBJ palette is mapped, colour by
// colour, onto the closest entry of the palette as its writers left it
// (platform/lp_fade.c's snapshot, so a fade in progress does not skew
// it), and the map is made again only when a palette or the scene's
// colours change. A sprite pixel is then an index like any other and
// fades and dims with the rest.
//
// Rotation and scaling (attr0 bit 8: the breaking penalty mark's spin,
// which the strip shows in its own way) are drawn unrotated at the
// entry's size; the double-size flag widens the box as the DS does.
//

#include <stdint.h>
#include <string.h>

#include "aa_gen/aa_iface_gen.h"

#include "aa_pack.h"
#include "aa_screen.h"

#include "lp_fade.h"
#include "lp_platform.h"
#include "lp_port.h"
#include "lp_record.h"
#include "lp_scene.h"
#include "lp_sprite.h"
#include "lp_video.h"
#include "lp_window.h"

#define REGIONS   12
#define PALETTES  16
#define OAM_SLOTS 128
#define TILE_BYTES 0x80u                /* the 1D boundary: DISPCNT bits 20-21 = 2 */

static struct {
	uint32_t dest;
	uint16_t len;
	const uint8_t *bytes;
} region[REGIONS];
static unsigned regions;

static uint16_t obj_pal[PALETTES][16];
static uint8_t obj_pal_have[PALETTES];
static unsigned pal_writes;             // transfers into the OBJ palette
static unsigned vram_writes;            // and into OBJ VRAM

static struct {
	uint16_t a0, a1, a2;
	uint8_t live;
} oam[OAM_SLOTS];

// The nearest-colour maps, one an OBJ palette, and the state of the
// live palette they were made against.
static uint8_t map[PALETTES][16];
static unsigned map_made[PALETTES];     // the generation each was made at, +1; 0 never
static unsigned drawn, missing;

unsigned LP_SpriteDrawn(void) { return drawn; }
unsigned LP_SpriteMissing(void) { return missing; }

static const uint8_t *BlockFind(uint32_t source, unsigned len)
{
	unsigned i;

	for (i = 0; i < AA_IFACE_BLOCKS; ++i) {
		const AaIfaceBlock *b = &aa_iface_block[i];

		if (source >= b->source && source + len <= b->source + b->len)
			return aa_iface_bytes + b->offset + (source - b->source);
	}
	return 0;
}

static int VerdictPaletteTransfer(uint32_t source, unsigned dest, unsigned len);

int LP_SpriteTransfer(uint32_t source, unsigned dest, unsigned len, unsigned slot)
{
	const uint8_t *bytes;
	unsigned i;

	if (slot != 0x0Fu && slot != 0x0Eu)
		return 0;
	if (slot == 0x0Eu && VerdictPaletteTransfer(source, dest, len))
		return 1;
	bytes = BlockFind(source, len);
	if (!bytes)
		return 0;
	if (slot == 0x0Eu) {
		// The OBJ palette: 0x20 bytes a palette, little-endian words
		// with red in the low five bits as the DS keeps them, turned
		// into the Loopy's words (red high) that the map and
		// LP_FadeBase compare. Read as they came, red and blue swapped
		// and the witness stand of opcode 65 came up blue.
		unsigned first = dest / 0x20u, n = len / 0x20u, p, c;

		for (p = 0; p < n && first + p < PALETTES; ++p) {
			const uint8_t *src = bytes + p * 0x20u;

			for (c = 0; c < 16u; ++c) {
				unsigned ds = (unsigned) src[2 * c] | ((unsigned) src[2 * c + 1] << 8);

				obj_pal[first + p][c] = (uint16_t) (((ds & 31u) << 10)
				                                    | (ds & 0x3E0u)
				                                    | ((ds >> 10) & 31u));
			}
			obj_pal_have[first + p] = 1;
			map_made[first + p] = 0;
		}
		pal_writes++;
		return 1;
	}
	// OBJ VRAM: a region, replacing any the new one overlaps.
	vram_writes++;
	for (i = 0; i < regions;) {
		if (region[i].dest < dest + len && dest < region[i].dest + region[i].len)
			region[i] = region[--regions];
		else
			i++;
	}
	if (regions < REGIONS) {
		region[regions].dest = dest;
		region[regions].len = (uint16_t) len;
		region[regions].bytes = bytes;
		regions++;
	}
	return 1;
}

static const uint8_t *RegionAt(uint32_t at, unsigned len)
{
	unsigned i;

	for (i = 0; i < regions; ++i)
		if (at >= region[i].dest && at + len <= region[i].dest + region[i].len)
			return region[i].bytes + (at - region[i].dest);
	return 0;
}

const uint8_t *LP_SpriteArtAt(uint32_t vram, unsigned len)
{
	return RegionAt(vram, len);
}

static void MapMake(unsigned p, unsigned gen);
static unsigned Generation(void);

const uint8_t *LP_SpriteMapOf(unsigned p)
{
	unsigned gen = Generation();

	if (p >= PALETTES || !obj_pal_have[p])
		return 0;
	if (map_made[p] != gen + 1u)
		MapMake(p, gen);
	return map[p];
}

void LP_SpriteOam(unsigned slot, unsigned attr0, unsigned attr1, unsigned attr2)
{
	if (slot >= OAM_SLOTS)
		return;
	oam[slot].a0 = (uint16_t) attr0;
	oam[slot].a1 = (uint16_t) attr1;
	oam[slot].a2 = (uint16_t) attr2;
	oam[slot].live = 1;
}

void LP_SpriteHide(unsigned slot)
{
	if (slot < OAM_SLOTS)
		oam[slot].live = 0;
}

// The penalty marks' entries (src/aa_state.c, PENALTY_FIRST_SLOT): kept
// here, left out of the view's passes, read by the strip.
int LP_SpriteIsTheStrips(unsigned slot)
{
	return slot >= 36u && slot <= 40u;
}

int LP_SpriteEntry(unsigned slot, unsigned *a0, unsigned *a1, unsigned *a2)
{
	if (slot >= OAM_SLOTS || !oam[slot].live)
		return 0;
	*a0 = oam[slot].a0;
	*a1 = oam[slot].a1;
	*a2 = oam[slot].a2;
	return (oam[slot].a0 & 0x300u) != 0x200u;
}

// sub_02018694 hides the 128 entries; the art in VRAM stays.
void LP_SpriteClear(void)
{
	memset(oam, 0, sizeof oam);
}

void LP_SpriteGet(LP_SpriteState *s)
{
	unsigned i;

	memset(s, 0, sizeof *s);
	s->regions = (uint16_t) regions;
	for (i = 0; i < regions && i < REGIONS; ++i) {
		s->dest[i] = region[i].dest;
		s->len[i] = region[i].len;
		s->off[i] = (uint32_t) (region[i].bytes - aa_iface_bytes);
	}
	for (i = 0; i < PALETTES; ++i) {
		s->pal_have[i] = obj_pal_have[i];
		memcpy(s->pal[i], obj_pal[i], sizeof s->pal[i]);
	}
	for (i = 0; i < OAM_SLOTS; ++i) {
		s->oam[i][0] = oam[i].a0;
		s->oam[i][1] = oam[i].a1;
		s->oam[i][2] = oam[i].a2;
		s->live[i] = oam[i].live;
	}
}

void LP_SpritePut(const LP_SpriteState *s)
{
	unsigned i;

	regions = s->regions <= REGIONS ? s->regions : 0u;
	for (i = 0; i < regions; ++i) {
		region[i].dest = s->dest[i];
		region[i].len = s->len[i];
		region[i].bytes = aa_iface_bytes + s->off[i];
	}
	for (i = 0; i < PALETTES; ++i) {
		obj_pal_have[i] = s->pal_have[i];
		memcpy(obj_pal[i], s->pal[i], sizeof obj_pal[i]);
		map_made[i] = 0;        // the maps are made again against the palette
	}
	for (i = 0; i < OAM_SLOTS; ++i) {
		oam[i].a0 = s->oam[i][0];
		oam[i].a1 = s->oam[i][1];
		oam[i].a2 = s->oam[i][2];
		oam[i].live = s->live[i];
	}
}

// The DS's shape (attr0 bits 14-15) and size (attr1 bits 14-15).
static void Shape(unsigned a0, unsigned a1, unsigned *w, unsigned *h)
{
	static const uint8_t wide_w[4] = { 16, 32, 32, 64 }, wide_h[4] = { 8, 8, 16, 32 };
	unsigned shape = a0 >> 14, size = a1 >> 14;

	switch (shape) {
	case 1:  *w = wide_w[size]; *h = wide_h[size]; break;
	case 2:  *w = wide_h[size]; *h = wide_w[size]; break;
	default: *w = *h = (unsigned) (8u << size); break;
	}
}

// The generation of the colours this frame: any change remakes the maps.
// **A change, not a write** (LP_FadeChanges): the objects lay their banks
// again every frame and the idle frame resyncs, so keyed on those the
// maps were remade every frame -- 15 searches of the whole palette per
// sprite palette, which made every scene with a bench slow on the console.
static unsigned Generation(void)
{
	return LP_FadeChanges() + LP_SceneLoads() + pal_writes;
}

// **The benches' sixteen (OBJ palette 4, AaPort_Control) are matched
// among the picture's own entries only.** The DS darkens them with the
// scene when the answers come up (opcode 65's AA_DIM_EXTRA); the port
// has no palette of theirs to darken, and relies on the entries they
// land on darkening with their owner. Matched across the whole palette,
// the desk's brightest wood landed on the answer plates' orange and
// the text's greys, which do not darken: bright orange patches and grey
// scratches on a dark desk under every choice at Phoenix's bench (the
// user, perf21). The picture's own entries darken with it.
#define BENCH_PALETTE 4u

static void MapMake(unsigned p, unsigned gen)
{
	unsigned c, lo = 1, hi = 256;

	if (p == BENCH_PALETTE && LP_ScenePaletteEnd() > LP_ScenePaletteBase()
	    && LP_ScenePaletteBase() >= 1u) {
		lo = LP_ScenePaletteBase();
		hi = LP_ScenePaletteEnd() < 256u ? LP_ScenePaletteEnd() : 256u;
	}
	map[p][0] = 0;
	for (c = 1; c < 16u; ++c) {
		unsigned rgb = obj_pal[p][c];
		int r = (int) ((rgb >> 10) & 31u), g = (int) ((rgb >> 5) & 31u), b = (int) (rgb & 31u);
		unsigned best = lo, i;
		int best_d = 0x7FFFFFFF;

		for (i = lo; i < hi; ++i) {
			unsigned q = LP_FadeBase(i);
			int dr = r - (int) ((q >> 10) & 31u), dg = g - (int) ((q >> 5) & 31u),
			    db = b - (int) (q & 31u);
			int d = dr * dr + dg * dg + db * db;

			if (d < best_d) {
				best_d = d;
				best = i;
				if (d == 0)
					break;
			}
		}
		map[p][c] = (uint8_t) best;
	}
	map_made[p] = gen + 1u;
}

// The rectangle a draw is confined to: the view, except while a held
// pass is put back where something landed on it.
static int clip_x0 = 0, clip_y0 = 0, clip_x1 = LP_FB_W, clip_y1 = AA_VIEW_H;
// Whether a draw declares itself (LP_FbTouch): not while the pass is held.
static int sprite_touch = 1;

// One 8x8 cell at (cx, cy), flipped as asked, through the map `m`. From
// work RAM and with constant shifts only: `b >> ((col & 1) * 4)` was a
// libgcc call a pixel, and the benches are some of the largest sprites
// the game shows, every frame of a courtroom scene.
LP_RAMLEAF static void SpriteCell(uint8_t *fb, const uint8_t *t, int cx, int cy,
                                  int hflip, int vflip, const uint8_t *m)
{
	int inside = cx >= clip_x0 && cx + 8 <= clip_x1 && cy >= clip_y0
	             && cy + 8 <= clip_y1;
	unsigned r, k;

	// Wholly inside, which is nearly every cell of the benches: a loop of
	// its own with no test a pixel, the flips taken as where a row starts
	// and which way it steps. The general loop below kept the row's
	// pointer on the stack and reread it at every store, each a change of
	// work RAM's row (tools/lp_cost.py: 20 ms of a courtroom frame).
	if (inside) {
		uint8_t *d = fb + (cy + (vflip ? 7 : 0)) * LP_FB_W + cx;
		int step = vflip ? -LP_FB_W : LP_FB_W;

#define SPRITE_PAIR(v, i, j) do {                          \
		if ((v) & 15u) d[i] = m[(v) & 15u];        \
		if ((v) >> 4)  d[j] = m[(v) >> 4];         \
	} while (0)
		for (r = 0; r < 8u; ++r, t += 4, d += step) {
			unsigned v;

			if (!hflip) {
				v = t[0]; SPRITE_PAIR(v, 0, 1);
				v = t[1]; SPRITE_PAIR(v, 2, 3);
				v = t[2]; SPRITE_PAIR(v, 4, 5);
				v = t[3]; SPRITE_PAIR(v, 6, 7);
			} else {
				v = t[0]; SPRITE_PAIR(v, 7, 6);
				v = t[1]; SPRITE_PAIR(v, 5, 4);
				v = t[2]; SPRITE_PAIR(v, 3, 2);
				v = t[3]; SPRITE_PAIR(v, 1, 0);
			}
		}
#undef SPRITE_PAIR
		return;
	}

	for (r = 0; r < 8u; ++r, t += 4) {
		int py = cy + (int) (vflip ? 7u - r : r);
		uint8_t *d;

		if (py < clip_y0 || py >= clip_y1)
			continue;
		d = fb + py * LP_FB_W;
		for (k = 0; k < 4u; ++k) {
			unsigned b = t[k], lo = b & 15u, hi = b >> 4;
			int c0 = (int) (2u * k), c1 = c0 + 1;

			if (hflip) {
				c0 = 7 - c0;
				c1 = 7 - c1;
			}
			c0 += cx;
			c1 += cx;
			if (lo && c0 >= clip_x0 && c0 < clip_x1)
				d[c0] = m[lo];
			if (hi && c1 >= clip_x0 && c1 < clip_x1)
				d[c1] = m[hi];
		}
	}
}

// One entry into the framebuffer: 8x8 tiles in 1D order, low nibble the
// left pixel, index 0 transparent.
static int Draw(unsigned slot, unsigned gen)
{
	unsigned a0 = oam[slot].a0, a1 = oam[slot].a1, a2 = oam[slot].a2;
	unsigned w, h, tiles_x, tx, ty, p = a2 >> 12, tile = a2 & 0x3FFu;
	int x = (int) (a1 & 0x1FFu), y = (int) (a0 & 0xFFu);
	int hflip = (a1 & 0x1000u) != 0, vflip = (a1 & 0x2000u) != 0;
	const uint8_t *bytes;
	uint8_t *fb = LP_Fb();

	if ((a0 & 0x300u) == 0x200u)
		return 0;                       // hidden
	if (x >= 256)
		x -= 512;
	if (y >= 192)
		y -= 256;
	Shape(a0, a1, &w, &h);
	if (a0 & 0x100u) {
		hflip = vflip = 0;              // an affine entry: no flips, drawn upright
		if (a0 & 0x200u) {              // double-size: the box, not the art
			x += (int) w / 2;
			y += (int) h / 2;
		}
	}
	bytes = RegionAt(tile * TILE_BYTES, w * h / 2u);
	if (!bytes)
		return -1;
	if (p >= PALETTES || !obj_pal_have[p])
		return -1;
	if (map_made[p] != gen + 1u)
		MapMake(p, gen);
	tiles_x = w / 8u;
	for (ty = 0; ty < h / 8u; ++ty) {
		int cy = y + (int) (vflip ? h - 8u - ty * 8u : ty * 8u);

		if (cy + 8 <= clip_y0 || cy >= clip_y1)
			continue;
		for (tx = 0; tx < tiles_x; ++tx) {
			int cx = x + (int) (hflip ? w - 8u - tx * 8u : tx * 8u);

			if (cx + 8 <= clip_x0 || cx >= clip_x1)
				continue;
			SpriteCell(fb, bytes + (ty * tiles_x + tx) * 32u, cx, cy,
			           hflip, vflip, map[p]);
		}
	}
	// The DS's screen is 192 lines, and what hangs below it is not
	// seen there: the benches' 64-line entries at y 144 reach 208. Below
	// the view is the port's own strip.
	if (sprite_touch)
		LP_FbTouch(x, y, (int) w,
		           y + (int) h > AA_VIEW_H ? AA_VIEW_H - y : (int) h);
	return 1;
}

// An entry's rectangle on the view, as Draw puts it; 0 when none.
static int EntryBox(unsigned slot, int *bx, int *by, int *bw, int *bh)
{
	unsigned a0 = oam[slot].a0, a1 = oam[slot].a1, w, h;
	int x = (int) (a1 & 0x1FFu), y = (int) (a0 & 0xFFu);

	if ((a0 & 0x300u) == 0x200u)
		return 0;
	if (x >= 256)
		x -= 512;
	if (y >= 192)
		y -= 256;
	Shape(a0, a1, &w, &h);
	if ((a0 & 0x100u) && (a0 & 0x200u)) {
		x += (int) w / 2;
		y += (int) h / 2;
	}
	if (x < 0) { w = x + (int) w > 0 ? (unsigned) (x + (int) w) : 0u; x = 0; }
	if (y < 0) { h = y + (int) h > 0 ? (unsigned) (y + (int) h) : 0u; y = 0; }
	if (x + (int) w > LP_FB_W) w = (unsigned) (LP_FB_W - x);
	if (y + (int) h > AA_VIEW_H) h = y < AA_VIEW_H ? (unsigned) (AA_VIEW_H - y) : 0u;
	if (!w || !h)
		return 0;
	*bx = x;
	*by = y;
	*bw = (int) w;
	*bh = (int) h;
	return 1;
}

// One of the two passes: the entries at OBJ priority 3 (attr2 bits
// 10-11) lie under BG1, the dialogue box, whose priority is 1 in every
// preset that sets it (m BG1 = 0x4205, 0x8205, 0x0215; docs/render.md
// in the notes), and under BG2's 0 to 2; they draw straight after the
// characters. The rest lie over every BG the scene shows and draw after
// the window. Opcode 65's witness stand is the priority-3 case.
// The dialogue box's solid rectangle while it is up (LP_WindowSolid): an
// entry wholly inside it cannot be seen, and is not drawn -- the benches
// under a courtroom line (y 0x90 on, under the box's rows 16-23), which
// cost the console a sixth of a frame's time every frame for nothing.
static int solid_on, solid_top, solid_bottom, solid_left, solid_right;

static int Hidden(unsigned slot)
{
	unsigned a0 = oam[slot].a0, a1 = oam[slot].a1, w, h;
	int x = (int) (a1 & 0x1FFu), y = (int) (a0 & 0xFFu);

	if (!solid_on || (a0 & 0x100u))
		return 0;                       // affine entries: their own box
	if (x >= 256)
		x -= 512;
	if (y >= 192)
		y -= 256;
	Shape(a0, a1, &w, &h);
	// Measured to the view's bottom: the benches at y 144 are 64 lines
	// tall, and the 16 below line 192 are no more on screen than the
	// 48 under the box -- counted, they kept all three drawn under
	// every line said at the defence's desk (the user, perf9).
	if (y + (int) h > AA_VIEW_H)
		h = (unsigned) (AA_VIEW_H - y);
	return y >= solid_top && y + (int) h <= solid_bottom
	       && x >= solid_left && x + (int) w <= solid_right;
}

// **The script's own sprites at OBJ priority 2 go under the box.**
// The box's layer is BG1 at priority 1 on the DS (presets 2, 0xB and
// 0x22, notes\docs\render.md), so an OBJ at 2 is beneath it, seen
// through the DS's translucent box; the port's box is opaque (DIFFERENCES,
// "The dialogue box is opaque"), so what lies under it is hidden. Drawn
// over it, the floor plan's body marker (opcode 39's ID 2, 64 lines tall
// from y 0x68) stood on the line Gumshoe was saying (the user, perf21).
// Entries 41-48 are the script's (src/aa_vm.c, Op39); the pass is drawn
// before the window (platform/lp_game.c).
#define SCRIPT_SLOT_FIRST 41u
#define SCRIPT_SLOT_LAST  48u

static int ScriptUnderBox(unsigned slot)
{
	return slot >= SCRIPT_SLOT_FIRST && slot <= SCRIPT_SLOT_LAST
	       && ((oam[slot].a2 >> 10) & 3u) == 2u;
}

// `under`: 1 the entries at priority 3 (under BG2 and the box), 2 the
// script's at priority 2 (under the box), 0 the rest (over it).
static void DrawPass(int under, int *box)
{
	unsigned slot, gen = Generation();

	// Lower slots draw over higher ones on the DS (OAM priority within a
	// priority level): back to front here.
	for (slot = OAM_SLOTS; slot-- > 0;) {
		int r;

		if (!oam[slot].live || LP_SpriteIsTheStrips(slot))
			continue;
		if (under == 2) {
			if (!ScriptUnderBox(slot))
				continue;
		} else if (ScriptUnderBox(slot)) {
			continue;
		} else if ((((oam[slot].a2 >> 10) & 3u) == 3u) != (under != 0)) {
			continue;
		}
		if (under && Hidden(slot))
			continue;
		r = Draw(slot, gen);
		if (r > 0 && box) {
			int bx, by, bw, bh;

			if (EntryBox(slot, &bx, &by, &bw, &bh)) {
				if (bx < box[0]) box[0] = bx;
				if (by < box[1]) box[1] = by;
				if (bx + bw > box[2]) box[2] = bx + bw;
				if (by + bh > box[3]) box[3] = by + bh;
			}
		}
		if (r > 0)
			drawn++;
		else if (r < 0) {
			missing++;
			LP_PortTrap(LP_TRAP_OBJECT);
		}
	}
}

// **The pass under the box is held** while it stands still, as the
// objects at priority 2 are (platform/lp_anim.c): the witness stand and
// the benches, drawn once without a touch, marked for both pages and
// guarded. Drawn every frame they were restored and drawn again, and
// their touch landed on the witness behind them every frame, so he was
// never kept either -- Sahwit's sweat drew him, the stand and the
// answers over them whole every frame of a choice (72 ms on LoopyMSE).
// Something landing on them puts back only that much: the ground under
// it has been laid again first, so the drawing again there is exact.
// When the entries change, what they covered comes back before the
// character's pass (LP_SpriteUnderCheck), and the character, finding
// its rectangle dirtied, draws itself again over the ground.
#define UNDER_MAX 16u
typedef struct {
	uint16_t slot, a0, a1, a2;
} UnderSig;
static UnderSig under_sig[UNDER_MAX], under_now[UNDER_MAX];
static unsigned under_n, under_now_n;
static unsigned under_gen, under_now_gen;
static int under_held, under_same, under_now_ok;
static int under_box[4];
static uint32_t under_fb_gen;

static void UnderLetGo(int restore)
{
	const uint8_t *bg = LP_FbBackdropPlain();
	uint8_t *fb = LP_Fb();
	int x = under_box[0], y = under_box[1];
	int w = under_box[2] - x, h = under_box[3] - y, r;

	if (!under_held)
		return;
	under_held = 0;
	LP_FbGuardDrop(LP_GUARD_SPRITES);
	if (!restore || w <= 0 || h <= 0 || under_fb_gen != LP_FbGen())
		return;
	if (!bg) {
		LP_FbTouch(x, y, w, h);
		return;
	}
	for (r = 0; r < h; ++r) {
		unsigned at = (unsigned) (y + r) * LP_FB_W + (unsigned) x;

		LP_CopyWork(fb + at, bg + at, (unsigned) w);
	}
	LP_FbBackdropMark(x, y, w, h);
}

void LP_SpriteUnderCheck(const struct AaDisplay *d)
{
	unsigned slot;

	solid_on = LP_WindowSolid(d, &solid_top, &solid_bottom, &solid_left,
	                          &solid_right);
	memset(under_now, 0, sizeof under_now);
	under_now_n = 0;
	under_now_ok = 1;
	under_now_gen = Generation() + vram_writes;
	for (slot = OAM_SLOTS; slot-- > 0;) {
		UnderSig *s;

		if (!oam[slot].live || ((oam[slot].a2 >> 10) & 3u) != 3u
		    || Hidden(slot) || (oam[slot].a0 & 0x300u) == 0x200u)
			continue;
		if (under_now_n >= UNDER_MAX) {
			under_now_ok = 0;
			break;
		}
		s = &under_now[under_now_n++];
		s->slot = (uint16_t) slot;
		s->a0 = oam[slot].a0;
		s->a1 = oam[slot].a1;
		s->a2 = oam[slot].a2;
	}
	under_same = under_held && under_now_ok && under_now_n == under_n
	             && under_now_gen == under_gen
	             && !memcmp(under_now, under_sig, sizeof under_sig);
	if (under_held && !under_same)
		UnderLetGo(1);
}

void LP_SpriteDrawUnder(const struct AaDisplay *d)
{
	int box[4] = { LP_FB_W, AA_VIEW_H, 0, 0 };
	int gx, gy, gw, gh, dirty;

	drawn = 0;
	solid_on = LP_WindowSolid(d, &solid_top, &solid_bottom, &solid_left,
	                          &solid_right);
	if (under_held && under_same && under_fb_gen == LP_FbGen()) {
		dirty = LP_FbGuardDirty(LP_GUARD_SPRITES, &gx, &gy, &gw, &gh);
		if (dirty == 0)
			return;                 // on the screen as they were
		if (dirty == 1) {
			// Only where something landed.
			clip_x0 = gx;
			clip_y0 = gy;
			clip_x1 = gx + gw;
			clip_y1 = gy + gh;
			sprite_touch = 0;
			DrawPass(1, 0);
			sprite_touch = 1;
			clip_x0 = 0;
			clip_y0 = 0;
			clip_x1 = LP_FB_W;
			clip_y1 = AA_VIEW_H;
			LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_SPRITES, gx, gy, gw, gh);
			LP_FbGuardArm(LP_GUARD_SPRITES, under_box[0], under_box[1],
			              under_box[2] - under_box[0],
			              under_box[3] - under_box[1]);
			return;
		}
	}
	if (!LP_FbBackdropPlain() || !under_now_ok) {
		UnderLetGo(0);
		DrawPass(1, 0);
		return;
	}
	sprite_touch = 0;
	DrawPass(1, box);
	sprite_touch = 1;
	if (box[2] <= box[0] || box[3] <= box[1]) {
		UnderLetGo(0);
		return;
	}
	LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_SPRITES, box[0], box[1],
	                      box[2] - box[0], box[3] - box[1]);
	LP_FbGuardArm(LP_GUARD_SPRITES, box[0], box[1], box[2] - box[0],
	              box[3] - box[1]);
	memcpy(under_box, box, sizeof under_box);
	memcpy(under_sig, under_now, sizeof under_sig);
	under_n = under_now_n;
	under_gen = under_now_gen;
	under_held = 1;
	under_same = 1;
	under_fb_gen = LP_FbGen();
}

void LP_SpriteDraw(void)
{
	DrawPass(0, 0);
}

void LP_SpriteDrawMid(void)
{
	DrawPass(2, 0);
}

// -- the verdict's letters (game state 9, src/aa_state.c) ---------------
//
// Each letter is an affine OBJ: the state hands the port the piece, the
// OAM position and the scale word it interpolates, 0x200 to 0x100 in
// 8.8 over ten frames (AaPort_VerdictLetter, every frame for every
// letter that has started). The reading here is the DS's affine unit's:
// the word is PA = PD, texels per pixel, so 0x200 shows the piece at
// half its size and 0x100 at its own, growing into place; the entry is
// double-size (the box twice the piece, the piece centred in it), so
// the centre is (x + w, y + h). **Which way round the original looks
// is still to be seen on the DS**; the timing is the
// core's either way.
//
// The pieces are the pack's, in the set palette 5 holds (below),
// unpacked once into the record's idle panel buffer (LP_RecordBorrow:
// 11 KB the RAM has not got twice) and drawn in the live palette's
// nearest colours like the sprites above.

#define VERDICT_MAX     9
#define VERDICT_PIECES  9

static struct {
	uint8_t piece;
	int16_t x, y;
	uint16_t scale;
} verdict[VERDICT_MAX];
static unsigned verdict_n;
static uint8_t *verdict_arena;
static unsigned verdict_arena_size;
static uint16_t verdict_at[VERDICT_PIECES];     // each piece's offset in the arena, +1
static uint8_t verdict_map[16];
static unsigned verdict_map_made;
static unsigned verdict_pal;            // the pack's set the letters are in (below)

static void VerdictLetGo(int gone);

// What palette 5 holds for the letters: the word's own set, sent by its
// first frame (0x0202D950: 0x01AB10B4 Guilty, 0x01AB10D4 Not Guilty), or
// the confetti's four from 0x01AB1034 over it (Not Guilty's [5]). The
// pack carries the six sets as they lie, one after the other.
#define VERDICT_PAL_BASE 0x01AB1034u
static int VerdictPaletteTransfer(uint32_t source, unsigned dest, unsigned len)
{
	unsigned set;

	if (dest != 0xA0u || source < VERDICT_PAL_BASE || (source - VERDICT_PAL_BASE) % 0x20u
	    || len == 0 || len % 0x20u)
		return 0;
	set = (source - VERDICT_PAL_BASE) / 0x20u;
	if (set + len / 0x20u > AaPack_VerdictPalettes())
		return 0;
	verdict_pal = set;
	verdict_map_made = 0;
	// And as OBJ palettes 5 up, for the sprites drawn in them (the
	// confetti's pieces in 5 to 8): the pack keeps the sets as the
	// Loopy's words already.
	{
		unsigned p, c, first = dest / 0x20u;

		for (p = 0; p < len / 0x20u && first + p < PALETTES; ++p) {
			const uint16_t *src = AaPack_VerdictPalette(set + p);

			for (c = 0; c < 16u; ++c)
				obj_pal[first + p][c] = src[c];
			obj_pal_have[first + p] = 1;
			map_made[first + p] = 0;
		}
	}
	return 1;
}

// **Each game frame hands the letters over afresh**, as each rewrites its
// OAM entries on the DS; the drawing shows the last. The catch-up runs up
// to four game frames a drawn one, and their letters piled up in the one
// list until it was full: the rest were dropped, so the drawing showed
// the first frame's -- "Guilty" held at its first half-size step, "Not"
// three times over -- and the count changing every frame kept the
// letters from being held (the user, perf11: "Guilty" late and brief).
void LP_VerdictFrame(void)
{
	verdict_n = 0;
}

void AaPort_VerdictClear(void)
{
	unsigned i;

	VerdictLetGo(1);
	verdict_n = 0;
	verdict_arena = LP_RecordBorrow(&verdict_arena_size);
	for (i = 0; i < VERDICT_PIECES; ++i)
		verdict_at[i] = 0;
	verdict_map_made = 0;
}

void AaPort_VerdictLetter(unsigned piece, int x, int y, unsigned scale)
{
	if (verdict_n >= VERDICT_MAX || piece >= VERDICT_PIECES)
		return;
	verdict[verdict_n].piece = (uint8_t) piece;
	verdict[verdict_n].x = (int16_t) x;
	verdict[verdict_n].y = (int16_t) y;
	verdict[verdict_n].scale = (uint16_t) (scale ? scale : 0x100u);
	verdict_n++;
}

static const uint8_t *VerdictPiece(unsigned piece, unsigned *w, unsigned *h)
{
	unsigned used = 0, i, raw;
	int n;

	AaPack_VerdictPieceShape(piece, w, h);
	if (!verdict_arena || *w == 0)
		return 0;
	if (verdict_at[piece])
		return verdict_arena + verdict_at[piece] - 1u;
	for (i = 0; i < VERDICT_PIECES; ++i)
		if (verdict_at[i]) {
			unsigned pw, ph;

			AaPack_VerdictPieceShape(i, &pw, &ph);
			if (verdict_at[i] - 1u + pw * ph / 2u > used)
				used = verdict_at[i] - 1u + pw * ph / 2u;
		}
	raw = *w * *h / 2u;
	if (used + raw > verdict_arena_size)
		return 0;
	n = AaPack_VerdictPiece(piece, verdict_arena + used, verdict_arena_size - used);
	if (n < 0)
		return 0;
	verdict_at[piece] = (uint16_t) (used + 1u);
	return verdict_arena + used;
}

static void VerdictMap(unsigned gen)
{
	const uint16_t *pal = AaPack_VerdictPalette(verdict_pal);
	unsigned c;

	verdict_map[0] = 0;
	for (c = 1; c < 16u; ++c) {
		unsigned rgb = pal[c];
		int r = (int) ((rgb >> 10) & 31u), g = (int) ((rgb >> 5) & 31u), b = (int) (rgb & 31u);
		unsigned best = 1, i;
		int best_d = 0x7FFFFFFF;

		for (i = 1; i < 256u; ++i) {
			unsigned q = LP_FadeBase(i);
			int dr = r - (int) ((q >> 10) & 31u), dg = g - (int) ((q >> 5) & 31u),
			    db = b - (int) (q & 31u);
			int d = dr * dr + dg * dg + db * db;

			if (d < best_d) {
				best_d = d;
				best = i;
				if (d == 0)
					break;
			}
		}
		verdict_map[c] = (uint8_t) best;
	}
	verdict_map_made = gen + 1u;
}

// One letter scaled into the framebuffer: destination (dx, dy) reads
// texel (dx * w / dw, dy * h / dh), stepped in 16.16 fixed point. The
// division and the nibble's shift were a libgcc call each **a pixel**
// (the SH-1 has neither a divider nor a barrel shifter): nine letters of
// about 64 x 64, and the judge's "Not Guilty" ran at a crawl, "Guilty"
// arriving late (the user, perf11). From work RAM; a letter at its rest
// scale steps by exactly one texel.
// The rectangle the letters are confined to: the surface, except while
// held letters are put back where something landed on them.
static int vclip_x0 = 0, vclip_y0 = 0, vclip_x1 = LP_FB_W, vclip_y1 = LP_FB_H;

LP_RAMLEAF static void VerdictBlit(uint8_t *fb, const uint8_t *px, unsigned w,
                                   unsigned dw, unsigned dh, uint32_t step_x,
                                   uint32_t step_y, int x0, int y0,
                                   const uint8_t *map)
{
	unsigned dy, dx;
	uint32_t ay = 0;

	for (dy = 0; dy < dh; ++dy, ay += step_y) {
		int py = y0 + (int) dy;
		const uint8_t *row = px + (ay >> 16) * (w >> 1);
		uint8_t *dst;
		uint32_t ax = 0;

		if (py < vclip_y0 || py >= vclip_y1)
			continue;
		dst = fb + py * LP_FB_W;
		// At rest (a texel a pixel) and wholly inside the clip: a byte
		// two pixels, and no stepping -- every letter but the one
		// arriving is drawn this way. (Byte stores: any column will do.)
		if (step_x == 0x10000u && x0 >= vclip_x0
		    && x0 + (int) dw <= vclip_x1) {
			const uint8_t *s = row, *e = row + (dw >> 1);
			uint8_t *d = dst + x0;

			for (; s < e; ++s, d += 2) {
				unsigned b = *s;

				if (!b)
					continue;
				if (b & 15u)
					d[0] = map[b & 15u];
				if (b >> 4)
					d[1] = map[b >> 4];
			}
			continue;
		}
		for (dx = 0; dx < dw; ++dx, ax += step_x) {
			int pxx = x0 + (int) dx;
			unsigned sx = ax >> 16;
			unsigned b = row[sx >> 1];
			unsigned v = (sx & 1u) ? b >> 4 : b & 15u;

			if (v && pxx >= vclip_x0 && pxx < vclip_x1)
				dst[pxx] = map[v];
		}
	}
}

static int verdict_touch = 1;

static void VerdictDrawOne(unsigned k, unsigned gen, int *box)
{
	unsigned w, h, dw, dh;
	const uint8_t *px = VerdictPiece(verdict[k].piece, &w, &h);
	uint8_t *fb = LP_Fb();
	int cx, cy, x0, y0;

	if (!px)
		return;
	if (verdict_map_made != gen + 1u)
		VerdictMap(gen);
	// The size on the screen: w * 0x100 / scale (PA texels a pixel).
	dw = w * 0x100u / verdict[k].scale;
	dh = h * 0x100u / verdict[k].scale;
	if (dw == 0 || dh == 0)
		return;
	cx = verdict[k].x + (int) w;
	cy = verdict[k].y + (int) h;
	x0 = cx - (int) dw / 2;
	y0 = cy - (int) dh / 2;
	VerdictBlit(fb, px, w, dw, dh, (uint32_t) (w << 16) / dw,
	            (uint32_t) (h << 16) / dh, x0, y0, verdict_map);
	if (verdict_touch)
		LP_FbTouch(x0, y0, (int) dw, (int) dh);
	if (box) {
		if (x0 < box[0]) box[0] = x0;
		if (y0 < box[1]) box[1] = y0;
		if (x0 + (int) dw > box[2]) box[2] = x0 + (int) dw;
		if (y0 + (int) dh > box[3]) box[3] = y0 + (int) dh;
	}
}

// **The letters at rest are held**, as the other layers are: a letter at
// rest is the same pixels every frame, and drawn and declared every frame
// the nine cost a third of a frame and their touches landed on the judge
// under them, who was drawn again every frame too (the user, perf11: his
// blinking slow, "Guilty" late after "Not"). They are drawn once without
// a touch, marked for both pages and guarded, and put back only where
// something under them changed; the one letter zooming in at a time is
// drawn the old way over them. Their marks leave everything under them
// alone.
#define VERDICT_UNDER (LP_GUARDS_BELOW_BOX | (1u << LP_GUARD_CHOICE) \
                       | (1u << LP_GUARD_TAG))

static struct {
	uint8_t piece;
	int16_t x, y;
	uint16_t scale;
} verdict_last[VERDICT_MAX];
static unsigned verdict_last_n, verdict_held_gen;
static int verdict_held, verdict_box[4];
static uint32_t verdict_held_fb;

// `gone`: the word has gone for good (the clear, or a frame with no
// letters), not merely the held set re-made because a letter landed.
static void VerdictLetGo(int gone)
{
	if (!verdict_held)
		return;
	verdict_held = 0;
	LP_FbGuardDrop(LP_GUARD_VERDICT);
	// Gone for good, put back now, not by the next clear: the core
	// clears the word in its logic, after this frame's clear, and the
	// judge under it redraws himself at once -- so "Not Guilty" went
	// from the middle first, the two ends standing a frame longer (the
	// user, perf20). **Only then**: put back as each letter landed, the
	// bare background (the judge's red chair) stood in for the judge
	// under the word for that frame -- a red flash a letter (the user,
	// perf21-23, "Guilty"; m12/gf_40, _45, _50, _55). For a re-made set
	// the touch is enough: the letters are drawn again in this frame.
	if (gone)
		LP_FbRestoreRect(verdict_box[0], verdict_box[1], verdict_box[2] - verdict_box[0],
		                 verdict_box[3] - verdict_box[1]);
	else
		LP_FbTouch(verdict_box[0], verdict_box[1], verdict_box[2] - verdict_box[0],
		           verdict_box[3] - verdict_box[1]);
}

void LP_VerdictDraw(void)
{
	unsigned k, gen = Generation();
	unsigned rest[VERDICT_MAX], moving[VERDICT_MAX], nr = 0, nm = 0;
	int box[4] = { LP_FB_W, LP_FB_H, 0, 0 };
	int gx, gy, gw, gh, same;

	if (verdict_n == 0) {
		VerdictLetGo(1);
		verdict_last_n = 0;
		return;
	}
	// The letters at rest are the held layer; the one arriving is drawn
	// the old way over them, and its touches -- put back by the next
	// clear -- are what makes the held ones draw themselves again there.
	for (k = 0; k < verdict_n; ++k) {
		if (verdict[k].scale == 0x100u)
			rest[nr++] = k;
		else
			moving[nm++] = k;
	}
	same = nr == verdict_last_n;
	for (k = 0; same && k < nr; ++k)
		same = verdict_last[k].piece == verdict[rest[k]].piece
		       && verdict_last[k].x == verdict[rest[k]].x
		       && verdict_last[k].y == verdict[rest[k]].y;
	if (verdict_held && same && verdict_held_gen == gen
	    && verdict_held_fb == LP_FbGen()) {
		int dirty = LP_FbGuardDirty(LP_GUARD_VERDICT, &gx, &gy, &gw, &gh);

		if (dirty == 1) {
			vclip_x0 = gx;
			vclip_y0 = gy;
			vclip_x1 = gx + gw;
			vclip_y1 = gy + gh;
			verdict_touch = 0;
			for (k = 0; k < nr; ++k)
				VerdictDrawOne(rest[k], gen, 0);
			verdict_touch = 1;
			vclip_x0 = 0;
			vclip_y0 = 0;
			vclip_x1 = LP_FB_W;
			vclip_y1 = LP_FB_H;
			LP_FbBackdropMarkSkip(VERDICT_UNDER, gx, gy, gw, gh);
			LP_FbGuardArm(LP_GUARD_VERDICT, verdict_box[0], verdict_box[1],
			              verdict_box[2] - verdict_box[0],
			              verdict_box[3] - verdict_box[1]);
		}
	} else {
		VerdictLetGo(0);
		if (nr && LP_FbBackdropPlain()) {
			verdict_touch = 0;
			for (k = 0; k < nr; ++k)
				VerdictDrawOne(rest[k], gen, box);
			verdict_touch = 1;
			if (box[2] > box[0] && box[3] > box[1]) {
				LP_FbBackdropMarkSkip(VERDICT_UNDER, box[0], box[1],
				                      box[2] - box[0], box[3] - box[1]);
				LP_FbGuardArm(LP_GUARD_VERDICT, box[0], box[1],
				              box[2] - box[0], box[3] - box[1]);
				memcpy(verdict_box, box, sizeof verdict_box);
				verdict_held = 1;
				verdict_held_gen = gen;
				verdict_held_fb = LP_FbGen();
			}
		} else {
			for (k = 0; k < nr; ++k)
				VerdictDrawOne(rest[k], gen, 0);
		}
		for (k = 0; k < nr; ++k) {
			verdict_last[k].piece = verdict[rest[k]].piece;
			verdict_last[k].x = verdict[rest[k]].x;
			verdict_last[k].y = verdict[rest[k]].y;
			verdict_last[k].scale = verdict[rest[k]].scale;
		}
		verdict_last_n = nr;
	}
	for (k = 0; k < nm; ++k)
		VerdictDrawOne(moving[k], gen, 0);
	verdict_n = 0;                  // the state hands them over again next frame
}
