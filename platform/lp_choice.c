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
//   * the leaving sequence of `sub_0203A070`, step for step: the blink
//     over 20 frames, hidden while `counter % 10 < 6`; one frame with
//     the others hidden and the chosen one shown; then the chosen one
//     **sliding up 8 pixels a frame until its y is at or above -32**.
//     From the confirming press to the jump is the same number of
//     frames it is on the DS.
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
//   * the **cursor**. What the DS draws round the answer the selection
//     is on has not been found -- the reference shows a gold frame, and
//     the call that looked like it placed one turned out to be the
//     zoom-out that leaves the choice (see below). Until it is traced
//     the port marks the selection with a triangle in the plate's own
//     left margin, in **index 3 of the answers' palette**, which is
//     their white: a stand-in that invents no colour and no art, and is
//     marked here and in notes\todo.md so it is replaced rather than
//     forgotten.
//
// ## The palette
//
// All 284 answer images in cases 1-4 share **one** 16-colour palette,
// measured rather than assumed (tools/aa_pack_gen.py asserts it), so it
// travels once and lands in one bank.
//
// Which bank: the **last of the cast's three**, kept back with
// LP_AnimReserveBank while a choice is up. The scene under the answers is
// dimmed and paused, not gone, so the background's range is not free the
// way it is under the court record -- and the objects still on screen are
// the character, held on its idle frame by opcode 65, and the bar. Two
// objects, two banks left: it fits, and an object that did not get one
// would be counted rather than drawn in the wrong colours.
//

#include <stdint.h>
#include <string.h>

#include "aa_pack.h"
#include "aa_inflate.h"
#include "aa_screen.h"
#include "aa_vm.h"

#include "lp_anim.h"
#include "lp_choice.h"
#include "lp_fade.h"
#include "lp_video.h"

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

// **The cursor's stand-in**, and where the original's goes.
//
// **What the DS's cursor is has not been found.** This comment used to
// say "interface element 0x1E, placed at (x + 9, y + 1)", from the call
// `sub_02037124(x + 9, y + 1, 0xEE, 0x1E)` at the end of
// `sub_0203A7DC`. Both halves of that were wrong:
//
//   * `0xEE` and `0x1E` are a **width and a height** -- 238 x 30, which
//     is the chosen plate's own size -- not an element number;
//   * and `sub_02037124(x, y, w, h, snap)` is not a placer. It fills a
//     rectangle record at `0x020D44E4` with that rect as the start, a
//     full screen (0, 0, 0x100, 0xC0) as the target, and quarter-step
//     deltas between them: a **zoom out from the chosen answer to the
//     whole screen**, which belongs to leaving the choice, not to
//     marking the selection.
//
// So what the original draws round the answer the cursor is on is still
// unknown -- `ref-ds-touch-03.png` shows a gold frame, and where that
// comes from has not been traced. Until it has, the selected answer
// gets a solid triangle in the plate's left margin (the art's ink runs
// x 16..239 of its 256 x 32 block, so x 0..15 is free), in **index 3 of
// the answers' own palette**, which is their white. It invents no
// colour and no art, and it is a stand-in, not a reading.
//
// The first attempt was a two-pixel frame round the whole plate, and it
// was invisible: the plate's own border is index 2, a near-white, so the
// frame read as part of the art (screenshots\m5-choice-83_5.png).
#define CURSOR_INK    3u
#define CURSOR_X      4                 // inside the 16-pixel margin
#define CURSOR_W      9
#define CURSOR_H      15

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
static int slide_y;
static unsigned loads;
static int last_result;
static int drew;                        // something was on screen last frame

unsigned LP_ChoiceLoads(void) { return loads; }
int LP_ChoiceLastResult(void) { return last_result; }
unsigned LP_ChoiceAnswers(void) { return answers; }
int LP_ChoiceUp(void) { return phase != PHASE_NONE; }

// The sixteen colours into the reserved bank, through the fade, so the
// answers are lit like the scene they are over.
static void Palette(void)
{
	const uint16_t *pal = AaPack_ChoicePalette(AA_CHOICE_PAL_PLAIN);
	unsigned base = LP_AnimReservedBase();
	unsigned i;

	for (i = 0; i < 16u; ++i)
		LP_PalSetFaded(base + i, pal[i]);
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
	LP_AnimReserveBank(1);
	Palette();
	return 1;
}

void LP_ChoiceClose(void)
{
	if (phase == PHASE_NONE)
		return;
	phase = PHASE_NONE;
	choice = -1;
	answers = 0;
	LP_AnimReserveBank(0);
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
	phase = PHASE_BLINK;
	counter = 0;
	slide_y = AaPack_ChoiceY(answers, chosen);
}

int LP_ChoiceStep(void)
{
	if (LP_CHOICE_SLOW > 1 && phase != PHASE_NONE && phase != PHASE_DONE) {
		static unsigned tick;

		if (++tick < (unsigned) LP_CHOICE_SLOW)
			return 0;
		tick = 0;
	}
	switch (phase) {
	case PHASE_BLINK:
		if (++counter >= BLINK_FRAMES) {
			phase = PHASE_HIDE;
			counter = 0;
		}
		return 0;
	case PHASE_HIDE:
		// One frame with the others gone and the chosen one shown.
		phase = PHASE_SLIDE;
		return 0;
	case PHASE_SLIDE:
		slide_y -= SLIDE_STEP;
		if (slide_y <= SLIDE_END) {
			phase = PHASE_DONE;
			return 1;
		}
		return 0;
	case PHASE_DONE:
		return 1;
	default:
		return 0;
	}
}

// One answer into the frame: 4bpp, low nibble the left pixel, index 0
// transparent -- the same form platform/lp_layer2.c draws the gavel from.
static void Blit(const uint8_t *block, int y0)
{
	uint8_t *fb = LP_Fb();
	unsigned base = LP_AnimReservedBase();
	unsigned y;

	for (y = 0; y < H; ++y) {
		const uint8_t *src = &block[y * (W / 2u)];
		int yy = y0 + (int) y;
		unsigned x;

		if (yy < 0 || yy >= AA_VIEW_H)
			continue;
		for (x = 0; x < W; x += 2u) {
			uint8_t b = *src++;

			if (b & 15u)
				fb[yy * LP_FB_W + x] =
				        (uint8_t) (base + (b & 15u));
			if (b >> 4)
				fb[yy * LP_FB_W + x + 1u] =
				        (uint8_t) (base + (b >> 4));
		}
	}
}

// The stand-in for whatever the DS draws: a solid triangle in the left
// margin, pointing at the answer it marks. Replaced when the interface
// transfer group is baked (notes\todo.md).
static void Cursor(int y0)
{
	uint8_t *fb = LP_Fb();
	uint8_t ink = (uint8_t) (LP_AnimReservedBase() + CURSOR_INK);
	int top = y0 + ((int) H - CURSOR_H) / 2;
	int row;

	for (row = 0; row < CURSOR_H; ++row) {
		// Widest in the middle, a pixel narrower each row away from
		// it: |row - middle| taken off both the width and nothing
		// else, so the point is on the right.
		int from = row < CURSOR_H / 2 ? row : CURSOR_H - 1 - row;
		int wide = (from * 2 * CURSOR_W) / (CURSOR_H - 1) + 1;
		int yy = top + row;
		int x;

		if (yy < 0 || yy >= AA_VIEW_H)
			continue;
		if (wide > CURSOR_W)
			wide = CURSOR_W;
		for (x = 0; x < wide; ++x)
			fb[yy * LP_FB_W + CURSOR_X + x] = ink;
	}
}

void LP_ChoiceDraw(unsigned selection)
{
	unsigned i;

	if (phase == PHASE_NONE || phase == PHASE_DONE)
		return;

	// The answers sit over a scene that is still there, so whatever they
	// covered last frame comes back first -- the same rule every other
	// overlay in the port follows.
	if (drew)
		LP_FbTouch(0, 0, (int) W, AA_VIEW_H);

	for (i = 0; i < answers; ++i) {
		int y = AaPack_ChoiceY(answers, i);

		if (y < 0)
			continue;
		switch (phase) {
		case PHASE_UP:
			Blit(art[i], y);
			if (i == selection)
				Cursor(y);
			break;
		case PHASE_BLINK:
			// sub_0203A070 step 1: only the chosen one blinks,
			// and the others stay where they are.
			if (i == chosen &&
			    counter % BLINK_PERIOD < BLINK_HIDDEN)
				break;
			Blit(art[i], y);
			break;
		case PHASE_HIDE:
			if (i == chosen)
				Blit(art[i], y);
			break;
		case PHASE_SLIDE:
			if (i == chosen)
				Blit(art[i], slide_y);
			break;
		default:
			break;
		}
	}
	LP_FbTouch(0, 0, (int) W, AA_VIEW_H);
	drew = 1;
}
