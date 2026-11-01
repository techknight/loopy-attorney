// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Characters and objects on the Loopy: the pair cache, and the draw.
//
// `docs\render.md` settled that a character **cannot be an OBJ sprite on
// this hardware** -- over all 8,638 animation frames in the game, 5,093
// (59%) put more than the Loopy's 128 sprite pixels on a scanline, the
// worst 312 -- so a character composites into BM0 exactly as the
// background does.
//
// The core does the animation and hands over a layout
// (`src/aa_anim.h`: "Drawing a frame's layout is the host's"); this file
// is that host. A layout is a piece count and then 4-byte pieces, each a
// signed (x, y) from the object's position and an attribute word giving
// the DS sprite shape, a palette and the first tile
// (`notes\docs\anim.md`). The pieces come out of the pair's **graphics**
// blob, 4bpp 8x8 tiles, sometimes run-length packed.
//
// ## Byte order
//
// The **animation** blob is big-endian in the cartridge, because the core
// reads it through a struct pointer; so the layout words this file reads
// are big-endian too. The **graphics** blob is byte-identical to the DS's
// and is read here byte-wise (`Le16`, `Le32`), which is why it did not
// have to be swapped. `tools/aa_pack_gen.py` has both halves of that.
//
// ## The one palette, and how it was divided
//
// The Loopy has **one 256-entry palette** for the bitmap, the tile layers
// and the sprites together. Measured (`notes\docs\render.md`): the text
// and the window want 16 between them, a background wants 224 as the DS
// stores it, and a character's animation wants 16 in 436 of the 449 slots
// cases 1-4 use -- 13 want 32 and exactly one wants more.
//
// 16 + 224 + 16 is 256 with nothing left over, so **decision D11** gave
// the background 192 instead of 224 and bought three banks with the
// difference (DIFFERENCES.md, "Backgrounds have 176 colours"; the
// pack came out 42 KB *smaller* as well).
//
// **And then four, for decision D15** (2026-09-22): a choice puts four
// things on screen that each want sixteen colours -- the character, the
// answers plain, the answers **gold**, which is how the original marks
// the one the selection is on, and the "Select your answer" bar, whose
// art resolves to eleven colours of its own. The background pays again,
// 192 to 176, and the pack came out another 20 KB smaller.
// A fifth object still goes without, and is counted rather than drawn in
// somebody else's colours.
//

#include <stdint.h>
#include <string.h>

#include "aa_anim.h"
#include "aa_pack.h"
#include "aa_vm.h"

#include "lp_anim.h"
#include "lp_fade.h"
#include "lp_platform.h"
#include "lp_port.h"
#include "lp_scene.h"
#include "lp_video.h"
#include "lp_window.h"

// The palette banks the characters and objects have; the split and the
// reasoning are in lp_anim.h, beside the numbers, because the fade needs
// them too.
#define PAL_BANK_FIRST  LP_PAL_BANK_FIRST
#define PAL_BANK_SIZE   LP_PAL_BANK_SIZE
#define PAL_BANKS       LP_PAL_BANKS

// The pair cache. A bump allocator over one arena, **compacted when it
// is full**: the pairs no live object uses are dropped, the rest moved
// down and their objects' pointers into them rebased (Evict). A trial
// is one scene with a dozen characters through it, and without that the
// ninth pair went unloaded and the benches stood empty from a quarter
// of an hour in (2026-09-24, m5-auto-g).
// The largest pair in the pack is 28,708 + 9,364 bytes
// (tools/aa_pack_gen.py prints both), so this holds two of the big ones.
//
// **64 KB is what there is**, not what a scene wants: SCENE=message is at
// 94% of the Loopy's 504 KB with it, and 272,462 of that is the script's
// two section buffers. Growing this means shrinking those first.
#define ARENA_BYTES     (64u * 1024u)
#define PAIRS_CACHED    8u

static uint8_t arena[ARENA_BYTES] __attribute__((aligned(4)));
static struct {
	uint16_t pair;
	uint32_t gfx;                   // offsets into the arena
	uint32_t anim;
} cached[PAIRS_CACHED];
static unsigned cached_n, arena_used;

// A piece's tiles when they are run-length packed: the largest DS sprite
// is 64x64, which is 2,048 bytes at 4bpp.
static uint8_t tilebuf[2048] __attribute__((aligned(4)));

static unsigned pieces_drawn, palette_clashes, hidden_pieces;
#define NO_UNBANKED 0xFFFFFFFFu
static uint32_t unbanked = NO_UNBANKED;
// **How many objects the draw considered and how many it drew**, this
// frame. The difference is the ones that went without a palette bank.
// Counts rather than a lamp, because "the panel is not on screen" has
// two very different causes -- it never reached the list, or it reached
// it and lost the bank -- and a lamp cannot tell them apart. The court
// record's panel is what wanted this (notes\docs\frame.md).
static unsigned list_count, drawn_count;
static int last_error;

// The rectangle the dialogue box covers solidly this frame, if any: a
// piece wholly inside it cannot show, and skipping one saves its
// run-length unpacking as well as its blit.
static int solid_on, solid_top, solid_bottom, solid_left, solid_right;

// **The detention centre's counter is in front of the visitor.** For
// picture 0x1E alone, sub_0201D3D4 (0x0201D414) calls sub_0201EAEC with
// !(scene +0x15 bit 0), which puts the picture's own tile rows 19-23 --
// screen lines 152-191, the window's lip and the grey counter, with no
// transparent pixel in them -- on BG0 at priority 2, over the characters
// at OBJ priority 3 and under the box. Opcode 4D's second argument turns
// it off for the scenes where the one on Phoenix's side of the glass is
// shown. The port draws nothing extra: the back pass simply stops at the
// band's top, which leaves the picture's own pixels there -- the same
// image, since the band is opaque. Maya was drawn over the counter (the
// user, perf11).
static int band_y = LP_FB_H;

void LP_AnimBand(int y)
{
	band_y = y > 0 && y < LP_FB_H ? y : LP_FB_H;
}

// This frame's band as one number, 0 when there is none.
static int SolidKey(void)
{
	if (!solid_on)
		return 0;
	return 1 | (solid_top + 512) << 1 | (solid_bottom + 512) << 11
	       | (solid_left + 512) << 21;
}

// -- the save-under, which is what stops the blit happening every frame --
//
// The framebuffer keeps what is written into it; what takes a drawing
// away again is LP_FbClear(), and it restores exactly the spans that
// declared themselves with LP_FbTouch(). A touch is also what marks a
// band for the blit into VRAM, so a writer cannot simply stop declaring
// itself -- except through LP_FbBackdropMark(), which marks the bands for
// both pages and arms no restore at all. That is the whole trick: draw
// the character, mark it, and it stays on the screen until something
// takes it away.
//
// What takes it away is the backdrop image -- the background picture
// itself, which is what LP_FbClear() restores from and therefore, by
// definition, what is under the character. So nothing has to be kept:
// undrawing is copying that rectangle back out of the backdrop.
//
// **A buffer was written first and thrown away**, 24 KB of it, holding
// the framebuffer as it was before the draw. It carried anything that had
// been left on the screen before -- including, on the first frames, black
// -- and then fed its own black back in: `screenshots\m4-under_2.png` is
// the judge in a black box the size of his own bounding rectangle. The
// backdrop cannot do that, because it is the picture and nothing else.
//
// A frame that does not change now costs **nothing** -- no unpacking, no
// blit, no restore -- which is the difference between 24 ms and 8
// (docs\render.md).
static int under_x, under_y, under_w, under_h;
static int under_valid;
// What was drawn there, so an unchanged frame can be left alone.
static const uint8_t *drawn_layout;
static int drawn_x, drawn_y, drawn_mirror, drawn_clip, drawn_wide;
// The box's band the drawing skipped pieces behind (SolidKey): a piece
// wholly behind the box is not drawn, so a character kept while the box
// was up has nothing under it -- and when the lowest piece drawn ends
// above the box, its rectangle and clip do not change as the box goes,
// so it was kept without its lower body (the user, perf11: Larry and
// Gumshoe as each box went; Mia and Maya, whose pieces straddle the
// box's edge, never).
static int drawn_solid;
static unsigned drawn_bank;
static uint8_t drawn_map[8];
// The drawn layout's entries, copied: the layout itself lives in the
// pairs' arena, which a load can write over while the character is kept.
#define DRAWN_PIECES 96u
static uint8_t drawn_copy[4u + 4u * DRAWN_PIECES];
static int drawn_copied;

static void DrawnCopy(const uint8_t *layout)
{
	unsigned n = layout ? ((unsigned) layout[0] << 8 | layout[1]) : 0u;

	drawn_copied = layout && n <= DRAWN_PIECES;
	if (drawn_copied)
		memcpy(drawn_copy, layout, 4u + 4u * n);
}
static unsigned kept_frames, saved_frames, too_big, partial_frames;

unsigned LP_AnimKept(void) { return kept_frames; }
unsigned LP_AnimPartial(void) { return partial_frames; }
unsigned LP_AnimSaved(void) { return saved_frames; }
unsigned LP_AnimTooBig(void) { return too_big; }

// The guard that says whether anything has drawn over the kept character
// (lp_video.h, LP_FbGuardArm), and the surface's generation when it was
// armed.
#define UNDER_GUARD LP_GUARD_UNDER
static uint32_t under_gen;

static void UnderForget(void)
{
	// The kept character's pixels are declared as they are let go, so
	// the next clear takes them away: dropped mid-frame (a choice
	// reserving the banks after the character was drawn) they stayed,
	// held by nothing.
	if (under_valid)
		LP_FbTouch(under_x, under_y, under_w, under_h);
	under_valid = 0;
	drawn_layout = 0;
	LP_FbGuardDrop(UNDER_GUARD);
	LP_FbHold(0, 0, 0, 0);
}

// Put the picture back where the character stood, and tell the blit.
static void UnderRestore(void)
{
	// The backdrop the clear restores from, and only when it lies pixel
	// for pixel under the framebuffer: the scene's buffer is still there
	// under a black screen, and a wide picture's rows are 512 apart.
	const uint8_t *bg = LP_FbBackdropPlain();
	uint8_t *fb = LP_Fb();
	int r;

	if (!under_valid)
		return;
	under_valid = 0;
	if (!bg)
		return;
	for (r = 0; r < under_h; ++r) {
		unsigned at = (unsigned) (under_y + r) * LP_FB_W
		              + (unsigned) under_x;

		LP_CopyWork(fb + at, bg + at, (unsigned) under_w);
	}
	LP_FbBackdropMark(under_x, under_y, under_w, under_h);
}

// Remember where the character is about to be drawn, so it can be
// undrawn. Only worth it once there is a picture to undraw it against.
static int UnderMark(int x, int y, int w, int h)
{
	if (!LP_FbBackdropPlain())
		return 0;
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > LP_FB_W) w = LP_FB_W - x;
	if (y + h > LP_FB_H) h = LP_FB_H - y;
	if (w <= 0 || h <= 0)
		return 0;
	under_x = x;
	under_y = y;
	under_w = w;
	under_h = h;
	under_valid = 1;
	saved_frames++;
	return 1;
}

// A scene change moves every pixel, so nothing under the character is
// what it was. lp_scene.c calls this when a background arrives.
static void MidLetGo(int restore);
static void MidCheck(AaObject **list, unsigned n, const unsigned *mine,
                     uint8_t (*map)[8]);

void LP_AnimBackdropChanged(void)
{
	UnderForget();
	MidLetGo(0);                    // the whole surface is put back anyway
}

// Whether LP_AnimDraw has run this game step (LP_AnimFrameBegin clears
// it): a bank taken before the draw can still be undone by it.
static int drawn_this_step = 1;

void LP_AnimFrameBegin(void)
{
	drawn_this_step = 0;
}

// A bank came or went (the choice, the cursor, the icon, layer 2's
// picture): what is on screen was drawn under the old arrangement, and
// no whole-surface restore follows, so the held layers are put back.
//
// **Before this step's draw** (the Move screen's sync, the pop-up's
// banks) the kept character is let go but its rectangle is kept, so the
// draw's own UnderRestore puts the picture back under it this frame --
// redrawn in its bank or not drawn at all. Let go entirely, the restore
// waited for the next clear, and the frame went out with the character's
// old pixels read through a bank that now held another screen's colours
// (the route's rc1\c4_1547: Gumshoe in the Move labels' palette for the
// frame the Move screen opened). After the draw only the next clear can.
static void BanksChanged(void)
{
	if (!drawn_this_step && under_valid) {
		LP_FbTouch(under_x, under_y, under_w, under_h);
		drawn_layout = 0;
		LP_FbGuardDrop(UNDER_GUARD);
		LP_FbHold(0, 0, 0, 0);
	} else {
		UnderForget();
	}
	MidLetGo(1);
}

// **What a frame costs, measured on LoopyMSE** (the strip's ruler in
// SCENE=message): 24 ms, of which the blit below is 16 -- taking it out
// altogether leaves 8. So this loop is two thirds of the port's frame.
//
// A **dead end, so it is not tried again**: expanding a source byte
// through a 256-entry table into one halfword store per two pixels,
// instead of two byte stores, came out *slower* -- 28 ms against 24. The
// table load and the two nibble tests cost more than the store saves, and
// the odd-x and mirrored cases still need the byte path anyway.
//
// What is left is not a faster loop but a loop run less often: the port
// redraws every object every frame because LP_FbClear() puts the backdrop
// back under it. Changing that needs either RAM for
// a pristine copy of the background or a way to mark rows for the VRAM
// blit without arming a restore.

unsigned LP_AnimPairsLoaded(void) { return cached_n; }
unsigned LP_AnimArenaUsed(void) { return arena_used; }
unsigned LP_AnimArenaSize(void) { return ARENA_BYTES; }
unsigned LP_AnimPiecesDrawn(void) { return pieces_drawn; }
unsigned LP_AnimPiecesHidden(void) { return hidden_pieces; }
unsigned LP_AnimListCount(void) { return list_count; }
unsigned LP_AnimDrawnCount(void) { return drawn_count; }

// The **last banks** kept back for a screen of its own (D13 and D15,
// lp_choice.c). An object that then gets none is counted as a clash
// exactly as one that loses out to other objects is: the port does not
// draw anything in the wrong sixteen colours.
//
// A count rather than a flag, because a choice needs **two** -- the
// answers' plain palette and the gold one the original marks the chosen
// answer with, both on screen together (D15).
static unsigned reserved;

void LP_AnimReserveBanks(unsigned banks)
{
	if (banks > PAL_BANKS)
		banks = PAL_BANKS;
	if (banks == reserved)
		return;
	reserved = banks;
	// The save-under holds a rectangle of a frame drawn under the old
	// arrangement; with a bank gone or back, what is on screen is not
	// what it recorded.
	BanksChanged();
}

// **The layer-2 picture's bank is the bottom one.** The gavel's burst and
// opcode 46's overlays are sixteen colours of their own, drawn over the
// scene while the objects are still up (the gavel's hammer and block are
// objects). They used to sit at a fixed 48..63, the last bank when there
// were three; with four (D15) that is the third, which an object could be
// handed too. The top banks belong to the screens that reserve them and
// write their colours once, when they open (the choice, the cursor, the
// icon), so the picture takes the bottom one and the objects -- which
// write theirs every frame they are drawn -- move up past it.
static int layer2_bank;

void LP_AnimLayer2Bank(int on)
{
	on = on != 0;
	if (on == layer2_bank)
		return;
	layer2_bank = on;
	BanksChanged();
}

unsigned LP_AnimLayer2Base(void) { return PAL_BANK_FIRST; }

// Where the first reserved bank starts. They are the **top** of the pool,
// so reserving two gives the caller this base and this base plus 16.
unsigned LP_AnimReservedBase(void)
{
	unsigned n = reserved ? reserved : 1u;

	return PAL_BANK_FIRST + (PAL_BANKS - n) * PAL_BANK_SIZE;
}
unsigned LP_AnimPaletteClashes(void) { return palette_clashes; }
// The last object this frame's draw left out for want of a bank, as
// id | pair << 8, or NO_UNBANKED: for a whole-game census of the scenes
// where a figure is missing (platform/lp_route.c prints each once).
uint32_t LP_AnimUnbanked(void) { return unbanked; }
int LP_AnimLastError(void) { return last_error; }

void LP_AnimReset(void)
{
	cached_n = 0;
	arena_used = 0;
}

// The graphics blob keeps the DS's byte order (above).
static unsigned Le16(const uint8_t *p)
{
	return (unsigned) p[0] | ((unsigned) p[1] << 8);
}

static uint32_t Le32(const uint8_t *p)
{
	return (uint32_t) p[0] | ((uint32_t) p[1] << 8) |
	       ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
}

// The animation blob is big-endian, so a layout's words are read straight.
static unsigned Be16(const uint8_t *p)
{
	return ((unsigned) p[0] << 8) | (unsigned) p[1];
}

static int Find(unsigned pair)
{
	unsigned i;

	for (i = 0; i < cached_n; ++i)
		if (cached[i].pair == pair)
			return (int) i;
	return -1;
}

// The globals the last draw saw: the objects whose blobs are in use.
static AaGlobals *anim_g;
static unsigned evictions;
unsigned LP_AnimEvictions(void) { return evictions; }

static int PairInUse(unsigned pair)
{
	unsigned i;

	if (!anim_g)
		return 0;
	for (i = 0; i < AA_OBJECTS; ++i) {
		const AaObject *o = &anim_g->objects[i];

		if ((o->flags & AA_OF_LIVE) && o->anim && o->pair == pair)
			return 1;
	}
	return 0;
}

// Keep the pairs live objects use, packed at the arena's start, and
// point the objects at where their blobs went.
static void Evict(void)
{
	unsigned i, used = 0, kept = 0;

	evictions++;
	for (i = 0; i < cached_n; ++i) {
		unsigned gfx_len = cached[i].anim - cached[i].gfx;
		unsigned anim_len = (i + 1 < cached_n ? cached[i + 1].gfx : arena_used) - cached[i].anim;
		unsigned new_gfx, new_anim;
		long delta;
		unsigned k;

		if (!PairInUse(cached[i].pair))
			continue;
		new_gfx = used;
		new_anim = used + gfx_len;
		if (new_gfx != cached[i].gfx) {
			memmove(arena + new_gfx, arena + cached[i].gfx, gfx_len + anim_len);
		}
		delta = (long) new_anim - (long) cached[i].anim;
		if (delta != 0 && anim_g) {
			for (k = 0; k < AA_OBJECTS; ++k) {
				AaObject *o = &anim_g->objects[k];

				if (!((o->flags & AA_OF_LIVE) && o->anim && o->pair == cached[i].pair))
					continue;
				o->anim += delta;
				if (o->record)
					o->record = (const AaFrameRecord *) (const void *)
					            ((const uint8_t *) (const void *) o->record + delta);
				if (o->layout)
					o->layout += delta;
			}
		}
		cached[kept].pair = cached[i].pair;
		cached[kept].gfx = new_gfx;
		cached[kept].anim = new_anim;
		kept++;
		used = new_anim + anim_len;
	}
	cached_n = kept;
	arena_used = used;
}

// Unpack a pair into the arena. -1 when the pack has not got it, or the
// arena has no room -- both of which are traps rather than failures: the
// core takes a null blob and leaves the object unloaded.
static int Load(unsigned pair)
{
	AaPackPairInfo info;
	unsigned gfx_at, anim_at;
	int n;

	if (!AaPack_PairInfo(pair, &info))
		return -1;
	if (cached_n >= PAIRS_CACHED || arena_used + info.gfx + info.anim > ARENA_BYTES)
		Evict();
	if (cached_n >= PAIRS_CACHED)
		return -1;
	gfx_at = arena_used;
	anim_at = gfx_at + info.gfx;
	if (anim_at + info.anim > ARENA_BYTES)
		return -1;

	n = AaPack_PairGfx(pair, arena + gfx_at, info.gfx);
	if (n < 0) {
		last_error = n;
		return -1;
	}
	n = AaPack_PairAnim(pair, arena + anim_at, info.anim);
	if (n < 0) {
		last_error = n;
		return -1;
	}
	cached[cached_n].pair = (uint16_t) pair;
	cached[cached_n].gfx = gfx_at;
	cached[cached_n].anim = anim_at;
	arena_used = anim_at + info.anim;
	return (int) cached_n++;
}

// **The arena lent to a sticker print** (platform/lp_print.c), which
// needs 61,696 bytes of work RAM for the BIOS to read and finds them
// nowhere else. The objects keep pointers into the pairs, so the lender
// gives it back through LP_AnimArenaRefill, which unpacks every cached
// pair again at its own offset: the same bytes where they were.
uint8_t *LP_AnimArenaLend(unsigned *bytes)
{
	*bytes = ARENA_BYTES;
	return arena;
}

int LP_AnimArenaRefill(void)
{
	unsigned i;
	int ok = 1;

	for (i = 0; i < cached_n; ++i) {
		AaPackPairInfo info;
		unsigned pair = cached[i].pair;

		if (!AaPack_PairInfo(pair, &info)
		    || AaPack_PairGfx(pair, arena + cached[i].gfx, info.gfx) < 0
		    || AaPack_PairAnim(pair, arena + cached[i].anim, info.anim) < 0)
			ok = 0;
	}
	if (!ok)
		LP_PortTrap(LP_TRAP_PAIR);
	return ok;
}

const uint8_t *AaPort_PairAnimations(unsigned pair)
{
	int at = Find(pair);

	if (at < 0)
		at = Load(pair);
	if (at < 0) {
		LP_PortTrap(LP_TRAP_PAIR);
		return 0;
	}
	return arena + cached[at].anim;
}

static const uint8_t *PairGfx(unsigned pair)
{
	int at = Find(pair);

	return at < 0 ? 0 : arena + cached[at].gfx;
}

// -- the draw ---------------------------------------------------------------

// A graphics section: u32 palette count (bit 31 = the tiles are packed),
// that many 32-byte palettes, then the tile base (notes\docs\anim.md).
#define SECTION_PACKED  0x80000000u

// One piece's tiles, unpacking the run-length form into tilebuf if that is
// what they are. `nbytes` comes from the shape table. What comes back is
// always at an even address, which CellFast reads by halfwords: plain
// tiles at an odd one (a section's place in the arena is any byte) are
// copied into tilebuf first.
LP_RAMLEAF static const uint8_t *PieceTiles(const uint8_t *base, int packed,
                                            unsigned tile, unsigned nbytes)
{
	const uint8_t *at;
	unsigned done = 0;

	if (!packed) {
		at = base + tile * 0x20u;
		if (!((uintptr_t) at & 1u))
			return at;
		if (nbytes > sizeof tilebuf)
			return 0;
		LP_CopyEq(tilebuf, at, nbytes);
		return tilebuf;
	}
	// Packed tiles are always numbered in nine bits, whatever the
	// frame's wide-field flag says (sub_02020D24 masks with 0x1FF on
	// this path; getting it wrong broke exactly two pairs).
	tile &= 0x1FFu;
	if (nbytes > sizeof tilebuf)
		return 0;
	at = base + Le32(base + tile * 4);
	if (!((uintptr_t) at & 1u)) {
		// The same, a halfword at a time: a run's word and every
		// literal's go as one access each, not two (tools/lp_cost.py:
		// each access here changes work RAM's row, the stream's and
		// tilebuf's being apart). A halfword copied is two bytes in
		// their order, whatever the CPU's.
		const uint16_t *in = (const uint16_t *) (const void *) at;
		uint16_t *out = (uint16_t *) (void *) tilebuf;
		unsigned left = nbytes / 2u;

		while (left) {
			unsigned word = in[0];

			word = ((word >> 8) | (word << 8)) & 0xFFFFu;    // Le16
			if (word & 0x8000u) {
				unsigned n = word & 0x7FFFu;
				uint16_t v = in[1];

				for (; n && left; --n, --left)
					*out++ = v;
				in += 2;
			} else {
				unsigned n = word;

				++in;
				for (; n && left; --n, --left)
					*out++ = *in++;
			}
		}
		return tilebuf;
	}
	while (done < nbytes) {
		unsigned word = Le16(at);

		if (word & 0x8000u) {
			unsigned n = word & 0x7FFFu;

			while (n-- && done + 2 <= nbytes) {
				tilebuf[done] = at[2];
				tilebuf[done + 1] = at[3];
				done += 2;
			}
			at += 4;
		} else {
			unsigned n = word;

			at += 2;
			while (n-- && done + 2 <= nbytes) {
				tilebuf[done] = at[0];
				tilebuf[done + 1] = at[1];
				done += 2;
				at += 2;
			}
		}
	}
	return tilebuf;
}

// One 8x8 cell wholly inside the framebuffer: eight rows of four bytes,
// two pixels a byte, unrolled, with no clipping and nothing in it but the
// nibble and the store. The port's hottest loop, so from on-chip RAM (it
// ran from the cartridge until 2026-09-26, with PieceTiles and Blit, and
// from work RAM until 2026-10-26). A row is
// read as two halfwords (`src` even: PieceTiles), not four bytes: each
// read changes work RAM's row away from the framebuffer's and back
// (tools/lp_cost.py), and a row wholly transparent is passed over.
#define CELL_PAIR(v, i, j) do {                                           \
		if ((v) & 15u) dst[i] = (uint8_t) (base + ((v) & 15u));   \
		if ((v) >> 4)  dst[j] = (uint8_t) (base + ((v) >> 4));    \
	} while (0)

LP_ONCHIP static void CellFast(const uint8_t *src, uint8_t *dst, unsigned base)
{
	const uint16_t *s = (const uint16_t *) (const void *) src;
	unsigned row;

	for (row = 0; row < 8; ++row, s += 2, dst += LP_FB_W) {
		unsigned a = s[0], b = s[1], v;

		if (!(a | b))
			continue;
		// Big-endian: a halfword's high byte is the first.
		v = a >> 8;    CELL_PAIR(v, 0, 1);
		v = a & 0xFFu; CELL_PAIR(v, 2, 3);
		v = b >> 8;    CELL_PAIR(v, 4, 5);
		v = b & 0xFFu; CELL_PAIR(v, 6, 7);
	}
}

// The same cell mirrored, wholly inside: `dst` is the cell's left edge on
// the screen, and source column j lands at 7 - j. Every witness who faces
// the other way is drawn through this. Read as CellFast reads.
LP_RAMLEAF static void CellFastMirror(const uint8_t *src, uint8_t *dst,
                                      unsigned base)
{
	const uint16_t *s = (const uint16_t *) (const void *) src;
	unsigned row;

	for (row = 0; row < 8; ++row, s += 2, dst += LP_FB_W) {
		unsigned a = s[0], b = s[1], v;

		if (!(a | b))
			continue;
		v = a >> 8;    CELL_PAIR(v, 7, 6);
		v = a & 0xFFu; CELL_PAIR(v, 5, 4);
		v = b >> 8;    CELL_PAIR(v, 3, 2);
		v = b & 0xFFu; CELL_PAIR(v, 1, 0);
	}
}

// The rectangle a draw is confined to: the framebuffer, except while
// PartialRedraw puts back one part of a kept character.
static int clip_x0 = 0, clip_y0 = 0, clip_x1 = LP_FB_W, clip_y1 = LP_FB_H;

// The same cell when it straddles an edge: every pixel checked. Rare,
// so it may be slow.
static void CellSlow(const uint8_t *src, int x0, int y0, unsigned base,
                     int mirror, int flip_about)
{
	uint8_t *fb = LP_Fb();
	unsigned row, b, k;

	for (row = 0; row < 8; ++row) {
		int y = y0 + (int) row;

		if (y < clip_y0 || y >= clip_y1)
			continue;
		for (b = 0; b < 4; ++b) {
			unsigned v = src[row * 4 + b];

			for (k = 0; k < 2; ++k) {
				unsigned c = k ? (v >> 4) : (v & 15u);
				int x = x0 + (int) (b * 2u + k);

				if (!c)
					continue;
				if (mirror)
					x = flip_about - x;
				if (x < clip_x0 || x >= clip_x1)
					continue;
				fb[y * LP_FB_W + x] = (uint8_t) (base + c);
			}
		}
	}
}

// Whether a blit declares itself to the clear. It does when the port is
// redrawing every frame; it does not when the save-under is carrying the
// character, because then the whole rectangle is marked once and must NOT
// be restored.
static int blit_touch = 1;

// 4bpp 8x8 cells, row-major over the sprite, into the framebuffer. Colour
// 0 is transparent, as it is on the DS's sprites.
LP_RAMLEAF static void PieceBlit(const uint8_t *tiles, unsigned w, unsigned h,
                            int x0, int y0, unsigned base, int mirror)
{
	uint8_t *fb = LP_Fb();
	unsigned across = w >> 3;
	unsigned cy, cx;

	for (cy = 0; cy < (h >> 3); ++cy) {
		int y = y0 + (int) cy * 8;
		int yin = y >= clip_y0 && y + 8 <= clip_y1;

		for (cx = 0; cx < across; ++cx) {
			const uint8_t *cell = tiles + (cy * across + cx) * 32u;
			int x = x0 + (int) cx * 8;
			// Mirrored about the piece's middle, the cell's left
			// edge on the screen is 2 * x0 + w - 1 - (x + 7).
			int mx = x0 + (int) w - 8 - (int) cx * 8;

			if (!mirror && yin && x >= clip_x0 && x + 8 <= clip_x1)
				CellFast(cell, fb + y * LP_FB_W + x, base);
			else if (mirror && yin && mx >= clip_x0 && mx + 8 <= clip_x1)
				CellFastMirror(cell, fb + y * LP_FB_W + mx, base);
			else
				CellSlow(cell, x, y, base, mirror,
				         2 * x0 + (int) w - 1);
		}
	}
	if (blit_touch)
		LP_FbTouch(x0, y0, (int) w, (int) h);
}

// **Banks above the picture** (D25, the user 2026-09-26): the entries a
// picture leaves free at the top of the palette, while nothing else has
// them -- not under the court record or the pop-up, whose screens lay
// their palettes in the background's range (lp_game.c says when). The
// courtroom's overview (picture 6, baked at 144 colours for this) has
// seven figures in six palettes; the objects' four banks showed four.
// Bank numbers past the pool's are these, in order.
#define EXTRA_BANKS 2u
static unsigned extra_allowed;
static unsigned extra_first;            // this frame's first extra entry; 0 none

void LP_AnimExtraBanks(unsigned n)
{
	extra_allowed = n < EXTRA_BANKS ? n : EXTRA_BANKS;
}

// How many extra banks there are this frame, and where they start.
static unsigned ExtraBanks(void)
{
	unsigned first = (LP_ScenePaletteEnd() + PAL_BANK_SIZE - 1u) & ~(PAL_BANK_SIZE - 1u);
	unsigned n;

	extra_first = 0;
	if (!extra_allowed || first < PAL_BANK_FIRST + PAL_BANKS * PAL_BANK_SIZE
	    || first >= 256u)
		return 0;
	n = (256u - first) / PAL_BANK_SIZE;
	if (n > extra_allowed)
		n = extra_allowed;
	extra_first = first;
	return n;
}

// A bank's first palette entry: the pool's (reserved banks are its top,
// so a number at or past the unreserved count is an extra one).
static unsigned BankBase(unsigned bank)
{
	unsigned pool = PAL_BANKS - reserved;

	if (bank >= pool && extra_first)
		return extra_first + (bank - pool) * PAL_BANK_SIZE;
	return PAL_BANK_FIRST + bank * PAL_BANK_SIZE;
}

// A 16-colour palette into one of the banks, converted to the Loopy's
// colour order (the DS packs b<<10|g<<5|r, the Loopy r<<10|g<<5|b).
static void Palette(unsigned bank, const uint8_t *pal)
{
	unsigned base = BankBase(bank);
	unsigned i;

	for (i = 0; i < PAL_BANK_SIZE; ++i) {
		unsigned w = Le16(pal + 2 * i);

		// Through the fade, not straight at the palette: a character
		// arriving during a fade, or while the banner rises, has to be
		// lit like the scene it is standing in (platform/lp_fade.c;
		// once the rise stops, its fresh upload ends the dim on it).
		LP_PalSetFaded(base + i,
		               (uint16_t) (((w & 31u) << 10)
		                           | (((w >> 5) & 31u) << 5)
		                           | ((w >> 10) & 31u)));
	}
}

// The animation's header: +0 unread, +4 the offset of the graphics section
// it uses. Big-endian, like the rest of that blob.
static uint32_t Be32(const uint8_t *p)
{
	return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) |
	       ((uint32_t) p[2] << 8) | (uint32_t) p[3];
}

#define PAL_NONE   0xFFu
#define CHARACTER_PALETTE 0x01000000u   // src/aa_anim.c's OF_PALETTE: a palette to upload
#define OBJ_PALS   8u                   // a piece's palette is three bits wide

// Which of its palettes an object's current layout uses, in the order
// DrawObject meets them (the last piece first). The first is the one that
// takes the object's own bank.
static unsigned ObjectPalettes(AaObject *obj, uint8_t *out)
{
	const uint8_t *gfx = PairGfx(obj->pair);
	const uint8_t *layout = obj->layout;
	const uint8_t *section;
	unsigned pals, n, k, m = 0, i;

	if (!gfx || !layout || !obj->anim || !obj->record)
		return 0;
	section = gfx + Be32(obj->anim + 4);
	pals = (unsigned) (Le32(section) & ~SECTION_PACKED);
	n = Be16(layout);
	for (k = n; k-- > 0;) {
		unsigned attr = Be16(layout + 4 + 4 * k + 2);
		unsigned which = (obj->record->flags & 1u) ? (attr >> 9) & 7u
		                                           : (attr >> 11) & 1u;
		unsigned w, h, bytes;

		AaPack_Shape(attr >> 12, &w, &h, &bytes);
		if (!w || which >= pals)
			continue;
		for (i = 0; i < m && out[i] != which; ++i)
			;
		if (i == m && m < OBJ_PALS)
			out[m++] = (uint8_t) which;
	}
	return m;
}

// Where a piece's left edge lands. A mirrored object (flag bit 0) has each
// piece put at the object's x less the piece's offset and width, and
// flipped (sub_02020D24: attr1 = x - (px + width) | 0x1000), so the whole
// figure turns about the object's x -- the courtroom's left gallery is the
// right one's art, turned this way (objects 0x9D, 0xA5).
static int PieceLeft(const AaObject *obj, int px, unsigned w)
{
	return (obj->flags & AA_OF_MIRRORED) ? obj->x - px - (int) w
	                                     : obj->x + px;
}

// One object's current layout. `map` gives each of its palettes a bank
// (PAL_NONE: none was free); a piece in a palette without one is drawn in
// `bank`, the object's own, and counted. Pieces are drawn **first
// first**: sub_02020D24 writes them into the OAM shadow from its top down
// (the count at 0x80, the pointer back an entry a piece), so the first
// piece takes entry 127 and is at the back, and a bitmap lays the back
// down first. Drawn last first until 2026-09-26, which put the gavel's
// block over its hammer (the user, on the console).
static void DrawObject(AaObject *obj, unsigned bank, const uint8_t *map)
{
	const uint8_t *gfx = PairGfx(obj->pair);
	const uint8_t *layout = obj->layout;
	const uint8_t *section, *tilebase;
	uint32_t count;
	unsigned pals, n, k, loaded = 0;
	int packed;

	if (!gfx || !layout || !obj->anim || !obj->record)
		return;
	section = gfx + Be32(obj->anim + 4);
	count = Le32(section);
	packed = (count & SECTION_PACKED) != 0;
	pals = (unsigned) (count & ~SECTION_PACKED);
	tilebase = section + 4 + 32u * pals;
	// The object's own palette first, so a piece drawn in its bank for
	// want of another finds it there.
	for (k = 0; k < OBJ_PALS && k < pals; ++k)
		if (map[k] == bank) {
			Palette(bank, section + 4 + 32u * k);
			loaded |= 1u << k;
			break;
		}

	n = Be16(layout);
	for (k = 0; k < n; ++k) {
		const uint8_t *p = layout + 4 + 4 * k;
		int px = (int8_t) p[0];
		int py = (int8_t) p[1];
		unsigned attr = Be16(p + 2);
		unsigned shape = attr >> 12;
		unsigned which, tile, w, h, bytes;
		const uint8_t *tiles;

		// The wide form is the frame record's flag bit 0; the port has
		// the record, so it reads the same field the original does.
		if (obj->record->flags & 1u) {
			which = (attr >> 9) & 7u;
			tile = attr & 0x7FFu;
		} else {
			which = (attr >> 11) & 1u;
			tile = attr & 0x1FFu;
		}
		AaPack_Shape(shape, &w, &h, &bytes);
		if (!w)
			continue;               // one of the four that is not a size
		if (which >= pals)
			continue;
		// Behind the dialogue box's flat body nothing of this piece
		// can show, and every sprite pair in the game keeps its tiles
		// run-length packed, so skipping one saves the unpacking too.
		if (solid_on) {
			int px0 = PieceLeft(obj, px, w), py0 = obj->y + py;

			if (py0 >= solid_top && py0 + (int) h <= solid_bottom
			    && px0 >= solid_left
			    && px0 + (int) w <= solid_right) {
				hidden_pieces++;
				continue;
			}
		}
		// A bank a palette, while there are banks (D11). 112 of the
		// game's 5,035 frames want two -- Larry's heated face among
		// them, whose cheek marks are in the second -- and a piece
		// whose palette found no bank is drawn in the object's own and
		// counted.
		{
			unsigned use = map[which] != PAL_NONE ? map[which] : bank;

			if (map[which] == PAL_NONE)
				palette_clashes++;
			else if (!(loaded & (1u << which))) {
				Palette(use, section + 4 + 32u * which);
				loaded |= 1u << which;
			}
			// Outside the clip: its palette is loaded (above) and
			// nothing else -- not even its tiles unpacked.
			{
				int bx0 = PieceLeft(obj, px, w), by0 = obj->y + py;

				if (bx0 >= clip_x1 || bx0 + (int) w <= clip_x0
				    || by0 >= clip_y1 || by0 + (int) h <= clip_y0)
					continue;
			}
			tiles = PieceTiles(tilebase, packed, tile, bytes);
			if (!tiles)
				continue;
			PieceBlit(tiles, w, h, PieceLeft(obj, px, w), obj->y + py,
			     BankBase(use),
			     (obj->flags & AA_OF_MIRRORED) != 0);
		}
		pieces_drawn++;
	}
}

// One piece's rectangle on the screen, half-open; empty for a shape the
// table does not have.
static void PieceRect(const AaObject *obj, const uint8_t *p,
                      int *x0, int *y0, int *x1, int *y1)
{
	unsigned w, h, bytes;

	AaPack_Shape(Be16(p + 2) >> 12, &w, &h, &bytes);
	*x0 = PieceLeft(obj, (int8_t) p[0], w);
	*y0 = obj->y + (int8_t) p[1];
	*x1 = *x0 + (int) w;
	*y1 = *y0 + (int) h;
}

// **A kept character whose frame changed in a few pieces** -- a mouth, an
// eye -- is put back only there: the union of the pieces that differ,
// old and new, restored from the backdrop and drawn again, every piece
// that crosses it clipped to it. A piece is the same when its entry is
// (offset, tile, palette, shape); the ones in only one of the two frames
// are what changed. The ones in both may have changed places: a pair
// whose order flipped draws differently only where the two overlap, so
// such a pair joins the union, and the rest keep their order -- then
// everything outside the union is drawn by the same pieces in the same
// order, and is the same. (April May's talk, slot 384, swaps two pieces
// of her mouth's palette at every frame; she was drawn whole for it,
// as were some thirty other slots.) A frame that changed over half
// the rectangle is drawn whole instead. The
// talking characters at the desks and the stand were drawn whole at
// every movement of the mouth, a 128-pixel-square figure for a few 8x8
// cells of lips (the user, perf9: "Phoenix, Payne, Larry and Sahwit's
// text speed and animation speed are noticeably slower").
static int PartialRedraw(AaObject *obj, unsigned bank, const uint8_t *map)
{
	const uint8_t *old = drawn_copied ? drawn_copy : 0, *now = obj->layout;
	const uint8_t *bg = LP_FbBackdropPlain();
	uint8_t *fb = LP_Fb();
	int x0 = LP_FB_W, y0 = LP_FB_H, x1 = 0, y1 = 0, r;
	unsigned n_old, n_new, i, j, pass;
	// Which entries of each frame have a twin in the other: for an old
	// entry, its twin's index in the new frame plus one, 0 for none.
	static uint8_t twin_old[DRAWN_PIECES], twin_new[DRAWN_PIECES];

	if (!old || !now || !bg)
		return 0;
	n_old = Be16(old);
	n_new = Be16(now);
	if (n_old > DRAWN_PIECES || n_new > DRAWN_PIECES)
		return 0;
	memset(twin_new, 0, n_new);
	for (i = 0; i < n_old; ++i) {
		const uint8_t *a = old + 4 + 4 * i;

		twin_old[i] = 0;
		for (j = 0; j < n_new; ++j) {
			const uint8_t *b = now + 4 + 4 * j;

			if (!twin_new[j] && a[0] == b[0] && a[1] == b[1]
			    && a[2] == b[2] && a[3] == b[3]) {
				twin_old[i] = (uint8_t) (j + 1u);
				twin_new[j] = 1;
				break;
			}
		}
	}
	// A pair of twins in the other order in the new frame, overlapping:
	// the later one now covers the earlier, so both are redrawn.
	for (i = 0; i < n_old; ++i) {
		int ax0, ay0, ax1, ay1;

		if (!twin_old[i])
			continue;
		PieceRect(obj, old + 4 + 4 * i, &ax0, &ay0, &ax1, &ay1);
		for (j = i + 1; j < n_old; ++j) {
			int bx0, by0, bx1, by1;

			if (!twin_old[j] || twin_old[j] > twin_old[i])
				continue;
			PieceRect(obj, old + 4 + 4 * j, &bx0, &by0, &bx1, &by1);
			if (ax0 >= bx1 || bx0 >= ax1 || ay0 >= by1 || by0 >= ay1)
				continue;
			if (ax0 < x0) x0 = ax0;
			if (bx0 < x0) x0 = bx0;
			if (ay0 < y0) y0 = ay0;
			if (by0 < y0) y0 = by0;
			if (ax1 > x1) x1 = ax1;
			if (bx1 > x1) x1 = bx1;
			if (ay1 > y1) y1 = ay1;
			if (by1 > y1) y1 = by1;
		}
	}
	for (pass = 0; pass < 2u; ++pass) {
		const uint8_t *list = pass ? now : old;
		const uint8_t *twin = pass ? twin_new : twin_old;
		unsigned n = pass ? n_new : n_old;

		for (i = 0; i < n; ++i) {
			const uint8_t *p = list + 4 + 4 * i;
			unsigned w, h, bytes;
			int px, py;

			if (twin[i])
				continue;
			AaPack_Shape(Be16(p + 2) >> 12, &w, &h, &bytes);
			if (!w)
				continue;
			px = PieceLeft(obj, (int8_t) p[0], w);
			py = obj->y + (int8_t) p[1];
			if (px < x0) x0 = px;
			if (py < y0) y0 = py;
			if (px + (int) w > x1) x1 = px + (int) w;
			if (py + (int) h > y1) y1 = py + (int) h;
		}
	}
	// The union, less what the box hides, has to lie inside the kept
	// rectangle, which is the frame first drawn's. A frame reaching past
	// it was clipped at its edge: Gumshoe's arm raised to his head (slot
	// 0x9D) reaches 48 pixels further left than his idle frame, and the
	// arm's outer part -- the elbow -- was never drawn (the user,
	// 2026-09-28, the lobby before case 4's last session). Drawn whole,
	// the rectangle is marked afresh around the new frame.
	// (Off the screen's edges nothing shows either: the kept rectangle
	// is clamped to the screen, so the union is too, or a character
	// with a piece past an edge would be drawn whole at every mouth.)
	// LP_ANIM_CLIP_CHECK=0 builds the old behaviour, for a comparison
	// capture; it is not a switch for the game.
#ifndef LP_ANIM_CLIP_CHECK
#define LP_ANIM_CLIP_CHECK 1
#endif
	if (LP_ANIM_CLIP_CHECK) {
		int lo = drawn_clip >> 16, hi = drawn_clip & 0xFFFF;
		int cx0 = x0 < 0 ? 0 : x0, cx1 = x1 > LP_FB_W ? LP_FB_W : x1;
		int cy0 = y0 < lo ? lo : y0, cy1 = y1 > hi ? hi : y1;

		if (cy0 < 0) cy0 = 0;
		if (cy1 > LP_FB_H) cy1 = LP_FB_H;
		if (cy1 > cy0 && cx1 > cx0
		    && (cx0 < under_x || cx1 > under_x + under_w
		        || cy0 < under_y || cy1 > under_y + under_h))
			return 0;
	}
	// What of it is inside the kept rectangle: the rest is under the box.
	if (x0 < under_x) x0 = under_x;
	if (y0 < under_y) y0 = under_y;
	if (x1 > under_x + under_w) x1 = under_x + under_w;
	if (y1 > under_y + under_h) y1 = under_y + under_h;
	if (x1 <= x0 || y1 <= y0)
		return 1;                       // nothing that shows has changed
	if ((x1 - x0) * (y1 - y0) * 2 > under_w * under_h)
		return 0;
	for (r = y0; r < y1; ++r) {
		unsigned at = (unsigned) r * LP_FB_W + (unsigned) x0;

		LP_CopyWork(fb + at, bg + at, (unsigned) (x1 - x0));
	}
	clip_x0 = x0;
	clip_y0 = y0;
	clip_x1 = x1;
	clip_y1 = y1;
	blit_touch = 0;
	DrawObject(obj, bank, map);
	blit_touch = 1;
	clip_x0 = 0;
	clip_y0 = 0;
	clip_x1 = LP_FB_W;
	clip_y1 = LP_FB_H;
	// Marked for both pages; the character's own guard is left alone,
	// as the whole draw leaves it -- the layers over it hear.
	LP_FbBackdropMarkSkip(1u << UNDER_GUARD, x0, y0, x1 - x0, y1 - y0);
	partial_frames++;
	return 1;
}

// The rectangle DrawObject would cover, by the same rules it draws by --
// the shapes that are sizes, the palettes that exist, and the pieces the
// dialogue box does not hide. No tiles are touched, so this costs nothing
// beside the draw it decides about.
static int ObjectBox(AaObject *obj, int *ox, int *oy, int *ow, int *oh)
{
	const uint8_t *gfx = PairGfx(obj->pair);
	const uint8_t *layout = obj->layout;
	const uint8_t *section;
	unsigned pals, n, k;
	int x0 = LP_FB_W, y0 = LP_FB_H, x1 = 0, y1 = 0;

	if (!gfx || !layout || !obj->anim || !obj->record)
		return 0;
	section = gfx + Be32(obj->anim + 4);
	pals = (unsigned) (Le32(section) & ~SECTION_PACKED);

	n = Be16(layout);
	for (k = 0; k < n; ++k) {
		const uint8_t *p = layout + 4 + 4 * k;
		int px, py = obj->y + (int8_t) p[1];
		unsigned attr = Be16(p + 2);
		unsigned which, w, h, bytes;

		which = (obj->record->flags & 1u) ? (attr >> 9) & 7u
		                                  : (attr >> 11) & 1u;
		AaPack_Shape(attr >> 12, &w, &h, &bytes);
		if (!w || which >= pals)
			continue;
		px = PieceLeft(obj, (int8_t) p[0], w);
		if (solid_on && py >= solid_top && py + (int) h <= solid_bottom
		    && px >= solid_left && px + (int) w <= solid_right)
			continue;
		if (px < x0) x0 = px;
		if (py < y0) y0 = py;
		if (px + (int) w > x1) x1 = px + (int) w;
		if (py + (int) h > y1) y1 = py + (int) h;
	}
	if (x1 <= x0 || y1 <= y0)
		return 0;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > LP_FB_W) x1 = LP_FB_W;
	if (y1 > LP_FB_H) y1 = LP_FB_H;
	*ox = x0;
	*oy = y0;
	*ow = x1 - x0;
	*oh = y1 - y0;
	return *ow > 0 && *oh > 0;
}

// **Three passes by OBJ priority** (AaObject.hw). 0-1 are over the
// dialogue box, BG1 at priority 1 in every preset that writes it; 2-3 are
// under it. And 2 is over the interface sprites at 3 -- the witness stand
// and the benches (OAM 30-33): "Select your answer" (0x45, priority 2)
// is in front of the stand on the DS (ref-ds-choice-5.png), so priority
// decides before OAM order. The shouts are 0, the testimony's banner and
// the answer bar 2, the character 3.
#define LAYER_OVER 1u                   // hw 0-1: LP_AnimDrawOver
#define LAYER_MID  2u                   // hw 2:   LP_AnimDrawMid
#define LAYER_BACK 4u                   // hw 3:   LP_AnimDraw

static unsigned Layer(const AaObject *obj)
{
	return obj->hw <= 1u ? LAYER_OVER : obj->hw == 2u ? LAYER_MID : LAYER_BACK;
}

static unsigned layers_pending;         // the later passes LP_AnimDraw found objects for

// The objects the frame shows, in **the draw list's order**: key highest
// first and, among equal keys, oldest first -- sub_020226C8 inserts a new
// object before the first with a smaller key, the core's pass keeps the
// same order (src/aa_anim.c), and sub_02020D24 writes the list's head
// into OAM entry 127, the back. So list[0] is drawn first. Until
// 2026-09-26 this ran the other way round, which put the shouts behind
// the witness and Larry over "Select your answer" (the user, on the
// console).
// **A blend in or out is rounded** (opcode 31, src/aa_anim.c): the DS
// weighs a fading object by the blend's first coefficient, 0 to 16 over
// the fade, and the port draws whole or not at all -- so whole from
// half weight up, and not below. Drawn whole from the first frame of a
// fade-in, Will Powers stood over the visitor room's counter for a frame
// when the script faded him in and then put Maya in his place before
// the blend had risen (section 9's 0x8E; the user, perf32). DIFFERENCES,
// "A character's fade".
#define FADE_SHOWN_FROM 8u

static int FadedOut(const AaGlobals *g, const AaObject *obj)
{
	return (obj->flags & AA_OF_FADING) && g->display
	       && (g->display->blend_alpha & 0x1Fu) < FADE_SHOWN_FROM;
}

static unsigned Collect(AaGlobals *g, AaObject **list, unsigned *layers)
{
	unsigned n = 0, i, j;

	*layers = 0;
	for (i = 0; i < AA_OBJECTS; ++i) {
		AaObject *obj = &g->objects[i];

		if ((obj->flags & (AA_OF_LIVE | AA_OF_DRAWN))
		    == (AA_OF_LIVE | AA_OF_DRAWN)
		    && !(obj->flags & AA_OF_SECOND) && obj->layout && obj->passed
		    && !FadedOut(g, obj)) {
			list[n++] = obj;
			*layers |= Layer(obj);
		}
	}
	for (i = 1; i < n; ++i) {
		AaObject *hold = list[i];

		for (j = i; j > 0 && (list[j - 1]->prio < hold->prio ||
		                      (list[j - 1]->prio == hold->prio &&
		                       list[j - 1]->order > hold->order)); --j)
			list[j] = list[j - 1];
		list[j] = hold;
	}
	return n;
}

// Banks are handed out **character first**, then by the draw order, and
// an object that gets none is not drawn: somebody else's sixteen colours
// would be nonsense on screen, and a missing object is at least honest
// about what the port cannot do yet. The count is what the decision D11 is
// about. Both passes call this on the same list and get the same banks.
// The section of its pair an object's animation draws from: its palettes.
static const uint8_t *ObjectSection(const AaObject *obj)
{
	const uint8_t *gfx = PairGfx(obj->pair);

	return gfx && obj->anim ? gfx + Be32(obj->anim + 4) : 0;
}

#define NO_TWIN 0xFFu

// Bank numbers the counter steps over: the character's other palettes'
// when Assign has put them in the extra banks (below).
static unsigned skip_at = 0xFFFFu, skip_n;

static void BankStep(unsigned *banks)
{
	if (*banks == skip_at)
		*banks += skip_n;
}

// A bank for list[i]: **the one an object drawn from the same section
// already has**, whose sixteen colours are the same ones -- the DS gives
// each object a palette slot of its own and loads the same colours into
// both, so sharing looks the same -- or else a new one while any is
// left. The courtroom's overview has both galleries from one section
// (objects 0x9C and 0x9D, 0xA4 and 0xA5, pair 255), and with a bank each
// they crowded out the judge and the cast (the user, on the console).
static unsigned Give(AaObject **list, unsigned i, unsigned n, unsigned *mine,
                     uint8_t *twin, unsigned *banks, unsigned pool)
{
	const uint8_t *section = ObjectSection(list[i]);
	unsigned j;

	for (j = 0; section && j < n; ++j)
		if (j != i && mine[j] != 0xFFFFu && twin[j] == NO_TWIN
		    && ObjectSection(list[j]) == section) {
			mine[i] = mine[j];
			twin[i] = (uint8_t) j;
			return 1;
		}
	BankStep(banks);
	if (*banks >= pool)
		return 0;
	mine[i] = (*banks)++;
	return 1;
}

static unsigned Assign(AaObject **list, unsigned n, unsigned *mine,
                       uint8_t (*map)[OBJ_PALS], unsigned *only, int count)
{
	unsigned banks = layer2_bank ? 1u : 0u;
	unsigned pool = PAL_BANKS - reserved + ExtraBanks();
	uint8_t pal[AA_OBJECTS][OBJ_PALS];
	uint8_t twin[AA_OBJECTS];
	unsigned pal_n[AA_OBJECTS];
	unsigned drawing = 0, pass, p, i, early = n, early_at = 0;

	for (i = 0; i < n; ++i) {
		mine[i] = 0xFFFFu;
		twin[i] = NO_TWIN;
	}
	for (i = 0; i < n; ++i)
		if (list[i]->id == 0xFFu)
			Give(list, i, n, mine, twin, &banks, pool);
	// **The character's other palettes where they will stay**, in palette
	// order: in the extra banks above the picture when the scene has
	// enough, else straight after its own bank, so long as every other
	// object still gets one. Handed out after everyone's first (below),
	// they moved whenever an object came or went, and the choice's
	// reservation of the top two banks moves whatever is in them -- with
	// it every bank numbered past them, which is how the extras are
	// numbered; their places in the palette do not move. The choice's
	// arrival moved Larry's second palette from entry 0x30 to 0x60 under
	// "Should I...?", and his face blinked as the court darkened (the
	// user, perf43; the LP_DIM_TRACE run). Short of banks, the order
	// below stands.
	skip_at = 0xFFFFu;
	skip_n = 0;
	for (i = 0; i < n && early == n; ++i)
		if (list[i]->id == 0xFFu && mine[i] != 0xFFFFu && twin[i] == NO_TWIN)
			early = i;
	if (early < n) {
		unsigned others = 0, main_end = PAL_BANKS - reserved, a, b, k;

		for (i = 0; i < n; ++i)
			if (mine[i] == 0xFFFFu)
				others++;
		pal_n[early] = ObjectPalettes(list[early], pal[early]);
		for (a = 1; a < pal_n[early]; ++a)
			for (b = a; b > 0 && pal[early][b - 1] > pal[early][b]; --b) {
				uint8_t t = pal[early][b];

				pal[early][b] = pal[early][b - 1];
				pal[early][b - 1] = t;
			}
		k = pal_n[early] > 1u ? pal_n[early] - 1u : 0u;
		if (k == 0 || banks + k + others > pool) {
			early = n;
		} else if (main_end + k <= pool && banks <= main_end) {
			early_at = main_end;            // the extras' first places
			skip_at = main_end;
			skip_n = k;
		} else {
			early_at = banks;
			banks += k;
		}
	}
	for (i = 0; i < n; ++i)
		if (mine[i] == 0xFFFFu)
			Give(list, i, n, mine, twin, &banks, pool);
	// **Then a second palette's bank**, for an object whose frame wants
	// one, the character first -- only from what is left once every
	// object has its first, so a palette never costs another object its
	// place on screen. A twin takes its first's banks.
	for (i = 0; i < n; ++i) {
		memset(map[i], PAL_NONE, sizeof map[i]);
		if (i == early) {
			map[i][pal[i][0]] = (uint8_t) mine[i];
			for (p = 1; p < pal_n[i]; ++p)
				map[i][pal[i][p]] = (uint8_t) (early_at + p - 1u);
			continue;
		}
		pal_n[i] = 0;
		if (mine[i] == 0xFFFFu || twin[i] != NO_TWIN)
			continue;
		pal_n[i] = ObjectPalettes(list[i], pal[i]);
		if (pal_n[i])
			map[i][pal[i][0]] = (uint8_t) mine[i];
	}
	for (pass = 0; pass < 2u; ++pass)
		for (i = 0; i < n; ++i)
			if (mine[i] != 0xFFFFu && i != early && (list[i]->id == 0xFFu) == (pass == 0u))
				for (p = 1; p < pal_n[i]; ++p) {
					BankStep(&banks);
					if (banks >= pool)
						break;
					map[i][pal[i][p]] = (uint8_t) banks++;
				}
	for (i = 0; i < n; ++i)
		if (twin[i] != NO_TWIN)
			memcpy(map[i], map[twin[i]], sizeof map[i]);
	for (i = 0; i < n; ++i)
		if (mine[i] == 0xFFFFu) {
			if (count) {
				palette_clashes++;
				unbanked = (uint32_t) list[i]->id | (uint32_t) list[i]->pair << 8;
			}
		} else {
			*only = i;
			drawing++;
		}
	return drawing;
}

// **The banner's dim on every bank of the character's** (sub_0201BCD0
// copies its art's first three palettes, 0x60 bytes): Larry's frame under
// case 1's "Should I?" has a second palette, which landed in a bank of its
// own, and only the first was dimmed -- part of him stayed lit as the box
// rose (the user, perf42). And with an overlay on layer 2 the character's
// first bank is not the pool's first.
static unsigned char_banks = 1u << (PAL_BANK_FIRST >> 4);

unsigned LP_AnimCharacterBanks(void) { return char_banks; }

void LP_AnimCharacterPaletteKept(AaGlobals *g)
{
	if (g->character)
		g->character->flags &= ~CHARACTER_PALETTE;
}

static unsigned CharacterBanks(AaObject **list, unsigned n, const unsigned *mine,
                               uint8_t (*map)[OBJ_PALS])
{
	unsigned m = 0, i, p;

	for (i = 0; i < n; ++i) {
		if (list[i]->id != 0xFFu || mine[i] == 0xFFFFu)
			continue;
		m |= 1u << (BankBase(mine[i]) >> 4);    // a piece without a bank of its own
		for (p = 0; p < 3u; ++p)
			if (map[i][p] != PAL_NONE)
				m |= 1u << (BankBase(map[i][p]) >> 4);
	}
	return m ? m : 1u << (PAL_BANK_FIRST >> 4);
}

// The back pass: the objects at OBJ priority 3, before the interface
// sprites at 3 and the box, with the pieces the box's flat body hides
// skipped. LP_AnimDrawMid and LP_AnimDrawOver draw the rest.
void LP_AnimDraw(AaGlobals *g)
{
	AaObject *list[AA_OBJECTS];
	unsigned n, i;

	anim_g = g;
	drawn_this_step = 1;
	// sub_02020D24: an object with 0x40000000 and 0x01000000 (which
	// sub_0202315C gives every object it makes) has its palette
	// uploaded from its art and the second flag cleared. For the
	// character that upload is undimmed, and ends the banner's dim on
	// it (platform/lp_fade.c).
	if (g->character && (g->character->flags & AA_OF_LIVE)
	    && (g->character->flags & (AA_OF_NEW_FRAME | CHARACTER_PALETTE))
	       == (AA_OF_NEW_FRAME | CHARACTER_PALETTE)) {
		LP_FadeDimDropCharacter();
		g->character->flags &= ~CHARACTER_PALETTE;
	}
	pieces_drawn = 0;
	palette_clashes = 0;
	unbanked = NO_UNBANKED;
	hidden_pieces = 0;
	list_count = 0;
	drawn_count = 0;
	solid_on = LP_WindowSolid(g->display, &solid_top, &solid_bottom,
	                          &solid_left, &solid_right);
	n = Collect(g, list, &layers_pending);
	clip_y1 = band_y;
	{
		unsigned mine[AA_OBJECTS];
		uint8_t map[AA_OBJECTS][OBJ_PALS];
		unsigned only = 0;
		unsigned drawing = Assign(list, n, mine, map, &only, 1);

		char_banks = CharacterBanks(list, n, mine, map);
		MidCheck(list, n, mine, map);

		unsigned back = 0;

		list_count = n;
		drawn_count = drawing;
		// Only the back pass's own objects count against the save-under:
		// the ones at OBJ priority 2 and 0-1 are drawn later, over it, and
		// declare themselves as they go. Counting them took the judge off
		// the save-under for every choice -- "Select your answer" is at
		// priority 2 -- and he and the answers over him were drawn again
		// every frame.
		for (i = 0; i < n; ++i)
			if (mine[i] != 0xFFFFu && Layer(list[i]) == LAYER_BACK) {
				back++;
				only = i;
			}

		// **The save-under path**, and the only one it is safe on: one
		// object drawn in this pass, and it the character. With more than one the
		// rectangles overlap and putting one back would take a bite
		// out of another; that wants a second buffer and a reason to
		// have it, and today PAL_BANKS is 1 so it cannot arise.
#ifndef LP_ANIM_NO_UNDER
#define LP_ANIM_NO_UNDER 0
#endif
		if (!LP_ANIM_NO_UNDER && back == 1 && list[only]->id == 0xFFu) {
			AaObject *obj = list[only];
			int mirror = (obj->flags & AA_OF_MIRRORED) != 0;
			// **Kept above the box.** The dialogue box is opaque from
			// edge to edge (LP_WindowSolid), so what of the character
			// lies under it is never seen, and the box and the text,
			// drawn there every frame, would dirty a rectangle that
			// reached down into it -- the character was redrawn every
			// frame of every line for that (the user, 2026-09-27: the
			// trial's slow text). So the rectangle stops at the box --
			// at its top edge for the box at rest, at its bottom edge
			// for the box risen over a choice (D14), when it covers the
			// top of the character. Only an end: a box across the
			// middle would leave a part below it unkept and unrestored.
			int bx, by, bw, bh;
			int have = ObjectBox(obj, &bx, &by, &bw, &bh);
			int lo = 0, hi = LP_FB_H, clip;

			if (have && solid_on && solid_left <= 0
			    && solid_right >= LP_FB_W) {
				if (solid_top <= by && solid_bottom > by)
					lo = solid_bottom;
				else if (solid_top < by + bh
				         && solid_bottom >= by + bh)
					hi = solid_top;
			}
			if (hi > band_y)
				hi = band_y;            // the front band's top
			clip = lo << 16 | hi;

			// Kept only while nothing else has drawn inside the
			// rectangle since (the guard) and the surface has not been
			// rewritten whole (the generation): a writer landing on the
			// character -- the answer plates, the mouse's arrow -- is
			// restored away by the next clear, and a kept character
			// would keep the hole until its frame changed. And only
			// while the box is where it was: gone, the character under
			// it has to be drawn.
			// The bank and the map are part of the key here too: a
			// two-palette frame's second palette moves up a bank when
			// another object appears (Assign hands out first banks
			// first), and a kept character would keep indexing the
			// bank the newcomer now writes its colours into.
			if (under_valid && drawn_layout == obj->layout
			    && drawn_x == obj->x && drawn_y == obj->y
			    && drawn_mirror == mirror && drawn_clip == clip
			    && drawn_solid == SolidKey()
			    && drawn_bank == mine[only]
			    && !memcmp(drawn_map, map[only], sizeof drawn_map)
			    && LP_FbGen() == under_gen) {
				int gx, gy, gw, gh;

				if (LP_FbGuardDirty(UNDER_GUARD, &gx, &gy, &gw, &gh) == 0) {
					kept_frames++;  // nothing to do at all
					clip_y1 = LP_FB_H;
					return;
				}
			}
			if (under_valid && drawn_layout && drawn_layout != obj->layout
			    && drawn_x == obj->x && drawn_y == obj->y
			    && drawn_mirror == mirror && drawn_clip == clip
			    && drawn_solid == SolidKey()
			    && drawn_wide == (obj->record && (obj->record->flags & 1u))
			    && drawn_bank == mine[only]
			    && !memcmp(drawn_map, map[only], sizeof drawn_map)
			    && LP_FbGen() == under_gen) {
				int gx, gy, gw, gh;

				if (LP_FbGuardDirty(UNDER_GUARD, &gx, &gy, &gw, &gh) == 0
				    && PartialRedraw(obj, mine[only], map[only])) {
					drawn_layout = obj->layout;
					DrawnCopy(obj->layout);
					clip_y1 = LP_FB_H;
					return;
				}
			}
			UnderRestore();
			if (have && lo > by) {
				bh -= lo - by;
				by = lo;
			}
			if (have && by + bh > hi)
				bh = hi - by;
			if (have && bh > 0 && UnderMark(bx, by, bw, bh)) {
				blit_touch = 0;
				DrawObject(obj, mine[only], map[only]);
				blit_touch = 1;
				LP_FbBackdropMark(under_x, under_y, under_w,
				                  under_h);
				LP_FbGuardArm(UNDER_GUARD, under_x, under_y, under_w,
				              under_h);
				LP_FbHold(under_x, under_y, under_w, under_h);
				under_gen = LP_FbGen();
				drawn_layout = obj->layout;
				drawn_x = obj->x;
				drawn_y = obj->y;
				drawn_mirror = mirror;
				drawn_clip = clip;
				drawn_solid = SolidKey();
				drawn_wide = obj->record && (obj->record->flags & 1u);
				drawn_bank = mine[only];
				memcpy(drawn_map, map[only], sizeof drawn_map);
				DrawnCopy(obj->layout);
			} else {
				// Too big to keep, so the old way: declared,
				// restored and drawn again every frame.
				DrawObject(obj, mine[only], map[only]);
				UnderForget();
			}
			clip_y1 = LP_FB_H;
			return;
		}

		UnderRestore();
		UnderForget();
		for (i = 0; i < n; ++i)
			if (mine[i] != 0xFFFFu && Layer(list[i]) == LAYER_BACK)
				DrawObject(list[i], mine[i], map[i]);
	}
	clip_y1 = LP_FB_H;
}

// A later pass: the list and the banks are LP_AnimDraw's, worked out
// again the same way. With a box, the rectangle the pass covered is
// grown into it.
static void DrawLayer(AaGlobals *g, unsigned layer, int *box)
{
	AaObject *list[AA_OBJECTS];
	unsigned mine[AA_OBJECTS];
	uint8_t map[AA_OBJECTS][OBJ_PALS];
	unsigned n, i, only = 0, layers;

	if (!(layers_pending & layer))
		return;
	layers_pending &= ~layer;
	n = Collect(g, list, &layers);
	Assign(list, n, mine, map, &only, 0);
	for (i = 0; i < n; ++i)
		if (mine[i] != 0xFFFFu && Layer(list[i]) == layer) {
			int bx, by, bw, bh;

			DrawObject(list[i], mine[i], map[i]);
			if (box && ObjectBox(list[i], &bx, &by, &bw, &bh)) {
				if (bx < box[0]) box[0] = bx;
				if (by < box[1]) box[1] = by;
				if (bx + bw > box[2]) box[2] = bx + bw;
				if (by + bh > box[3]) box[3] = by + bh;
			}
		}
}

// **The objects at OBJ priority 2 are held** while they stand still: the
// judge's bench in front of him, the courtroom overview's figures, "Select
// your answer" at rest. Drawn every frame, each was restored and drawn
// again whole -- 8 ms a frame at the judge's bench, 10 over the overview
// -- and, over the character, dirtied its kept rectangle. Held, they are
// drawn once without a touch, marked for both pages and guarded, and
// drawn again only when something lands on them (the character under
// them redrawn, which puts back what they cover first, so the drawing
// again is exact). **When they change**, what they covered comes back at
// once, before the character's pass: LP_AnimDraw sees the change before
// it draws the character, and the character it then draws finds its
// rectangle dirtied and draws itself again over the ground.
#define MID_MAX 4u
typedef struct {
	const uint8_t *layout;
	int x, y, mirror;
	unsigned bank;
	uint8_t map[OBJ_PALS];
	int solid;                      // SolidKey(): their pieces behind the box
} MidSig;
static MidSig mid_sig[MID_MAX], mid_now[MID_MAX];
static unsigned mid_n, mid_now_n;
static int mid_held, mid_same, mid_now_ok;
static int mid_box[4];
static uint32_t mid_gen;

static void MidLetGo(int restore)
{
	const uint8_t *bg = LP_FbBackdropPlain();
	uint8_t *fb = LP_Fb();
	int x = mid_box[0], y = mid_box[1];
	int w = mid_box[2] - x, h = mid_box[3] - y, r;

	if (!mid_held)
		return;
	mid_held = 0;
	LP_FbGuardDrop(LP_GUARD_MID);
	if (!restore || w <= 0 || h <= 0)
		return;
	if (!bg || mid_gen != LP_FbGen()) {
		LP_FbTouch(x, y, w, h);
		return;
	}
	for (r = 0; r < h; ++r) {
		unsigned at = (unsigned) (y + r) * LP_FB_W + (unsigned) x;

		LP_CopyWork(fb + at, bg + at, (unsigned) w);
	}
	LP_FbBackdropMark(x, y, w, h);
}

// This frame's objects at priority 2, against the held ones.
static void MidCheck(AaObject **list, unsigned n, const unsigned *mine,
                     uint8_t (*map)[OBJ_PALS])
{
	unsigned i;

	memset(mid_now, 0, sizeof mid_now);
	mid_now_n = 0;
	mid_now_ok = 1;
	for (i = 0; i < n; ++i) {
		MidSig *s;

		if (mine[i] == 0xFFFFu || Layer(list[i]) != LAYER_MID)
			continue;
		if (mid_now_n >= MID_MAX) {
			mid_now_ok = 0;
			break;
		}
		s = &mid_now[mid_now_n++];
		s->layout = list[i]->layout;
		s->x = list[i]->x;
		s->y = list[i]->y;
		s->mirror = (list[i]->flags & AA_OF_MIRRORED) != 0;
		s->bank = mine[i];
		memcpy(s->map, map[i], sizeof s->map);
		s->solid = SolidKey();
	}
	mid_same = mid_held && mid_now_ok && mid_now_n == mid_n
	           && !memcmp(mid_now, mid_sig, sizeof mid_sig);
	if (mid_held && !mid_same)
		MidLetGo(1);
}

// OBJ priority 2 -- the testimony's banner, "Select your answer" -- after
// the interface sprites at 3 and still under the box, whose flat body
// hides pieces as it does for the back pass.
void LP_AnimDrawMid(AaGlobals *g)
{
	int gx, gy, gw, gh;
	int box[4] = { LP_FB_W, LP_FB_H, 0, 0 };

	if (!(layers_pending & LAYER_MID))
		return;
	if (mid_held && mid_same && mid_gen == LP_FbGen()) {
		int dirty = LP_FbGuardDirty(LP_GUARD_MID, &gx, &gy, &gw, &gh);

		if (dirty == 0) {
			layers_pending &= ~LAYER_MID;
			return;                 // on the screen as they were
		}
		if (dirty == 1) {
			// Only where something landed: the ground there has been
			// laid again first, so drawing them again there is exact.
			clip_x0 = gx;
			clip_y0 = gy;
			clip_x1 = gx + gw;
			clip_y1 = gy + gh;
			blit_touch = 0;
			DrawLayer(g, LAYER_MID, 0);
			blit_touch = 1;
			clip_x0 = 0;
			clip_y0 = 0;
			clip_x1 = LP_FB_W;
			clip_y1 = LP_FB_H;
			LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_MID, gx, gy, gw, gh);
			LP_FbGuardArm(LP_GUARD_MID, mid_box[0], mid_box[1],
			              mid_box[2] - mid_box[0], mid_box[3] - mid_box[1]);
			return;
		}
	}
	if (!LP_FbBackdropPlain() || !mid_now_ok) {
		MidLetGo(0);
		DrawLayer(g, LAYER_MID, 0);
		return;
	}
	blit_touch = 0;
	DrawLayer(g, LAYER_MID, box);
	blit_touch = 1;
	if (box[2] <= box[0] || box[3] <= box[1]) {
		MidLetGo(0);
		return;
	}
	LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_MID, box[0], box[1],
	                      box[2] - box[0], box[3] - box[1]);
	LP_FbGuardArm(LP_GUARD_MID, box[0], box[1], box[2] - box[0],
	              box[3] - box[1]);
	memcpy(mid_box, box, sizeof mid_box);
	memcpy(mid_sig, mid_now, sizeof mid_sig);
	mid_n = mid_now_n;
	mid_held = 1;
	mid_same = 1;
	mid_gen = LP_FbGen();
}

// OBJ priority 0-1 -- "Hold it!", "Objection!" -- after the box and the
// icon window and before the interface sprites at 0-2, whose OAM entries
// are lower and so in front. Nothing hides these pieces.
void LP_AnimDrawOver(AaGlobals *g)
{
	solid_on = 0;
	DrawLayer(g, LAYER_OVER, 0);
}
