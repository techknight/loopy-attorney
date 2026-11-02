// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The screen fade, and the banner's dim.
//
// On the DS this is hardware: `sub_02017E54` sets a kind and the display
// record's **brightness** (`+0x4C`) runs 0..0x10 while `blend_control`
// says which way -- `| 0xC0` towards black, `| 0xA0` towards white
// (src/aa_frame.c, transcribed from `sub_02017ADC`). The core already
// steps all of that; nothing was missing but the part that makes the
// screen actually change.
//
// The Loopy has no master-brightness register, so the port does it in the
// palette, which is where LoopyPuzzleBobble's fades live too. Each frame:
//
//     black:  c' = c * (0x10 - brightness) / 0x10
//     white:  c' = c + (0x1F - c) * brightness / 0x10
//
// per five-bit channel, against a **snapshot** of the palette as its
// writers left it -- scaling the live palette would compound, and two
// frames in the picture would be black.
//
// The snapshot is taken when the palette is known good: whenever nothing
// is running (every frame at brightness 0 with no dim), and when a fade
// starts. In between, a writer that puts the game's colours up goes
// through LP_PalSetFaded, which keeps the snapshot and the screen in step
// -- so art whose palette arrives mid-effect is dimmed and faded like the
// art beside it rather than standing at full brightness.
//
// ## And the banner's dim, which is the same machine
//
// Sub-command 65 darkens the scene while the "Select your answer" banner
// rises over it (src/aa_fx.c). On the DS that is three routines scaling
// three palettes into VRAM -- the picture's 256 colours
// (`sub_0201BD98`), the character's one to three banks (`sub_0201BCD0`)
// and a fixed sixteen at sprite palette 4 (`sub_0201BC30`,
// `sub_0201BB4C`) -- all through `sub_0201C088` kind 3, which is
//
//     c' = (c * (0x1F - level)) >> 5      per 5-bit channel
//
// and returns the colour untouched at level 0. The level runs 0 to 0x12,
// so the deepest dim keeps 13/32 of each channel: a darkening, not a
// blackout.
//
// The port has one palette for everything, so a dim is a range of it:
// D11's split puts the background at AaPack_PaletteBase() and up and the
// character in the cast's banks it was given (platform/lp_anim.h). The
// fixed sixteen at sprite palette 4 belong to art this port does not load
// yet, and platform/lp_port.c counts that rather than dimming something
// else in its place.
//

#include <stdint.h>
#ifdef LP_DIM_TRACE
#include <stdio.h>
#endif

#include "aa_pack.h"
#include "aa_vm.h"

#include "lp_anim.h"
#include "lp_fade.h"
#include "lp_port.h"
#include "lp_video.h"

#define LEVELS 0x10u
#define DIM_MAX 0x1Fu                   // sub_0201C088 clamps there itself

static uint16_t base[256];
static unsigned applied;                // the level the palette carries
static int white_applied;               // and which way it was going
static unsigned dim_applied, dim_what_applied, dim_banks_applied;
static unsigned dim_level, dim_what;
static unsigned resyncs, fades;

unsigned LP_FadeResyncs(void) { return resyncs; }
unsigned LP_FadeCount(void) { return fades; }
unsigned LP_FadeLevel(void) { return applied; }
unsigned LP_FadeDimLevel(void) { return dim_level; }
unsigned LP_FadeDimWhat(void) { return dim_what; }

// **Changes, not writes.** How many times an entry's colour has become a
// different colour: what platform/lp_sprite.c's nearest-colour maps are
// made against. The objects lay their banks every frame and the idle
// frame resyncs every frame, so counting writes or resyncs remade every
// map every frame -- 15 searches of the whole palette per sprite palette
// -- which is what slowed every scene with a bench in it on the console
// (the user, 2026-09-27: Phoenix, Payne, Larry and Sahwit, not the judge
// or Mia).
static unsigned changes;

unsigned LP_FadeChanges(void) { return changes; }

void LP_FadeResync(void)
{
	unsigned i;

	for (i = 0; i < 256; ++i) {
		uint16_t c = LP_PalGet(i);

		if (base[i] != c) {
			base[i] = c;
			changes++;
		}
	}
	resyncs++;
}

// **Which colours a fade takes.** The DS's fade is its blend unit's,
// layer by layer (`layers`, BLDCNT's first-target bits); the port's is
// the palette's, so it takes everything -- except for a fade of BG3
// alone (8: the episode select's art, sub_02017E54(2, 1, 2, 8)), where
// the picture's range is BG3's and the rest (the strip, the case banner)
// stays lit, as the DS's sprites do. Set as each fade starts.
#define FADE_LAYERS_BG3 0x08u
static unsigned fade_first;             // the first entry this fade takes
static unsigned first_applied;

// sub_02017E54(kind, ...). The core keeps the kind, the counter and the
// step; all the port needs from the call is that the palette in hand is
// the one to fade from, and which colours it takes.
void AaPort_Fade(unsigned kind, unsigned layers)
{
	(void) kind;
	fade_first = layers == FADE_LAYERS_BG3 ? AaPack_PaletteBase() : 0u;
	// **Only when nothing is on the palette.** A fade that starts while
	// another is applied -- the office's entry message fades out and in
	// again five times over (section 1, message 0xB4) -- would snapshot
	// the faded colours as the truth, and the text bank, which nothing
	// re-sets after boot, stayed black from then on: a black strip and
	// black dialogue on 2026-09-23. The colours in hand are still in
	// `base`; the game's own writes went through LP_PalSetFaded.
	if (!applied && !dim_applied)
		LP_FadeResync();
	fades++;
}

// sub_0201C088 kind 3, on one colour.
static uint16_t DimOne(uint16_t rgb, unsigned level)
{
	unsigned keep = DIM_MAX - level;
	unsigned r = (((rgb >> 10) & 31u) * keep) >> 5;
	unsigned g = (((rgb >> 5) & 31u) * keep) >> 5;
	unsigned b = ((rgb & 31u) * keep) >> 5;

	return (uint16_t) ((r << 10) | (g << 5) | b);
}

// **Not while the court record has the view** (platform/lp_game.c): the
// banner's dim is the DS's top screen's, and the record is its touch
// screen's, which nothing dims -- here its banks are the dimmed ranges'
// (the objects', the picture's), and a record opened from a choice came
// up dark.
static int dim_held;

void LP_FadeDimHold(int held)
{
	dim_held = held != 0;
}

static unsigned DimWhat(void)
{
	return dim_held ? 0u : dim_what;
}

// Which entries this frame's `what` names. The character's are the banks
// its palettes 0-2 were given (LP_AnimCharacterBanks).
static int Dimmed(unsigned idx)
{
	unsigned what = DimWhat();

	if ((what & AA_DIM_CHARACTER) && idx < 256u
	    && ((LP_AnimCharacterBanks() >> (idx >> 4)) & 1u))
		return 1;
	if ((what & AA_DIM_PICTURE) && idx >= AaPack_PaletteBase())
		return 1;
	return 0;
}

// Sub-command 65, once a frame while the banner rises.
void AaPort_Dim(unsigned level, unsigned what)
{
	// The fixed sixteen at the DS's sprite palette 4 (offset 0x80) are
	// the benches' (AaPort_Control, platform/lp_port.c). The port keeps
	// no palette of theirs to darken: a bench is drawn in the live
	// palette's nearest colours (platform/lp_sprite.c), which dim with
	// whichever target owns the entries they land on. So this part is
	// counted rather than done on colours of its own (DIFFERENCES "The
	// benches under the answer banner").
	if (what & AA_DIM_EXTRA)
		LP_PortTrap(LP_TRAP_EFFECT);
	dim_level = level > DIM_MAX ? DIM_MAX : level;
	dim_what = what;
}

// **The character's part of the dim is one write on the DS.** The
// banner's rise (sub_0205AF68, case 0x65) dims the character's bank from
// its art every frame it rises and then stops writing it; the colours
// stay in palette memory until the character's palette is next uploaded
// fresh -- sub_02020D24, for an object sub_0202315C has just made (opcode
// 1E's path) -- which is undimmed. Where the banner's tear-down starts no
// put-back (picture 0xFFF, banner kind 4), that upload is what lights the
// character again: case 4's 0xE1 left every character dark for 4,800
// frames while this dim stood (the route's rc1\c4_1146-1181).
void LP_FadeDimDropCharacter(void)
{
	if (!(dim_what & AA_DIM_CHARACTER))
		return;
#ifdef LP_DIM_TRACE
	printf("D drop l%u\n", dim_level);
#endif
	dim_what &= ~AA_DIM_CHARACTER;
	if (!(dim_what & (AA_DIM_CHARACTER | AA_DIM_PICTURE)))
		dim_level = 0;          // what is left (the fixed sixteen) is only counted
}

// **One channel at the level in hand, looked up.** The fade is the same
// sum on each five-bit channel, so it is worked out once for the 32
// values whenever the level or the way changes, and each entry is three
// lookups: the whole palette's pass had cost about 7 ms of the console's
// frame (tools/lp_cost.py), every frame of every fade.
static uint8_t chan[32];
static unsigned chan_level;
static int chan_white;

static void Chan(unsigned level, int white)
{
	unsigned c;

	if (level == chan_level && white == chan_white)
		return;
	for (c = 0; c < 32u; ++c)
		chan[c] = (uint8_t) (white ? c + ((31u - c) * level) / LEVELS
		                           : (c * (LEVELS - level)) / LEVELS);
	chan_level = level;
	chan_white = white;
}

//     black:  c' = c * (0x10 - brightness) / 0x10
//     white:  c' = c + (0x1F - c) * brightness / 0x10
// through chan[], which Chan() made for this level.
static uint16_t Scale(uint16_t rgb)
{
	return (uint16_t) (chan[(rgb >> 10) & 31u] << 10 | chan[(rgb >> 5) & 31u] << 5
	                   | chan[rgb & 31u]);
}

// One entry as this frame's effects leave it: the dim first, because on
// the DS it is done to the palette the picture and the character own and
// the fade is the hardware scaling whatever is in VRAM afterwards.
static uint16_t Compose(unsigned idx, unsigned level, int white)
{
	uint16_t c = base[idx];

	if (dim_level && Dimmed(idx))
		c = DimOne(c, dim_level);
	if (level && idx >= first_applied) {
		Chan(level, white);
		c = Scale(c);
	}
	return c;
}

// A writer putting the game's own colours up while an effect is running.
static unsigned writes;
unsigned LP_FadeWrites(void) { return writes; }

void LP_PalSetFaded(unsigned idx, uint16_t rgb)
{
	if (idx >= 256u)
		return;
	if (base[idx] != rgb)
		changes++;
	base[idx] = rgb;
	writes++;
	LP_PalSet(idx, Compose(idx, applied, white_applied));
}

// The colour an entry has as its writers left it: the snapshot while a
// fade or a dim is on the screen, the screen itself otherwise.
uint16_t LP_FadeBase(unsigned idx)
{
	if (idx >= 256u)
		return 0;
	return (applied || dim_applied) ? base[idx] : LP_PalGet(idx);
}

void LP_FadeApply(const AaDisplay *d, unsigned touch)
{
	unsigned level = d ? d->brightness : 0u;
	int white = d && (d->blend_control & 0xE0u) == 0xA0u;
	unsigned i;

	if (touch) {
		level = touch;
		white = 0;
	}
	if (level > LEVELS)
		level = LEVELS;
	if (!level && !dim_level) {
		// Nothing running: the palette on the screen is the truth.
		if (applied || dim_applied) {
			for (i = 0; i < 256; ++i)
				LP_PalSet(i, base[i]);
			LP_BackdropSet(base[0]);
			applied = 0;
			dim_applied = 0;
			dim_what_applied = 0;
		}
		white_applied = 0;
		LP_FadeResync();
		return;
	}
#ifdef LP_DIM_TRACE
	// For a capture: the dim as each frame leaves it, on the debug port.
	{
		static unsigned n;

		n++;
		if (dim_level || dim_applied)
			printf("D %u l%u w%x b%x a%u\n", n, dim_level, DimWhat(),
			       LP_AnimCharacterBanks(), applied);
	}
#endif
	if (level == applied && white == white_applied && fade_first == first_applied
	    && dim_level == dim_applied && DimWhat() == dim_what_applied
	    && (!dim_level || LP_AnimCharacterBanks() == dim_banks_applied))
		return;                         // already on the screen
	first_applied = fade_first;
	if (level)
		Chan(level, white);
#ifndef LP_PAL_TRACE
	if (level && !dim_level) {
		// A fade alone, which is most of them: the table on the snapshot
		// straight into the staged palette, with no call an entry (and
		// the entries below a BG3 fade's first as they are).
		uint16_t *pal = LP_PalShadow();

		for (i = 0; i < first_applied; ++i)
			pal[i] = base[i];
		for (; i < 256; ++i) {
			unsigned c = base[i];

			pal[i] = (uint16_t) (chan[(c >> 10) & 31u] << 10
			                     | chan[(c >> 5) & 31u] << 5 | chan[c & 31u]);
		}
	} else
#endif
	for (i = 0; i < 256; ++i)
		LP_PalSet(i, Compose(i, level, white));
	// A pixel of 0 shows the VDP's backdrop colour, not entry 0: a black
	// screen (picture 0xFFF) under a fade to white or a flash goes white
	// on the DS, whose master brightness covers its backdrop, so the
	// backdrop follows entry 0 here.
	LP_BackdropSet(Compose(0, level, white));
	applied = level;
	white_applied = white;
	dim_applied = dim_level;
	dim_what_applied = DimWhat();
	dim_banks_applied = LP_AnimCharacterBanks();
}
