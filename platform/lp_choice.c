// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The choice screen's answers.**
//
// Decision D13 (answered by the user 2026-09-22): the DS puts the
// question text and the 256 x 24 "Select your answer" bar on the top
// screen -- the bar sliding up out of the bottom edge into lines 168-192
// as the text rises -- and the two or three answers on the **touch
// screen**, with two arrows at the ends of the bar bobbing down off the
// bottom edge to send the eye there.
//
// The port puts the answers in the view above the bar, and **does not
// draw the arrows at all**: with the answers in the same view they would
// point at something already in front of the player. Object 0x46 is
// never created.
//
// ## What is the original's and what is not
//
// The original's, unchanged:
//
//   * the answers' own art -- 256 x 32, 4bpp, the words drawn into the
//     image, index 0 transparent (there is no text for them anywhere
//     else in the game, so the port has none either);
//   * **y 57 and 119** for a choice of two, which is exactly where
//     sub_0203A7DC's table at 0x020B4848 puts them;
//   * the leaving sequence of `sub_0203A070`, step for step: a frame
//     for the highlight; the blink over 20 frames, hidden while
//     `counter % 10 < 6`, and a frame at 20; one frame with the others
//     hidden and the chosen one shown; then the chosen one **sliding up
//     8 pixels a frame until its y would be at or above -32** -- counted
//     on the DS's own y for that answer, so that from the confirming
//     press to the jump is the same number of frames it is on the DS
//     whatever the port's grid puts it at (two frames short, and the
//     slide by the grid's y, until 2026-10-26).
//
// Changed, and in DIFFERENCES.md:
//
//   * **the whole grid, which is decision D14.** The DS keeps the
//     dialogue box up through a choice -- ref-ds-touch-03.png, the
//     nameplate and both lines of the question inside it -- and on one
//     screen the box, the answers and the bar share 192 lines:
//
//         8..71     the box, the question inside it
//         72..168   the answers
//         168..192  "Select your answer"
//
//     So a choice of **three** is y 72, 104, 136, 32 apart where the DS
//     is 44; and a choice of **two** is y 72 and 136, where D13 had kept
//     the DS's own 57 and 119 for 107 of the 163 choices in cases 1-4.
//     57 is inside the risen box, so it could not stay. The two counts
//     share one grid, the pair taking its outer slots;
// Nothing else is. **The cursor is the original's own again** (D15): the
// selection is the gold palette, which is what `ref-ds-touch-03.png`
// shows and what the pack has carried all along. The port's stand-in
// triangle is gone.
//
// ## The palette, and the gold answer (D15)
//
// All 284 answer images in cases 1-4 share **one** 16-colour palette,
// measured rather than assumed (tools/aa_pack_gen.py asserts it), so it
// travels once and lands in one bank.
//
// **And the original marks the chosen answer by swapping that palette for
// a second, gold one.** Every answer block carries five palettes and the
// selection draws in palette 1; no sprite, no extra art, and all five are
// already baked (AA_CHOICE_PAL_ON). So the port needs **two** banks
// while a choice is up -- one plain, one gold, both on screen together --
// and reserves the top two with LP_AnimReserveBanks(2).
//
// That is what took the cast's banks from three to four (decision D15,
// lp_anim.h). The four things wanting sixteen colours during a choice are
// the character, held on its idle frame by opcode 65; the answers plain;
// the answers gold; and the "Select your answer" bar, whose art resolves
// to eleven colours of its own and shares nothing with the answers'
// greyscale ramp. With three banks the bar was counted as a clash and not
// drawn at all.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_screen.h"
#include "aa_touch.h"
#include "aa_vm.h"

#include "lp_anim.h"
#include "lp_choice.h"
#include "lp_fade.h"
#include "lp_platform.h"
#include "lp_video.h"
#include "lp_mouse.h"

#define MAX_ANSWERS 3u
#define W           256u
#define H           32u
#define BYTES       (W * H / 2u)        // 0x1000, 4 bits a pixel

// sub_0203A070's own numbers.
#define BLINK_FRAMES  20u
#define BLINK_PERIOD  10u
#define BLINK_HIDDEN   6u               // hidden while counter % 10 < 6
#define SLIDE_STEP     8                // pixels a frame, upward
#define SLIDE_END    (-32)              // until y is at or above this

// **The cursor is a palette, and finding that retired two stand-ins.**
//
// This file used to mark the selection with a triangle of its own, under
// a comment that said what the DS draws round the chosen answer "has not
// been found". It had been found and not recognised: every answer block
// in the pack carries **five palettes**, and the selection is drawn in
// palette 1, which is gold. `ref-ds-touch-03.png` shows exactly that --
// a gold plate, not a frame round a grey one -- and the pack has carried
// all five since the blocks were first baked.
//
// Two earlier readings are retired with it, and both were wrong in the
// same way, by naming a routine from the shape of its arguments:
//
//   * `sub_02037124(x + 9, y + 1, 0xEE, 0x1E)` at the end of
//     `sub_0203A7DC` was read as placing interface element `0x1E` at
//     (x + 9, y + 1). `0xEE` and `0x1E` are a **width and a height** --
//     238 x 30, the chosen plate's own size -- and the routine fills a
//     rectangle record at `0x020D44E4` with that rect as the start and a
//     full screen as the target: a **zoom out from the chosen answer**,
//     which belongs to leaving the choice.
//   * before that, a two-pixel frame round the whole plate, which was
//     invisible because the plate's own border is index 2, a near-white
//     (screenshots\m5-choice-83_5.png).
//
// The port now draws what the original draws, and invents nothing.

// **A capture switch, for the leaving sequence only.** The blink, the
// hidden frame and the slide come to 33 frames -- a little over half a
// second -- and three runs of shots 700 ms apart failed to land in it,
// which is the same hunt `LP_MESSAGE_RECORD` was written to end. This
// steps the sequence once every N frames instead of every frame, so a
// capture can walk through it; 1 is the game's own speed and is the
// default, and **the frame counts below are the original's either way**.
#ifndef LP_CHOICE_SLOW
#define LP_CHOICE_SLOW 1
#endif

enum {
	PHASE_NONE = 0,
	PHASE_UP,                       // the player is choosing
	PHASE_WAIT,                     // step 0: a frame for the highlight to settle
	PHASE_BLINK,
	PHASE_HIDE,
	PHASE_SLIDE,
	PHASE_DONE
};

static uint8_t art[MAX_ANSWERS][BYTES];
static unsigned answers;
static int choice = -1;
static int phase;
static unsigned chosen;
static unsigned counter;
static int blink_hidden;                // the chosen plate's +5, set from the count before its step
static int slide_y;
static int ds_y;                        // the DS's own y of the chosen answer, which times the slide
static unsigned loads;
static int last_result;
static int drew;                        // something was on screen last frame
static void LetGo(void);

unsigned LP_ChoiceLoads(void) { return loads; }
int LP_ChoiceLastResult(void) { return last_result; }
unsigned LP_ChoiceAnswers(void) { return answers; }
int LP_ChoiceUp(void) { return phase != PHASE_NONE; }

// The two sixteens into the reserved banks, through the fade, so the
// answers are lit like the scene they are over. Plain in the first,
// **gold in the second** -- the original's own mark for the answer the
// selection is on (D15).
static void Palette(void)
{
	unsigned base = LP_AnimReservedBase();
	unsigned i;

	for (i = 0; i < 16u; ++i) {
		LP_PalSetFaded(base + i,
		               AaPack_ChoicePalette(AA_CHOICE_PAL_PLAIN)[i]);
		LP_PalSetFaded(base + LP_PAL_BANK_SIZE + i,
		               AaPack_ChoicePalette(AA_CHOICE_PAL_ON)[i]);
	}
}

// The answers' colours again: the court record's art lays the objects'
// banks while it has the view (platform/lp_record.c), and a choice left
// for the record comes back to them.
void LP_ChoiceRepalette(void)
{
	if (phase != PHASE_NONE)
		Palette();
}

int LP_ChoiceOpen(const struct AaCtx *ctx, const struct AaGlobals *g)
{
	int found;
	unsigned n;

	if (phase != PHASE_NONE)
		return 1;
	if (!ctx || !g)
		return 0;
	found = AaPack_ChoiceFind(g->section, ctx->message);
	if (found < 0) {
		last_result = AA_INFLATE_ERR_DATA;
		return 0;
	}
	n = AaPack_ChoiceAnswers(found);
	if (n < 2u || n > MAX_ANSWERS)
		return 0;
	for (unsigned i = 0; i < n; ++i) {
		last_result = AaPack_ChoiceBlock(found, i, art[i], BYTES);
		if (last_result < 0)
			return 0;
	}
	choice = found;
	answers = n;
	phase = PHASE_UP;
	counter = 0;
	slide_y = 0;
	chosen = 0;
	loads++;
	LP_AnimReserveBanks(2);         // plain and gold (D15)
	Palette();
	return 1;
}

void LP_ChoiceClose(void)
{
	if (phase == PHASE_NONE)
		return;
	LetGo();
	phase = PHASE_NONE;
	choice = -1;
	answers = 0;
	LP_AnimReserveBanks(0);
	if (drew) {
		// The answers were over the scene, so the whole of their band
		// has to come back from the backdrop.
		LP_FbTouch(0, 0, (int) W, AA_VIEW_H);
		drew = 0;
	}
}

void LP_ChoiceConfirm(unsigned selection)
{
	if (phase != PHASE_UP)
		return;
	chosen = selection < answers ? selection : 0;
	phase = PHASE_WAIT;
	counter = 0;
	blink_hidden = 0;
	slide_y = AaPack_ChoiceY(answers, chosen);
	ds_y = AaChoice_RestY(answers, chosen);
}

int LP_ChoiceStep(void)
{
	if (LP_CHOICE_SLOW > 1 && phase != PHASE_NONE && phase != PHASE_DONE) {
		static unsigned tick;

		if (++tick < (unsigned) LP_CHOICE_SLOW)
			return 0;
		tick = 0;
	}
	// sub_0203A070's steps frame for frame (2026-10-26; the port's were
	// two frames short and its slide timed by its own y):
	switch (phase) {
	case PHASE_WAIT:
		// Step 0 (0x0203A0B4): the highlight settled, a frame.
		phase = PHASE_BLINK;
		return 0;
	case PHASE_BLINK:
		// Step 1 (0x0203A114): while the count is under 20 the plate's
		// hidden flag from the count before its step, then the count
		// up; at 20 a frame that only moves on, the flag as it was.
		if (counter < BLINK_FRAMES) {
			blink_hidden = counter % BLINK_PERIOD < BLINK_HIDDEN;
			counter++;
		} else {
			phase = PHASE_HIDE;
			counter = 0;
		}
		return 0;
	case PHASE_HIDE:
		// One frame with the others gone and the chosen one shown.
		phase = PHASE_SLIDE;
		return 0;
	case PHASE_SLIDE:
		// Step 3 (0x0203A1FC): y - 8 kept while it is above -32, the
		// jump on the frame it would not be -- counted on the DS's own
		// y for the answer (57/119, 44/88/132), though the port draws it
		// from its own grid (D14), so the frames are the DS's.
		if (ds_y - SLIDE_STEP <= SLIDE_END) {
			phase = PHASE_DONE;
			return 1;
		}
		ds_y -= SLIDE_STEP;
		slide_y -= SLIDE_STEP;
		return 0;
	case PHASE_DONE:
		return 1;
	default:
		return 0;
	}
}

// One answer into the frame: 4bpp, low nibble the left pixel, index 0
// transparent -- the same form platform/lp_layer2.c draws the gavel from.
//
// `gold` picks the second reserved bank, which is the original's mark for
// the answer the selection is on (D15). Same pixels either way: it is a
// palette swap and nothing else, which is why it costs no art.
//
// Every frame a choice is up, two or three plates of 8 K pixels each, so
// from work RAM with the row tested once; and each plate declares its own
// band, which is all the next clear has to put back (the whole view was
// declared twice a frame until 2026-09-26).
LP_RAMLEAF static void PlateBlit(const uint8_t *block, int y0, int gold, int touch)
{
	uint8_t *fb = LP_Fb();
	unsigned base = LP_AnimReservedBase() +
	                (gold ? LP_PAL_BANK_SIZE : 0u);
	unsigned y;

	for (y = 0; y < H; ++y) {
		const uint8_t *src = &block[y * (W / 2u)];
		int yy = y0 + (int) y;
		uint8_t *dst;
		unsigned x;

		if (yy < 0 || yy >= AA_VIEW_H)
			continue;
		dst = fb + (unsigned) yy * LP_FB_W;
		for (x = 0; x < W; x += 2u, dst += 2) {
			unsigned b = *src++;

			if (b & 15u)
				dst[0] = (uint8_t) (base + (b & 15u));
			if (b >> 4)
				dst[1] = (uint8_t) (base + (b >> 4));
		}
	}
	if (touch)
		LP_FbTouch(0, y0, (int) W, (int) H);
}

// One answer's pixels inside [cx0, cx1) x [cy0, cy1) only: a held answer
// put back where something landed on it.
LP_RAMLEAF static void PlateClip(const uint8_t *block, int y0, int gold,
                                 int cx0, int cy0, int cx1, int cy1)
{
	uint8_t *fb = LP_Fb();
	unsigned base = LP_AnimReservedBase() +
	                (gold ? LP_PAL_BANK_SIZE : 0u);
	int y, x;

	if (cy0 < y0)
		cy0 = y0;
	if (cy1 > y0 + (int) H)
		cy1 = y0 + (int) H;
	if (cy1 > AA_VIEW_H)
		cy1 = AA_VIEW_H;
	if (cx0 < 0)
		cx0 = 0;
	if (cx1 > (int) W)
		cx1 = (int) W;
	for (y = cy0 < 0 ? 0 : cy0; y < cy1; ++y) {
		const uint8_t *src = &block[(y - y0) * (int) (W / 2u)];
		uint8_t *dst = fb + (unsigned) y * LP_FB_W;

		for (x = cx0; x < cx1; ++x) {
			unsigned b = src[x >> 1];
			unsigned v = (x & 1) ? b >> 4 : b & 15u;

			if (v)
				dst[x] = (uint8_t) (base + v);
		}
	}
}

// **The answers at rest are held**, not drawn again every frame: drawn
// once without a touch (so no clear takes them away), their rows marked
// for both pages, a guard over them -- and drawn again only when the
// selection moves, the surface is rewritten, or something lands on them
// (the character under them redrawn, the mouse's arrow). Drawn every
// frame they cost a third of the frame, and dirtied the character's own
// rectangle so it was drawn every frame too (the user: choices slow to
// answer). Their marks leave the character's guard alone: the answers
// over it change nothing it holds. Gold and plain are the same pixels
// in two banks, so a move of the selection overwrites exactly.
static int held;
static unsigned held_sel;
static uint32_t held_gen;
static int held_y0, held_y1;

static void LetGo(void)
{
	if (!held)
		return;
	held = 0;
	LP_FbGuardDrop(LP_GUARD_CHOICE);
	LP_FbTouch(0, held_y0, (int) W, held_y1 - held_y0);
}

static int DrawHeld(unsigned selection)
{
	unsigned i;
	int gx, gy, gw, gh, y0 = AA_VIEW_H, y1 = 0;

	if (!LP_FbBackdropPlain())
		return 0;
	if (held && held_sel != selection && held_gen == LP_FbGen()
	    && LP_FbGuardDirty(LP_GUARD_CHOICE, &gx, &gy, &gw, &gh) == 0) {
		// The selection moved: only the two answers whose bank
		// changes, each over itself (the same pixels, plain or gold).
		for (i = 0; i < answers; ++i) {
			int y = AaPack_ChoiceY(answers, i);

			if (y < 0 || (i != selection && i != held_sel))
				continue;
			PlateBlit(art[i], y, i == selection, 0);
			LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_BOX, 0, y, (int) W,
			                      (int) H);
		}
		LP_FbGuardArm(LP_GUARD_CHOICE, 0, held_y0, (int) W,
		              held_y1 - held_y0);
		held_sel = selection;
		return 1;
	}
	if (held && held_sel == selection && held_gen == LP_FbGen()) {
		int dirty = LP_FbGuardDirty(LP_GUARD_CHOICE, &gx, &gy, &gw, &gh);

		if (dirty == 0)
			return 1;               // on the screen as they were
		if (dirty == 1) {
			// Only where something landed (the character under
			// them drawn again): the ground there is laid first.
			for (i = 0; i < answers; ++i) {
				int y = AaPack_ChoiceY(answers, i);

				if (y >= 0 && y < gy + gh && y + (int) H > gy)
					PlateClip(art[i], y, i == selection,
					          gx, gy, gx + gw, gy + gh);
			}
			LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_BOX, gx, gy, gw, gh);
			LP_FbGuardArm(LP_GUARD_CHOICE, 0, held_y0, (int) W,
			              held_y1 - held_y0);
			return 1;
		}
	}
	for (i = 0; i < answers; ++i) {
		int y = AaPack_ChoiceY(answers, i);

		if (y < 0)
			continue;
		PlateBlit(art[i], y, i == selection, 0);
		LP_FbBackdropMarkSkip(LP_GUARDS_BELOW_BOX, 0, y, (int) W, (int) H);
		if (y < y0)
			y0 = y;
		if (y + (int) H > y1)
			y1 = y + (int) H;
	}
	if (y1 <= y0)
		return 1;
	LP_FbGuardArm(LP_GUARD_CHOICE, 0, y0, (int) W, y1 - y0);
	held = 1;
	held_sel = selection;
	held_gen = LP_FbGen();
	held_y0 = y0;
	held_y1 = y1;
	return 1;
}

void LP_ChoiceDraw(unsigned selection)
{
	unsigned i;

	if (phase == PHASE_NONE || phase == PHASE_DONE) {
		LetGo();
		return;
	}
	if (phase == PHASE_UP && DrawHeld(selection)) {
		drew = 1;
		return;
	}
	LetGo();

	// The answers sit over a scene that is still there, so whatever they
	// covered last frame comes back first -- the same rule every other
	// overlay in the port follows: each plate declares its own band as it
	// is drawn (PlateBlit), and the next clear restores it.
	for (i = 0; i < answers; ++i) {
		int y = AaPack_ChoiceY(answers, i);

		if (y < 0)
			continue;
		switch (phase) {
		case PHASE_UP:
			// **The gold is the cursor** (D15): the answer the
			// selection is on draws in the second reserved bank
			// and the others in the first.
			PlateBlit(art[i], y, i == selection, 1);
			break;
		case PHASE_WAIT:
		case PHASE_BLINK:
			// sub_0203A070 step 1: only the chosen one blinks,
			// and the others stay where they are. The chosen one
			// keeps its gold through the blink -- it is the one
			// the player picked and it is still picked.
			if (i == chosen && blink_hidden)
				break;
			PlateBlit(art[i], y, i == chosen, 1);
			break;
		case PHASE_HIDE:
			if (i == chosen)
				PlateBlit(art[i], y, 1, 1);
			break;
		case PHASE_SLIDE:
			if (i == chosen)
				PlateBlit(art[i], slide_y, 1, 1);
			break;
		default:
			break;
		}
	}
	drew = 1;
}

// **The mouse** (decision D1): each answer on show is a target that
// moves the choice to it and confirms, as the DS's tap on an answer does.
void LP_ChoiceTargets(unsigned list)
{
	unsigned i;

	if (phase != PHASE_UP)
		return;
	for (i = 0; i < answers; ++i) {
		int y = AaPack_ChoiceY(answers, i);

		if (y >= 0)
			LP_MouseTarget(0, y, (int) W, (int) H, AA_MT_CHOOSE, list, i, AA_KEY_A);
	}
}
