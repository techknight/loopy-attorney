// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The save question and the erase prompt**: game state 10 with touch
// state 0F ("Save game and suspend play?" from Start, "Save cleared
// stage data up to this point?" at a section's end), and game state 14
// with touch state 1C ("Erase all data and restore default settings?",
// B and R held at power-on). Read from the ARM9 in notes\docs\menu.md;
// every routine and literal cited below is there.
//
// What the port keeps and what it does not:
//
//   * the order, the keys, the effects, the messages and the timing are
//     the DS's. The plates are the strip's words (D12, D18); their
//     motion is not drawn, but where it decides *when* something
//     happens -- a plate's delay, its turn, its slide, a blink -- it is
//     stepped here with the routine's own numbers;
//   * the questions are typed on the DS's touch-screen context; the
//     port has one context and one box, so they are typed there, over a
//     top screen blanked as state 10's sub-state 1 blanks the DS's
//     (AaPort_MenuScreen), and the second screen's fades are run on the
//     one screen (DIFFERENCES.md, "Saving");
//   * the hint plate ("Press START at anytime during the game to save
//     your data.") is drawn under the panel where the DS has it, sliding
//     in with it (AaSave_HintX, platform/lp_window.c);
//   * Start's "Yes" writes the slot as the DS's suspend does -- the part
//     it was in, the progress, the places and the globals -- and ends at
//     the title as the DS's does; Continue then goes on from the line
//     (decision D24 B, state 13's sub-state 4: AaSave_Resume).

#include <string.h>

#include "aa_save.h"
#include "aa_anim.h"
#include "aa_element.h"
#include "aa_render.h"
#include "aa_section.h"
#include "aa_sound.h"
#include "aa_state.h"
#include "aa_title.h"
#include "aa_touch.h"

// -- shared ---------------------------------------------------------------

#define EFFECT_MOVE      0x2Au          // Left or Right
#define EFFECT_OK        0x2Bu
#define EFFECT_NO        0x2Cu
#define EFFECT_YES       0x40u

#define MSG_SAVE_STAGE   0u             // resident 36: "Save cleared stage data up to this point?"
#define MSG_SAVE_SUSPEND 1u             // "Save game and suspend play?"
#define MSG_SAVE_FAILED  3u             // "Save failed."
#define MSG_ERASE        4u             // "Erase all data and restore default settings?"
#define MSG_SUSPENDING   6u             // "Suspending game."

#define REQ_OPEN         0x22u          // state 10's: the screen on top pushes 0F
#define REQ_POP          0x23u          // No from Start: 0F pops
#define REQ_NEXT         0x24u          // the next part: the stack to 1B
#define REQ_SELECT       0x36u          // a case's end: the episode select
#define REQ_ERASE_NO     0x44u
#define REQ_ERASE_YES    0x45u

#define FADE_LAYERS      0x1Fu
#define HOLD_FRAMES      0x3Cu          // state 10 sub-state 7
#define NEXT_MESSAGE     0x80u
#define STATE_CASE_END   0x0Cu
#define WORD_TITLE       0x00000001u    // game state 1, sub-state 0
#define WORD_LOGO        0x00000400u    // game state 0, sub-state 4
#define SCENE_RESTORED   0x0Cu          // the scene's byte 0 |= 0xC
#define MUSIC_BACK_FADE  0x1Eu          // sub_020254E4(0x1E, 0xFF)

// The plates of 0F and 1C (notes\docs\menu.md, mode 0's table): the
// hint, Yes, No, the panel and "Saving...", each with the fields the
// modes step: x (+8), the angle (+0x10, 90 is edge-on), the delay (+3)
// and hidden (+5). y is 0x74 for Yes and No throughout.
enum { P_HINT, P_YES, P_NO, P_PANEL, P_SAVING, PLATES };

#define YES_X            0x13
#define NO_X             0x88
#define PLATE_Y          0x74
#define HINT_X0          0x120
#define HINT_X1          0x20
#define PANEL_X0         0x100
#define SLIDE_STEP       12             // hint and panel in, Yes across
#define YES_ACROSS_X     0x4E
#define TURN_IN_FAST     24             // mode 1: 90, 66, 42, 18, 0
#define TURN_STEP        10             // every other turn
#define EDGE_ON          90
#define YES_DELAY        10
#define NO_DELAY         0x14
#define BLINK_FRAMES     20             // hidden while n % 10 < 6
#define SAVING_DELAY     5
#define SAVING_PERIOD    40             // shown while frames % 40 < 31
#define SAVING_SHOWN     31

typedef struct Plate {
	int16_t x, angle;
	uint8_t delay, hidden;
} Plate;

static struct {
	Plate p[PLATES];
	unsigned count;
	// The second put-by (state 10's sub-state 0): the script context
	// and the script's switch (+0x24), put back after No from Start.
	// And the display record (0x020CE23C, 0xA8 bytes to 0x022738CC), and
	// the objects (sub_02021D64 to 0x02276FD4 at 0x02027BC8;
	// sub_02021DE8 puts them back on No).
	AaCtx ctx;
	uint8_t script_on;
	AaDisplay display;
	AaObjectKept objects[AA_KEPT_OBJECTS];
	// The scene's eight script sprites (0x020CE0F8 to 0x02274734 at
	// 0x02027BA4, each then marked free; back at 0x020273CC), and the two
	// globals No puts back from the copy Start took (flags1 and the
	// shake's count, 0x020273F4-0x02027400).
	AaSprite sprites[AA_SCRIPT_SPRITES];
	uint32_t flags1;
	uint16_t shake_frames;
} sv;

// sub_02017E54(kind, 1, 1, 0x1F).
static void Fade(AaGlobals *g, unsigned kind)
{
	g->fade_kind = (uint16_t) kind;
	g->fade_period = 1;
	g->fade_step = 1;
	g->fade_counter = 0;
	g->fade_layers = FADE_LAYERS;
	AaPort_Fade(kind, FADE_LAYERS);
}

// sub_02017AA8(kind, 1, 1, 0x1F), the second screen's. What it fades
// is what the port shows in the box and the strip while these screens
// are up, so it runs on the one screen as well -- the waits here are on
// that fade, which runs as long -- and its own count is kept too
// (AaFrame_Fade2) for whatever waits on it later.
static void Fade2(AaGlobals *g, unsigned kind)
{
	Fade(g, kind);
	AaFrame_Fade2Start(g, kind, 1, 1, 0x1F);
}

static void Word(AaGlobals *g, uint32_t word)
{
	g->state = (uint8_t) word;
	g->sub_state = (uint8_t) (word >> 8);
	g->state_b2 = (uint8_t) (word >> 16);
	g->state_b3 = (uint8_t) (word >> 24);
}

// A message on the touch screen's context: sub_020250F0(1), the
// context's +0x4A = 0xFFFF (so the go-to marks nothing read), +0x2D = 1,
// g[0x24] = 1 and sub_020250B4(n).
// The context's +0x82 (mode word 7): 0xFFFC once an answer banner is up
// (src/aa_fx.c), which makes the next jump take the banner down.
#define CTX_WORD_82      7u

// **Where the line goes**: after each of these messages starts, the DS
// puts the context's origin (+0x44, +0x46) on the panel and places it
// (sub_020243F0) -- in English (9, 0x3E) for the questions (0x02047A64,
// 0x020270F0, 0x02045748, 0x02044BC4) and (9, 0x36) for "Save failed."
// and "Suspending game." (0x020276F0, 0x020277BC, 0x02027868,
// 0x02044B00). Left at the message's default (9, 0x86), the question sat
// at the bottom of the view, over the closing card (the user, perf42).
#define SAY_X            9
#define SAY_Y_QUESTION   0x3E
#define SAY_Y_NOTE       0x36

static void Say(AaCtx *ctx, AaGlobals *g, unsigned message, int y)
{
	g->second_ctx = 1;
	ctx->message = (uint16_t) AA_TITLE_NO_MESSAGE;
	// The DS types the question in the **second** context (0x020CF114),
	// whose +0x82 never holds a banner's 0xFFFC, so its jump leaves the
	// answer banner of a choice waiting in the first alone. The port has
	// one context for both, put back whole on No; the question's jump
	// must not read the banner's word in it, or it takes the banner down
	// -- the "Select your answer" bar gone and the box lowered.
	ctx->mode_words[CTX_WORD_82] = 0;
	AaTitle_Message(ctx, g, message);
	ctx->margin = SAY_X;
	ctx->text_y = (uint16_t) y;
	AaPort_TextPlace(SAY_X, (unsigned) y);
}

static int TurnIn(Plate *p, int step)
{
	if (p->angle > 0) {
		p->angle = (int16_t) (p->angle - step);
		if (p->angle < 0)
			p->angle = 0;
	}
	return p->angle == 0;
}

static int TurnAway(Plate *p)
{
	if (p->angle < EDGE_ON) {
		p->angle = (int16_t) (p->angle + TURN_STEP);
		if (p->angle > EDGE_ON)
			p->angle = EDGE_ON;
	}
	return p->angle == EDGE_ON;
}

static int Blinking(unsigned n)
{
	return n % 10u < 6u;
}

static int CursorX(const AaGlobals *g)
{
	return g->card_option ? NO_X : YES_X;
}

// sub_02037124(x - 3, y + 1, 0x6A, 0x1E, kind) on the cursor's plate.
static void HighlightCursor(AaGlobals *g, unsigned kind)
{
	AaTouch_Highlight(g->touch, CursorX(g) - 3, PLATE_Y + 1, 0x6A, 0x1E, kind);
}

// The strip's words for the plates that are up: a plate shows while it
// is not hidden and not edge-on. `hide` takes one away for a blink;
// `extra` is AA_SAVE_SHOW_DELETING on the erase prompt.
static void Show(const AaGlobals *g, unsigned hide, int b_answers, unsigned extra)
{
	unsigned mask = extra;

	if (!sv.p[P_YES].hidden && sv.p[P_YES].angle < EDGE_ON)
		mask |= AA_SAVE_SHOW_YES;
	if (!sv.p[P_NO].hidden && sv.p[P_NO].angle < EDGE_ON)
		mask |= AA_SAVE_SHOW_NO;
	if (!sv.p[P_SAVING].hidden && sv.p[P_SAVING].angle < EDGE_ON)
		mask |= AA_SAVE_SHOW_SAVING;
	mask &= ~hide;
	if (b_answers)
		mask |= AA_SAVE_SHOW_B;
	AaPort_TitleMenu(mask & 7u ? AA_TITLE_MENU_QUESTION : AA_TITLE_MENU_OFF,
	                 g->card_option, mask);
}

// The panel's place, for the platform: plate 3 is drawn in every mode
// 1-4 of 0F and 1C at (x, 8) (sub_02040ED0, notes\docs\menu.md), sliding
// in from 0x100 in mode 1. Not before mode 1's phase 0 has placed the
// plates: until then they are the last question's.
int AaSave_PanelX(const AaGlobals *g, int *x)
{
	const AaTouch *t = g->touch;
	unsigned d, state, mode;

	if (!t)
		return 0;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	state = t->state[d];
	mode = t->mode[d];
	// **And after 0F has answered**, while state 10 holds the line 60
	// frames (sub-state 7), fades (4, 5) or shows "Save failed." (6): the
	// DS's panel is its touch screen's picture, which stays until that
	// screen fades with the text on it. The port took the panel down with
	// the touch state, and the text went a second later (the user, perf43).
	if (state != AA_TS_MENU && state != AA_TS_ERASE && g->state == 10
	    && g->sub_state >= 4u && g->sub_state <= 7u) {
		*x = sv.p[P_PANEL].x;
		return 1;
	}
	if ((state != AA_TS_MENU && state != AA_TS_ERASE) || mode < 1u || mode > 4u
	    || (mode == 1u && t->phase[d] == 0))
		return 0;
	*x = sv.p[P_PANEL].x;
	return 1;
}

// The hint plate (plate 0, piece 0x8D, 256 x 32 at (x, 0x9C): "Press
// START at anytime during the game to save your data."): up with the
// panel, wherever its own plate is not hidden (the erase prompt's mode 1,
// 0x02045574, hides it in its phase 0), at its own x as it slides.
int AaSave_HintX(const AaGlobals *g, int *x)
{
	if (sv.p[P_HINT].hidden || !AaSave_PanelX(g, x))
		return 0;
	*x = sv.p[P_HINT].x;
	return 1;
}

static void Mode(AaTouch *t, unsigned mode)
{
	unsigned d = t->depth;

	t->mode[d] = (uint8_t) mode;
	t->phase[d] = 0;
	t->state_b3[d] = 0;
	sv.count = 0;
}

// Mode 0 of both: the plates zeroed, Yes and No hidden until they turn
// in, "Saving..." hidden.
static void PlatesReset(void)
{
	memset(sv.p, 0, sizeof sv.p);
	sv.p[P_HINT].x = HINT_X0;
	sv.p[P_HINT].delay = 1;
	sv.p[P_YES].x = YES_X;
	sv.p[P_YES].angle = EDGE_ON;
	sv.p[P_YES].delay = YES_DELAY;
	sv.p[P_YES].hidden = 1;
	sv.p[P_NO].x = NO_X;
	sv.p[P_NO].angle = EDGE_ON;
	sv.p[P_NO].delay = NO_DELAY;
	sv.p[P_NO].hidden = 1;
	sv.p[P_PANEL].x = PANEL_X0;
	sv.p[P_SAVING].hidden = 1;
	sv.p[P_SAVING].angle = EDGE_ON;
}

// x toward `to` by SLIDE_STEP a frame; 1 once there.
static int SlideTo(Plate *p, int to)
{
	if (p->x > to) {
		p->x = (int16_t) (p->x - SLIDE_STEP);
		if (p->x < to)
			p->x = (int16_t) to;
	} else if (p->x < to) {
		p->x = (int16_t) (p->x + SLIDE_STEP);
		if (p->x > to)
			p->x = (int16_t) to;
	}
	return p->x == to;
}

// Mode 1, phase 3 of both: once the question has been typed (the
// context halted, flag 8), Yes and No count their delays and turn in.
// 1 when No is square.
static int PlatesIn(const AaCtx *ctx)
{
	unsigned i;

	if (!(ctx->flags & AA_CF_HALTED))
		return 0;
	for (i = P_YES; i <= P_NO; ++i) {
		Plate *p = &sv.p[i];

		if (p->delay) {
			p->delay--;
			continue;
		}
		p->hidden = 0;
		TurnIn(p, TURN_IN_FAST);
	}
	return !sv.p[P_NO].hidden && sv.p[P_NO].angle == 0;
}

// The answers that end 0F (mode 3's phase 3, mode 4's phase 7):
// 0x23 pops it, 0x24 empties the stack to 1B, 0x36 empties it to the
// episode select (touch 01, mode 3, phase 5). 1 when one came.
static int Answered(AaTouch *t)
{
	switch (t->request) {
	case REQ_POP:
		/* sub_020444E0(sl, depth - 1), sub_02043898() (the touch
		   screen's sprites hidden): the second screen's */
		t->leaving = 1;
		t->request = 0;
		t->busy_word = 0;
		if (t->depth > 0)
			t->depth--;
		return 1;
	case REQ_NEXT:                  // neither of these clears the request
		t->depth = 0;
		t->byte_698 = 0;
		t->state[0] = AA_TS_REST2;
		t->mode[0] = 0;
		t->phase[0] = 0;
		t->state_b3[0] = 0;
		return 1;
	case REQ_SELECT:
		t->depth = 0;
		t->state[0] = AA_TS_TITLE;
		t->mode[0] = 3;
		t->phase[0] = 5;
		t->state_b3[0] = 0;
		return 1;
	default:
		return 0;
	}
}

// -- touch state 0F (0x02047EFC, modes through 0x020BBC10) ----------------

static void Q_Load(AaGlobals *g)           /* mode 0, 0x02047D38 */
{
	AaTouch *t = g->touch;

	if (g->fade2_kind != 0)                 /* 0x02047D50 */
		return;
	/* the five containers: the strip's words */
	t->busy_byte = 2;
	AaTouch_Layout(t, 0x23);
	g->card_option = (uint8_t) (g->state_b3 == 0 ? 1 : 0);
	// The highlight's machine (+0xE29) back to its start: the DS's store
	// is in the screen's set-up (0x02047948), before this mode, and it
	// holds the same 0 when mode 1 first reads it, which waits for it to
	// arrive and could never do so from 3 (hidden).
	t->highlight = 0;
	Mode(t, 1);
}

static void Q_In(AaCtx *ctx, AaGlobals *g, int hint)   /* mode 1 */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:         /* 0x0204787C: placed, the highlight snapped */
		PlatesReset();
		if (!hint)
			sv.p[P_HINT].hidden = 1;
		HighlightCursor(g, 0);
		t->phase[d] = 1;
		return;
	case 1: {       /* the panel and the hint slide in, 12 a frame */
		int there = SlideTo(&sv.p[P_PANEL], 0);

		if (hint) {
			if (sv.p[P_HINT].delay) {
				sv.p[P_HINT].delay--;
				there = 0;
			} else if (!SlideTo(&sv.p[P_HINT], HINT_X1)) {
				there = 0;
			}
		}
		if (there)
			t->phase[d] = 2;
		return;
	}
	case 2:         /* 0x02047A38: the question, on the touch context */
		if (g->fade2_kind != 0)         /* 0x02047A08 */
			return;
		Say(ctx, g, g->state_b3 ? MSG_SAVE_STAGE : MSG_SAVE_SUSPEND,
		    SAY_Y_QUESTION);            /* 0x02047A88 */
		t->phase[d] = 3;
		return;
	case 3:         /* Yes and No turn in; No square: the highlight goes */
		if (!PlatesIn(ctx))
			return;
		HighlightCursor(g, 0);
		t->byte_e2a = 1;
		t->phase[d] = 4;
		return;
	case 4:         /* the highlight arrived */
		if (t->highlight != 2)
			return;
		t->busy_word = 0;
		t->request = 0;
		Mode(t, 2);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

static void Q_Input(AaGlobals *g, const AaPad *pad)    /* mode 2, 0x02047480 */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	int answered = 0;

	if (t->phase[d] == 0) {
		if (pad->pressed & (AA_KEY_LEFT | AA_KEY_RIGHT)) {
			g->card_option ^= 1u;
			AaSound_Effect(EFFECT_MOVE);
		} else if ((pad->pressed & AA_KEY_B) && g->state_b3 == 0) {
			AaSound_Effect(EFFECT_NO);
			g->card_option = 1;
			g->sub_state = 7;
			g->state_b2 = 0;
			answered = 1;
		} else if (pad->pressed & AA_KEY_A) {
			if (g->card_option == 0) {
				AaSound_Effect(EFFECT_YES);
				g->state_b2++;
			} else {
				AaSound_Effect(EFFECT_NO);
				g->sub_state = 7;
				g->state_b2 = 0;
			}
			answered = 1;
		}
		// (A tap on either plate, 0x020BBB84, has no pointer here.)
		if (answered) {
			/* g[0x34] = 2 (the fourth case's reveal): sub_02025788 */
			if (g->reveal == 2)
				AaSound_MusicStop(g->sound);
			t->phase[d] = 1;
		}
	} else {        /* 0x020476AC: the chosen plate; its mode */
		if (g->card_option) {
			Mode(t, 3);
		} else {
			sv.p[P_SAVING].hidden = 1;
			Mode(t, 4);
		}
	}
	HighlightCursor(g, 1);
}

static void Q_No(AaGlobals *g)             /* mode 3, 0x02047164 */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:
		if (t->highlight != 2)
			return;
		sv.count = 0;
		t->phase[d] = 1;
		return;
	case 1:         /* No blinks, 20 frames */
		if (++sv.count >= BLINK_FRAMES)
			t->phase[d] = 2;
		return;
	case 2:         /* Yes turns away */
		if (!TurnAway(&sv.p[P_YES]))
			return;
		t->request = 0;
		t->phase[d] = 3;
		return;
	case 3:         /* 0x02047254: state 10's answer */
		Answered(t);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

static void Q_Yes(AaGlobals *g)            /* mode 4, 0x02046BC4 */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:
		if (t->highlight != 2)
			return;
		sv.count = 0;
		t->phase[d] = 1;
		return;
	case 1:         /* Yes blinks, 20 frames */
		if (++sv.count >= BLINK_FRAMES)
			t->phase[d] = 2;
		return;
	case 2:         /* No turns away; the request cleared every frame */
		t->request = 0;
		if (!TurnAway(&sv.p[P_NO]))
			return;
		t->leaving = 1;
		t->phase[d] = 3;
		return;
	case 3:         /* Yes slides right, 12 a frame, to 0x4E */
		if (!SlideTo(&sv.p[P_YES], YES_ACROSS_X))
			return;
		sv.count = SAVING_DELAY;
		t->phase[d] = 4;
		return;
	case 4:         /* 5 frames; Yes turns away; "Saving..." in its place */
		if (sv.count) {
			sv.count--;
			return;
		}
		if (!TurnAway(&sv.p[P_YES]))
			return;
		sv.p[P_YES].hidden = 1;
		sv.p[P_SAVING].hidden = 0;
		sv.p[P_SAVING].x = sv.p[P_YES].x;
		sv.p[P_SAVING].angle = EDGE_ON;
		t->phase[d] = 5;
		return;
	case 5:
		if (TurnIn(&sv.p[P_SAVING], TURN_STEP))
			t->phase[d] = 6;
		return;
	case 6:         /* 0x02046DB8: until state 10 fails (6) or is done (7) */
		if (g->state == 10 && (g->sub_state == 6 || g->sub_state == 7))
			t->phase[d] = 7;
		return;
	case 7:         /* 0x02046E04: "Saving..." away; the answer */
		if (!sv.p[P_SAVING].hidden) {
			if (TurnAway(&sv.p[P_SAVING]))
				sv.p[P_SAVING].hidden = 1;
			return;
		}
		if (t->request == REQ_OPEN) {   /* after "Save failed.": again */
			sv.p[P_YES].x = YES_X;
			sv.p[P_YES].angle = EDGE_ON;
			sv.p[P_YES].hidden = 0;
			HighlightCursor(g, 0);
			t->phase[d] = 8;
			return;
		}
		Answered(t);
		return;
	case 8:         /* Yes and No turn in; the question again */
		if (TurnIn(&sv.p[P_YES], TURN_STEP) & TurnIn(&sv.p[P_NO], TURN_STEP)) {
			t->byte_e2a = 1;
			t->request = 0;
			Mode(t, 2);
		}
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

void AaTouch_State0F(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	unsigned mode = t->mode[d], phase = t->phase[d], hide = 0;

	switch (mode) {
	case 0: Q_Load(g); break;
	case 1: Q_In(ctx, g, 1); break;
	case 2: Q_Input(g, pad); break;
	case 3: Q_No(g); break;
	case 4: Q_Yes(g); break;
	default: g->state_trap = 1; return;
	}
	if (t->state[t->depth] != AA_TS_MENU) {         /* answered: gone */
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		return;
	}
	if (mode == 3 && phase == 1)
		hide = Blinking(sv.count) ? AA_SAVE_SHOW_NO : 0;
	if (mode == 4 && phase == 1)
		hide = Blinking(sv.count) ? AA_SAVE_SHOW_YES : 0;
	if (mode == 4 && phase == 6 && g->frames % SAVING_PERIOD >= SAVING_SHOWN)
		hide = AA_SAVE_SHOW_SAVING;
	Show(g, hide, g->state_b3 == 0, 0);
}

// -- game state 10 (0x02027C58, table 0x020B41FC) ------------------------

// **Stand-in: the write's length.** The DS's backup is a card written
// through a polled routine (sub_020686C0: 0 while busy), and 0F relies
// on it taking longer than "Saving..." takes to come up: its mode 4 waits
// in phase 6 for state 10's sub-state 6 or 7, sub-state 7 lasts 60
// frames, and the answer that follows (request 0x24) is overwritten by
// the next scene's own a frame later -- so 0F must already be waiting
// when sub-state 7 ends. "Saving..." is up some 58 frames after Yes; the
// cartridge's SRAM is written at once. The port holds the write as busy
// until 0F is in that phase (DIFFERENCES.md, "Saving").
static int SavingUp(const AaTouch *t)
{
	unsigned d = t->depth;

	if (t->state[d] != AA_TS_MENU)
		return 1;
	return t->mode[d] == 4 && t->phase[d] >= 6;
}

// Sub-state 3, the write (0x02027618): on g[0xA], once the context has
// halted and the touch machine is idle.
static void Write(AaCtx *ctx, AaGlobals *g)
{
	int r;

	if (!(ctx->flags & AA_CF_HALTED) || AaTouch_Busy(g->touch))
		return;
	switch (g->state_b2) {
	case 0:                 /* waiting for 0F's answer */
		return;
	case 1:                 /* sub_020287B4(suspended), the lock */
		AaPort_SaveLock();
		g->byte241 = 0;
		g->state_b2 = 2;
		return;
	case 2:                 /* sub_0202859C: the slot */
		if (!SavingUp(g->touch))
			return;         /* the write's length: above */
		r = AaPort_SaveWriteSlot(g, g->state_b3 == 0);
		if (r == 0)
			return;
		if (r < 0) {
			AaPort_SaveUnlock();
			Say(ctx, g, MSG_SAVE_FAILED, SAY_Y_NOTE);       /* 0x02027714 */
			g->sub_state = 6;
			g->state_b2 = 0;
			return;
		}
		g->byte241 = 0;
		g->state_b2 = 3;
		return;
	case 3:                 /* sub_02028634: the header */
		r = AaPort_SaveWriteHeader(g);
		if (r == 0)
			return;
		AaPort_SaveUnlock();
		if (r < 0) {    /* g[0xA] is left at 3 */
			Say(ctx, g, MSG_SAVE_FAILED, SAY_Y_NOTE);       /* 0x020277E0 */
			g->sub_state = 6;
			return;
		}
		g->state_b2 = 4;
		return;
	case 4:
		if (g->state_b3 == 0)
			Say(ctx, g, MSG_SUSPENDING, SAY_Y_NOTE);        /* 0x0202788C */
		g->sub_state = 7;
		g->state_b2 = 0;
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

// Sub-state 4's No (the RAM-to-RAM restore): what state 10 put by, back.
// The port's screen is drawn from the records every frame, so what has to
// come back is what the question changed in them: the context, the box's
// text, the blank top, and the display record -- the question's own
// messages set its text layer's scroll to 0, which under a choice is the
// box's rise (src/aa_fx.c, opcode 65), and the DS copies the whole record
// back here.
static void Restore(AaCtx *ctx, AaGlobals *g)
{
	*ctx = sv.ctx;
	*g->display = sv.display;
	memcpy(g->scene->sprite, sv.sprites, sizeof sv.sprites);        /* 0x020273CC */
	g->flags1 = sv.flags1;                  /* 0x020273F8 */
	g->shake_frames = sv.shake_frames;      /* 0x02027400 */
	AaAnim_Rebuild(g, sv.objects);          /* sub_02021DE8, 0x0202740C */
	g->script_on = sv.script_on;
	g->byte37 |= 3;                 /* 0x02027424: the object pass back on */
	AaPort_RestoreState();
	AaPort_NameTag(ctx->speaker, g->tag_side);      /* with the window's map */
	AaPort_MenuScreen(0);
	AaPort_PictureNow(g->scene->picture);   /* sub_0201EC30 on the scene's */
	// and the room's pasted detail, which the reload ends with on the DS
	// (sub_0205D77C) and the resume below already does.
	AaInvest_RoomDetail(g, g->scene->picture & 0x7FFFu);
	/* the pop-up slide group by +0x240 and a character palette case by
	   +0x23C: nothing in the port's records changed under the question */
	g->state = (uint8_t) g->return_state;
	g->sub_state = (uint8_t) (g->return_state >> 8);
	g->state_b2 = (uint8_t) (g->return_state >> 16);
	g->state_b3 = (uint8_t) (g->return_state >> 24);
	AaSound_Music(g->sound, MUSIC_BACK_FADE, AA_NO_TRACK);
	Fade2(g, 1);            /* and sub_02017AA8(1, 1, 1, 0x1F), 0x0202758C */
	g->scene->flags |= SCENE_RESTORED;
	AaTouch_Request(g->touch, REQ_POP, g->lives);
	g->second_ctx = 0;                      /* sub_020250F0(0) */
}

// -- the suspended game (decision D24 B, aa_save.h) ------------------------

const AaCtx *AaSave_KeptContext(void) { return &sv.ctx; }
const AaDisplay *AaSave_KeptDisplay(void) { return &sv.display; }
const AaObjectKept *AaSave_KeptObjects(void) { return sv.objects; }

void AaSave_SwapKeptSprites(AaSprite *sprites)
{
	unsigned i;

	for (i = 0; i < AA_SCRIPT_SPRITES; ++i) {
		AaSprite t = sprites[i];

		sprites[i] = sv.sprites[i];
		sv.sprites[i] = t;
	}
}

// The globals as Start found them: what Restore puts back on No, applied
// to a copy -- the game state from return_state, the script's switch as
// put by, the object pass on.
void AaSave_KeptGlobals(const AaGlobals *g, AaGlobals *out)
{
	*out = *g;
	out->state = (uint8_t) g->return_state;
	out->sub_state = (uint8_t) (g->return_state >> 8);
	out->state_b2 = (uint8_t) (g->return_state >> 16);
	out->state_b3 = (uint8_t) (g->return_state >> 24);
	out->script_on = sv.script_on;
	out->flags1 = sv.flags1;
	out->shake_frames = sv.shake_frames;
	out->byte37 |= 3;
	out->second_ctx = 0;
}

#define SCENE_RESUMED    0x04u          // 13 [8]: the scene's byte 0 |= 4
#define MUSIC_RESUME     0x14u          // 13 [8]: sub_020254E4(0x14, +0x32)

// State 13's sub-state 8 (0x02026384) after its copies, where the port's
// screen is rebuilt from the records as Restore rebuilds it after No:
// the touch stack popped once **directly** (the slot holds it with the
// question on top, as the DS's does: 0x0202641C clears the request,
// 0x02026420-0x02026428 lower the depth; no request is posted -- the
// question's screen, parked at mode 4 phase 6, answers none, and a
// posted 0x23 stood until the watchdog dropped it: four seconds with A
// refused, and Start's question never typed, the user's hang), the
// box's text, the name tag, the top screen
// shown, the backdrop, the music from +0x32 rising over 0x14 frames, a
// fade in, the scene's byte 0 |= 4. The game state is the one the slot's
// globals hold -- Start's (AaSave_KeptGlobals).
//
// Not yet: 13 [8]'s cases by game state -- state 4 with the dialogue
// over the examine screen (display bits 0x200 and 0x800 dropped), states
// 5 and 6 loading their own pictures -- and the slide group by +0x240.
void AaSave_Resume(AaCtx *ctx, AaGlobals *g)
{
	unsigned track = g->sound->track;
	AaTouch *t = g->touch;

	t->request = 0;                         /* 0x0202641C: [+0xE30] = 0 */
	if (t->depth)                           /* 0x02026420: [+0xE31] -= 1 */
		t->depth--;
	/* sub_020437CC(+0xEA6), sub_020444E0(t, depth) at 0x020267DC and
	   0x020267E8: unread, as on No */
	AaPort_RestoreState();
	AaPort_NameTag(ctx->speaker, g->tag_side);
	AaPort_MenuScreen(0);
	AaPort_PictureNow(g->scene->picture);
	// And the room's pasted detail, which the picture's load does not
	// carry: sub_0205D77C, as the Check's return does it
	// (src/aa_touch_record.c).
	AaInvest_RoomDetail(g, g->scene->picture & 0x7FFFu);
	// Opcode 46's overlay set up again when the character is its
	// (0x02026780-0x020267A4: the character's byte 0x1D or 0x1E,
	// sub_02027C88(0 or 1)): its scroll's speed by the scene's +0x15 bit 1,
	// preset 7, layer 2 at (0, 0) and on, and BG3 off under picture 0xFFF.
	// And the item icon window's art when it is up or coming (+0x395 4 to
	// 6, sub_020300F4 at 0x02026834). Neither came back until 2026-10-26:
	// an overlay's layer was on with nothing in it, and the icon's box
	// empty, after a resume.
	if (g->character) {
		unsigned who = g->character->character & 0xFFu;

		if (who == 0x1Du || who == 0x1Eu) {
			unsigned n = who == 0x1Eu;
			AaDisplay *d = g->display;

			g->scene->scroll_dx = (int8_t) (n ? -0x0E : 0x0E);
			if (!(g->scene->flags15 & 2))
				g->scene->scroll_dx = 0;
			AaPort_Overlay(n);
			AaPort_DisplayPreset(7);
			d->layer2_x = 0;
			d->layer2_y = 0;
			d->flags |= AA_DF_LAYER_2;
			// (sub_0201C770 at 0x02027E34 then refills BG3's map
			// from 0x020A7398's rows: a layer just turned off,
			// whose next picture brings its own map.)
			if ((g->scene->picture & 0x7FFFu) == SCENE_NO_PICTURE)
				d->flags &= ~AA_DF_LAYER_1;
		}
	}
	if (ctx->run_state >= 4 && ctx->run_state <= 6)
		AaPort_IconLoad(ctx->icon_item, ctx->icon_style == 0 ? 0 : 1);
	// The music: 0x02026394 resets the sound block (sub_020259A0), then
	// the globals copied back from the backup (0x020263D8, 0x2CC bytes)
	// put the saved block over it -- the block is the globals' own +0x30
	// to +0x3B, as sub_02025874's stores say -- and 0x02026838 calls
	// sub_020254E4(0x14, +0x32) **on that saved state**. So a song that
	// was playing at Start (paused by sub_02025C24: state 2) starts
	// again and rises; one the script had faded out (state 0x13 after
	// the pause: asked, paused, fading) is loaded paused at volume 0 and
	// stays silent until the script asks for it; none (track 0xFF,
	// state 1) does nothing. The port used to zero the state and start
	// whatever +0x32 named, so a faded-out song came back at the resume
	// (the user, perf20: the cross-examination's music early).
	AaSound_Music(g->sound, MUSIC_RESUME, track);
	Fade2(g, 1);            /* and the second screen's, 0x02026998 */
	g->scene->flags |= SCENE_RESUMED;
}

void AaState_Menu(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned i, next;

	switch (g->sub_state) {
	case 0:                 /* 0x02027B30 */
		// The second put-by: the context (and the switch it runs
		// under, which the first put-by's globals hold). The objects'
		// block at 0x020CE0F8 is hidden by the blank below.
		sv.ctx = *ctx;
		sv.display = *g->display;
		sv.script_on = g->script_on;
		sv.flags1 = g->flags1;
		sv.shake_frames = g->shake_frames;
		// 0x02027B98-0x02027BC0: the script's sprites put by and every
		// slot freed. Not kept until 2026-10-26, and the question's own
		// message then freed them for good (the port's one context
		// frees at a message's start where the DS's touch context does
		// not): a sprite up at Start was gone after No and after a
		// resume.
		memcpy(sv.sprites, g->scene->sprite, sizeof sv.sprites);
		for (i = 0; i < AA_SCRIPT_SPRITES; ++i)
			g->scene->sprite[i].id = AA_SPRITE_FREE;
		AaAnim_Keep(g, sv.objects);             /* sub_02021D64, 0x02027BC8 */
		g->script_on = 0;
		if (g->state_b2 != 1 && g->state_b2 != 2) {
			Fade2(g, 2);    /* and sub_02017AA8(2, 1, 1, 0x1F), 0x02027C10 */
		}
		AaTouch_Request(g->touch, REQ_OPEN, g->lives);
		g->sub_state = 1;
		return;
	case 1:                 /* 0x02027958: the display to its defaults */
		if (g->fade_kind != 0)
			return;
		// Sub-state 0 faded the top out unless the end came from a
		// dialogue (1) or the reveal (2); then it stays, the sprites
		// gone (0x02027A50).
		AaPort_MenuScreen(g->state_b2 == 1 || g->state_b2 == 2
		                  ? AA_MENU_SCREEN_KEEP : AA_MENU_SCREEN_BLANK);
		// The object pass off for the question (0x02027A48, after the
		// third put-by): the objects stay as they were until No makes
		// them again from the put-by (sub_02021DE8, in Restore).
		g->byte37 &= (uint8_t) ~3u;
		// The DS types the question in its second context, away from
		// the top screen's box; the port types it in the box
		// (DIFFERENCES.md, "Saving"), which a choice waiting under the
		// question has risen (opcode 65). So the box goes back down
		// here, and the display record put by at the entry raises it
		// again on No.
		g->display->text_scroll_y = 0;
		ctx->window_shown = 0;          /* +0x2D of a context = 0 */
		// And for the same reason the item icon window's hold on this
		// context goes: while game state 10 is up it parks the run
		// state at 6 (sub_02030290), and the script runs only at 0 or
		// 4 (script_run, 0x020249E8) -- the DS's second context is not
		// held, but this one is, so Start with an item's icon up left
		// the question untyped and the game stuck. The put-by at the
		// entry keeps the real run state for No and for the save.
		ctx->run_state = 0;
		// The two maps cleared take the name tag with them (it is on
		// the window's map); the touch context names no speaker.
		AaPort_NameTag(0, 0);           /* sub_0201AB50 */
		g->sub_state = 2;
		return;
	case 2:                 /* 0x020278E0 */
		/* sub_02037B00 (AaPiece_Cleared), then the busy byte */
		if (!AaPiece_Cleared(&g->touch->pieces) || g->touch->busy_byte != 0)
			return;
		if (g->state_b2 != 2)
			Fade2(g, 1);
		g->sub_state = 3;
		g->state_b2 = 0;
		return;
	case 3:
		Write(ctx, g);
		return;
	case 4:                 /* 0x0202725C: back to play, or the title */
		if (g->fade_kind != 0 || AaTouch_Busy(g->touch))
			return;
		if (g->card_option == 0) {
			Word(g, WORD_TITLE);
			return;
		}
		Restore(ctx, g);
		return;
	case 5:                 /* 0x02027198: after a section-end question */
		if (g->fade_kind != 0)
			return;
		for (i = 0; i < 4u; ++i)
			if (g->section == aa_part_last[i])
				break;
		g->second_ctx = 0;              /* sub_020250F0(0) */
		AaAnim_HideSprites(g);
		// The question's box, which the port put on the top screen
		// (the DS's is the touch screen's): left up, it stood empty on
		// the black before the next part (rc1\c3_325, 2447).
		AaPort_WindowClear();
		if (i < 4u) {
			// g[0x24] = 0 and the context's +0x2D = 0: the touch
			// context down, and with it its text (the port's is the
			// box's canvas, which would otherwise stay over the
			// episode select).
			AaTitle_Message(ctx, g, AA_TITLE_NO_MESSAGE);
			Word(g, (uint32_t) (i + 1u) << 24 | STATE_CASE_END);
			return;
		}
		ctx->message = NEXT_MESSAGE;
		// Its text with it. The DS's line is on the touch screen, which
		// the next part's picture replaces; the port's is the box's
		// canvas on the view, and it stayed over the next part's card a
		// moment after the save's panel had gone (the user, perf53).
		AaPort_TextClear();
		next = AaSection_PartState(g->section);
		if (next == 0) {
			g->state_trap = 1;      // past the table: not a part
			return;
		}
		Word(g, next);
		AaTouch_Request(g->touch, REQ_NEXT, g->lives);
		return;
	case 6:                 /* 0x02027084: "Save failed.", then A */
		if (!(ctx->flags & AA_CF_HALTED) || !(pad->pressed & AA_KEY_A)) {
			// Waiting: top OAM 40 and 41 hidden every frame
			// (0x02027160): 40 is the last penalty mark, 41 the
			// script's first sprite (aa_vm.h, its own hook).
			AaPort_HideSprite(40);
			AaPort_ScriptSpriteHide(41);
			return;
		}
		Say(ctx, g, g->state_b3 ? MSG_SAVE_STAGE : MSG_SAVE_SUSPEND,
		    SAY_Y_QUESTION);            /* 0x02027114 */
		g->card_option = 0;
		AaTouch_Request(g->touch, REQ_OPEN, g->lives);
		g->sub_state = 3;
		g->state_b2 = 0;
		return;
	case 7:                 /* 0x02027020: 60 frames */
		if (++g->state_b2 < HOLD_FRAMES)
			return;
		if (g->state_b3 == 0) {
			Fade2(g, 2);
			g->sub_state = 4;
		} else {
			g->sub_state = 5;
		}
		g->state_b2 = 0;
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

// -- touch state 1C (0x02045BAC, table 0x020BBBE8) ----------------------

static void E_Load(AaGlobals *g)           /* mode 0, 0x020459B8 */
{
	AaTouch *t = g->touch;

	if (g->fade2_kind != 0)                 /* 0x020459D0 */
		return;
	/* the same containers as 0F's but sai_20, 0x0257FD94 in English:
	   "Deleting..." (AA_SAVE_SHOW_DELETING) */
	t->busy_byte = 2;
	AaTouch_Layout(t, 0x23);
	t->byte_698 = 1;
	g->card_option = 1;                     /* No */
	t->highlight = 0;                       /* as Q_Load's (0x02047948) */
	Mode(t, 1);
}

static void E_In(AaCtx *ctx, AaGlobals *g)  /* mode 1, 0x02045574 */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:
		PlatesReset();
		sv.p[P_HINT].hidden = 1;
		HighlightCursor(g, 0);
		t->phase[d] = 1;
		sv.count = 0;
		return;
	case 1:         /* the panel in; the second screen fades in */
		if (sv.count++ == 0)
			Fade2(g, 1);
		if (SlideTo(&sv.p[P_PANEL], 0))
			t->phase[d] = 2;
		return;
	case 2:         /* sub_020251E8(), then message 4 */
		if (g->fade_kind != 0)
			return;
		// Of sub_020251E8 the port has the sections in ROM and the canvas
		// it clears per message; what is left is the blips-off cleared
		// (0x0202527C).
		ctx->flags2 &= ~AA_CF2_NO_BLIPS;
		Say(ctx, g, MSG_ERASE, SAY_Y_QUESTION);         /* 0x0204576C */
		t->phase[d] = 3;
		return;
	case 3:         /* Yes and No in; no wait for the highlight */
		if (!PlatesIn(ctx))
			return;
		HighlightCursor(g, 0);
		t->byte_e2a = 1;
		t->busy_word = 0;
		t->request = 0;
		Mode(t, 2);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

static void E_Input(AaGlobals *g, const AaPad *pad)    /* mode 2, 0x0204525C */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	if (t->phase[d] == 0) {
		// 0x020452DC-0x020453D0, in order; a tap (0x020BBB94) has no
		// pointer here.
		if (pad->pressed & (AA_KEY_LEFT | AA_KEY_RIGHT)) {
			AaSound_Effect(EFFECT_MOVE);
			g->card_option ^= 1u;
		}
		if ((pad->pressed & AA_KEY_B) ||
		    ((pad->pressed & AA_KEY_A) && g->card_option != 0))
			t->request = REQ_ERASE_NO;
		else if (pad->pressed & AA_KEY_A)
			t->request = REQ_ERASE_YES;
		if (t->request == REQ_ERASE_NO) {
			t->request = 0;
			g->card_option = 1;
			t->phase[d] = 1;
		} else if (t->request == REQ_ERASE_YES) {
			t->request = 0;
			g->card_option = 0;
			t->phase[d] = 1;
		}
		return;
	}
	AaSound_Effect(EFFECT_OK);
	if (g->state == 14)
		g->sub_state = 3;               /* state 14 acts */
	if (g->card_option) {
		Mode(t, 3);
	} else {
		sv.p[P_SAVING].hidden = 1;
		Mode(t, 4);
	}
}

// Both answers end here: the box down, the stack to 1B, and the game
// word 0x400 -- the CAPCOM logo, then the title (0x020450E8).
static void E_End(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;

	/* sub_02043898() hides the touch screen's sprites, and the
	   display's +0xA4 &= ~0x400: the second screen's alone */
	t->byte_698 = 0;
	AaTitle_Message(ctx, g, AA_TITLE_NO_MESSAGE);
	g->second_ctx = 0;
	t->request = 0;
	t->busy_word = 0;
	Word(g, WORD_LOGO);
	t->depth = 0;
	t->state[0] = AA_TS_REST2;
	t->mode[0] = 0;
	t->phase[0] = 0;
	t->state_b3[0] = 0;
}

static void E_No(AaCtx *ctx, AaGlobals *g)  /* mode 3, 0x02044F90 */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:
		sv.count = 0;
		t->phase[d] = 1;
		return;
	case 1:
		if (++sv.count >= BLINK_FRAMES)
			t->phase[d] = 2;
		return;
	case 2:
		if (!TurnAway(&sv.p[P_YES]))
			return;
		t->request = 0;
		Fade2(g, 2);
		t->phase[d] = 3;
		return;
	case 3:
		if (g->fade_kind == 0)
			E_End(ctx, g);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

static void E_Yes(AaCtx *ctx, AaGlobals *g, const AaPad *pad)   /* mode 4, 0x020448C4 */
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0: case 1: case 2: case 3: case 4: case 5:
		// As 0F's mode 4: the blink, No away, Yes across, "Saving..."
		// in. (0F's phase 0 waits for the highlight; so does this.)
		Q_Yes(g);
		return;
	case 6:         /* "Saving..." blinks; state 14's sub-state decides */
		if (g->sub_state == 7) {
			ctx->flags2 &= ~AA_CF2_NO_BLIPS;        /* sub_020251E8() first */
			Say(ctx, g, MSG_SAVE_FAILED, SAY_Y_NOTE);       /* 0x02044B24 */
			t->phase[d] = 7;
		} else if (g->sub_state == 6) {
			Fade2(g, 2);
			t->phase[d] = 9;
		}
		return;
	case 7:         /* "Saving..." away; A: the question again */
		if (!sv.p[P_SAVING].hidden) {
			if (TurnAway(&sv.p[P_SAVING]))
				sv.p[P_SAVING].hidden = 1;
			return;
		}
		if (!(ctx->flags & AA_CF_HALTED) || !(pad->pressed & AA_KEY_A))
			return;
		Say(ctx, g, MSG_ERASE, SAY_Y_QUESTION);         /* 0x02044BE8 */
		sv.p[P_YES].x = YES_X;
		sv.p[P_YES].angle = EDGE_ON;
		sv.p[P_YES].hidden = 0;
		g->sub_state = 2;
		t->phase[d] = 8;
		return;
	case 8:
		if (TurnIn(&sv.p[P_YES], TURN_STEP) & TurnIn(&sv.p[P_NO], TURN_STEP))
			Mode(t, 2);
		return;
	case 9:
		if (g->fade_kind == 0)
			E_End(ctx, g);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

void AaTouch_State1C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	unsigned mode = t->mode[d], phase = t->phase[d], hide = 0;

	switch (mode) {
	case 0: E_Load(g); break;
	case 1: E_In(ctx, g); break;
	case 2: E_Input(g, pad); break;
	case 3: E_No(ctx, g); break;
	case 4: E_Yes(ctx, g, pad); break;
	default: g->state_trap = 1; return;
	}
	if (t->state[t->depth] != AA_TS_ERASE) {
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		return;
	}
	if (mode == 3 && phase == 1)
		hide = Blinking(sv.count) ? AA_SAVE_SHOW_NO : 0;
	if (mode == 4 && phase == 1)
		hide = Blinking(sv.count) ? AA_SAVE_SHOW_YES : 0;
	if (mode == 4 && phase == 6 && g->frames % SAVING_PERIOD >= SAVING_SHOWN)
		hide = AA_SAVE_SHOW_SAVING;
	Show(g, hide, 1, AA_SAVE_SHOW_DELETING);
}

// -- game state 14 (0x02027E6C) -------------------------------------------

void AaState_Erase(AaCtx *ctx, AaGlobals *g)
{
	int r;

	(void) ctx;
	switch (g->sub_state) {
	case 0:                 /* both screens out (0x02027ECC the second's) */
		Fade2(g, 2);
		g->sub_state = 1;
		return;
	case 1:
		if (g->fade_kind != 0 || g->fade2_kind != 0)   /* 0x02027EFC the second's */
			return;
		AaPort_MenuScreen(AA_MENU_SCREEN_BLANK);        /* nothing is up yet; as state 10's */
		g->sub_state = 2;
		return;
	case 2:                 /* 1C answers by writing 3 */
		return;
	case 3:
		if (g->fade_kind != 0)
			return;
		if (g->card_option != 0) {
			g->sub_state = 6;
			g->state_b2 = 0;
			return;
		}
		/* sub_0200744C: the slot's and the header's RAM zeroed */
		AaPort_SaveLock();
		g->sub_state = 4;
		return;
	case 4:                 /* sub_02028748: the zero header */
		r = AaPort_SaveEraseHeader();
		if (r == 0)
			return;
		if (r < 0) {
			AaPort_SaveUnlock();
			g->sub_state = 7;
			return;
		}
		g->sub_state = 5;
		g->state_b2 = 0;
		return;
	case 5:                 /* sub_020286EC(g[0xA]): the zero slots */
		r = AaPort_SaveEraseSlot(g->state_b2);
		if (r == 0)
			return;
		if (r < 0) {
			AaPort_SaveUnlock();
			g->sub_state = 7;
			return;
		}
		if (++g->state_b2 > 1u) {
			AaPort_SaveUnlock();
			g->sub_state = 6;
			g->state_b2 = 0;
		}
		return;
	default:                /* 6, 7: 1C watches for them */
		return;
	}
}
