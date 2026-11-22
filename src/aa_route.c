// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The route player (src/aa_route.h): the walker's baked decisions
// replayed on the pad, keyed on the game's state.
//
// The steps are taken in order. The driver keeps the first step not yet
// taken and, on a screen at rest, asks whether that step applies to it
// (`Next`): a step for a room the player is not in is reached by Move
// through the room table's exits first; a choice's step is found by its
// message when the answers come up, wherever the choice fell in the
// sweep; a step whose screen never comes is given up after a bounded
// wait and counted as skipped, so a run never parks on it. What a
// player would press to get through the text -- A, every other frame
// -- is the default wherever no step applies, as in the walker.
//
// Every key is the port's own (src/aa_vm.h); the two things written
// directly are what the DS's pen would have set: Examine's cursor and
// nothing else (the walker does the same, host/walk_inv.c), and the
// evidence examine's cursor is moved by the held directions.

#include <string.h>

#include "aa_route.h"
#include "aa_touch.h"
#include "aa_touch_inv.h"
#include "aa_spot.h"
#include "aa_talk.h"
#include "aa_move.h"
#include "aa_anim.h"
#include "aa_drive.h"

#define KEY_GAP         2u      // frames of nothing after a key (the walker's KEY_HOLD)
#define GAP             rt.gap_frames   // KEY_GAP, or AaRoute_Pace's
#define READ_TYPED_MAX  90u     // the pace's most added for a long line's typing
#define NUDGE_FRAMES    600u    // the pace's A for text that waits without the flag
#define MENU_GAP        30u     // after A on a plate: the flip (the walker's MENU_FLIP_HOLD)
#define STUCK_MAX       4u      // list steps that moved the cursor nowhere
#define XX_STUCK_MAX    8u      // frames the evidence examine's cursor would not move
#define PANS_MAX        4u      // pans tried for one hotspot
#define ADVANCES_MAX    80u     // statements passed while a step waits for its own
#define UNMET_FRAMES    3600u   // frames a step may wait on a screen it cannot use
#define EVENTS          32u
#define NO_STEP         0xFFFFFFFFu
#define NO_ROOM         0xFFu
#define OPTIONS(ctx)    ((ctx)->token == 0x08u ? 2u : 3u)
#define CONTINUE_MODE   4u      // the title's Continue (src/aa_title.c, T_MODE_CONTINUE)
#define CONTINUE_ROW    1u      // the title menu's Continue plate (card_option)
#define SUSPEND_WAIT    300u    // frames from Start for the question to come
#define SUSPEND_COOL    240u    // and before Start is tried again when it did not

static struct {
	const AaRouteStep *steps;
	unsigned count, case_index, flags, hold_frames;
	uint8_t done[AA_ROUTE_MAX_STEPS / 8];
	unsigned first;                 // the first step not taken or skipped
	unsigned gap, hold;
	unsigned gap_frames, read_frames;       // AaRoute_Pace
	unsigned rest, typed, idle;             // the pace's counts (ReadOn)
	unsigned sit, last_sit;
	unsigned last_picture, last_state;
	int in_testimony;
	unsigned taken, skipped, penalties;
	unsigned stuck, last_cursor;    // a list's cursor that would not move
	unsigned pans_left;
	unsigned aim;                   // the examine step whose cursor is easing in, or NO_STEP
	unsigned travel;                // the room a Move is heading for, or NO_ROOM
	unsigned pending, advanced;     // a trial step and the statements passed waiting for it
	unsigned unmet, unmet_step;     // frames the first step has sat on a screen it cannot use
	unsigned confirm;               // the choice step whose A is in
	unsigned choice_visits;         // the answers cycled when no step names one
	int xx_target, xx_x, xx_y, xx_last_x, xx_last_y;
	unsigned xx_stuck;
	unsigned nostep_sit;            // the situation the last no-step note was for
	// The suspend round trip (AaRoute_SuspendEvery): 0 none under way,
	// 1 Start pressed, 2 Yes given, the title to come.
	unsigned suspend_every, suspend_at, suspend_state, suspend_wait, suspends;
	unsigned events;
	AaRouteEvent ring[EVENTS];
	uint32_t frame;
} rt;

static void Event(unsigned kind, unsigned code, unsigned step)
{
	AaRouteEvent *e = &rt.ring[rt.events % EVENTS];

	e->kind = (uint8_t) kind;
	e->code = (uint8_t) code;
	e->situation = (uint8_t) rt.sit;
	e->step = (uint16_t) (step < 0xFFFFu ? step : 0xFFFFu);
	e->frame = rt.frame;
	rt.events++;
}

static int IsDone(unsigned i)
{
	return (rt.done[i >> 3] >> (i & 7u)) & 1u;
}

static void SetDone(unsigned i)
{
	rt.done[i >> 3] = (uint8_t) (rt.done[i >> 3] | (1u << (i & 7u)));
	while (rt.first < rt.count && IsDone(rt.first))
		rt.first++;
}

static void Skip(unsigned i, unsigned code)
{
	if (i >= rt.count || IsDone(i))
		return;
	SetDone(i);
	rt.skipped++;
	Event(AA_RE_SKIP, code, i);
}

// Step `i` taken. Bound choices (x 1: asked by the investigation
// action before them) still open behind it are orphans: the action
// that asked them has been and gone, so they can no longer come. Free
// ones (a trial's) are left for their message's next visit.
static void Taken(unsigned i)
{
	unsigned j;

	if (i >= rt.count || IsDone(i))
		return;
	for (j = rt.first; j < i; ++j)
		if (!IsDone(j) && rt.steps[j].kind == AA_RT_CHOICE && rt.steps[j].x != 0)
			Skip(j, AA_RK_ORPHAN);
	SetDone(i);
	rt.taken++;
	Event(AA_RE_ACT, rt.steps[i].kind, i);
}

static void Note(unsigned code, unsigned step)
{
	Event(AA_RE_NOTE, code, step);
}

// The first step not taken that is not a choice, when it is this
// section's. Steps left behind by the section are given up.
static int Next(const AaGlobals *g, unsigned *index)
{
	unsigned i;

	for (i = rt.first; i < rt.count; ++i) {
		const AaRouteStep *s = &rt.steps[i];

		if (IsDone(i))
			continue;
		if (s->section < g->section) {
			Skip(i, AA_RK_LATE);
			continue;
		}
		if (s->kind == AA_RT_CHOICE)
			continue;
		if (s->section > g->section)
			return 0;
		*index = i;
		return 1;
	}
	return 0;
}

// The choice step for `message`: the first still open in this section,
// in the order the sweep answered the message's visits.
static int NextChoice(const AaGlobals *g, unsigned message, unsigned *index)
{
	unsigned i;

	for (i = rt.first; i < rt.count; ++i) {
		const AaRouteStep *s = &rt.steps[i];

		if (IsDone(i))
			continue;
		if (s->section < g->section) {
			Skip(i, AA_RK_LATE);
			continue;
		}
		if (s->section > g->section)
			return 0;
		if (s->kind == AA_RT_CHOICE && s->key == message) {
			*index = i;
			return 1;
		}
	}
	return 0;
}

static unsigned CharacterKey(const AaGlobals *g)
{
	return g->character ? (unsigned) g->character->character : 0u;
}

// The exit slot of the first hop from `from` toward `to` over the room
// table's exits, or -1: a breadth-first search, the rooms being few.
static int FirstHop(const AaGlobals *g, unsigned from, unsigned to)
{
	uint8_t parent[AA_ROOM_RECORDS], queue[AA_ROOM_RECORDS];
	unsigned head = 0, tail = 0, r, k;

	if (from >= AA_ROOM_RECORDS || to >= AA_ROOM_RECORDS || from == to)
		return -1;
	memset(parent, NO_ROOM, sizeof parent);
	parent[from] = (uint8_t) from;
	queue[tail++] = (uint8_t) from;
	while (head < tail) {
		r = queue[head++];
		for (k = 0; k < 4u; ++k) {
			unsigned d = g->room[r][4 + k];

			if (d >= AA_ROOM_RECORDS || parent[d] != NO_ROOM)
				continue;
			parent[d] = (uint8_t) r;
			if (d == to) {
				// Back to the room after `from`, then its slot.
				while (parent[d] != from)
					d = parent[d];
				for (k = 0; k < 4u; ++k)
					if (g->room[from][4 + k] == d)
						return (int) k;
				return -1;
			}
			if (tail < AA_ROOM_RECORDS)
				queue[tail++] = (uint8_t) d;
		}
	}
	return -1;
}

static unsigned Situation(const AaCtx *ctx, const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	unsigned top = t->state[d], mode = t->mode[d], phase = t->phase[d];
	int busy = AaTouch_Busy(t);
	int halted = (ctx->flags & AA_CF_HALTED) != 0;

	if (g->state == 11)
		return AA_RS_CLOSING;
	if (g->state == 13)
		return g->sub_state == 3 && halted ? AA_RS_CARD : AA_RS_TEXT;
	switch (top) {
	case AA_TS_TITLE:
		if (mode == 5)
			return halted ? AA_RS_REVEAL : AA_RS_WAIT;
		if (mode == 3 && phase == 1)
			return AA_RS_SELECT;
		if (mode == 1 && phase == 2)
			return AA_RS_TITLE_MENU;
		if (mode == CONTINUE_MODE && phase == 1)
			return AA_RS_CONTINUE;
		return AA_RS_WAIT;
	case AA_TS_MENU:
		return mode == 2 && phase == 0 ? AA_RS_QUESTION : AA_RS_WAIT;
	case AA_TS_ERASE:
		return AA_RS_WAIT;
	case AA_TS_CHOICE:
		return mode == 2 && !busy ? AA_RS_CHOICE : AA_RS_WAIT;
	case AA_TS_PANEL:
		if (mode == 4 && !busy && g->state == 4 && g->sub_state == 1)
			return AA_RS_MENU;
		return mode == 2 ? AA_RS_TEXT : AA_RS_WAIT;
	case AA_TS_EXAMINE:
		return mode == 2 && !busy ? AA_RS_EXAMINE : AA_RS_WAIT;
	case AA_TS_TALK:
		return mode == 2 && !busy ? AA_RS_TALK : AA_RS_WAIT;
	case AA_TS_MOVE:
		return mode == 2 && !busy ? AA_RS_MOVE : AA_RS_WAIT;
	case AA_TS_RECORD:
		if (mode == 6)
			return AA_RS_POPUP;
		if (mode != 2 || busy || phase != 0)
			return AA_RS_WAIT;
		if (g->state == 7 && g->state_b3 == 1)
			return AA_RS_RECORD_TRIAL;
		if (g->state_b3 == 2)
			return AA_RS_RECORD_INV;
		return AA_RS_RECORD_OTHER;
	case AA_TS_DETAIL:
	case AA_TS_CHECK:
		return AA_RS_DETAIL;
	case AA_TS_XEXAM:
		return mode == 3 && phase == 0 && t->request == 0 && !busy
		       ? AA_RS_XEXAM : AA_RS_WAIT;
	case AA_TS_TEXT2:
		if (busy)
			return AA_RS_WAIT;
		if (g->state == 6 && g->sub_state != 1)
			return AA_RS_WAIT;
		if (g->state != 6 || !halted)
			return AA_RS_TEXT;
		// The statement's keys are read only at rest (src/aa_trial.c,
		// Xe1): no fade, the halt's first frame gone, nothing armed.
		if (g->fade_kind != 0 || (ctx->scratch & 1u)
		    || (ctx->flags & (AA_CF_ARMED | AA_CF_WAIT_KEY)))
			return AA_RS_WAIT;
		return AA_RS_STATEMENT;
	default:
		return AA_RS_TEXT;
	}
}

static int InHoldSet(unsigned sit)
{
	return sit != AA_RS_TEXT && sit != AA_RS_WAIT && sit != AA_RS_DETAIL
	       && sit != AA_RS_RECORD_OTHER;
}

void AaRoute_Begin(const AaRouteCase *c, unsigned case_index, unsigned flags,
                   unsigned hold_frames)
{
	memset(&rt, 0, sizeof rt);
	rt.steps = c->steps;
	rt.count = c->count < AA_ROUTE_MAX_STEPS ? c->count : AA_ROUTE_MAX_STEPS;
	rt.case_index = case_index;
	rt.flags = flags;
	rt.hold_frames = hold_frames;
	rt.gap_frames = KEY_GAP;
	rt.travel = NO_ROOM;
	rt.pending = NO_STEP;
	rt.unmet_step = NO_STEP;
	rt.confirm = NO_STEP;
	rt.aim = NO_STEP;
	rt.xx_target = -1;
	rt.last_picture = 0xFFFFu;
	rt.last_state = 0xFFu;
	rt.last_sit = AA_RS_COUNT;
	rt.nostep_sit = AA_RS_COUNT;
}

void AaRoute_SuspendEvery(unsigned steps)
{
	rt.suspend_every = steps;
	rt.suspend_at = steps;
}

unsigned AaRoute_Suspends(void) { return rt.suspends; }

void AaRoute_Pace(unsigned read_frames, unsigned gap)
{
	rt.read_frames = read_frames;
	rt.gap_frames = gap;
}

// The pace's gate (AaRoute_Pace): 1 when the screen's key may go this
// frame. A line still typing is counted, not answered; once it waits
// (or the screen is a card, a statement, the reveal or the pop-up) it
// is left up the reading time first. Text that runs NUDGE_FRAMES with
// no wait gets an A all the same, as the walker's pace would have given
// it: a screen that takes A without the wait opcode must not park.
static int ReadOn(const AaCtx *ctx, unsigned sit)
{
	unsigned more;

	if (sit == AA_RS_TEXT && !(ctx->flags & (AA_CF_IN_WAIT | AA_CF_HALTED))) {
		rt.rest = 0;
		rt.typed++;
		if (++rt.idle < NUDGE_FRAMES)
			return 0;
		rt.idle = 0;
		return 1;
	}
	rt.idle = 0;
	more = rt.typed / 4u;
	if (more > READ_TYPED_MAX)
		more = READ_TYPED_MAX;
	if (++rt.rest < rt.read_frames + more)
		return 0;
	rt.rest = 0;
	rt.typed = 0;
	return 1;
}

// At a line, the command menu, the examine or a statement at rest: Start,
// when a round trip is due and the game is in a state whose Start can ask
// the question (the talk state 3, the investigation's 4, the testimony's
// 5, the cross-examination's 6). 1 when it pressed; a refusal is timed
// out and tried again later.
static int SuspendStart(const AaGlobals *g, AaPad *pad)
{
	if (!rt.suspend_every || rt.suspend_state != 0 || rt.taken < rt.suspend_at)
		return 0;
	if (rt.suspend_wait) {          // cooling after a refusal
		rt.suspend_wait--;
		return 0;
	}
	if (g->state < 3 || g->state > 6)
		return 0;
	pad->pressed = AA_KEY_START;
	rt.suspend_state = 1;
	rt.suspend_wait = SUSPEND_WAIT;
	rt.gap = GAP;
	Event(AA_RE_NOTE, AA_RK_SUSPEND, rt.first);
	return 1;
}

// A list's cursor that has not moved for STUCK_MAX steps: 1, give up.
static int Stuck(unsigned cursor)
{
	if (cursor == rt.last_cursor) {
		if (++rt.stuck >= STUCK_MAX) {
			rt.stuck = 0;
			return 1;
		}
	} else {
		rt.stuck = 0;
	}
	rt.last_cursor = cursor;
	return 0;
}

static void Fresh(void)
{
	rt.stuck = 0;
	rt.last_cursor = 0xFFFFu;
}

// The first step sits on a screen it cannot use: after UNMET_FRAMES of
// that, it is given up, so a route whose next screen never comes does
// not park the run. Counted only while the screen is at rest.
static void Unmet(unsigned i)
{
	if (rt.unmet_step != i) {
		rt.unmet_step = i;
		rt.unmet = 0;
	}
	if (++rt.unmet > UNMET_FRAMES) {
		Skip(i, AA_RK_LOOPED);
		rt.unmet_step = NO_STEP;
	}
}

static void NoStep(void)
{
	if (rt.nostep_sit != rt.sit) {
		rt.nostep_sit = rt.sit;
		Note(AA_RK_NOSTEP, rt.first);
	}
}

// -- the screens ------------------------------------------------------------

static void Choice(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	unsigned options = OPTIONS(ctx), want, i;
	int have;

	if (rt.confirm != NO_STEP && rt.steps[rt.confirm].key == ctx->message) {
		i = rt.confirm;
		have = 1;
	} else {
		rt.confirm = NO_STEP;
		have = NextChoice(g, ctx->message, &i);
	}
	if (have) {
		want = rt.steps[i].a % options;
	} else {
		NoStep();
		want = rt.choice_visits % options;
	}
	if (ctx->selection != want) {
		pad->pressed = AA_KEY_DOWN;
		rt.gap = GAP;
		return;
	}
	pad->pressed = AA_KEY_A;
	rt.gap = GAP;
	if (have)
		rt.confirm = i;             // taken once the answers have gone
	else
		rt.choice_visits++;
}

static void Menu(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	unsigned i, cmd, count = g->character_shown ? 4u : 2u;
	const AaRouteStep *s;

	(void) ctx;
	rt.travel = NO_ROOM;
	if (!Next(g, &i)) {
		NoStep();
		return;
	}
	s = &rt.steps[i];
	if (s->kind < AA_RT_EXAMINE || s->kind > AA_RT_PRESENT) {
		Unmet(i);               // a trial's step: this screen cannot take it
		return;
	}
	if (s->room != g->room_index) {
		if (FirstHop(g, g->room_index, s->room) < 0) {
			Skip(i, AA_RK_NOEXIT);
			return;
		}
		rt.travel = s->room;
		cmd = AA_CMD_MOVE;
	} else {
		switch (s->kind) {
		case AA_RT_EXAMINE:
			if (g->spot_table != s->b) {
				Skip(i, AA_RK_TABLE);
				return;
			}
			cmd = AA_CMD_EXAMINE;
			break;
		case AA_RT_TALK:
		case AA_RT_PRESENT:
			if (count < 4u) {
				Skip(i, AA_RK_NOCHAR);
				return;
			}
			cmd = s->kind == AA_RT_TALK ? AA_CMD_TALK : AA_CMD_PRESENT;
			break;
		default:
			cmd = AA_CMD_MOVE;
			break;
		}
	}
	if (g->ui_bytea != cmd) {
		pad->pressed = AA_KEY_RIGHT;
		rt.gap = GAP;
		return;
	}
	pad->pressed = AA_KEY_A;
	rt.gap = MENU_GAP;
	rt.pans_left = PANS_MAX;
	Fresh();
}

static void Examine(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	AaTouchScreen *scr = AaTouch_Screen(g->touch);
	unsigned i;
	const AaRouteStep *s;
	int sx, sy;

	(void) ctx;
	if (!Next(g, &i) || rt.steps[i].kind != AA_RT_EXAMINE
	    || rt.steps[i].room != g->room_index) {
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	s = &rt.steps[i];
	if (g->spot_table != s->b) {
		Skip(i, AA_RK_TABLE);
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	sx = s->x - g->scene->scroll_x;
	sy = s->y - g->scene->scroll_y;
	if (sx < AA_DRIVE_CUR_MIN_X || sx > AA_DRIVE_CUR_MAX_X) {
		if (AaInv_RoomPans(g) && rt.pans_left) {
			rt.pans_left--;
			pad->pressed = AA_KEY_L;
			rt.gap = GAP;
			return;
		}
		Skip(i, AA_RK_OFFSCREEN);
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	// A tests the cursor the player sees, the eased one (sub_020353D8):
	// the target is put there once, and A goes when the eased cursor has
	// caught up with it as the game's clamp left it.
	if (rt.aim != i) {
		rt.aim = i;
		scr->cursor_x = (int16_t) sx;
		scr->cursor_y = (int16_t) sy;
		return;
	}
	if (g->ex_x != scr->cursor_x || g->ex_y != scr->cursor_y)
		return;
	rt.aim = NO_STEP;
	if (AaSpot_Message(g, g->scene->scroll_x, g->scene->scroll_y, sx, sy) != s->key)
		Note(AA_RK_MISMATCH, i);
	pad->pressed = AA_KEY_A;
	rt.gap = GAP;
	Taken(i);
}

static void Talk(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	unsigned i;
	const AaRouteStep *s;
	int record;

	(void) ctx;
	if (!Next(g, &i) || rt.steps[i].kind != AA_RT_TALK
	    || rt.steps[i].room != g->room_index) {
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	s = &rt.steps[i];
	record = g->character_shown && g->character ? AaTalk_Find(g, CharacterKey(g)) : -1;
	if (record < 0 || (unsigned) record != s->b || s->a >= AA_TALK_TOPICS
	    || !AaTalk_Live(g, (unsigned) record, s->a)
	    || AaTalk_Message(g, (unsigned) record, s->a) != s->key) {
		Skip(i, AA_RK_NOTOPIC);
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	if (g->menu_cursor != s->a) {
		if (Stuck(g->menu_cursor)) {
			Skip(i, AA_RK_STUCK);
			pad->pressed = AA_KEY_B;
		} else {
			pad->pressed = AA_KEY_DOWN;
		}
		rt.gap = GAP;
		return;
	}
	pad->pressed = AA_KEY_A;
	rt.gap = GAP;
	Fresh();
	Taken(i);
}

static void Move(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	const AaMove *m = g->move;
	unsigned i = NO_STEP, idx;
	int hop = -1;

	(void) ctx;
	if (rt.travel != NO_ROOM) {
		hop = FirstHop(g, g->room_index, rt.travel);
		if (hop < 0) {
			rt.travel = NO_ROOM;
			if (Next(g, &i))
				Skip(i, AA_RK_NOEXIT);
			pad->pressed = AA_KEY_B;
			rt.gap = GAP;
			return;
		}
		idx = (unsigned) hop;
	} else if (Next(g, &i) && rt.steps[i].kind == AA_RT_MOVE
	           && rt.steps[i].room == g->room_index) {
		const AaRouteStep *s = &rt.steps[i];

		idx = s->a;
		if (idx >= AA_MOVE_SLOTS || m->place[idx] != s->b) {
			for (idx = 0; idx < AA_MOVE_SLOTS; ++idx)
				if (m->place[idx] == s->b)
					break;
		}
		if (idx >= AA_MOVE_SLOTS || idx >= m->count) {
			Skip(i, AA_RK_NOEXIT);
			pad->pressed = AA_KEY_B;
			rt.gap = GAP;
			return;
		}
	} else {
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	if (idx >= m->count || m->place[idx] == AA_MOVE_NONE) {
		if (i != NO_STEP)
			Skip(i, AA_RK_NOEXIT);
		rt.travel = NO_ROOM;
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	if (m->cursor != idx) {
		if (Stuck(m->cursor)) {
			if (i != NO_STEP)
				Skip(i, AA_RK_STUCK);
			rt.travel = NO_ROOM;
			pad->pressed = AA_KEY_B;
		} else {
			pad->pressed = AA_KEY_DOWN;
		}
		rt.gap = GAP;
		return;
	}
	pad->pressed = AA_KEY_A;
	rt.gap = GAP;
	Fresh();
	if (rt.travel == NO_ROOM)
		Taken(i);
	rt.travel = NO_ROOM;
}

// The record's list steered to evidence index `want`, then X. 1 once
// X has gone; 0 while a step is still on its way; -1 given up.
static int PresentItem(AaGlobals *g, AaPad *pad, unsigned want)
{
	int cur = AaDrive_EvidenceIndex(g, AaRecord_CursorItem(g));

	if (cur < 0)
		cur = 0;
	if ((unsigned) cur != want) {
		if (Stuck(AaRecord_CursorItem(g)))
			return -1;
		pad->pressed = (uint16_t) AaDrive_RecordKey((unsigned) cur, want);
		rt.gap = GAP;
		return 0;
	}
	pad->pressed = AA_KEY_X;
	rt.gap = GAP;
	Fresh();
	return 1;
}

static void RecordInv(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	unsigned i;
	const AaRouteStep *s;
	int want, r;

	(void) ctx;
	if (!Next(g, &i) || rt.steps[i].kind != AA_RT_PRESENT
	    || rt.steps[i].room != g->room_index) {
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	s = &rt.steps[i];
	if (s->key != CharacterKey(g)) {
		Skip(i, AA_RK_NOCHAR);
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	want = AaDrive_EvidenceIndex(g, s->b);
	if (want < 0) {
		Skip(i, AA_RK_NOITEM);
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	r = PresentItem(g, pad, (unsigned) want);
	if (r < 0) {
		Skip(i, AA_RK_STUCK);
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
	} else if (r > 0) {
		Taken(i);
	}
}

// The step for the record's list against `message`: the first open
// present or prompt for it, past open prompts for other messages (a
// prompt the sweep met twice and the game asks once leaves one behind;
// it is given up as the section moves on) but not past anything else.
static int NextForRecord(const AaGlobals *g, unsigned message, unsigned *index)
{
	unsigned i;

	for (i = rt.first; i < rt.count; ++i) {
		const AaRouteStep *s = &rt.steps[i];

		if (IsDone(i))
			continue;
		if (s->section < g->section) {
			Skip(i, AA_RK_LATE);
			continue;
		}
		if (s->section > g->section)
			return 0;
		if (s->kind == AA_RT_CHOICE)
			continue;
		if (s->kind != AA_RT_XPRESENT && s->kind != AA_RT_PROMPT)
			return 0;
		if (s->key == message) {
			*index = i;
			return 1;
		}
		if (s->kind != AA_RT_PROMPT)
			return 0;
	}
	return 0;
}

static void RecordTrial(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	unsigned i;
	int want = -1, have = 0, r;

	if (NextForRecord(g, ctx->message, &i)) {
		want = AaDrive_EvidenceIndex(g, rt.steps[i].b);
		if (want < 0) {
			Skip(i, AA_RK_NOITEM);
			want = -1;
		} else {
			have = 1;
		}
	}
	if (g->screen->evidence_count == 0) {
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	}
	if (want < 0) {
		// No step names an item: the cursor's own goes, as the
		// walker's does for a prompt with no row.
		NoStep();
		want = AaDrive_EvidenceIndex(g, AaRecord_CursorItem(g));
		if (want < 0)
			want = 0;
	}
	r = PresentItem(g, pad, (unsigned) want);
	if (r < 0) {
		// Out of the cursor's reach: whatever it is on goes.
		if (have)
			Note(AA_RK_STUCK, i);
		pad->pressed = AA_KEY_X;
		rt.gap = GAP;
		Fresh();
		if (have)
			Taken(i);
	} else if (r > 0 && have) {
		Taken(i);
	}
}

static void Statement(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	unsigned i;
	const AaRouteStep *s;

	if (Next(g, &i)) {
		s = &rt.steps[i];
		if (s->kind == AA_RT_PRESS && s->key == ctx->message) {
			if (ctx->word58 == 0) {
				Skip(i, AA_RK_NOTOPIC);      // nothing to press here
			} else {
				pad->pressed = AA_KEY_L;
				rt.gap = GAP;
				Taken(i);
				return;
			}
		} else if (s->kind == AA_RT_XPRESENT && s->key == ctx->message) {
			pad->pressed = AA_KEY_R;        // taken at the X
			rt.gap = GAP;
			Fresh();
			return;
		} else if (s->kind >= AA_RT_PRESS && s->kind <= AA_RT_XEXAM) {
			// Waiting for its statement, or for the script to bring
			// its prompt or examine: round the testimony, bounded.
			if (rt.pending != i) {
				rt.pending = i;
				rt.advanced = 0;
			}
			if (++rt.advanced > ADVANCES_MAX)
				Skip(i, AA_RK_LOOPED);
		} else {
			Unmet(i);                       // an investigation's step
		}
	} else {
		NoStep();
	}
	pad->pressed = AA_KEY_A;                // the next statement
	rt.gap = GAP;
}

static void Xexam(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	AaTouchScreen *scr = AaTouch_Screen(g->touch);
	unsigned row = g->ui_byte9, i, k = 0;
	int have = 0;

	(void) ctx;
	if (Next(g, &i) && rt.steps[i].kind == AA_RT_XEXAM && rt.steps[i].b == row) {
		have = 1;
		k = rt.steps[i].a;
	} else {
		NoStep();
	}
	if (rt.xx_target < 0) {
		if (AaDrive_XexamSpot(g, row, k, &rt.xx_x, &rt.xx_y) < 0) {
			rt.xx_x = scr->cursor_x;
			rt.xx_y = scr->cursor_y;
		}
		rt.xx_target = (int) k;
		rt.xx_stuck = 0;
		rt.xx_last_x = -1;
		rt.xx_last_y = -1;
	}
	{
		unsigned keys = AaDrive_Steer(scr->cursor_x, scr->cursor_y, rt.xx_x, rt.xx_y);

		if (keys != 0) {
			if (scr->cursor_x == rt.xx_last_x && scr->cursor_y == rt.xx_last_y) {
				if (++rt.xx_stuck >= XX_STUCK_MAX)
					keys = 0;       // out of reach: checked here
			} else {
				rt.xx_stuck = 0;
			}
			rt.xx_last_x = scr->cursor_x;
			rt.xx_last_y = scr->cursor_y;
			if (keys != 0) {
				pad->pressed = (uint16_t) keys;
				pad->held = (uint16_t) keys;
				return;
			}
		}
	}
	if (g->ex_x != scr->cursor_x || g->ex_y != scr->cursor_y)
		return;                 // the eased cursor catching up
	pad->pressed = AA_KEY_X;
	rt.gap = GAP;
	rt.xx_target = -1;
	if (have)
		Taken(i);
}

// -- the frame -------------------------------------------------------------

void AaRoute_Pad(AaCtx *ctx, AaGlobals *g, AaPad *pad, unsigned *situation)
{
	unsigned sit;
	int new_hold = 0;

	pad->pressed = 0;
	pad->held = 0;
	rt.frame = g->frames;
	if ((rt.flags & AA_ROUTE_LIVES) && g->lives < 5) {
		rt.penalties++;
		Event(AA_RE_PENALTY, 0, rt.first);
		g->lives = 5;
	}
	sit = Situation(ctx, g);
	rt.sit = sit;
	if (situation)
		*situation = sit;
	// A choice's A has gone and the answers with it: taken.
	if (sit != AA_RS_CHOICE && rt.confirm != NO_STEP) {
		Taken(rt.confirm);
		rt.confirm = NO_STEP;
	}
	if (g->state != 6)
		rt.in_testimony = 0;
	// What is worth a picture: a new screen of the hold set, a new
	// picture, the verdict, a testimony's first statement.
	if (sit != rt.last_sit && InHoldSet(sit))
		new_hold = 1;
	if (g->scene->picture != rt.last_picture)
		new_hold = 1;
	if (g->state != rt.last_state && g->state == 9)
		new_hold = 1;
	if (sit == AA_RS_STATEMENT && !rt.in_testimony) {
		rt.in_testimony = 1;
		new_hold = 1;
	}
	if (sit != rt.last_sit)
		rt.rest = 0;
	rt.last_sit = sit;
	rt.last_picture = g->scene->picture;
	rt.last_state = g->state;
	if (sit != AA_RS_XEXAM)
		rt.xx_target = -1;
	if (new_hold && rt.hold_frames) {
		rt.hold = rt.hold_frames;
		Event(AA_RE_HOLD, 0, rt.first);
	}
	// Start went and no question came: refused here, tried again later.
	if (rt.suspend_state == 1 && sit != AA_RS_QUESTION && --rt.suspend_wait == 0) {
		rt.suspend_state = 0;
		rt.suspend_wait = SUSPEND_COOL;
		Event(AA_RE_NOTE, AA_RK_NOSUSPEND, rt.first);
	}
	if (rt.hold) {
		rt.hold--;
		return;
	}
	if (rt.gap) {
		rt.gap--;
		return;
	}
	if (sit != AA_RS_EXAMINE)
		rt.aim = NO_STEP;               // an aim does not outlive the screen
	switch (sit) {
	case AA_RS_TEXT:
	case AA_RS_CARD:
	case AA_RS_REVEAL:
	case AA_RS_POPUP:
		if (sit == AA_RS_TEXT && SuspendStart(g, pad))
			return;
		if (rt.read_frames) {
			if (ReadOn(ctx, sit))
				pad->pressed = AA_KEY_A;
			return;
		}
		if (rt.frame & 1u)
			pad->pressed = AA_KEY_A;
		return;
	case AA_RS_WAIT:
	case AA_RS_CLOSING:
		return;
	case AA_RS_CHOICE:
		Choice(ctx, g, pad);
		return;
	case AA_RS_MENU:
		if (SuspendStart(g, pad))
			return;
		Menu(ctx, g, pad);
		return;
	case AA_RS_EXAMINE:
		if (SuspendStart(g, pad))
			return;
		Examine(ctx, g, pad);
		return;
	case AA_RS_TALK:
		Talk(ctx, g, pad);
		return;
	case AA_RS_MOVE:
		Move(ctx, g, pad);
		return;
	case AA_RS_RECORD_INV:
		RecordInv(ctx, g, pad);
		return;
	case AA_RS_RECORD_TRIAL:
		RecordTrial(ctx, g, pad);
		return;
	case AA_RS_RECORD_OTHER:
	case AA_RS_DETAIL:
		pad->pressed = AA_KEY_B;
		rt.gap = GAP;
		return;
	case AA_RS_STATEMENT:
		if (SuspendStart(g, pad))
			return;
		if (rt.read_frames && !ReadOn(ctx, sit))
			return;
		Statement(ctx, g, pad);
		return;
	case AA_RS_XEXAM:
		Xexam(ctx, g, pad);
		return;
	case AA_RS_QUESTION:
		// Yes: the section's save (the question starts there), and
		// the case-end's, and Start's for a suspend.
		if (rt.suspend_state == 1)
			rt.suspend_state = 2;
		pad->pressed = g->card_option != 0 ? AA_KEY_LEFT : AA_KEY_A;
		rt.gap = GAP;
		return;
	case AA_RS_SELECT:
		if (g->card_option < rt.case_index)
			pad->pressed = AA_KEY_RIGHT;
		else if (g->card_option > rt.case_index)
			pad->pressed = AA_KEY_LEFT;
		else
			pad->pressed = AA_KEY_A;
		rt.gap = GAP;
		return;
	case AA_RS_TITLE_MENU: {
		// New Game; Continue after a suspend.
		unsigned want = rt.suspend_state == 2 ? CONTINUE_ROW : 0u;

		pad->pressed = g->card_option != want ? AA_KEY_DOWN : AA_KEY_A;
		rt.gap = GAP;
		return;
	}
	case AA_RS_CONTINUE:
		pad->pressed = AA_KEY_A;
		rt.gap = GAP;
		if (rt.suspend_state == 2) {
			rt.suspend_state = 0;
			rt.suspend_at = rt.taken + rt.suspend_every;
			rt.suspends++;
			Event(AA_RE_NOTE, AA_RK_RESUMED, rt.first);
		}
		return;
	default:
		return;
	}
}

// -- the queries -------------------------------------------------------------

int AaRoute_Holding(void) { return rt.hold != 0; }

int AaRoute_SkipOk(const AaGlobals *g)
{
	if (rt.hold)
		return 0;
	if (rt.sit != AA_RS_TEXT && rt.sit != AA_RS_WAIT && rt.sit != AA_RS_STATEMENT)
		return 0;
	return g->state == 3 || g->state == 4 || g->state == 6 || g->state == 7
	       || g->state == 8 || g->state == 9;
}

int AaRoute_Done(const AaGlobals *g)
{
	return g->state == 11 && g->sub_state == 2;
}

unsigned AaRoute_Step(void) { return rt.first; }
unsigned AaRoute_Taken(void) { return rt.taken; }
unsigned AaRoute_Skipped(void) { return rt.skipped; }
unsigned AaRoute_Penalties(void) { return rt.penalties; }
unsigned AaRoute_Situation(void) { return rt.sit; }
unsigned AaRoute_Events(void) { return rt.events; }

int AaRoute_Event(unsigned n, AaRouteEvent *out)
{
	if (n >= rt.events || n + EVENTS <= rt.events)
		return 0;
	*out = rt.ring[n % EVENTS];
	return 1;
}
