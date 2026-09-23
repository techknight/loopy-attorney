// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game state: what runs once a frame after the script, and decides what
// the screen is doing. sub_02019490 dispatches on the byte at globals + 8
// through the 15-entry table at 0x020B3B2C; each state dispatches again on
// the sub-state at globals + 9. Transcribed from the USA ROM's ARM9.
//
// Only the states cases 1-4 reach are here, and of those only the parts that
// are not the renderer's; anything else traps, as an unported opcode does.

#include <string.h>
#include "aa_state.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_gen/aa_item_gen.h"
#include "aa_sound.h"
#include "aa_section.h"
#include "aa_spot.h"
#include "aa_gen/aa_verdict_gen.h"
#include "aa_gen/aa_picture_gen.h"

// The penalty bar: the five marks at OAM entries 36 to 40 (the ones opcodes
// 29 and 43 hide), and the ten frames the breaking one plays.
#define PENALTY_FIRST_SLOT 36
#define PENALTY_MARKS      5
#define PENALTY_FRAMES     10
#define PENALTY_TICKS      3            // frames an animation frame is held
#define PENALTY_NONE       0xFFu        // globals + 0x66 when none is breaking

// What sub_0202CF70 puts in the marks' three OAM words.
#define MARK_HIDDEN     0x0200u
#define MARK_PLAIN      0x0010u
#define MARK_DOUBLE     0x0308u         // the rotated, double-sized frames
#define MARK_TILE       0x39C6u
#define MARK_TILE_BREAK 0x39C7u
#define MARK_X_BASE     0x4000u
#define MARK_SPACING    0x10
#define MARK_X_SHIFT    0x3FF8u         // from frame 5 the mark is drawn wider

// sub_0202CF70: the penalty bar, once a frame while the flag opcode 43 sets
// is on. `bar_x` is the block's word the state slides in (globals + 0x90's
// bit 10 turns the bar on; the state walks the word down to 0xB0).
static void PenaltyBar(AaGlobals *g, unsigned bar_x)
{
	unsigned slot;

	for (slot = 0; slot < PENALTY_MARKS; ++slot) {
		unsigned entry = PENALTY_FIRST_SLOT + slot;
		unsigned x = bar_x + MARK_X_BASE + slot * MARK_SPACING;

		if (g->penalty_from == PENALTY_NONE ||
		    slot != (unsigned) (PENALTY_MARKS - g->penalty_from)) {
			if (slot < (unsigned) (PENALTY_MARKS - g->lives))
				AaPort_SpriteOam(entry, MARK_HIDDEN, 0, 0);
			else
				AaPort_SpriteOam(entry, MARK_PLAIN, x, MARK_TILE);
			continue;
		}
		// The one being taken away: it turns as it goes (the original sets
		// the four affine words of OAM entries 0 to 3 from a sine of 0x200),
		// and its ten frames are uploaded one at a time.
		AaPort_PenaltySpin();
		g->penalty_tick++;
		if (g->penalty_tick > PENALTY_TICKS - 1) {
			g->penalty_tick = 0;
			if (g->penalty_frame < PENALTY_FRAMES - 1) {
				AaPort_PenaltyFrame(g->penalty_frame);
				g->penalty_frame++;
			} else {
				g->penalty_from = PENALTY_NONE;
			}
		}
		if (g->penalty_frame >= PENALTY_FRAMES - 1) {
			AaPort_SpriteOam(entry, MARK_HIDDEN, 0, MARK_TILE_BREAK);
			continue;
		}
		if (g->penalty_frame < 5)
			AaPort_SpriteOam(entry, MARK_PLAIN, x, MARK_TILE_BREAK);
		else
			AaPort_SpriteOam(entry, MARK_DOUBLE,
			                 (bar_x + slot * MARK_SPACING + MARK_X_SHIFT) & 0xFFFFu,
			                 MARK_TILE_BREAK);
	}
}

// sub_0202D16C(globals, ui2, force): **the penalty bar's slide and
// draw**, which game state 6 calls at the end of two of its sub-states.
// It is the general form of what the talk state does inline:
//
//     if (!((ctx->word58 && force) || (flags1 & bit 10))) {
//             hide the five marks;  return;
//     }
//     if (ui2[0] == 1)       { if (ui2[4] < 0x100) ui2[4] += 8; }
//     else if (ui2[0] == 0)  { if (ui2[4] > 0xB0)  ui2[4] -= 4; }
//     sub_0202CF70(...);              // PenaltyBar, below
//
// -- so the bar slides **up** toward 0x100 at eight a frame while
// `ui2[0]` is 1 and **down** toward 0xB0 at four while it is 0, and the
// talk state only ever sees the second of those.
static void PenaltyPanel(AaCtx *ctx, AaGlobals *g, int force)
{
	unsigned slot;

	if (!((ctx->word58 != 0 && force) || (g->flags1 & AA_GF1_BIT10))) {
		for (slot = 0; slot < PENALTY_MARKS; ++slot)
			AaPort_SpriteOam(PENALTY_FIRST_SLOT + slot,
			                 MARK_HIDDEN, 0, 0);
		return;
	}
	if (g->ui2_byte0 == 1) {
		if (g->ui2_word4 < 0x100)
			g->ui2_word4 = (uint16_t) (g->ui2_word4 + 8);
	} else if (g->ui2_byte0 == 0) {
		if (g->ui2_word4 > 0xB0)
			g->ui2_word4 = (uint16_t) (g->ui2_word4 - 4);
	}
	PenaltyBar(g, g->ui2_word4);
}

// sub_0202FA04 and sub_0202F9BC: whether the two keys are allowed just now.
// Each is off while its own flag is set, and both are off while the
// background is scrolling unless the scene says otherwise.
static int KeyAllowed(const AaGlobals *g, uint32_t off_flag)
{
	if (g->flags1 & off_flag)
		return 0;
	if (g->scene->scrolling && !(g->scene->flags15 & 2))
		return 0;
	return 1;
}

// state3_sub1 (0x0202F578): the talk state, once a frame. The script is
// already running by itself; this is what the two keys do while it waits,
// and the penalty bar.
static void Talk(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	if (g->fade_kind != 0)                  // a screen fade has the frame
		return;
	// Both keys are only offered while the script is waiting for the player
	// (the context's flags 1 and 4).
	if (!AaTouch_Busy(g->touch) && (ctx->flags & (AA_CF_IN_WAIT | AA_CF_FIXED_SPEED))) {
		if ((pad->pressed & AA_KEY_START) && KeyAllowed(g, AA_GF1_BIT11)) {
			AaState_Suspend(ctx, g);        // sub_02025C24(0)
			AaSound_Effect(0x31);
		} else if ((pad->pressed & AA_KEY_R) && KeyAllowed(g, AA_GF1_BIT4)) {
			AaSound_Effect(0x31);
			g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
			                              g->state_b2 << 16 | g->state_b3 << 24);
			g->state = 7;                   // the court record
			g->sub_state = 0;
			g->state_b2 = 0;
			g->state_b3 = 0;
		}
	}
	if (!(g->flags1 & AA_GF1_BIT10))        // opcode 43 turns the bar on
		return;
	if (g->ui2_word4 > 0xB0)
		g->ui2_word4 = (uint16_t) (g->ui2_word4 - 4);
	PenaltyBar(g, g->ui2_word4);
}

// sub_02025C24: the menu key. The music is paused, a shake ended, four
// blocks of state are put by, and game state 10 takes over; the wait opcode
// is told to let one frame go by when the script comes back (its counter's
// bit 7, which its own handler clears).
void AaState_Suspend(AaCtx *ctx, AaGlobals *g)
{
	AaSound_MusicPause(g->sound);
	AaFrame_ShakeStop(g);
	AaPort_SaveState();
	g->flags1 &= ~AA_GF1_SHAKING;
	ctx->scratch |= 0x80;
	g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
	                              g->state_b2 << 16 | g->state_b3 << 24);
	g->state = 10;
	g->sub_state = 0;
	g->state_b2 = 0;
	g->state_b3 = 0;
}

// state3_sub0 (0x0202F690): the scene's whole set-up, and what used to be
// the gap between "a section begins" and "this port can run". Every
// routine it calls is read (notes/docs/frame.md), and the two that looked
// like they wanted generated tables turned out not to: one is the sound
// bank's and is deliberately unported, the other is the font and the
// script section, both of which the cartridge already carries. Three small
// calls at the end are still untraced and are counted, not skipped
// silently -- see the tail of this routine.
// sub_02025CE4, which state3_sub0 reaches through sub_02025F18's tail
// call: **how far the player has got**, which is what the episode select
// and the Move screen both read. Two things come out of one switch.
//
// The switch maps the part (globals + 0x69) onto a **case number and an
// index within it**, and the numbers are the game's own division of
// itself:
//
//     part  0            case 1, index 1
//     parts 1..4         case 2, index = the part
//     parts 5..0x0A      case 3, index = part - 4
//     parts 0x0B..0x10   case 4, index = part - 10
//     parts 0x11 up      case 5, in ten groups of its own
//
// -- 1 + 4 + 6 + 6 = 17 parts for cases 1-4, which is sections 0..0x10
// exactly as the cases were split at M1, arrived at from the other end.
//
// The progress byte at +0x6A is `case * 16 + index` and only ever moves
// **forward**: the routine raises it to `case * 16` if it is below, and
// returns without doing anything else if it is already at or past this
// part. So reaching a part again does not un-finish anything.
//
// It also fills the **place** array with 1 -- `0x15` of them once the
// progress byte is in the fifth case's range, all `0x3C` once past it --
// which is the unlock the cartridge offers. `0x15` is the place count of
// the 21-room sections, which is what settles what the array is for.
// Cases 1-4 never reach either, so the port's episode select will offer
// episode 1 alone until the fifth case's parts exist, which they never
// will here.
void AaState_PartReached(AaGlobals *g)
{
	unsigned part = g->section;
	unsigned which = 1, index = 1;
	unsigned i;

	// The two places cases 1-4 themselves unlock.
	if (part > 2u)
		g->place[PLACE_CASE2_DAY2] = 1;
	if (part >= 0x0Bu && part < PART_CASE5_FIRST)
		g->place[PLACE_CASE4] = 1;
	// And the wholesale unlocks, which only the fifth case reaches -- so
	// in this port they never fire. Transcribed anyway, because the test
	// is on the progress byte and not on the part, and a saved game from
	// somewhere else could carry one.
	if (g->progress >= PROGRESS_CASE5_DONE) {
		for (i = 0; i < AA_PLACES; ++i)
			g->place[i] = 1;
	} else if (g->progress >= PROGRESS_CASE5_LOW) {
		for (i = 0; i < PLACES_CASE5; ++i)
			g->place[i] = 1;
	}

	if (part >= PART_CASE5_FIRST)
		return;                 /* the fifth case's parts are not here */
	if (part >= 0x0Bu) {
		which = 4;
		index = part - 10u;
	} else if (part >= 5u) {
		which = 3;
		index = part - 4u;
	} else if (part >= 1u) {
		which = 2;
		index = part;
	}
	// Raised to the case's floor if it is below it, and never lowered.
	if (g->progress < which * 16u)
		g->progress = (uint8_t) (which * 16u);
	// The original goes on only when the progress byte is **ahead** of
	// the part being started -- that is, when an earlier part is being
	// replayed. What it then does is clear twelve words at globals +
	// 0xD8 and, when a halfword of the script context is above 0x7F, set
	// a bit of it. Neither is traced, so neither is done here, and
	// `scene_start_partial` is what says so.
	if (PROGRESS_CASE(g->progress) <= which &&
	    PROGRESS_INDEX(g->progress) <= index)
		return;
}

static void SceneStart(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;
	AaScene *scene = g->scene;
	unsigned i;

	AaTouch_Request(g->touch, SCENE_REQUEST, g->lives);
	AaPort_ClearOam();              /* sub_02018694, 128 entries */
	AaPort_DisplayPreset(1);        /* sub_020186B4's eight */
	AaPort_DisplayPreset(2);
	AaPort_DisplayPreset(3);
	AaPort_DisplayPreset(4);
	AaPort_DisplayPreset(0x12);
	AaPort_DisplayPreset(0x13);
	AaPort_DisplayPreset(0x14);
	AaPort_DisplayPreset(0x15);
	AaPort_TextLayer();             /* sub_02020878 */

	AaPort_Transfer(SCENE_ART_1, 0x3800, 0x800, 0x12);
	AaPort_Transfer(SCENE_ART_2, 0, 0x1000, 0x12);
	AaPort_Transfer(SCENE_ART_3, 0xE300, 0x80, 0x0F);
	AaPort_Transfer(SCENE_ART_4, 0x60, 0x20, 0x0E);

	// **The two routines this used to stop on are both answered now**,
	// and neither needed the generator it looked like it wanted
	// (notes/docs/frame.md):
	//
	//   sub_020234E4  is the **sound bank's** set-up -- 562 (offset,
	//                 length) pairs describing 3.10 MB of PCM wave data
	//                 in the SDAT, read out of the running game to prove
	//                 it. The Loopy's uPD937 has no PCM path of that kind
	//                 and 3.10 MB could not go in the cartridge anyway,
	//                 so it is **deliberately not ported** (M7 replaces
	//                 the whole audio path).
	//   sub_020251E8  loads the font and the part's own text. The font is
	//                 baked into the cartridge already
	//                 (tools/aa_font_gen.py), and "the part's text" is
	//                 the script section -- tools/aa_scene_gen.py sized
	//                 them and they are the sections the cartridge
	//                 carries. The host supplies it, because where a
	//                 section lives, and how much of it is unpacked at
	//                 once, is the host's business and no part of the
	//                 game's.
	AaPort_SceneText(g->section);

	// The display record: [+0x50] = 0x40211F10, then the eight presets
	// above. The port models the bits it uses; the rest are the DS's
	// layers, which notes\docs\render.md now names.
	d->flags = SCENE_DISPLAY_FLAGS;

	// sub_0201EC30(scene, 1), sub_0201E164(scene, 1), then
	// sub_0201E164(scene, 0xFFF): picture 1 is loaded and shown, and then
	// the scene is left showing **none**. The script's own opcode 1B is
	// what puts the real background up a moment later.
	scene->picture_before = 0;
	AaPort_PictureNow(SCENE_FIRST_PICTURE);
	AaPort_PictureShow(SCENE_FIRST_PICTURE);
	AaPort_PictureShow(SCENE_NO_PICTURE);
	scene->picture = SCENE_NO_PICTURE;

	d->text_scroll_y = 0;
	d->flags &= ~AA_DF_TEXT_LAYER;

	// sub_02031AE8: the court record cleared **and seeded** with what
	// this part starts with (src/aa_record.c).
	AaRecord_Start(g->record, g->section);

	// The part branch (sub_0201A170). **Cases 1-4 take only the first
	// arm**: parts below 0x11 clear flag group 0 and, above part 1, put
	// up the one sprite every later part wants. The 0x13, 0x19 and 0x1F
	// arms are the fifth case's parts and are not here for the same
	// reason nothing else of the fifth case is.
	if (g->section < 0x11u) {
		for (i = 0; i < 8u; ++i)
			g->flags0[i] = 0;       /* globals + 0x70, 0x20 bytes */
		// sub_0201A170(0, 0x41, 1): **the flag setter** (group,
		// bit, value), not a sprite -- read as one until 2026-09-23.
		// Flag 0x41 is what sub_020353D8 tests before it answers an
		// examine in any part below 0x11: part 1 earns it, every
		// later part starts with it.
		if (g->section > 1)
			AaGlobals_FlagSet(g, 0, EXAMINE_FLAG, 1);
	}

	g->flags1 = 0;                  /* globals[0x90] = 0 */
	scene->flags15 = 0;
	scene->flags = SCENE_FLAGS_0F;
	g->script_on = 1;               /* globals[0x24] = 1 */
	ctx->window_shown = 1;          /* [0x020CF4B4 + 0x2D] = 1 */

	// sub_020250B4(0x80): every scene starts at this message.
	AaVm_GoTo(ctx, g, SCENE_START_MSG);

	// sub_02025788: the music stopped. (Listed below as untraced until
	// 2026-09-22; it is AaSound_MusicStop, read for game state 4's
	// room code, which calls it after every first-visit message.)
	AaSound_MusicStop(g->sound);

	g->lives = SCENE_LIVES;         /* globals[0x6B] = 5 */
	g->penalty_from = PENALTY_NONE; /* globals[0x66] = 0xFF */

	// sub_02025F18's tail call: how far the player has got, which is what
	// the episode select and the Move screen read.
	AaState_PartReached(g);

	// sub_02017E54(1, 1, 1, 0x1F) with the screen starting black: kind 1,
	// a step of one every frame, over all the layers.
	g->fade_kind = 1;
	g->fade_period = 1;
	g->fade_step = 1;
	g->fade_counter = 0;
	g->fade_layers = SCENE_FADE_LAYERS;
	AaPort_Fade(1, SCENE_FADE_LAYERS);
	d->brightness = 0x10;

	// globals.word[8] = 0x0103: the talk state, which is next door.
	g->state = 3;
	g->sub_state = 1;
	g->state_b2 = 0;
	g->state_b3 = 0;

	// **What is still not here**, each named where it bites rather than
	// skipped silently:
	//
	//   sub_02018054(0x30, 0x0F), two halfwords into the pad block at
	//                   +0xA and +0xC whose meaning is untraced;
	//   and the tail of AaState_PartReached above, for a part being
	//                   replayed.
	//
	// Neither stops a scene coming up, so the trap is a counter now
	// rather than a stop: the scene runs and this says what it went
	// without.
	g->scene_start_partial = 1;
}

// state_03 (0x0202FA4C): through the 3-entry table at 0x020B457C.
static void State3(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	switch (g->sub_state) {
	case 0:
		SceneStart(ctx, g);
		break;
	case 1:
		Talk(ctx, g, pad);
		break;
	case 2:
		AaState_SceneEnd(ctx, g);
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// state_12 (0x02026D90): fade both screens out, then ask the touch screen
// for request 0x36. Two sub-states and that is the whole of it.
//
// **The original waits for two fades and this waits for one.** It reads
// globals + 0x46 (the main screen) and globals + 0x4E (the second), and
// the port has no second screen: aa_vm.h keeps fade2_kind without ever
// stepping it, so waiting on it here would hang for ever. DIFFERENCES.md
// carries the entry; notes/docs/render.md has the reading.
//
// Kind 2 is the fade out, against the kind 1 a scene starts with.
#define FADE_OUT        2
#define FADE_LAYERS     0x1F
#define REQUEST_AFTER   0x36

static void State12(AaGlobals *g)
{
	switch (g->sub_state) {
	case 0:
		// **sub_02017E54 is `(kind, period, step, layers)`** -- it
		// writes globals `+0x46`, `+0x4A`, `+0x4B`, `+0x44` and zeroes
		// the counter at `+0x48`, and `AaPort_Fade` is only the
		// backend's notice. The original here is
		// `sub_02017E54(2, 0, 1, 0x1F)`.
		//
		// **These five lines were missing**, so `fade_kind` stayed 0:
		// `AaFrame_Fade` did nothing, the screen never went to black,
		// and sub-state 1's wait fell straight through. Found while
		// transcribing game state 6, which uses the same call with a
		// period and a step that matter (kind 3, from white).
		g->fade_kind = FADE_OUT;
		g->fade_period = 0;
		g->fade_step = 1;
		g->fade_counter = 0;
		g->fade_layers = FADE_LAYERS;
		AaPort_Fade(FADE_OUT, FADE_LAYERS);
		g->sub_state++;
		break;
	case 1:
		// sub_02017E54's counter. The original tests the second
		// screen's here too; see above for why this does not.
		if (g->fade_kind != 0)
			return;
		AaTouch_Request(g->touch, REQUEST_AFTER, g->lives);
		break;
	default:
		break;                  // the original returns for anything else
	}
}

// One frame of the slide, from sub_0201AE50 (488 bytes) and its larger
// twin sub_0201B04C (780), which are the same shape:
//
//     rec->pos += rec->step;
//     rec->x   -= rec->step;   rec->x &= 0x1FF;
//
// and then, while the position is eight pixels or more from home, it
// takes eight off, steps the ring index, and shifts a **twelve-row
// window** of tilemap. The larger twin carries a second offset and pulls
// fresh rows from two tables in the ARM9; the smaller recycles what the
// buffers already hold.
//
// The ring is 0x21 rows and wraps both ways: up past 0x20 to 0, and down
// below 0 to 0x20. Reaching the end of the travel in either direction
// parks the position and copies it into `step`, which is how the original
// stops.
#define SLIDE_STEP      8               // pixels a shift is worth
#define SLIDE_RING      0x20            // the highest row index
#define SLIDE_X_MASK    0x1FF
#define SLIDE_X_HOME    0x110           // where kinds 1 and 2 put the sprites
#define SLIDE_TWIN_KIND 5               // kinds from here run the larger twin

// sub_0201B378: the position goes to nought, the sprites' second offset
// takes the first, bit 2 of the flags comes off (the marks stay hidden
// until the slide stops), and the kind says the rest: 1 rides up from
// row 0, 2 rides down from row 0x21, both with the sprites at 0x110;
// 3 and 4 only set the velocity, so they carry on round the ring from
// wherever the last slide parked. 0 is "not moving".
void AaScreen_SlideStart(AaScreen *rec, unsigned kind, int step)
{
	if (kind < SLIDE_TWIN_KIND) {
		rec->twin = 0;
	} else {
		rec->twin = 1;
		kind -= SLIDE_TWIN_KIND - 1u;
	}
	rec->slide = (uint8_t) kind;
	rec->pos = 0;
	rec->x2 = rec->x;
	rec->flags0c &= (uint8_t) ~4u;
	switch (kind) {
	case 1:
		rec->step = (int8_t) step;
		rec->ring = 0;
		rec->x = SLIDE_X_HOME;
		break;
	case 2:
		rec->step = (int8_t) -step;
		rec->ring = SLIDE_RING + 1;
		rec->x = SLIDE_X_HOME;
		break;
	case 3:
		rec->step = (int8_t) step;
		break;
	case 4:
		rec->step = (int8_t) -step;
		break;
	default:
		break;
	}
}

void AaScreen_Slide(AaScreen *rec)
{
	rec->pos = (int8_t) (rec->pos + rec->step);
	rec->x = (uint16_t) ((rec->x - (uint16_t) (int16_t) rec->step)
	                     & SLIDE_X_MASK);

	while (rec->pos >= SLIDE_STEP) {
		rec->pos = (int8_t) (rec->pos - SLIDE_STEP);
		rec->ring = (int8_t) (rec->ring + 1);
		if (rec->ring > SLIDE_RING) {
			rec->ring = 0;
		} else if (rec->ring == SLIDE_RING) {
			rec->pos = 0;           // the end of the travel
			rec->step = rec->pos;
		}
		AaPort_TilemapScroll(0, 1);   // one eight-pixel shift
	}

	while (rec->pos <= -SLIDE_STEP) {
		rec->pos = (int8_t) (rec->pos + SLIDE_STEP);
		rec->ring = (int8_t) (rec->ring - 1);
		if (rec->ring < 0) {
			rec->ring = SLIDE_RING;
		} else if (rec->ring == 0) {
			rec->pos = 0;
			rec->step = rec->pos;
		}
		AaPort_TilemapScroll(0, -1);
	}
}

// sub_0203093C, every frame while the screen is up: seven sprites, one
// alone and then two groups, **all carried sideways by rec->x**. That is
// the whole of the sprites' part in the slide -- they do not move
// themselves.
//
// The entries are main-screen: 51 for the single one, then 41-42 and
// 43-46. (They are written in the original from 0x020D01EC and
// 0x020D019C, which are the main shadow 0x020D0054 plus 0x198 and 0x148 --
// see the note on 0x020D0154 in render.md before reading them as a second
// screen, which is a mistake this port has now made twice.)
#define REC_LONE_ENTRY  51
#define REC_LONE_ATTR0  0x18
#define REC_LONE_ATTR1  0xC000
#define REC_LONE_ATTR2  0x1030
#define REC_LONE_WRAP   0xFE            // x == 0xFE: add 0x140 instead
#define REC_PAIR_ENTRY  41
#define REC_QUAD_ENTRY  43
#define REC_SPRITES     7

void AaScreen_Sprites(const AaScreen *rec)
{
	unsigned i;
	unsigned x = rec->x;

	AaPort_SpriteOam(REC_LONE_ENTRY, REC_LONE_ATTR0,
	                 REC_LONE_ATTR1 + (x == REC_LONE_WRAP ? 0x140 : x),
	                 REC_LONE_ATTR2);

	// Two at y 0x28, then four at y 0x18, each with its own tile and
	// palette step. The literals are the original's packed words.
	for (i = 0; i < 2; ++i)
		AaPort_SpriteOam(REC_PAIR_ENTRY + i, 0x0028,
		                 (0xC000 | (0x60 + i * 0x40)) + x,
		                 0x2000 | (0x40 + i * 0x10));

	for (i = 0; i < 4; ++i)
		AaPort_SpriteOam(REC_QUAD_ENTRY + i, 0x4018,
		                 (0x8000 | (0x60 + i * 0x20)) + x,
		                 0x3000 | (0x60 + i * 2));
}

// sub_0203090C: put them away. Eleven entries, not seven -- the original
// clears more than it draws, which costs nothing and covers whatever a
// previous screen left behind.
void AaScreen_Hide(void)
{
	unsigned i;

	AaPort_HideSprite(REC_LONE_ENTRY);
	for (i = 0; i < 10; ++i)
		AaPort_HideSprite(REC_PAIR_ENTRY + i);
}

// state7_sub0 (0x02031A2C): the court record's screen opens.
//
//     rec[0x0C] = 0;  rec[0x0D] = 0;  rec[0x12] = 0;
//     rec[0x0E] = rec[0x10];
//     rec[0x14] = rec + 0x18;
//
// so it opens on the **evidence** list every time -- rec + 0x18 -- and
// `shown` is a copy of the evidence count at +0x10. The cursor starts at
// nought. Only the screens that own it move it off (see Screen7Load).
#define RECORD_REQUEST  0x18            // the same request the pop-up makes

static void Screen7Enter(AaGlobals *g)
{
	AaScreen *rec = g->screen;

	rec->flags0c = 0;
	rec->selected = 0;
	rec->flag12 = 0;
	rec->shown = rec->evidence_count;
	rec->profiles = 0;              // rec[0x14] = rec + 0x18
	g->sub_state = 1;
	AaTouch_Request(g->touch, RECORD_REQUEST, g->lives);
}

// state7_sub6 (0x02031410), which is two lines in the original:
//
//     item = ((uint8_t *) rec[0x14])[rec[0x0D]];
//     sub_02030A3C(item);
//     globals[9] = 3;
//
// `rec + 0x14` is whichever list is on show -- rec + 0x18, the evidence,
// or rec + 0x38, the profiles -- and `+0x0D` is the cursor, so it loads
// whatever the player is on.
//
// **Nothing in game state 7 moves that cursor.** The four sites that
// write it are all in the screen above (0x02092370, 0x0209238C,
// 0x02095948, 0x02095964) and all have the one shape:
//
//     rec[0x14] = cursor[8] ? rec + 0x38 : rec + 0x18;
//     rec[0x0D] = cursor[col] + (cursor[row] << 3);
//
// -- a grid eight wide, with cursor[8] the tab. Game state 7 is the
// presentation: it slides in, loads what is already chosen, and slides
// out again. The list itself belongs to the screen that calls it, which
// is M6's work.
#define SCREEN7_AFTER_LOAD 3

static void Screen7Load(AaGlobals *g)
{
	AaScreen *rec = g->screen;
	const uint8_t *list = rec->profiles ? rec->profile : rec->evidence;

	if (rec->selected < AA_RECORD_SLOTS
			&& list[rec->selected] != AA_RECORD_EMPTY)
		AaPort_ItemArt(list[rec->selected]);
	g->sub_state = SCREEN7_AFTER_LOAD;
}

// -- game state 9, the verdict ---------------------------------------------
//
// `state_09` (`0x0202D218`) **splits on the language byte in its first
// four instructions**, English branching away to `0x0202D818` and the
// Japanese falling through -- two whole bodies, and they are not even
// the same length (three sub-states against five). This port is English
// only (DIFFERENCES.md), so only the English body is here.
//
// `globals + 0x0B` picks the word: 0 is "Guilty", six letters, and
// anything else "NotGuilty", nine. A letter arrives after its own delay
// -- ten frames apart -- and **zooms**, its scale running 0x200 to
// 0x100 over five steps while its x and y stay put. The tables are
// baked (`tools/aa_pack_gen.py`), delays and all.
//
// Transcribed here: `[0]`, `[1]` and `[2]`. The **confetti** -- the
// tail's 5 to 8, 31 sprites seeded with three random numbers each and
// drifted for 240 frames -- is not, and traps: it is the one part of
// this state that has to step the RNG in exactly the original's places
// (`docs\frame.md`), and it wants doing deliberately.
#define VERDICT_HOLD    0x3Cu           // frames [2] counts down at the end

// Which word, and how many letters: the byte at globals + 0x0B.
static const AaVerdictLetter *VerdictWord(const AaGlobals *g, unsigned *n)
{
	if (g->verdict_not_guilty) {
		*n = (unsigned) (sizeof aa_verdict_not_guilty /
		                 sizeof aa_verdict_not_guilty[0]);
		return aa_verdict_not_guilty;
	}
	*n = (unsigned) (sizeof aa_verdict_guilty /
	                 sizeof aa_verdict_guilty[0]);
	return aa_verdict_guilty;
}

static void Verdict0(AaGlobals *g)
{
	const AaVerdictLetter *letters;
	unsigned n, i;

	letters = VerdictWord(g, &n);
	AaPort_VerdictClear();
	for (i = 0; i < n && i < AA_VERDICT_LETTERS; ++i) {
		g->verdict_delay[i] = (uint8_t) letters[i].delay;
		g->verdict_step[i] = 0;
	}
	g->verdict_count = (uint8_t) n;
	g->sub_state = 1;
	g->state_b2 = 0;
}

// `[1]`: each letter counts its delay down, then steps its zoom. When
// every one of them has run its five steps the word is up, and `[2]`
// holds it.
static void Verdict1(AaGlobals *g)
{
	const AaVerdictLetter *letters;
	unsigned n, i, done = 0;
	unsigned steps = AA_VERDICT_STEPS;

	letters = VerdictWord(g, &n);
	if (n > AA_VERDICT_LETTERS)
		n = AA_VERDICT_LETTERS;
	for (i = 0; i < n; ++i) {
		const AaVerdictLetter *l = &letters[i];
		unsigned p, scale;

		if (g->verdict_delay[i] != 0) {
			g->verdict_delay[i]--;
			continue;
		}
		p = g->verdict_step[i];
		// The original's five-step interpolation, and x and y are the
		// same at both ends in every record -- the generator refuses a
		// table where they are not -- so only the scale moves.
		// **Signed all the way to the end.** The delta is negative --
		// 0x100 - 0x200 -- so casting to unsigned before the divide
		// turns it into a very large number and the letter comes out
		// at an absurd scale. The test catches it; this is why.
		scale = (unsigned) ((int) l->scale0 +
		                    ((int) l->scale1 - (int) l->scale0) *
		                    (int) p / (int) steps);
		AaPort_VerdictLetter(l->piece, l->x, l->y, scale);
		if (p < steps)
			g->verdict_step[i] = (uint8_t) (p + 1);
		else
			done++;
	}
	if (done == n) {
		g->sub_state = 2;
		g->state_b2 = (uint8_t) VERDICT_HOLD;
	}
}

// `[2]`: the hold, and then either the state comes back or "NotGuilty"
// goes on to the confetti.
static void Verdict2(AaGlobals *g)
{
	if (g->state_b2 != 0) {
		g->state_b2--;
		return;
	}
	AaPort_VerdictClear();
	if (g->verdict_not_guilty) {
		g->sub_state = 5;       // the confetti, which is not ported
		g->state_b2 = 0;
		return;
	}
	g->state = (uint8_t) (g->return_state & 0xFFu);
	g->sub_state = (uint8_t) ((g->return_state >> 8) & 0xFFu);
	g->state_b2 = (uint8_t) ((g->return_state >> 16) & 0xFFu);
	g->state_b3 = (uint8_t) ((g->return_state >> 24) & 0xFFu);
}

// -- the confetti (the shared tail's 5 to 8) --------------------------
//
// Only "NotGuilty" reaches it. **Thirty-one sprites from OAM entry 57**,
// each seeded with three random numbers and then drifted for 240
// frames, three more a frame apiece -- 22,320 draws of
// `sub_0201A1C0` in all.
//
// The **order** of those draws is the whole of the correctness here:
// `docs\frame.md`'s note on the random numbers says matching the
// original does not mean stepping a generator every frame, it means
// stepping it in exactly these places. So the loops below are written
// in the original's order and nothing is hoisted out of them.
#define CONFETTI_COUNT   0x1Fu          // 31
#define CONFETTI_SLOT    57u            // 0x020D021C, the main shadow + 0x1C8
#define CONFETTI_SPREAD  0x20u          // added per item to both axes
#define CONFETTI_TILE    0x474u
#define CONFETTI_PAL     5u             // and three more above it
#define CONFETTI_BOTTOM  0xC4u          // where a piece wraps to the top
#define CONFETTI_FRAMES  0xF0u          // 240
#define CONFETTI_EFFECT  0x66u
#define CONFETTI_HIDDEN  0x200u
#define CONFETTI_ART_1   0x01A9A5D4u
#define CONFETTI_ART_2   0x01AB1034u

static void Confetti5(AaGlobals *g)
{
	AaPort_Transfer(CONFETTI_ART_1, 0x3A00, 0x20, 0x0F);
	AaPort_Transfer(CONFETTI_ART_2, 0xA0, 0x80, 0x0E);
	g->sub_state++;
}

static void Confetti6(AaGlobals *g)
{
	unsigned i;

	for (i = 0; i < CONFETTI_COUNT; ++i) {
		unsigned spread = i * CONFETTI_SPREAD;
		unsigned y = (AaFrame_Random(g) + spread) & 0x7Fu;
		unsigned x = ((AaFrame_Random(g) & 0x1Fu) + spread) & 0xFFu;
		unsigned pal = (AaFrame_Random(g) & 3u) + CONFETTI_PAL;

		g->confetti_y[i] = (uint8_t) y;
		g->confetti_x[i] = (uint8_t) x;
		g->confetti_pal[i] = (uint8_t) pal;
		AaPort_SpriteOam(CONFETTI_SLOT + i, y, x,
		                 CONFETTI_TILE | pal << 12);
	}
	AaSound_Effect(CONFETTI_EFFECT);
	g->sub_state++;
}

static void Confetti7(AaGlobals *g)
{
	unsigned i;

	if (g->state_b2 >= CONFETTI_FRAMES) {
		for (i = 0; i < CONFETTI_COUNT; ++i)
			AaPort_SpriteOam(CONFETTI_SLOT + i, CONFETTI_HIDDEN,
			                 0, 0);
		g->sub_state++;
		return;
	}
	g->state_b2++;
	for (i = 0; i < CONFETTI_COUNT; ++i) {
		unsigned y = g->confetti_y[i] + (AaFrame_Random(g) & 3u);
		unsigned x = g->confetti_x[i];

		if (y >= CONFETTI_BOTTOM)
			y = 0;
		// **Two draws, always** -- the direction and then the step --
		// because the original asks for both on either branch, and
		// the count is what the next item sees.
		if (AaFrame_Random(g) & 1u)
			x = (x + (AaFrame_Random(g) & 3u)) & 0xFFu;
		else
			x = (x - (AaFrame_Random(g) & 3u)) & 0xFFu;
		g->confetti_y[i] = (uint8_t) y;
		g->confetti_x[i] = (uint8_t) x;
		AaPort_SpriteOam(CONFETTI_SLOT + i, y, x,
		                 CONFETTI_TILE | (unsigned) g->confetti_pal[i] << 12);
	}
}

static void State9(AaGlobals *g)
{
	switch (g->sub_state) {
	case 0:
		Verdict0(g);
		break;
	case 1:
		Verdict1(g);
		break;
	case 2:
		Verdict2(g);
		break;
	case 5:
		Confetti5(g);
		break;
	case 6:
		Confetti6(g);
		break;
	case 7:
		Confetti7(g);
		break;
	case 8:
		g->state = (uint8_t) (g->return_state & 0xFFu);
		g->sub_state = (uint8_t) ((g->return_state >> 8) & 0xFFu);
		g->state_b2 = (uint8_t) ((g->return_state >> 16) & 0xFFu);
		g->state_b3 = (uint8_t) ((g->return_state >> 24) & 0xFFu);
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// -- game state 6, the cross-examination -----------------------------------
//
// `state_06` (0x0202E9EC) is a bare dispatch on globals + 9 through the
// six-entry table at 0x020B4598 (notes\docs\frame.md). Transcribed here:
// the entry, the testimony, the stub and the statement's end. `[3]`, the
// "Cross" / "Examination" title card, and `[5]`, the testimony's ending,
// are not, and **what each of them actually wants was got wrong once**,
// so it is written out:
//
//   `[3]`  `sub_02017AA8`, the **second screen's** fade, which is
//          deliberately unported (src\aa_render.h, DIFFERENCES.md);
//          `sub_0203ADD0(7)`, the touch screen's VRAM set-up, which the
//          status strip stands in for; and `sub_0202219C(id, x, y)`,
//          which is `sub_02022038` with a position -- the creator
//          AaAnim_Object already is, wanting only the two coordinates.
//          **Nothing to do with the slides.**
//   `[5]`  `sub_0202D16C`, the panel slide, which the port has not got,
//          and `sub_02017F44`, the *other* copy routine.
//
// `sub_0202C154` is neither: it is the **slide's setter**, and it writes
// exactly what Op1A writes into AaSlide (kind = (a << 1) | (b & 1),
// character, slot). The port has had those fields all along.
#define XE_TITLE_LEFT   0x18u           // "Cross"
#define XE_TITLE_RIGHT  0x19u           // "Examination"
#define XE_PRESS_OBJECT 0x01u
#define XE_EFFECT_MOVE  0x2Bu           // stepping between statements
#define XE_EFFECT_PRESS 0x47u
#define XE_EFFECT_KEY   0x31u           // the menu, and present
#define XE_REQUEST_NEXT 0x47u
#define XE_REQUEST_PREV 0x46u
#define XE_REQUEST_PRESS 0x0Cu
#define XE_FADE_WHITE   3u              // kind 3: from white
#define XE_FADE_LAYERS  0x1Fu
// The four the press sets on the block at 0x020CDEC4.
#define XE_PANEL_TOP    0xE0u
#define XE_PANEL_WIDE   0x100u
#define XE_PRESS_COUNT  0x39u
// The two 16 x 16 sprites the entry puts in the pair of OBJ slots the
// court record's page arrows share (0x3A00 and 0x3A80).
#define XE_ARROW_ART_1  0x01A8CE74u
#define XE_ARROW_ART_2  0x01A8CFF4u

// state6_sub0 (0x0202E910): the entry. Five transfers -- the penalty
// mark's frames and palette re-armed, and two 16 x 16 sprites into the
// pair of OBJ slots the court record's page arrows also use -- then the
// message it began on is saved, the panel block is set up, and it goes
// to `[3]`.
static void Xe0(AaCtx *ctx, AaGlobals *g)
{

	AaPort_Transfer(SCENE_ART_3, 0x3E00, 0x80, 0x0F);
	AaPort_Transfer(SCENE_ART_3, 0x3E00, 0x80, 0x0F);   // twice, as the DS does
	AaPort_Transfer(SCENE_ART_4, 0x60, 0x20, 0x0E);
	AaPort_Transfer(XE_ARROW_ART_1, 0x3A00, 0x80, 0x0F);
	AaPort_Transfer(XE_ARROW_ART_2, 0x3A80, 0x80, 0x0F);
	g->testimony_first = ctx->message;
	g->screen->byte9 = 0;
	g->screen->counter++;
	g->ui2_word4 = XE_PANEL_WIDE;
	g->ui2_byte2 = XE_PANEL_TOP;
	g->ui2_byte0 = 0;
	g->ui2_byte3 = g->ui2_byte2;
	g->sub_state = 3;
}

// state6_sub4 case 1 (0x0202E424): **opcode 0F's consumer**. `byte5a`
// decides whether the window stays up or is put away; `word58` is the
// message to resume at. Then to the testimony, `[1]`.
static void Xe4(AaCtx *ctx, AaGlobals *g)
{
	if (g->state_b2 != 1) {         // cases 0 and 2 are not transcribed
		g->state_trap = 1;
		return;
	}
	if (g->ui2_word4 != 0)
		return;
	if (ctx->byte5a != 0) {
		g->script_on = 1;
		ctx->window_shown = 1;
		g->display->text_scroll_y = 0;
		ctx->halt = 0;
	} else {
		AaFrame_WindowStart(ctx, g, 3);
	}
	AaVm_GoTo(ctx, g, ctx->word58);
	g->ui2_byte2 = XE_PANEL_TOP;
	g->ui2_byte3 = g->ui2_byte2;
	g->ui2_word4 = XE_PANEL_WIDE;
	g->ui2_byte0 = 0;
	g->sub_state = 1;
	g->state_b2 = 0;
}

// state6_sub1 (0x0202E4FC): the testimony. A is next and B previous --
// with Right and Left doing the same -- L presses, R presents, and Start
// is the menu. The guards are the original's: nothing happens while a
// screen fade runs, while the script is not waiting, or while the touch
// screen is busy.
static void Xe1(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned pressed = pad->pressed;

	if (g->fade_kind != 0)
		return;
	if (!(ctx->flags & (AA_CF_IN_WAIT | AA_CF_FIXED_SPEED | AA_CF_HALTED)))
		return;
	if (AaTouch_Busy(g->touch))
		return;

	if ((pressed & AA_KEY_START) && KeyAllowed(g, AA_GF1_BIT11)) {
		AaState_Suspend(ctx, g);
		AaSound_Effect(XE_EFFECT_KEY);
		return;
	}
	if (pressed & (AA_KEY_A | AA_KEY_RIGHT)) {
		AaTouch_Request(g->touch, XE_REQUEST_NEXT, g->lives);
		AaSound_Effect(XE_EFFECT_MOVE);
		AaVm_GoTo(ctx, g, ctx->next_message);
		return;
	}
	if (pressed & (AA_KEY_B | AA_KEY_LEFT)) {
		unsigned back = (unsigned) (ctx->message - 1);

		// **The first statement has no previous**: the entry saved
		// where the testimony began, and this is the test.
		if (back == g->testimony_first)
			return;
		AaTouch_Request(g->touch, XE_REQUEST_PREV, g->lives);
		AaSound_Effect(XE_EFFECT_MOVE);
		AaVm_GoTo(ctx, g, back);
		return;
	}
	if (pressed & AA_KEY_L) {
		// **Only a statement opcode 0F gave a message to can be
		// pressed.** The microphone shout reaches the same branch on
		// the DS and the port has no microphone (docs\input.md: every
		// shout site has a button beside it), so L alone does it.
		if (ctx->word58 == 0)
			return;
		AaAnim_Object(g, XE_PRESS_OBJECT, 0);
		AaSound_Effect(XE_EFFECT_PRESS);
		g->fade_kind = XE_FADE_WHITE;
		g->fade_period = 1;
		g->fade_step = 4;
		g->fade_counter = 0;
		g->fade_layers = XE_FADE_LAYERS;
		AaPort_Fade(XE_FADE_WHITE, XE_FADE_LAYERS);
		g->ui2_word4 = XE_PANEL_WIDE;
		g->ui2_byte2 = XE_PANEL_TOP;
		g->ui2_byte1 = XE_PRESS_COUNT;
		g->ui2_byte3 = g->ui2_byte2;
		g->script_on = 0;
		ctx->window_shown = 0;
		AaPort_NameTag(0, 0);
		g->sub_state = 4;
		g->state_b2 = 1;
		AaTouch_Request(g->touch, XE_REQUEST_PRESS, g->lives);
		return;
	}
	if (pressed & AA_KEY_R) {
		// Present: the court record, opened **to present**, which is
		// what state_b3 = 1 tells it. The state to come back to goes
		// where it always goes (globals + 0x0C).
		AaSound_Effect(XE_EFFECT_KEY);
		g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
		                              g->state_b2 << 16 | g->state_b3 << 24);
		g->state = 7;
		g->sub_state = 0;
		g->state_b2 = 0;
		g->state_b3 = 1;
	}
}

// sub_0202219C(id, x, y): `sub_02022038(id, x, y, 0)`, which is the
// creator AaAnim_Object already is with a position instead of the
// record's own. Expressed as the creation and the two coordinates,
// because that is what it amounts to.
static AaObject *XeObjectAt(AaGlobals *g, unsigned id, int x, int y)
{
	AaObject *obj = AaAnim_Object(g, id, 0);

	if (obj) {
		obj->x = (int16_t) x;
		obj->y = (int16_t) y;
	}
	return obj;
}

// state6_sub3 (0x0202EA14): **the title card.** "Cross" (object 0x18)
// comes in from the left and "Examination" (0x19) from the right, they
// meet in the middle, the joined card (0x15) plays its twelve frames,
// and then the two words come back stacked at the centre and rise.
// Every number is the original's; the art was named by rendering it
// (notes\docs\frame.md).
#define XE_CARD_STEP    10              // pixels a frame, toward the middle
#define XE_CARD_MIDDLE  0x80
#define XE_CARD_RISE    7               // pixels a frame, once it is joined
#define XE_CARD_Y_EN    0x3Au           // 58; Japanese is 0x4C
#define XE_CARD_JOINED  0x15u
#define XE_EFFECT_CARD  0x53u
#define XE_TOUCH_READY  4u              // the record's byte 0, before it starts
#define XE_TOUCH_RISEN  3u              // and byte 3, before the words rise

static void Xe3(AaGlobals *g)
{
	AaObject *left, *right, *joined;

	switch (g->state_b2) {
	case 0:
		if (g->touch->state[g->touch->depth] != XE_TOUCH_READY)
			return;
		AaAnim_Object(g, XE_TITLE_LEFT, 0);
		AaAnim_Object(g, XE_TITLE_RIGHT, 0);
		AaSound_Effect(XE_EFFECT_CARD);
		g->state_b2++;
		break;
	case 1:
		left = AaAnim_Find(g, XE_TITLE_LEFT);
		right = AaAnim_Find(g, XE_TITLE_RIGHT);
		if (!left || !right)
			return;
		left->x = (int16_t) (left->x + XE_CARD_STEP);
		left->flags |= AA_OF_DRAWN;
		right->x = (int16_t) (right->x - XE_CARD_STEP);
		right->flags |= AA_OF_DRAWN;
		if (left->x < XE_CARD_MIDDLE)
			return;
		// sub_02017E54(3, 1, 8, 0x1F). The original's second call is
		// sub_02017AA8, the **second screen's** fade, which this port
		// has not got (src\aa_render.h, DIFFERENCES.md); and
		// sub_0203ADD0(7) sets the touch screen's VRAM up, which the
		// status strip stands in for.
		g->fade_kind = XE_FADE_WHITE;
		g->fade_period = 1;
		g->fade_step = 8;
		g->fade_counter = 0;
		g->fade_layers = XE_FADE_LAYERS;
		AaPort_Fade(XE_FADE_WHITE, XE_FADE_LAYERS);
		AaAnim_Remove(left);
		AaAnim_Remove(right);
		AaAnim_Object(g, XE_CARD_JOINED, 0);
		g->state_b2++;
		break;
	case 2:
		if (g->fade_kind != 0)
			return;
		g->state_b2++;
		break;
	case 3:
		joined = AaAnim_Find(g, XE_CARD_JOINED);
		if (joined) {
			if (joined->flags & AA_OF_PLAYING)
				return;         // its twelve frames are not done
			AaAnim_Remove(joined);
			// The original picks 0x3A or 0x4C off the language
			// byte; this port is **English only** (DIFFERENCES.md,
			// Content), so it is always 0x3A -- which is also the
			// animation records' own default y for all three of
			// these objects, and that is the check on the branch.
			XeObjectAt(g, XE_TITLE_LEFT, XE_CARD_MIDDLE, XE_CARD_Y_EN);
			XeObjectAt(g, XE_TITLE_RIGHT, XE_CARD_MIDDLE, XE_CARD_Y_EN);
			return;
		}
		if (g->touch->state_b3[g->touch->depth] == XE_TOUCH_RISEN)
			g->state_b2++;
		break;
	case 4:
		left = AaAnim_Find(g, XE_TITLE_LEFT);
		right = AaAnim_Find(g, XE_TITLE_RIGHT);
		if (left) {
			left->y = (int16_t) (left->y - XE_CARD_RISE);
			left->flags |= AA_OF_DRAWN;
		}
		if (right) {
			right->y = (int16_t) (right->y - XE_CARD_RISE);
			right->flags |= AA_OF_DRAWN;
		}
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// state6_sub5 (0x0202E110): **the testimony's ending.** A timed
// sequence, counted down on the block's byte 1: a fade, forty-six
// frames, the character sliding off, the window away, twenty more.
//
// Case 3's tail branches on `ctx[0x5F]`, which has **not been read**, so
// it traps there rather than guessing what comes after.
#define XE_END_WAIT_1   0x2Eu
#define XE_END_WAIT_2   0x14u
#define XE_SLIDE_CHAR   2u              // sub_0202C154(0, 1, 2, 0x0B)
#define XE_SLIDE_SLOT   0x0Bu
#define XE_SLIDE_ART    0x021F2F00u     // the character slide's graphics

static void Xe5(AaCtx *ctx, AaGlobals *g)
{
	switch (g->state_b2) {
	case 0:
		if (g->ui2_byte1 != 0) {
			g->ui2_byte1--;
			break;
		}
		g->fade_kind = XE_FADE_WHITE;
		g->fade_period = 1;
		g->fade_step = 4;
		g->fade_counter = 0;
		g->fade_layers = XE_FADE_LAYERS;
		AaPort_Fade(XE_FADE_WHITE, XE_FADE_LAYERS);
		g->ui2_byte1 = XE_END_WAIT_1;
		g->state_b2++;
		break;
	case 1:
		if (g->ui2_byte1 != 0) {
			g->ui2_byte1--;
			break;
		}
		// sub_0202C154(0, 1, 2, 0x0B): the **slide's setter**, which
		// writes what opcode 1A writes -- kind = (0 << 1) | 1.
		g->slide->kind = 1;
		g->slide->character = XE_SLIDE_CHAR;
		g->slide->slot = XE_SLIDE_SLOT;
		// sub_02017F44 here where [4] sends the same block through
		// sub_02019878: two copy routines, one piece of art.
		AaPort_Transfer(XE_SLIDE_ART, 0x1E, 0x1F, 1);
		AaFrame_WindowStart(ctx, g, 4);
		g->state_b2++;
		break;
	case 2:
		if (g->ui2_word4 != 0)
			return;
		g->ui2_byte1 = XE_END_WAIT_2;
		g->state_b2++;
		break;
	case 3:
		if (g->ui2_byte1 != 0) {
			g->ui2_byte1--;
			break;
		}
		g->ui2_byte2 = XE_PANEL_TOP;
		g->ui2_byte3 = g->ui2_byte2;
		g->ui2_word4 = XE_PANEL_WIDE;
		g->ui2_byte0 = 0;
		// **`ctx + 0x5F` is `+0x5A` again**, for the ending: set, the
		// window stays up; clear, it is slid in.
		if (ctx->byte5f != 0) {
			g->script_on = 1;
			ctx->window_shown = 1;
			g->display->text_scroll_y = 0;
			ctx->halt = 0;
		} else {
			AaFrame_WindowStart(ctx, g, 3);
		}
		// And **the state the cross-examination interrupted comes
		// back**, out of globals + 0x0C -- the fourth place that word
		// is seen doing this job: the evidence opcode saves there
		// going into state 8, state 7's `[2]` restores from it, the
		// testimony saves there to present, and this puts it back.
		g->state = (uint8_t) (g->return_state & 0xFFu);
		g->sub_state = (uint8_t) ((g->return_state >> 8) & 0xFFu);
		g->state_b2 = (uint8_t) ((g->return_state >> 16) & 0xFFu);
		g->state_b3 = (uint8_t) ((g->return_state >> 24) & 0xFFu);
		break;
	default:
		g->state_trap = 1;
		break;
	}
	PenaltyPanel(ctx, g, 0);
}

static void State6(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	switch (g->sub_state) {
	case 0:
		Xe0(ctx, g);
		break;
	case 1:
		Xe1(ctx, g, pad);
		break;
	case 2:
		break;                  // 0x0202E4F8, a stub
	case 3:
		Xe3(g);
		break;
	case 4:
		Xe4(ctx, g);
		break;
	case 5:
		Xe5(ctx, g);
		break;
	default:
		// [3] and [5]; what each wants is listed above this routine.
		g->state_trap = 1;
		break;
	}
}

// state7_sub7 (0x020311C0), **which was written off as a stub here and
// is the record presenting an item**.
//
// Only `[4]`, `[5]` and `[8]` of the table are four-byte stubs. `[7]` is
// a real routine, `f(globals, record)` like its siblings, switching four
// ways on globals + 0x0A. Case 0:
//
//     sub_02022328(4);        // create animation object 4
//     sub_020258F4(0x37);     // an effect
//     *(uint8_t *) 0x020CDEC5 = 6;
//     if (sub_0202327C(0x45)) sub_02021440(...);
//     if (sub_0202327C(0x46)) sub_02021440(...);
//
// **Animation 4 is "Take That!"** -- red letters on a white star, twelve
// pieces over the whole 256 x 192 (slot 0x214, pair 164, which the pack
// already carries). Rendering it is what settled that
// (`aa_anim.py --sheet 0x214`).
//
// **It was read here as the court record's panel, and it is not.** The
// reasoning that went wrong is worth keeping: a full-screen object,
// created by the record's own state, while the record is on screen, read
// as the backdrop the record had been drawing on black for want of. The
// piece extents said "full screen"; they do not say what the picture is,
// and the one cheap check -- draw it -- came last instead of first.
//
// So this sub-state is the record **presenting** the item the cursor is
// on, which is what B on its list screen asks for (`0x02047508`), and
// which is why the same case fires an effect and takes the answer banner
// down. The panel is still unfound.
//
// Cases 1-3 of the switch are not transcribed: they are the other ways
// the screen is entered, and nothing the port drives reaches them yet.
#define PRESENT_EFFECT  0x37u
#define BANNER_ANSWER   0x45u
#define BANNER_ARROWS   0x46u

static void Screen7Present(AaGlobals *g)
{
	AaObject *obj;

	// The switch is on globals + 0x0A, which is `state_b2`: the third
	// byte of the same packed word as the state and its sub-state.
	if (g->state_b2 != 0) {         // cases 1-3, not transcribed
		g->state_trap = 1;
		return;
	}
	AaAnim_Object(g, AA_ANIM_TAKE_THAT, 0);
	AaSound_Effect(PRESENT_EFFECT);
	obj = AaAnim_Find(g, BANNER_ANSWER);
	if (obj)
		AaAnim_Remove(obj);
	obj = AaAnim_Find(g, BANNER_ARROWS);
	if (obj)
		AaAnim_Remove(obj);
}

// state7_sub1 (0x02031978): the record is up and waiting.
//
//     if (sub_0203BE18()) return;                 // the touch screen is busy
//     if (pressed & A) {
//             if (!sub_02036BA4(0, 0, 0x100, 0xC0)) {
//                     globals[9] = 8;
//                     sub_0203BE50(0x1A);
//                     return;
//             }
//     }
//     if (globals[0x0B] != 1) return;
//     if ((uint8_t) globals[0x0C] == 4) return;
//     sub_0202D16C(globals, 0x020CDEC4, 1);       // the penalty panel
//
// Two of those lines are worth spelling out.
//
// **`globals[0x0C] == 4` is the state the record interrupted**, read as
// a byte -- the low byte of the packed word every handler saves there
// -- and 4 is the investigation. So the penalty bar is a trial thing:
// open the record while examining a room and no bar is drawn. That is
// also the tenth independent sighting of what `return_state` holds, and
// the first that reads it as a *state number* rather than restoring it
// whole.
//
// **The A branch has no counterpart here.** `sub_02036BA4(0, 0, 0x100,
// 0xC0)` asks whether the stylus is on the record's own screen, and the
// port has neither a stylus nor a second screen: the record is in the
// view and the pad drives it (DIFFERENCES.md, D6). Sub-state 8 is a
// `bx lr` in the original, so what A really does is hand over to the
// touch screen's own code -- the list, the cursor and the tabs -- which
// is M6's work and not ported. Until it is, A is not offered.
//
// What **is** offered is the exit, which D6 settles: **B leaves the
// screen**, by going to sub-state 2.
//
// **That path is the port's own.** state7_sub2 is the routine that puts
// the interrupted state back, but nothing in the original reaches it:
// all five packed writes that enter game state 7 enter at sub-state 0,
// all four `globals[9] = 2` writes in the ARM9 are gated on
// `globals[8] == 8` -- game state 8, the pop-up -- and the record's own
// Back plate sets `globals[9] = 1` and pops the **touch screen stack**
// (sub_02091B18, notes\docs\frame.md).
//
// The reason is that **the original never restores the saved word: it
// writes where it is going.** sub_02031514 leaves with `globals[8] =
// 0x0707` to present, or `0x104` -- state 4, sub-state 1 -- to go back
// to the investigation, each chosen by which way the record was
// entered. state7_sub2 is the general answer to a question the DS
// always knows the answer to.
//
// So the port's B is a *more general* exit than the original has, and
// from the investigation it lands in the same place: `return_state`
// holds state 4's own packed word, which is what 0x104 spells.
// DIFFERENCES.md.
//
// **Now that the list is transcribed** (src/aa_touch_record.c,
// 2026-09-23) the exit is the original's own: the list's mode 2 puts
// the saved word back whole on B or the Back plate (0x020957E4), and
// the port's B-to-sub-state-2 door is closed again. A is the
// original's too: with no stylus on the screen -- there never is one
// -- it hands over with request 0x1A, which the list answers by opening
// the detail.
#define SCREEN7_HANDED_OVER 8
#define SCREEN7_REQUEST_OPEN 0x1Au
#define SCREEN7_STATE_INVESTIGATION 4

static void Screen7Wait(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	if (AaTouch_Busy(g->touch))
		return;
	if (pad->pressed & AA_KEY_A) {
		/* !sub_02036BA4(0, 0, 0x100, 0xC0): the pen is never down */
		g->sub_state = SCREEN7_HANDED_OVER;
		AaTouch_Request(g->touch, SCREEN7_REQUEST_OPEN, g->lives);
		return;
	}
	if (g->state_b3 != 1)
		return;
	if ((g->return_state & 0xFFu) == SCREEN7_STATE_INVESTIGATION)
		return;
	PenaltyPanel(ctx, g, 1);
}

// state7_sub2 (0x02031500), four instructions:
//
//     globals[8] = globals[0x0C];
//
// -- the packed state the record interrupted, put back whole. Not the
// state number alone: the sub-state, b2 and b3 go back with it, which is
// why the screen returns to the exact frame it took over.
static void Screen7Leave(AaGlobals *g)
{
	g->state = (uint8_t) (g->return_state & 0xFFu);
	g->sub_state = (uint8_t) ((g->return_state >> 8) & 0xFFu);
	g->state_b2 = (uint8_t) ((g->return_state >> 16) & 0xFFu);
	g->state_b3 = (uint8_t) ((g->return_state >> 24) & 0xFFu);
}

// state7_sub3 (0x02031440): the slide, and the marks.
//
//     if (globals[0x0B] == 2 && (int8_t) rec[2] > 8)
//             <a scroll register at 0x020D01F4 + 2>
//     sub_0201AD88(rec);              // AaScreen_Step
//     sub_02030C68(rec);              // the "!" and "?"
//     if ((int8_t) rec[1] == 0) {
//             rec[0x0C] |= 4;
//             rec[0x0C] &= ~2;
//             globals[9] = rec[0x0F];
//     }
//
// The scroll register is the original's own hardware and has no
// counterpart: `rec->ring` is the tilemap row the port composites from,
// not a register to nudge. The rest is exact.
//
// `rec->step` reaching nought is the slide having stopped, and that is
// when the marks are turned on and the screen hands to whatever
// `rec->next_state` names.
static void Screen7Slide(AaGlobals *g)
{
	AaScreen *rec = g->screen;

	AaScreen_Step(g, rec);
	AaScreen_Marks(g, rec);
	if (rec->step == 0) {
		rec->flags0c = (uint8_t) ((rec->flags0c | AA_SCREEN_MARKS)
		                          & ~AA_SCREEN_SLIDING);
		g->sub_state = rec->next_state;
	}
}

// sub_02030C68: the two marks at either end of the record, OAM 34 and
// 35. Their art is tiles 124 and 125 -- a blue "!" and a blue "?", which
// is what they are, rendered before being named (notes\docs\frame.md) --
// and they are drawn only while the record holds more than one item.
//
//     if (rec[0x0C] & 4) {
//             oam[34] = (rec[0x0E] > 1) ? y 0x30 : hidden;  x 0x00
//             oam[35] = (rec[0x0E] > 1) ? y 0x30 : hidden;  x 0xE0
//     } else
//             both hidden;
//
// The port draws them from the pack (AA_PACK_MARK_BANG / _QUERY) rather
// than from OAM, like the rest of this screen.
#define SCREEN_MARK_Y     0x30
#define SCREEN_MARK_LEFT  0x00
#define SCREEN_MARK_RIGHT 0xE0

void AaScreen_Marks(AaGlobals *g, const AaScreen *rec)
{
	int show = (rec->flags0c & AA_SCREEN_MARKS) && rec->shown > 1;

	(void) g;
	AaPort_ScreenMark(0, show, SCREEN_MARK_LEFT, SCREEN_MARK_Y);
	AaPort_ScreenMark(1, show, SCREEN_MARK_RIGHT, SCREEN_MARK_Y);
}

// state_07 (0x02031AB4): through the table at 0x020B4764. Sub-states 4, 5
// and 8 are `bx lr` in the original -- deliberately empty, so they return
// rather than trap. Eight is where sub-state 1 sends A, and it waits
// there for the screen's own code.
static void State7(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	switch (g->sub_state) {
	case 0:
		Screen7Enter(g);
		break;
	case 1:
		Screen7Wait(ctx, g, pad);
		break;
	case 2:
		Screen7Leave(g);
		break;
	case 3:
		Screen7Slide(g);
		break;
	case 4:
	case 5:
	case 8:
		break;
	case 6:
		Screen7Load(g);
		break;
	case 7:
		Screen7Present(g);
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// sub_0201AD88: a frame of the screen. It does nothing at all while a
// screen fade is running (globals + 0x46), and otherwise runs whichever
// slide rec->slide names through the table at 0x020B3B8C. Entry 0 of that
// table is a stub, so slide 0 is "not moving".
void AaScreen_Step(AaGlobals *g, AaScreen *rec)
{
	if (g->fade_kind != 0)
		return;
	if (rec->slide != 0)
		AaScreen_Slide(rec);
}

// state8_sub1 (0x02031078): the pop-up is up; wait, then bring the music
// back. Three tests in a row, any of which ends the frame, and the last is
// what makes the ramp happen once rather than every frame.
#define POPUP_MUSIC_BACK   0x100        // full; AaSound_MusicRamp halves it
#define POPUP_MUSIC_FRAMES 30

static void Popup8Wait2(AaCtx *ctx, AaGlobals *g)
{
	AaScreen *rec = g->screen;

	AaScreen_Step(g, rec);
	AaScreen_Sprites(rec);

	if (rec->step != 0)             // still sliding
		return;
	if ((ctx->flags & 1) == 0)      // the script has not got there yet
		return;
	if (g->state_b2 != 0)           // done already
		return;
	AaSound_MusicRamp(g->sound, POPUP_MUSIC_BACK, POPUP_MUSIC_FRAMES);
	g->state_b2 = 1;
}

// state8_sub2 (0x02030EC8): take it down and put back what it borrowed.
//
// The art it restores is the **penalty mark's** (0x01A8D174 and its
// palette) plus a third piece, and for a return to game state 5 that
// state's own banner sheet -- which is why those transfers appear in two
// places. The pop-up can interrupt either, and has to leave it as found.
#define POPUP_PENALTY_AT   0x01A8D174u
#define POPUP_PENALTY_PAL  0x01AB0BB4u
#define POPUP_THIRD_AT     0x01C043B4u
#define POPUP_S5_SHEET     0x01A961F4u  /* English; see state 5 */
#define POPUP_S5_PAL       0x01AB0D34u
#define SCENE_POPUP_BIT    0x04u
#define DISPLAY_POPUP_BIT  0x400u

static void Popup8Down(AaGlobals *g)
{
	AaScreen *rec = g->screen;

	AaScreen_Step(g, rec);
	AaScreen_Sprites(rec);
	if (rec->step != 0)
		return;

	AaScreen_Hide();
	g->scene->flags &= (uint8_t) ~SCENE_POPUP_BIT;
	g->display->flags &= ~DISPLAY_POPUP_BIT;

	// globals + 8 = globals + 0xC: the whole state word at once.
	g->state = (uint8_t) g->return_state;
	g->sub_state = (uint8_t) (g->return_state >> 8);
	g->state_b2 = (uint8_t) (g->return_state >> 16);
	g->state_b3 = (uint8_t) (g->return_state >> 24);

	if (g->state == 4)              // the investigation reloads its own
		return;

	AaPort_Transfer(POPUP_PENALTY_AT, 0xE300, 0x80, 0x0F);
	AaPort_Transfer(POPUP_PENALTY_PAL, 0x60, 0x20, 0x0E);
	AaPort_Transfer(POPUP_THIRD_AT, 0xC0, 0x20, 0x0E);

	if (g->state == 5) {
		// English only, as state 5 itself is (DIFFERENCES.md).
		AaPort_Transfer(POPUP_S5_SHEET, 0x3A00, 0x800, 0x0F);
		AaPort_Transfer(POPUP_S5_PAL, 0xA0, 0x20, 0x0E);
	}
}

// sub_02030A3C(item): the item's art. Two pieces, both indexed out of the
// record table at 0x020AB048 by tools/aa_item_gen.py:
//
//   the icon     0x820 bytes -- 0x20 of palette to 0x20 in slot 0x0E,
//                then 0x800 of tiles to 0x1800 in slot 0x0F;
//   the picture  compressed, unpacking to exactly 0x1000, which the
//                generator checks for all 107 items.
#define ITEM_PAL_TO     0x20
#define ITEM_TILES_TO   0x1800
#define ITEM_PIC_TO     0x2000
#define ITEM_PIC_LEN    0x1000
#define ITEM_LAST_PAL   0x01AB13B4u

void AaScreen_ItemArt(unsigned item)
{
	const AaItemArt *art;

	if (item >= AA_ITEMS)
		return;                 // the original indexes without checking
	art = &aa_item_art[item];
	AaPort_Transfer(art->icon, ITEM_PAL_TO, 0x20, 0x0E);
	AaPort_Transfer(art->icon + 0x20, ITEM_TILES_TO, 0x800, 0x0F);
	AaPort_TransferPacked(art->picture, art->packed_len, ITEM_PIC_TO,
	                      ITEM_PIC_LEN, 0x0F);
	AaPort_Transfer(ITEM_LAST_PAL, 0x40, 0x20, 0x0E);
}

// state8_sub0 (0x020310FC): the pop-up goes up.
#define POPUP_ART_1     0x01A817D4u     /* sub_02030D60's three */
#define POPUP_ART_2     0x01A817F4u
#define POPUP_ART_3     0x01A807B4u
#define POPUP_REQUEST   0x18
#define POPUP_EFFECT    0x0F
#define POPUP_DUCK_FRAMES 4
#define POPUP_SLIDE_KIND 1              /* up from row 0 */
#define POPUP_SLIDE_STEP 0x0C
#define POPUP_FORCED_SHOW 3             /* globals + 0xB: the list's forced show */

static void Popup8Up(AaGlobals *g)
{
	AaPort_TilemapClear(0);         // 0x800 halfwords at 0x020D5580
	AaPort_DisplayPreset(3);

	g->scene->flags |= SCENE_POPUP_BIT;
	g->display->flags |= DISPLAY_POPUP_BIT;
	g->display->layer2_y = 0;
	g->display->layer2_x = 8;

	// sub_02030D60: the slide up started, then the pop-up's own art,
	// three transfers.
	AaScreen_SlideStart(g->screen, POPUP_SLIDE_KIND, POPUP_SLIDE_STEP);
	AaPort_Transfer(POPUP_ART_1, 0x20, 0x20, 0x11);
	AaPort_Transfer(POPUP_ART_2, 0x1000, 0x460, 0x14);
	AaPort_Transfer(POPUP_ART_3, 0x40, 0x20, 0x0E);

	AaScreen_ItemArt(g->popup_item);

	// Duck the music. The original passes globals.s16[0x3A] >> 1, and
	// AaSound_MusicRamp halves again -- that second halving is
	// sub_020253D4's own, so both belong.
	AaSound_MusicRamp(g->sound, (unsigned) (g->music_level >> 1),
	                  POPUP_DUCK_FRAMES);
	AaSound_Effect(POPUP_EFFECT);

	// globals + 0xB, before the request: the game state's own fourth
	// byte, which the record's list reads as "a forced show" and the
	// screen under it as "hand the pop-up on" (0x0205287C, 0x020505AC's
	// mode 4, sub_02059464's mode 0). The port wrote this into the
	// penalty count until 2026-09-23, so the list never took the path.
	g->state_b3 = POPUP_FORCED_SHOW;
	AaTouch_Request(g->touch, POPUP_REQUEST, g->lives);
	g->sub_state = 3;
	g->state_b2 = 0;
}

// state8_sub3 (0x02030E70): the pop-up waits for the court record's list.
// It advances on the screen, not on a timer: all three bytes of the touch
// machine's record at the current depth have to read 0x0B, 0 and 1.
#define RECORD_LIST_STATE   0x0B

static void Popup8Wait(AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned d = t->depth;

	if (t->state[d] != RECORD_LIST_STATE)
		return;
	// Now that the three bytes have names: the record's screen, in
	// **mode 0, phase 1** (notes\docs\input.md).
	if (t->mode[d] != 0 || t->phase[d] != 1)
		return;
	g->sub_state = 1;
	g->state_b2 = 0;
}

// state_08 (0x02031A70): sets bit 2 of the scene record and dispatches
// through 0x020B4718. The order is 0 -> 3 -> 1 -> 2, because sub-state 0
// ends by writing 3.
static void State8(AaCtx *ctx, AaGlobals *g)
{
	switch (g->sub_state) {
	case 0:
		Popup8Up(g);
		break;
	case 1:
		Popup8Wait2(ctx, g);
		break;
	case 2:
		Popup8Down(g);
		break;
	case 3:
		Popup8Wait(g);
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// state_02 (0x02036410), sub-state 0: a full-screen panel goes up. Four
// sub-states in the original; this is the one that is wholly traced.
//
// It is the **third** customer of the tilemap buffer game state 8's slide
// scrolls, after the court record and the pop-up, and it uses the same two
// transfer slots the pop-up's art loader does -- which is the argument for
// the renderer buying that surface once (notes/docs/render.md).
#define S2_TILES_AT     0x01A97AF4u     // /data.bin, not the ROM image
#define S2_TILES_LEN    0x2E0
#define S2_TILES_SLOT   0x14
#define S2_PAL_AT       0x01AB0FB4u
#define S2_PAL_LEN      0x20
#define S2_PAL_SLOT     0x11
#define S2_BLEND_ALPHA  0x071Fu
#define S2_BLEND_CTRL   0x1Fu
#define S2_DISPLAY_FLAGS 0x00211D10u
#define S2_SCENE_FLAGS  0x0Du

static void State2(AaGlobals *g)
{
	if (g->sub_state != 0) {
		g->state_trap = 1;      // 1 to 3 are not read yet
		return;
	}
	AaPort_Transfer(S2_TILES_AT, 0x1000, S2_TILES_LEN, S2_TILES_SLOT);
	AaPort_Transfer(S2_PAL_AT, 0x20, S2_PAL_LEN, S2_PAL_SLOT);
	AaPort_TilemapClear(0);         // 0x800 halfwords at 0x020D5580

	g->display->layer2_y = 0;       // +0x12
	g->display->layer2_x = 8;       // +0x10
	AaPort_DisplayPreset(3);
	g->display->blend_alpha = S2_BLEND_ALPHA;
	g->display->blend_control = S2_BLEND_CTRL;
	g->display->flags = S2_DISPLAY_FLAGS;
	g->scene->flags = S2_SCENE_FLAGS;

	g->sub_state++;
	g->state_b2 = 0;
}

// state_05 (0x0202EEDC): a banner, of the kind the testimony's title card
// is. Four sub-states; 0 and 2 are the two that are wholly read.
//
// **Its art is what game state 8's pop-up restores** when it returns to
// state 5 -- same sources, same destinations, same slots -- because the
// pop-up can interrupt this state and has to leave it as it found it.
#define S5_SHEET_AT     0x01A961F4u     // English; see below
#define S5_SHEET_LEN    0x800
#define S5_PAL_AT       0x01AB0D34u
#define S5_PAL_LEN      0x20

static void State5(AaGlobals *g)
{
	switch (g->sub_state) {
	case 0:
		// The original branches on globals + 4, the language byte, and
		// loads 0x01A959F4 / 0x01AB0D14 when it is 0. **This port is
		// English only** (DIFFERENCES.md, Content), so the Japanese arm
		// is not transcribed rather than transcribed and never taken.
		AaPort_Transfer(S5_SHEET_AT, 0x3A00, S5_SHEET_LEN, 0x0F);
		AaPort_Transfer(S5_PAL_AT, 0xA0, S5_PAL_LEN, 0x0E);
		g->ui2_byte1 = 0;
		g->sub_state = 3;
		break;
	case 2:
		// It hides one sprite by writing 0x200 into 0x020D0154 + 0x10.
		// **That is not a second screen**, which is what this said at
		// first: 0x020D0154 is the main shadow 0x020D0054 **plus 32
		// entries**, as the penalty bar proves -- its marks live at
		// 0x020D0154 + 4*8, which is entry 36, exactly
		// PENALTY_FIRST_SLOT above. So +0x10 is entry 34, a real sprite
		// this port has.
		AaPort_HideSprite(34);
		g->state = 3;
		g->sub_state = 1;
		g->state_b2 = 0;
		g->state_b3 = 0;
		break;
	default:
		g->state_trap = 1;      // 1 and 3 are not read yet
		break;
	}
}

// sub_02019490's dispatch, the table at 0x020B3B2C.

void AaState_Run(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	switch (g->state) {
	case 3:
		State3(ctx, g, pad);
		break;
	case 4:
		AaState_Investigation(ctx, g, pad);
		break;
	case 2:
		State2(g);
		break;
	case 5:
		State5(g);
		break;
	case 6:
		State6(ctx, g, pad);
		break;
	case 7:
		State7(ctx, g, pad);
		break;
	case 8:
		State8(ctx, g);
		break;
	case 9:
		State9(g);
		break;
	case 10:
		AaState_Menu(ctx, g);
		break;
	case 12:
		State12(g);
		break;
	case 13:
		AaState_PartStart(ctx, g, pad);
		break;
	default:
		g->state_trap = 1;
		break;
	}
}
