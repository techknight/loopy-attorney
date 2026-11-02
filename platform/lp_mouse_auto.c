// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The mouse autopilot**, for a capture only (make 'CFLAGS_EXTRA=
// -DLP_MOUSE_AUTOPILOT'; decision D1, notes\docs\mouse.md). It proves the
// mouse the honest way: it never touches the pointer. It asks the
// emulator to move the mouse and press its buttons -- LoopyMSE's mouse
// fork, run with --autodrive -- and everything after that is the path a
// player's hand takes: the XN-110's counters, the sampler, the shaping,
// the targets, the keys. The protocol is loopy-maniac's
// (platform/lp_apmouse.c there): four VDP registers the port's video
// leaves alone in this build,
//
//   BG_SUBPAL[0]  where the pointer is,   (y << 8) | x
//   BG_SUBPAL[1]  where it should go,     (y << 8) | x
//   BG_SCROLL[0]  0x0A00, bit 0 a target, bit 1 the left button, bit 2 the right
//   BG_SCROLL[1]  the script's step, for watching a run
//
// The script is a tour of the investigation from case 2's first part
// (boot it with LP_GAME_PART=1): the dialogue by clicks, the command
// menu's words, Examine at a point, Move's rows, the court record's slots
// and its page's arrows, and Back with the right button. Where it is,
// and where it stopped, is the step number in the strip's bottom-right
// corner. Each click is found by what it does -- a key, or a list's item
// -- among the targets the frame registered, so the script names no
// coordinates but the Examine point's.

#ifdef LP_MOUSE_AUTOPILOT

#include <stdint.h>
#include <stdio.h>

#include "loopy.h"
#include "aa_vm.h"
#include "aa_touch.h"
#include "aa_mouse.h"
#include "lp_game.h"
#include "lp_input.h"
#include "lp_choice.h"
#include "lp_mouse.h"
#include "lp_mouse_auto.h"

enum {
	OP_ADVANCE,     // click the view until `a` holds
	OP_KEY,         // click the target that presses key `a`
	OP_CHOICE,      // click list item `a`
	OP_POINT,       // click the view at (a, b)
	OP_RIGHT,       // the right button
	OP_WAIT,        // until `a` holds
	OP_PAUSE,       // `a` frames
	OP_EXPECT,      // until the court record shows `a` (X_*) at `b`; else the run fails
	OP_END
};

// What OP_EXPECT reads off the court record, on the tab on show.
enum { X_COL, X_ROW, X_TAB, X_CHECK_PAGE };

enum { U_NONE, U_MENU, U_EXAMINE, U_MOVE, U_RECORD, U_DETAIL, U_NOT_MENU,
       U_QUESTION, U_SELECT, U_PLAYING, U_TITLE_MENU, U_STATEMENT, U_RKEY,
       U_NO_RECORD, U_SETTINGS };

typedef struct {
	uint8_t op;
	uint16_t a, b;
} Step;

#ifndef LP_MOUSE_TOUR
#define LP_MOUSE_TOUR 1
#endif

#if LP_MOUSE_TOUR == 1
// **The investigation** (boot LP_GAME_PART=1, case 2's first part).
static const Step script[] = {
	{ OP_ADVANCE, U_MENU, 0 },      /* the part's card and the opening */
	{ OP_CHOICE, 0, 0 },            /* "Examine" */
	{ OP_WAIT, U_EXAMINE, 0 },
	{ OP_POINT, 128, 96 },          /* a look at the middle of the room */
	{ OP_ADVANCE, U_EXAMINE, 0 },
	{ OP_RIGHT, 0, 0 },             /* Back */
	{ OP_WAIT, U_MENU, 0 },
	{ OP_CHOICE, 1, 0 },            /* "Move" */
	{ OP_WAIT, U_MOVE, 0 },
	{ OP_PAUSE, 60, 0 },
	{ OP_RIGHT, 0, 0 },             /* Back, without going */
	{ OP_WAIT, U_MENU, 0 },
	{ OP_KEY, AA_KEY_R, 0 },        /* "R Record" */
	{ OP_WAIT, U_RECORD, 0 },
	{ OP_CHOICE, 0, 0 },            /* the item under the cursor: it opens */
	{ OP_WAIT, U_DETAIL, 0 },
	{ OP_PAUSE, 60, 0 },
	{ OP_KEY, AA_KEY_LEFT, 0 },     /* "<": the item before (round) */
	{ OP_PAUSE, 60, 0 },
	{ OP_RIGHT, 0, 0 },             /* Back to the list */
	{ OP_WAIT, U_RECORD, 0 },
	{ OP_KEY, AA_KEY_R, 0 },        /* the other tab */
	{ OP_PAUSE, 90, 0 },
	{ OP_WAIT, U_RECORD, 0 },
	{ OP_RIGHT, 0, 0 },             /* and out */
	{ OP_WAIT, U_MENU, 0 },
	{ OP_CHOICE, 1, 0 },            /* "Move", and this time go */
	{ OP_WAIT, U_MOVE, 0 },
	{ OP_CHOICE, 0, 0 },            /* the first place */
	{ OP_WAIT, U_NOT_MENU, 0 },
	{ OP_ADVANCE, U_MENU, 0 },
	{ OP_END, 0, 0 },
};
#elif LP_MOUSE_TOUR == 4
// **The court record by clicks** (boot LP_GAME_PART=14: fifteen pieces
// of evidence and eleven profiles, two pages of each; item 0x67, the
// second page's slot 5, has a Check of three pages). Every click is
// checked by what it should have done (OP_EXPECT), so a click that
// lands wrong stops the run there. The user's perf44 report: a click
// walked the cursor by keys and never reached the second row.
#define TAP_BACK 0xF0                   /* the list's arrows' items */
#define TAP_ON   0xF1                   /* (platform/lp_record.h) */
static const Step script[] = {
	{ OP_ADVANCE, U_RKEY, 0 },      /* the part's opening, until R is offered */
	{ OP_KEY, AA_KEY_R, 0 },        /* "R Record" */
	{ OP_WAIT, U_RECORD, 0 },
	{ OP_EXPECT, X_TAB, 0 },
	{ OP_EXPECT, X_ROW, 0 },
	{ OP_CHOICE, 5, 0 },            /* a slot on the second row */
	{ OP_EXPECT, X_COL, 5 },
	{ OP_EXPECT, X_ROW, 0 },        /* and no page turned */
	{ OP_CHOICE, 2, 0 },            /* back up to the first row */
	{ OP_EXPECT, X_COL, 2 },
	{ OP_CHOICE, TAP_ON, 0 },       /* the right arrow: the next page */
	{ OP_EXPECT, X_ROW, 1 },
	{ OP_CHOICE, 5, 0 },            /* item 0x67 */
	{ OP_EXPECT, X_COL, 5 },
	{ OP_CHOICE, 5, 0 },            /* the item chosen: it opens */
	{ OP_WAIT, U_DETAIL, 0 },
	{ OP_PAUSE, 30, 0 },
	{ OP_KEY, AA_KEY_A, 0 },        /* the Check plate */
	{ OP_EXPECT, X_CHECK_PAGE, 0 },
	{ OP_PAUSE, 30, 0 },
	{ OP_POINT, 128, 90 },          /* a click on the picture: the next page */
	{ OP_EXPECT, X_CHECK_PAGE, 1 },
	{ OP_RIGHT, 0, 0 },             /* Back to the item */
	{ OP_WAIT, U_DETAIL, 0 },
	{ OP_PAUSE, 30, 0 },
	{ OP_KEY, AA_KEY_LEFT, 0 },     /* the detail's left arrow: the item before */
	{ OP_EXPECT, X_COL, 4 },
	{ OP_PAUSE, 30, 0 },
	{ OP_KEY, AA_KEY_B, 0 },        /* the Back plate */
	{ OP_WAIT, U_RECORD, 0 },
	{ OP_CHOICE, TAP_BACK, 0 },     /* the left arrow: the first page */
	{ OP_EXPECT, X_ROW, 0 },
	{ OP_KEY, AA_KEY_R, 0 },        /* the Profiles plate */
	{ OP_EXPECT, X_TAB, 1 },
	{ OP_CHOICE, 6, 0 },            /* a profile on the second row */
	{ OP_EXPECT, X_COL, 6 },
	{ OP_RIGHT, 0, 0 },             /* and out */
	{ OP_PAUSE, 60, 0 },
	{ OP_END, 0, 0 },
};
#elif LP_MOUSE_TOUR == 5
// **Presenting by clicks** (boot LP_GAME_PART=3: an investigation with
// nine pieces of evidence): the menu's "Present", a click straight to a
// slot on the second row, a page turn and back by the arrows, then the
// Present plate, which hands the item over and takes the record away.
// (Not clicked on through the reply: April's answer opens the record
// again for a present of the game's own, which is not this tour's.)
static const Step script[] = {
	{ OP_ADVANCE, U_MENU, 0 },      /* the part's opening */
	{ OP_CHOICE, 3, 0 },            /* "Present" */
	{ OP_WAIT, U_RECORD, 0 },
	{ OP_EXPECT, X_TAB, 0 },
	{ OP_CHOICE, 6, 0 },            /* a slot on the second row */
	{ OP_EXPECT, X_COL, 6 },
	{ OP_EXPECT, X_ROW, 0 },
	{ OP_CHOICE, 0xF1, 0 },         /* the next page: the ninth item */
	{ OP_EXPECT, X_ROW, 1 },
	{ OP_CHOICE, 0xF0, 0 },         /* and back */
	{ OP_EXPECT, X_ROW, 0 },
	{ OP_CHOICE, 6, 0 },
	{ OP_EXPECT, X_COL, 6 },
	{ OP_KEY, AA_KEY_X, 0 },        /* the Present plate: handed over */
	{ OP_PAUSE, 90, 0 },            /* (past the slide, when the record's state is neither) */
	{ OP_WAIT, U_NO_RECORD, 0 },
	{ OP_PAUSE, 120, 0 },           /* the reply begins; that is the end */
	{ OP_WAIT, U_NO_RECORD, 0 },
	{ OP_END, 0, 0 },
};
#elif LP_MOUSE_TOUR == 3
// **The title and case 1's trial** (the ordinary boot): "New Game" and
// "A Start" by their words, the dialogue by clicks (the choices answered
// by clicking an answer, a different one each time), then in the
// cross-examination a press by "L Press" and the record by "R Present",
// and Back out of it.
static const Step script[] = {
	{ OP_WAIT, U_TITLE_MENU, 0 },
	{ OP_CHOICE, 0, 0 },            /* "New Game" */
	{ OP_WAIT, U_SELECT, 0 },
	{ OP_KEY, AA_KEY_A, 0 },        /* "A Start" */
	{ OP_WAIT, U_PLAYING, 0 },
	{ OP_ADVANCE, U_STATEMENT, 0 },
	{ OP_KEY, AA_KEY_L, 0 },        /* "L Press" */
	{ OP_PAUSE, 60, 0 },
	{ OP_ADVANCE, U_STATEMENT, 0 },
	{ OP_KEY, AA_KEY_R, 0 },        /* "R Present" */
	{ OP_WAIT, U_RECORD, 0 },
	{ OP_PAUSE, 60, 0 },
	{ OP_RIGHT, 0, 0 },             /* Back */
	{ OP_WAIT, U_STATEMENT, 0 },
	{ OP_END, 0, 0 },
};
#elif LP_MOUSE_TOUR == 6
// **The title's Settings** (the ordinary boot): "Settings" by its word,
// the skip changed by a click on its row in the view and the text box
// stepped by a click on its own, "B Back", then "New Game".
static const Step script[] = {
	{ OP_WAIT, U_TITLE_MENU, 0 },
	{ OP_PAUSE, 60, 0 },
	{ OP_CHOICE, 2, 0 },            /* "Settings" */
	{ OP_WAIT, U_SETTINGS, 0 },
	{ OP_PAUSE, 90, 0 },
	{ OP_CHOICE, 0, 0 },            /* the skip's row: on */
	{ OP_PAUSE, 90, 0 },
	{ OP_CHOICE, 1, 0 },            /* the text box's row: Checker */
	{ OP_PAUSE, 90, 0 },
	{ OP_KEY, AA_KEY_B, 0 },        /* "B Back" */
	{ OP_WAIT, U_TITLE_MENU, 0 },
	{ OP_PAUSE, 90, 0 },
	{ OP_CHOICE, 0, 0 },            /* "New Game" */
	{ OP_WAIT, U_SELECT, 0 },
	{ OP_END, 0, 0 },
};
#else
// **A case's end** (boot LP_GAME_REVEAL=1): the reveal, the save
// question answered No with a click on the word, the episode select by
// its arrows, and case 1 started from its name.
static const Step script[] = {
	{ OP_ADVANCE, U_QUESTION, 0 },  /* the reveal's line, then any click */
	{ OP_CHOICE, 1, 0 },            /* "No" */
	{ OP_WAIT, U_SELECT, 0 },
	{ OP_KEY, AA_KEY_LEFT, 0 },     /* "<": case 1 */
	{ OP_PAUSE, 60, 0 },
	{ OP_WAIT, U_SELECT, 0 },
	{ OP_KEY, AA_KEY_RIGHT, 0 },    /* ">": case 2 again */
	{ OP_PAUSE, 60, 0 },
	{ OP_WAIT, U_SELECT, 0 },
	{ OP_KEY, AA_KEY_LEFT, 0 },     /* and back to case 1 */
	{ OP_PAUSE, 60, 0 },
	{ OP_WAIT, U_SELECT, 0 },
	{ OP_KEY, AA_KEY_A, 0 },        /* "A Start" */
	{ OP_WAIT, U_PLAYING, 0 },
	{ OP_END, 0, 0 },
};
#endif

#define DEADLINE   1800u        // frames an actuation may take
#define ADVANCE_GAP 6u          // frames between clicks on the view
#define STEP_GAP    10u         // frames between steps
// Frames the pointer must stay inside a target before the press. On a
// heavy screen the emulator can apply a queued move more than once, so a
// pointer that only passes through the target would be clicked wherever
// it lands. The likely story of a run where the record list's "R
// Profiles" ended as a click at (255, 187) -- A on the list, and the item
// opened (m9-mousetour1d_*).
#define SETTLE      4u
static unsigned inside;

enum { PH_IDLE, PH_CHASE, PH_PRESS, PH_RELEASE };

static unsigned pc, phase, age, gap;
static int tgt_x, tgt_y, tgt_valid;
// Where the click is aimed, and the rectangle any point of which will do.
static int aim_x, aim_y, box_x0, box_y0, box_x1, box_y1;
static uint16_t req;
static int failed;

static void Publish(void)
{
	uint16_t ctl = 0x0A00;

	if (tgt_valid)
		ctl |= 1u;
	if (req & MOUSE_BTN_LEFT)
		ctl |= 2u;
	if (req & MOUSE_BTN_RIGHT)
		ctl |= 4u;
	VDP.BG_SUBPAL[0] = (uint16_t) ((LP_MouseY() << 8) | LP_MouseX());
	VDP.BG_SUBPAL[1] = (uint16_t) ((tgt_y << 8) | tgt_x);
	VDP.BG_SCROLL[0] = ctl;
	VDP.BG_SCROLL[1] = (uint16_t) (pc & 0xFFFu);
}

static int Holds(unsigned u)
{
	const AaGlobals *g = LP_GameGlobals();
	const AaTouch *t = g->touch;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	unsigned top = t->state[d], mode = t->mode[d];

	switch (u) {
	case U_MENU:
		return g->state == 4 && top == AA_TS_PANEL && mode == 4 && !AaTouch_Busy(t);
	case U_NOT_MENU:
		return !(top == AA_TS_PANEL && mode == 4) && top != AA_TS_MOVE;
	case U_EXAMINE:
		return top == AA_TS_EXAMINE && mode == 2;
	case U_MOVE:
		return top == AA_TS_MOVE && mode == 2;
	case U_RECORD:
		return top == AA_TS_RECORD && mode == 2;
	case U_DETAIL:
		return top == AA_TS_DETAIL && !AaTouch_Busy(t);
	case U_QUESTION:
		return top == AA_TS_MENU && mode == 2;
	case U_SELECT:
		return top == AA_TS_TITLE && mode == 3 && t->phase[d] == 1;
	case U_PLAYING:
		return g->state == 3 || g->state == 4;
	case U_TITLE_MENU:
		return top == AA_TS_TITLE && mode == 1 && t->phase[d] == 2;
	case U_SETTINGS:
		return top == AA_TS_TITLE && mode == 1 && t->phase[d] == 5;
	case U_NO_RECORD:
		return top != AA_TS_RECORD && top != AA_TS_DETAIL;
	case U_RKEY: {
		int x, y;

		return LP_MouseFindKey(AA_KEY_R, &x, &y);
	}
	case U_STATEMENT: {
		// A cross-examination's statement, halted: what the strip
		// offers Press and Present on (platform/lp_strip.c).
		const AaCtx *ctx = LP_GameCtx();

		return g->state == 6 && g->sub_state == 1 && (ctx->flags & AA_CF_HALTED)
		       && !(ctx->scratch & 1) && g->fade_kind == 0
		       && !(ctx->flags & (AA_CF_ARMED | AA_CF_WAIT_KEY)) && !AaTouch_Busy(t);
	}
	default:
		return 1;
	}
}

// OP_EXPECT's reading: the record at rest (the list's mode 2, the detail
// settled, or the Check up), and what is asked of it.
static int Expect(unsigned what, unsigned want, unsigned *got)
{
	const AaGlobals *g = LP_GameGlobals();
	const AaTouch *t = g->touch;
	const AaListCursor *c = &t->cursor;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;

	switch (what) {
	case X_COL:
		*got = c->profiles ? c->profile_col : c->col;
		return (Holds(U_RECORD) || Holds(U_DETAIL)) && *got == want;
	case X_ROW:
		*got = c->profiles ? c->profile_row : c->row;
		return Holds(U_RECORD) && *got == want;
	case X_TAB:
		*got = c->profiles;
		return Holds(U_RECORD) && *got == want;
	case X_CHECK_PAGE:
		*got = t->scr[d].byte2f;
		return AaRecord_CheckUp(g) && t->mode[d] == 4 && t->phase[d] == 3 && *got == want;
	default:
		*got = 0xFFu;
		return 0;
	}
}

static void Fail(const char *why, unsigned got)
{
	failed = 1;
	printf("A FAIL step %u: %s (read %u)\n", pc, why, got);
}

static uint16_t pending_button;

// Aim at (x, y) and press `button` anywhere within `slack` of it; the
// right button needs no aim.
static void Actuate(int x, int y, uint16_t button, int slack_x, int slack_y)
{
	aim_x = x < 0 ? 0 : x > 255 ? 255 : x;
	aim_y = y < 0 ? 0 : y > 223 ? 223 : y;
	box_x0 = aim_x - slack_x;
	box_x1 = aim_x + slack_x;
	box_y0 = aim_y - slack_y;
	box_y1 = aim_y + slack_y;
	tgt_x = aim_x;
	tgt_y = aim_y;
	pending_button = button;
	age = 0;
	inside = 0;
	if (button == MOUSE_BTN_RIGHT) {
		tgt_valid = 0;
		req = button;
		phase = PH_PRESS;
	} else {
		tgt_valid = 1;
		req = 0;
		phase = PH_CHASE;
	}
}

static void Next(void)
{
	printf("A step %u done\n", pc);
	pc++;
	age = 0;
	gap = STEP_GAP;
}

// One frame, after the mouse is read.
void LP_MouseAutoTick(void)
{
	const Step *s;
	int x, y;

	if (failed || !LP_MousePresent()) {
		Publish();
		return;
	}
	s = &script[pc < sizeof script / sizeof script[0] ? pc : 0];
	if (phase != PH_IDLE && ++age > DEADLINE) {
		Fail("the click never landed", phase);
		tgt_valid = 0;
		req = 0;
		Publish();
		return;
	}
	switch (phase) {
	case PH_CHASE:
		x = LP_MouseX();
		y = LP_MouseY();
		if (x >= box_x0 && x <= box_x1 && y >= box_y0 && y <= box_y1) {
			// Held where it is until it has stayed (SETTLE).
			if (++inside < SETTLE) {
				tgt_x = x;
				tgt_y = y;
				break;
			}
			req = pending_button;
			tgt_valid = 0;
			phase = PH_PRESS;
			break;
		}
		inside = 0;
		// **Halfway, each time.** The emulator re-sends a move when the
		// game's frame outlasts its wait, and on a heavy screen the
		// same move landed twice: the pointer rocked either side of
		// the target for ever. Aimed halfway, a doubled move lands on
		// it and a single one closes half the gap.
		tgt_x = x + (aim_x - x) / 2 + (aim_x > x ? 1 : aim_x < x ? -1 : 0);
		tgt_y = y + (aim_y - y) / 2 + (aim_y > y ? 1 : aim_y < y ? -1 : 0);
		break;
	case PH_PRESS:
		if (LP_MouseHeld() & req) {
			req = 0;
			tgt_valid = 0;
			phase = PH_RELEASE;
		}
		break;
	case PH_RELEASE:
		if (!(LP_MouseHeld() & (MOUSE_BTN_LEFT | MOUSE_BTN_RIGHT))) {
			phase = PH_IDLE;
			age = 0;
			if (s->op == OP_ADVANCE)
				gap = ADVANCE_GAP;
			else
				Next();
		}
		break;
	default:
		if (gap) {
			gap--;
			break;
		}
		switch (s->op) {
		case OP_ADVANCE:
			if (Holds(s->a)) {
				Next();
				break;
			}
			// A choice is answered by a click on an answer -- the
			// next one round each time, so a wrong first answer is
			// not repeated for ever (the pad's LP_GAME_AUTO does the
			// same) -- and never by a click on whatever lies under
			// the middle of the view.
			if (LP_ChoiceUp()) {
				static unsigned answer;
				unsigned n;

				for (n = 0; n < 3u; ++n)
					if (LP_MouseFindItem((answer + n) % 3u, &x, &y))
						break;
				if (n == 3u)
					break;
				answer = (answer + n + 1u) % 3u;
				Actuate(x, y, MOUSE_BTN_LEFT, 2, 4);
				break;
			}
			Actuate(128, 96, MOUSE_BTN_LEFT, 8, 8);
			break;
		case OP_KEY:
			if (!LP_MouseFindKey(s->a, &x, &y)) {
				if (++age > DEADLINE)
					Fail("no target presses that key", s->a);
				break;
			}
			Actuate(x, y, MOUSE_BTN_LEFT, 2, 4);
			break;
		case OP_CHOICE:
			if (!LP_MouseFindItem(s->a, &x, &y)) {
				if (++age > DEADLINE)
					Fail("no target is that item", s->a);
				break;
			}
			Actuate(x, y, MOUSE_BTN_LEFT, 2, 4);
			break;
		case OP_POINT:
			Actuate(s->a, s->b, MOUSE_BTN_LEFT, 1, 1);
			break;
		case OP_RIGHT:
			Actuate(LP_MouseX(), LP_MouseY(), MOUSE_BTN_RIGHT, 0, 0);
			break;
		case OP_WAIT:
			if (Holds(s->a)) {
				age = 0;
				Next();
			} else if (++age > DEADLINE) {
				Fail("the screen never came", s->a);
			}
			break;
		case OP_PAUSE:
			Next();
			gap = s->a;
			break;
		case OP_EXPECT: {
			unsigned got;

			if (Expect(s->a, s->b, &got)) {
				Next();
			} else if (++age > DEADLINE) {
				static const char *const what[] = {
					"column", "page", "tab", "Check page"
				};

				Fail(s->a < 4u ? what[s->a] : "?", got);
			}
			break;
		}
		default:        /* OP_END */
			break;
		}
		break;
	}
	Publish();
}

// The phase as a letter: Idle, Chase, Press, Release.
char LP_MouseAutoPhase(void) { return "ICPR"[phase & 3u]; }

// The step, and whether it stopped, for the strip's corner.
unsigned LP_MouseAutoStep(void) { return pc; }
int LP_MouseAutoFailed(void) { return failed; }
int LP_MouseAutoDone(void) { return script[pc < sizeof script / sizeof script[0] ? pc : 0].op == OP_END; }

#endif
