// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// aahost invest: the walker's investigation mode. Game state 4 runs for
// real -- the section's own trees, the touch machine's panel, Examine,
// Move, Talk, Present and the court record -- and this file plays the
// pad: at the command menu it picks the command with something left
// untried, on each screen it steers to the next untried entry and takes
// it, and it keeps a set of what it has done so that a walk ends. It is
// coverage, not play: every reachable hotspot, topic, exit and present is
// tried once per state of the story flags, the first choice is always
// taken, and nothing is timed.
//
// The pad it plays is the port's own: A through text, the directions on
// a list, L for the pan, X to present, B to leave a screen. What it
// writes directly is what a stylus would have set -- the menu's cursor
// (g->ui_bytea, as the harness's sequence knob does) and Examine's
// cursor position (the screen's own fields, which the pen writes in the
// original). It asks for nothing else.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_state.h"
#include "aa_touch.h"
#include "aa_touch_inv.h"
#include "aa_spot.h"
#include "aa_talk.h"
#include "aa_gen/aa_present_gen.h"
#include "aa_gen/aa_xexam_gen.h"
#include "aa_move.h"
#include "aa_anim.h"
#include "aa_drive.h"
#include "walk.h"

enum { KIND_EXAMINE = 1, KIND_MOVE, KIND_TALK, KIND_PRESENT, KIND_CHOICE };
#define CMD_EXAMINE 0
#define CMD_MOVE    1
#define CMD_TALK    2
#define CMD_PRESENT 3

#define TRIED_MAX   8192
#define ROOMS_MAX   64
#define REQUEST_AGE_MAX 240     // frames a request may sit unanswered
#define PANS_MAX    4           // pans tried for one Examine plan
#define KEY_HOLD    2           // frames of nothing after a key
#define MENU_FLIP_HOLD   30          // after A on a plate: the flip

// Examine's cursor limits: src/aa_drive.h has them.
#define MSG_NOTHING 0x2B        // AaSpot_Message's answer for no hotspot
#define MSG_FIRST   0x8D        // section 1's before flag 0x41
// The tried set's keys for a hotspot that could not be examined: off
// the screen at every pan, or never the cursor's first hit.
#define SPOT_OFF_SCREEN 0xFFFFu
#define SPOT_HIDDEN     0xFFFEu
#define ROOM_NO_CHARACTER 0xFFFFu

#define REQ_REC_BACK_PLATE 0x19

typedef struct Tried {
	uint8_t kind, room;
	uint16_t a, b;
	uint32_t flags;
} Tried;

static struct {
	unsigned section;
	int aim_index, aim_x, aim_y;    // the hotspot Examine's cursor is easing to; -1 none
	Tried tried[TRIED_MAX];
	unsigned tried_n, overflow;
	unsigned visits[ROOMS_MAX];
	unsigned moved[ROOMS_MAX][4];   // exits taken, by room and slot
	unsigned room_char[ROOMS_MAX];  // the character last seen in each room
	Tried last_action;              // the last examine, topic, present or move
	int have_last;
	unsigned examines, talks, moves, presents, pans, unreachable, choices;
	unsigned idle_moves;            // fallback moves in a row with nothing else to do
	unsigned sweep_seen, sweeps;    // messages seen at the last sweep, and sweeps made
	unsigned rooms_seen;
	int plan;                       // KIND_* chosen at the menu, 0 none
	unsigned pans_left;
	unsigned rights;                // the list's cursor index, by Rights pressed
	uint8_t rights_valid;           // read off the cursor since the list came up
	unsigned stuck, last_cursor_item; // steps that moved the cursor nowhere
	uint8_t list_seen_entry;
	unsigned hold;
	unsigned request_age;
	uint8_t last_request;
	unsigned dropped[0x50];
	int done;
	const char *why;
	uint8_t last_room;
	uint8_t room_swept[ROOMS_MAX];  // the sweep whose pans this room has had
	uint8_t choice_last[0x200];     // the branch each choice message took last, +1; 0 none
	uint8_t choice_opts[0x200];     // how many branches it offers; 0 not met
	uint8_t choice_room[0x200];     // and the room it was met in
	unsigned open_sweeps;           // sweeps made for an open choice alone
} inv;

#define OPEN_SWEEPS_MAX 12u

static int WasTried(unsigned kind, unsigned room, unsigned a, unsigned b, uint32_t flags)
{
	unsigned i;

	for (i = 0; i < inv.tried_n; ++i) {
		const Tried *t = &inv.tried[i];

		if (t->kind == kind && t->room == room && t->a == a && t->b == b
		    && t->flags == flags)
			return 1;
	}
	return 0;
}

// A choice the walk has met with a branch not yet taken: worth another
// sweep even when the last found nothing new, since the way to it can
// run through other choices' later branches (section 13's air tank:
// three levels deep, the way on under the second branch of the first
// two and the second of the third).
int WalkInvest_OpenChoice(void)
{
	unsigned m, k;

	for (m = 0; m < 0x200u; ++m)
		for (k = 0; k < inv.choice_opts[m]; ++k)
			if (!WasTried(KIND_CHOICE, inv.choice_room[m], m, k, 0))
				return 1;
	return 0;
}

// Tried with any outcome at all.
static int WasTriedAny(unsigned kind, unsigned room, unsigned a, unsigned b)
{
	unsigned i;

	for (i = 0; i < inv.tried_n; ++i) {
		const Tried *t = &inv.tried[i];

		if (t->kind == kind && t->room == room && t->a == a && t->b == b)
			return 1;
	}
	return 0;
}

static void MarkTried(unsigned kind, unsigned room, unsigned a, unsigned b, uint32_t flags)
{
	Tried *t;

	if (WasTried(kind, room, a, b, flags))
		return;
	if (inv.tried_n >= TRIED_MAX) {
		inv.overflow++;
		return;
	}
	t = &inv.tried[inv.tried_n++];
	t->kind = (uint8_t) kind;
	t->room = (uint8_t) room;
	t->a = (uint16_t) a;
	t->b = (uint16_t) b;
	t->flags = flags;
	if (kind != KIND_CHOICE) {
		inv.last_action = *t;
		inv.have_last = 1;
	}
}

// Taken out of the set again: the action that led to a choice with
// branches still untaken has to be done again to reach them.
static void Untry(const Tried *key)
{
	unsigned i;

	for (i = 0; i < inv.tried_n; ++i) {
		const Tried *t = &inv.tried[i];

		if (t->kind == key->kind && t->room == key->room && t->a == key->a
		    && t->b == key->b && t->flags == key->flags) {
			inv.tried[i] = inv.tried[--inv.tried_n];
			return;
		}
	}
}

static unsigned Room(const AaGlobals *g)
{
	return g->room_index < ROOMS_MAX ? g->room_index : ROOMS_MAX - 1u;
}

static unsigned CharacterKey(const AaGlobals *g)
{
	return g->character ? (unsigned) g->character->character : 0u;
}

void WalkInvest_Begin(unsigned section)
{
	unsigned i;

	memset(&inv, 0, sizeof inv);
	inv.section = section;
	inv.aim_index = -1;
	inv.last_room = 0xFF;
	for (i = 0; i < ROOMS_MAX; ++i)
		inv.room_char[i] = ROOM_NO_CHARACTER;
}

int WalkInvest_Done(void)
{
	return inv.done;
}

// How much has been done: the script's pointer stands still while the
// player wanders, so the walker's quiet timer counts this instead.
unsigned WalkInvest_Actions(void)
{
	return inv.examines + inv.talks + inv.moves + inv.presents + inv.choices + inv.pans;
}

const char *WalkInvest_Why(void)
{
	return inv.why ? inv.why : "the investigation is done";
}

// -- Examine ------------------------------------------------------------

// A point the cursor could sit on for a hotspot: src/aa_drive.c has
// the search (the route player uses the same).
#define SpotPoint(g, s, table, i, sx, sy) AaDrive_SpotPoint((g), (s), (sx), (sy))

// An off-screen hotspot is worth a pan when it was never examined, and
// once more per sweep (a conditional record's answer may have changed
// while it was out of view). A hotspot already tried used to ask for a
// pan at every visit, spend the plan's pans, and be reported
// unreachable at the end.
static int WantsPan(unsigned room, unsigned table, unsigned i)
{
	if (WasTried(KIND_EXAMINE, room, table, i, SPOT_OFF_SCREEN))
		return 0;
	if (!WasTriedAny(KIND_EXAMINE, room, table, i))
		return 1;
	return inv.room_swept[room] != (uint8_t) (inv.sweeps + 1u);
}

// The next hotspot worth an examine at this pan. Answers 1 with the
// cursor placed (in *sx, *sy) and the message it would play, -1 when
// something untried is off the screen and a pan might bring it on, 0
// when nothing is left here.
static int NextSpot(AaGlobals *g, int *sx, int *sy, unsigned *index, unsigned *msg)
{
	unsigned count, i, table = g->spot_table, room = Room(g);
	const AaSpot *spots = AaSpot_Table(table, &count);
	int off_screen = 0;

	for (i = 0; i < count; ++i) {
		int r = SpotPoint(g, &spots[i], table, i, sx, sy);

		if (r < 0) {
			if (WantsPan(room, table, i))
				off_screen = 1;
			continue;
		}
		if (r == 0) {
			if (WasTried(KIND_EXAMINE, room, table, i, SPOT_HIDDEN))
				continue;
			// Under another hotspot at every point: the original's
			// first-in-table rule hides it. Worth a line, as the edge
			// report is.
			printf("walk: room %u: hotspot %u of table %u (%d,%d)-(%d,%d) "
			       "is never the cursor's first hit; skipped\n",
			       room, i, table, spots[i].x[0], spots[i].y[0],
			       spots[i].x[2], spots[i].y[2]);
			inv.unreachable++;
			MarkTried(KIND_EXAMINE, room, table, i, SPOT_HIDDEN);
			continue;
		}
		// Keyed by the message the examine plays: a hotspot is tried
		// again only when the story has changed its answer (the
		// conditional records), not on every flag that moves.
		*msg = AaSpot_Message(g, g->scene->scroll_x, g->scene->scroll_y, *sx, *sy);
		if (WasTried(KIND_EXAMINE, room, table, i, *msg))
			continue;
		if (*msg == MSG_NOTHING || (g->section == 1 && *msg == MSG_FIRST)) {
			MarkTried(KIND_EXAMINE, room, table, i, *msg);
			continue;
		}
		*index = i;
		return 1;
	}
	return off_screen ? -1 : 0;
}

// Everything untried that is off the screen at this pan, once the pans
// are spent: marked, and reported. Hotspots examined before are not:
// this room has had its pans for the sweep.
static void GiveUpOffScreen(AaGlobals *g)
{
	unsigned count, i, table = g->spot_table, room = Room(g);
	const AaSpot *spots = AaSpot_Table(table, &count);

	inv.room_swept[room] = (uint8_t) (inv.sweeps + 1u);
	for (i = 0; i < count; ++i) {
		int sx, sy;

		if (WasTried(KIND_EXAMINE, room, table, i, SPOT_OFF_SCREEN))
			continue;
		if (WasTriedAny(KIND_EXAMINE, room, table, i))
			continue;
		if (SpotPoint(g, &spots[i], table, i, &sx, &sy) != -1)
			continue;
		printf("walk: room %u: hotspot %u of table %u (%d,%d)-(%d,%d) "
		       "is off the screen at every pan (scroll %d); skipped\n",
		       room, i, table, spots[i].x[0], spots[i].y[0],
		       spots[i].x[2], spots[i].y[2], g->scene->scroll_x);
		inv.unreachable++;
		MarkTried(KIND_EXAMINE, room, table, i, SPOT_OFF_SCREEN);
	}
}

// Whether an examine here would be new: judged at the room's current
// pan, the way NextSpot judges it once the screen is up.
static int AnySpotUntried(const AaGlobals *g)
{
	unsigned count, i, table = g->spot_table, room = Room(g);
	const AaSpot *spots = AaSpot_Table(table, &count);

	for (i = 0; i < count; ++i) {
		int sx, sy, r = SpotPoint(g, &spots[i], table, i, &sx, &sy);
		unsigned key;

		if (r < 0) {
			if (WantsPan(room, table, i))
				return 1;
			continue;
		}
		key = r == 1 ? AaSpot_Message(g, g->scene->scroll_x, g->scene->scroll_y, sx, sy)
		             : SPOT_HIDDEN;
		if (!WasTried(KIND_EXAMINE, room, table, i, key))
			return 1;
	}
	return 0;
}

// -- Talk, Present, Move ------------------------------------------------

// A topic is tried once per message it leads to (opcode 37 turns
// topics on and off; the message behind one is fixed).
static int NextTopic(const AaGlobals *g, int *record_out)
{
	int record;
	unsigned i, n;

	if (!g->character_shown || !g->character)
		return -1;
	record = AaTalk_Find(g, CharacterKey(g));
	if (record < 0)
		return -1;
	*record_out = record;
	n = AaTalk_Count(g, (unsigned) record);
	for (i = 0; i < n && i < AA_TALK_TOPICS; ++i)
		if (AaTalk_Live(g, (unsigned) record, i)
		    && !WasTried(KIND_TALK, Room(g), (unsigned) record, i,
		                 AaTalk_Message(g, (unsigned) record, i)))
			return (int) i;
	return -1;
}

// A present's answer is the table's (room, item, character) and nothing
// else, so each is tried once.
static int UntriedPresentFor(const AaGlobals *g, unsigned room, unsigned key)
{
	unsigned i;

	for (i = 0; i < g->screen->evidence_count && i < AA_RECORD_SLOTS; ++i)
		if (!WasTried(KIND_PRESENT, room, key, g->screen->evidence[i], 0))
			return (int) i;
	return -1;
}

static int NextPresent(const AaGlobals *g)
{
	if (!g->character_shown || !g->character)
		return -1;
	return UntriedPresentFor(g, Room(g), CharacterKey(g));
}

// The exit to take: an untried one; else one to a room whose character
// (as last seen there) has a present still to be shown, which is how a
// new item finds its owner; else the least taken. Answers the slot, or
// -1 with no exit at all; *fallback says whether nothing was new.
static int NextExit(const AaGlobals *g, int *fallback, int *for_present)
{
	unsigned room = Room(g), i, best_n = ~0u;
	int best = -1;

	*fallback = 1;
	*for_present = 0;
	for (i = 0; i < 4u; ++i) {
		unsigned d = g->room[g->room_index][4 + i];

		if (d == AA_MOVE_NONE || d >= ROOMS_MAX)
			continue;
		if (inv.room_char[d] != ROOM_NO_CHARACTER
		    && UntriedPresentFor(g, d, inv.room_char[d]) >= 0) {
			*fallback = 0;
			*for_present = 1;
			return (int) i;
		}
	}
	for (i = 0; i < 4u; ++i) {
		if (g->room[g->room_index][4 + i] == AA_MOVE_NONE)
			continue;
		if (inv.moved[room][i] == 0) {
			*fallback = 0;
			return (int) i;
		}
	}
	for (i = 0; i < 4u; ++i) {
		if (g->room[g->room_index][4 + i] == AA_MOVE_NONE)
			continue;
		if (inv.moved[room][i] < best_n) {
			best_n = inv.moved[room][i];
			best = (int) i;
		}
	}
	return best;
}

// -- the menu ------------------------------------------------------------

// In this order: a topic here, a present here, the way to a room whose
// character has one to see (a new item goes to its owner before
// anything else, which is how the story is moved), the hotspots here,
// and then an exit.
static int MenuChoice(AaGlobals *g)
{
	int record, fallback, for_present, exit;

	if (NextTopic(g, &record) >= 0) {
		inv.idle_moves = 0;
		return CMD_TALK;
	}
	if (NextPresent(g) >= 0) {
		inv.idle_moves = 0;
		return CMD_PRESENT;
	}
	exit = NextExit(g, &fallback, &for_present);
	if (exit >= 0 && for_present) {
		inv.idle_moves = 0;
		return CMD_MOVE;
	}
	if (AnySpotUntried(g)) {
		inv.idle_moves = 0;
		return CMD_EXAMINE;
	}
	if (exit >= 0) {
		if (fallback) {
			unsigned k;

			inv.idle_moves++;
			printf("walk: room %u: nothing untried here (character %s, %u, "
			       "table %u, items", Room(g),
			       g->character_shown ? "shown" : "away", CharacterKey(g),
			       g->spot_table);
			for (k = 0; k < g->screen->evidence_count; ++k)
				printf(" %u", g->screen->evidence[k]);
			printf(")\n");
			if (inv.idle_moves > 2u * inv.rooms_seen + 2u) {
				// Everything tried once -- but a topic, a present or
				// an examine can answer differently once the story
				// has moved (the tried set keys them without the
				// flags; a plain hotspot's message can branch on a
				// flag itself: section 1's hotel drawer is one, 0xF3
				// jumping to the wiretap once flag 0x54 is set). If
				// the walk has entered messages since the last
				// sweep, all three are untried and it goes round
				// again; only a sweep that found nothing new ends it.
				unsigned seen = Walk_MessagesSeen(), i;

				if (seen > inv.sweep_seen
				    || (WalkInvest_OpenChoice() && inv.open_sweeps++ < OPEN_SWEEPS_MAX)) {
					inv.sweep_seen = seen;
					inv.sweeps++;
					for (i = 0; i < inv.tried_n; )
						if (inv.tried[i].kind == KIND_TALK ||
						    inv.tried[i].kind == KIND_PRESENT ||
						    inv.tried[i].kind == KIND_EXAMINE)
							inv.tried[i] = inv.tried[--inv.tried_n];
						else
							i++;
					inv.idle_moves = 0;
					printf("walk: sweep %u: the story moved (%u messages seen); "
					       "examines, topics and presents tried again\n",
					       inv.sweeps, seen);
					return -1;
				}
				inv.done = 1;
				inv.why = "every room's hotspots, topics, exits and "
				          "presents tried: the investigation is exhausted";
				return -1;
			}
		} else {
			inv.idle_moves = 0;
		}
		return CMD_MOVE;
	}
	inv.done = 1;
	inv.why = "nothing left to try and no exit from this room";
	return -1;
}

// -- the frame -----------------------------------------------------------

unsigned WalkInvest_Pad(AaCtx *ctx, AaGlobals *g, unsigned frame)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	unsigned kind = t->state[d], mode = t->mode[d];
	int busy = AaTouch_Busy(t);
	unsigned room = Room(g);

	(void) ctx;
	// A request nobody answers would hold the wait opcode for ever;
	// the original's states all answer theirs, so one that sits is a
	// state the port lacks. Counted and dropped.
	if (t->request != 0 && t->request == inv.last_request) {
		if (++inv.request_age > REQUEST_AGE_MAX) {
			inv.dropped[t->request < 0x50 ? t->request : 0]++;
			t->request = 0;
			inv.request_age = 0;
		}
	} else {
		inv.request_age = 0;
	}
	inv.last_request = t->request;

	if (g->state == 4 && g->room_index != inv.last_room) {
		inv.last_room = g->room_index;
		if (inv.visits[room]++ == 0)
			inv.rooms_seen++;
	}
	// The list's cursor is read afresh each time the list comes up: it
	// starts at nought, or where the last present left it.
	if (kind == AA_TS_RECORD && mode == 0) {
		inv.list_seen_entry = 1;
	} else if (inv.list_seen_entry) {
		inv.list_seen_entry = 0;
		inv.rights_valid = 0;
		// The steps that moved nothing are this entry's: carried
		// over, one dead first press per opening added up to a
		// give-up on the fourth room (2026-09-23).
		inv.stuck = 0;
		inv.last_cursor_item = 0xFFFFu;
	}

	if (inv.hold) {
		inv.hold--;
		return 0;
	}
	if (!(frame & 1u))
		return 0;

	// The command menu, idle: choose.
	if (kind == AA_TS_PANEL && mode == 4 && !busy && g->state == 4 && g->sub_state == 1) {
		int cmd;

		inv.room_char[room] = g->character_shown && g->character
		                      ? CharacterKey(g) : ROOM_NO_CHARACTER;
		cmd = MenuChoice(g);

		if (cmd < 0)
			return 0;
		if (g->ui_bytea != (unsigned) cmd) {
			g->ui_bytea = (uint8_t) cmd;
			return 0;
		}
		inv.plan = cmd == CMD_EXAMINE ? KIND_EXAMINE : cmd == CMD_MOVE ? KIND_MOVE
		           : cmd == CMD_TALK ? KIND_TALK : KIND_PRESENT;
		inv.pans_left = PANS_MAX;
		inv.hold = MENU_FLIP_HOLD;
		return AA_KEY_A;
	}
	if (kind == AA_TS_PANEL) {
		// Mode 2 is the dialogue under the panel: A reads it. The other
		// modes are the plates moving: nothing.
		return mode == 2 ? AA_KEY_A : 0;
	}

	if (kind != AA_TS_EXAMINE)
		inv.aim_index = -1;             // an aim does not outlive the screen
	if (kind == AA_TS_EXAMINE) {
		AaTouchScreen *s = &t->scr[d];
		int sx, sy, r;
		unsigned index, msg;

		if (mode != 2 || busy) {
			inv.aim_index = -1;
			return 0;
		}
		{
			// A present due here or next door comes before the next
			// hotspot (the menu's order), so an item just picked up
			// goes to its owner instead of being put back.
			int fb, fp;

			if (NextPresent(g) >= 0 || (NextExit(g, &fb, &fp) >= 0 && fp)) {
				inv.hold = KEY_HOLD;
				return AA_KEY_B;
			}
		}
		r = NextSpot(g, &sx, &sy, &index, &msg);
		if (r == 1) {
			// A tests the cursor the player sees (sub_020353D8 on the
			// eased one), so the walk puts the target there once and
			// presses when the eased cursor has caught up with it --
			// with the target as the game's clamp left it, which near
			// an edge is not the point asked for. NextSpot finds the
			// same hotspot each frame meanwhile.
			if (inv.aim_index != (int) index || inv.aim_x != sx || inv.aim_y != sy) {
				inv.aim_index = (int) index;
				inv.aim_x = sx;
				inv.aim_y = sy;
				s->cursor_x = (int16_t) sx;
				s->cursor_y = (int16_t) sy;
				return 0;
			}
			if (g->ex_x != s->cursor_x || g->ex_y != s->cursor_y)
				return 0;
			inv.aim_index = -1;
			printf("walk: room %u: examine hotspot %u of table %u at (%d,%d), "
			       "message 0x%X\n", room, index, g->spot_table,
			       sx + g->scene->scroll_x, sy, msg);
			WalkRoute_Line(g, 'X', room, index, msg, g->spot_table,
			               sx + g->scene->scroll_x, sy);
			MarkTried(KIND_EXAMINE, room, g->spot_table, index, msg);
			inv.examines++;
			inv.hold = KEY_HOLD;
			return AA_KEY_A;
		}
		if (r < 0 && AaInv_RoomPans(g) && inv.pans_left) {
			inv.pans_left--;
			inv.pans++;
			inv.hold = KEY_HOLD;
			return AA_KEY_L;
		}
		if (r < 0)
			GiveUpOffScreen(g);
		inv.hold = KEY_HOLD;
		return AA_KEY_B;
	}

	if (kind == AA_TS_TALK) {
		int record, i;

		if (mode != 2 || busy)
			return 0;
		i = NextTopic(g, &record);
		if (i < 0) {
			inv.hold = KEY_HOLD;
			return AA_KEY_B;
		}
		if (g->menu_cursor != (unsigned) i) {
			inv.hold = KEY_HOLD;
			return AA_KEY_DOWN;
		}
		printf("walk: room %u: talk topic %u of record %d, message 0x%X\n",
		       room, (unsigned) i, record,
		       AaTalk_Message(g, (unsigned) record, (unsigned) i));
		WalkRoute_Line(g, 'T', room, (unsigned) i,
		               AaTalk_Message(g, (unsigned) record, (unsigned) i),
		               (unsigned) record, 0, 0);
		MarkTried(KIND_TALK, room, (unsigned) record, (unsigned) i,
		          AaTalk_Message(g, (unsigned) record, (unsigned) i));
		inv.talks++;
		inv.hold = KEY_HOLD;
		return AA_KEY_A;
	}

	if (kind == AA_TS_MOVE) {
		AaMove *m = g->move;
		int fallback, for_present, i;

		if (mode != 2 || busy)
			return 0;
		i = NextExit(g, &fallback, &for_present);
		if (i < 0 || (unsigned) i >= m->count) {
			inv.hold = KEY_HOLD;
			return AA_KEY_B;
		}
		if (m->cursor != (unsigned) i) {
			inv.hold = KEY_HOLD;
			return AA_KEY_DOWN;
		}
		printf("walk: room %u: move by exit %d (place %u)%s\n", room, i,
		       m->place[i], fallback ? ", again" : "");
		WalkRoute_Line(g, 'M', room, (unsigned) i, 0, m->place[i], 0, 0);
		inv.moved[room][i]++;
		inv.moves++;
		inv.hold = KEY_HOLD;
		return AA_KEY_A;
	}

	if (kind == AA_TS_RECORD) {
		int i;

		if (mode == 6)          // the pop-up's forced show: any key
			return AA_KEY_A;
		if (mode != 2 || busy || t->phase[d] != 0)
			return 0;
		if (g->state_b3 != 2) {
			// Not the Present command's list (never opened by this
			// walker): leave it.
			inv.hold = KEY_HOLD;
			return AA_KEY_B;
		}
		if (!inv.rights_valid) {
			// Where the cursor is: nought on a fresh entry, the last
			// item presented when the list comes back after one.
			unsigned k, item = AaRecord_CursorItem(g);

			for (k = 0; k < g->screen->evidence_count; ++k)
				if (g->screen->evidence[k] == item)
					break;
			if (k >= g->screen->evidence_count)
				printf("walk: room %u: the record's cursor is on item %u, not "
				       "in the evidence list (profiles %u, row %u col %u)\n",
				       room, item, t->cursor.profiles, t->cursor.row,
				       t->cursor.col);
			inv.rights = k < g->screen->evidence_count ? k : 0;
			inv.rights_valid = 1;
		}
		i = NextPresent(g);
		if (i < 0) {
			// Every item tried: the Back plate's request (B is dead
			// in Present mode, 0x020957E4).
			AaTouch_Request(t, REQ_REC_BACK_PLATE, g->lives);
			inv.hold = KEY_HOLD;
			return 0;
		}
		if (inv.rights != (unsigned) i) {
			// One step of the grid toward it: the page by Right off
			// its right edge or Left off its left (0x02084EB4's
			// landings), then the row, then the column. The cursor is
			// read again after every key, so a landing elsewhere only
			// costs a step.
			unsigned key = AaDrive_RecordKey(inv.rights, (unsigned) i);

			// (The column first, then the row: src/aa_drive.c.)
			// A key the list ignores would be pressed for ever: after
			// four that moved nothing, the item is given up.
			if (AaRecord_CursorItem(g) == inv.last_cursor_item) {
				if (++inv.stuck >= 4u) {
					printf("walk: room %u: item %u out of the cursor's reach; skipped\n",
					       room, g->screen->evidence[i]);
					MarkTried(KIND_PRESENT, room, CharacterKey(g),
					          g->screen->evidence[i], 0);
					inv.stuck = 0;
					return 0;
				}
			} else {
				inv.stuck = 0;
			}
			inv.last_cursor_item = AaRecord_CursorItem(g);
			inv.rights_valid = 0;
			inv.hold = KEY_HOLD;
			return key;
		}
		if (AaRecord_CursorItem(g) != g->screen->evidence[i]) {
			// Out of step with the list: read the cursor again.
			inv.rights_valid = 0;
			inv.hold = KEY_HOLD;
			return 0;
		}
		printf("walk: room %u: present item %u to character %u\n", room,
		       g->screen->evidence[i], CharacterKey(g));
		WalkRoute_Line(g, 'P', room, 0, CharacterKey(g), g->screen->evidence[i], 0, 0);
		MarkTried(KIND_PRESENT, room, CharacterKey(g), g->screen->evidence[i], 0);
		inv.presents++;
		inv.hold = KEY_HOLD;
		return AA_KEY_X;
	}

	if (kind == AA_TS_DETAIL)
		return AA_KEY_B;

	if (kind == AA_TS_CHOICE) {
		// Stand-in for the choice screen (03), which the machine has
		// not got yet: its set-up (sub_0203A7DC) takes the request and
		// frees the machine, the choice opcode then reads the pad, and
		// its request 8 is resolved in host/walk.c as the original's
		// step 3 does -- the first outcome, always.
		if (t->request == 7)
			t->request = 0;
		t->busy_word = 0;
		return AA_KEY_A;
	}

	// The dialogue screen, the rest states, the choice: A reads on.
	return AA_KEY_A;
}

// The choice to make: the first outcome of this message not taken at
// these flags, so that every branch of a choice is walked once the
// story is back at it (opcode 08 offers two, 09 three).
unsigned WalkInvest_Choose(const AaCtx *ctx, const AaGlobals *g)
{
	unsigned options = ctx->token == 0x08 ? 2u : 3u, k;
	uint32_t fl = 0;                // by message alone: its branches are the point

	for (k = 0; k < options; ++k)
		if (!WasTried(KIND_CHOICE, Room(g), ctx->message, k, fl))
			break;
	if (k >= options) {
		// Every branch taken: the next one round from the branch taken
		// last, and nothing untried, or the action that leads here is
		// done for ever (it was, 2026-09-23: a present and its two-way
		// choice, 190 times). Round, not always the first: a choice
		// further on can still have a branch left under a branch other
		// than the first (section 13: the air tank shown to Larry asks
		// 0xB0 or 0xB1, and 0xB1 asks 0xB3 or 0xB2, the way on), and
		// the sweeps bring the walk back until each has had its turn.
		// Not always the last either: that held part 5 on a wrong
		// answer for good.
		unsigned m = ctx->message & 0x1FFu;

		k = inv.choice_last[m] % options;
	} else {
		MarkTried(KIND_CHOICE, Room(g), ctx->message, k, fl);
		// Branches left: whatever was done to get here is to be done
		// again, so the next visit takes the next one -- at once, for
		// an examine, a present or a move; for a talk, at the next
		// sweep (which untries every talk). A talk's choice can be a
		// trade: section 13's Gumshoe lends one of three things, each
		// taking back the others, and Missile, the first, is what
		// Lotta must be shown in another room. Asked again at once,
		// the walk left holding the third, every time.
		if (k + 1u < options && inv.have_last && inv.last_action.kind != KIND_TALK)
			Untry(&inv.last_action);
	}
	inv.choice_last[ctx->message & 0x1FFu] = (uint8_t) (k + 1u);
	inv.choice_opts[ctx->message & 0x1FFu] = (uint8_t) options;
	inv.choice_room[ctx->message & 0x1FFu] = (uint8_t) Room(g);
	printf("walk: room %u: choice %u of %u in message 0x%X\n", Room(g), k,
	       options, ctx->message);
	WalkRoute_Line(g, 'C', Room(g), k, ctx->message, options, 0, 0);
	inv.choices++;
	return k;
}

void WalkInvest_Report(void)
{
	unsigned i, total = 0;

	printf("walk: investigation of section %u: %u rooms seen, %u examines, "
	       "%u talks, %u moves, %u presents, %u choices, %u pans; %u hotspots "
	       "the cursor could not reach\n", inv.section, inv.rooms_seen,
	       inv.examines, inv.talks, inv.moves, inv.presents, inv.choices,
	       inv.pans, inv.unreachable);
	printf("walk: rooms visited:");
	for (i = 0; i < ROOMS_MAX; ++i)
		if (inv.visits[i])
			printf(" %u:%u", i, inv.visits[i]);
	printf("\n");
	printf("walk: requests dropped unanswered:");
	for (i = 0; i < 0x50; ++i)
		if (inv.dropped[i]) {
			printf(" %02X:%u", i, inv.dropped[i]);
			total += inv.dropped[i];
		}
	printf(total ? "\n" : " none\n");
	if (inv.overflow)
		printf("walk: the tried set overflowed %u times\n", inv.overflow);
}

// -- the cross-examination, in script mode ---------------------------------
//
// Under a testimony (game state 6's sub-state 1, the statement halted,
// touch state 04 on top) every statement opcode 0F gave a message to is
// pressed (L) -- once, and again whenever the walk has reached a message
// it had not seen since that press: a press conversation can end in a
// choice, and the walk's choices take one branch a time, so the other is
// only reached by pressing again (section 2's 0xBF asks 0xC0 or 0xBD,
// and 0xBD, "That testimony stinks!", is the way on). A pass of the
// testimony that finds nothing new presses nothing more. Every row of
// the trial table (tools/aa_present_gen.py)
// naming this statement and an item the record holds is presented once
// (R, then the list steered to the item and X); A moves on. The record
// opened by opcode 21 (state 7 with b3 1 and flags1 bits 8-9) is driven
// the same way, and with no row for it the first item goes, so the
// script's put-down and its loop are walked too.
#define XE_ROWS_MAX 256
// How often a statement is pressed, or a row presented, again for an
// open choice alone -- a choice met with a branch not yet taken, the
// way to which goes back through the press or the present (section
// 16: the parrot's 0x98 asks three ways and only the press of 0x95
// brings it back; the first way yields nothing new).
#define XE_OPEN_REPEATS 24u

static struct {
	uint16_t pressed_at[0x200];     // messages seen when each statement was last pressed; 0 never
	uint16_t presented_at[XE_ROWS_MAX]; // messages seen when each row was last presented, +1; 0 never
	uint8_t open_presses[0x200];    // repeats made for an open choice alone, by statement
	uint8_t open_presents[XE_ROWS_MAX]; // and by row
	uint8_t checked[AA_XEXAM_ROWS][3]; // the examine's spots checked: quad a, b, a miss
	int xx_target;                  // the spot being steered to, or -1
	int xx_x, xx_y;                 // and where it is
	unsigned xx_stuck, xx_checks;
	int xx_last_x, xx_last_y;
	int want;                       // the evidence index the list is steered to
	int row;                        // the table row it presents, or -1
	unsigned hold, stuck, last_cursor_item;
	uint8_t on_record;              // the record's steering has begun this entry
	uint8_t prompt;                 // the record was opened by the script (opcode 21)
	uint8_t wrong;                  // WALK_WRONG: this present is one no row names
	uint8_t wronged[0x200];         // and each statement has had its one
	unsigned presses, presents, giveups;
} xe;

void WalkXe_Begin(void)
{
	memset(&xe, 0, sizeof xe);
	xe.want = -1;
	xe.row = -1;
	xe.xx_target = -1;
}

// A new part: its statements are new messages, whatever their numbers.
void WalkXe_NewSection(void)
{
	memset(xe.pressed_at, 0, sizeof xe.pressed_at);
	memset(xe.presented_at, 0, sizeof xe.presented_at);
	memset(xe.open_presses, 0, sizeof xe.open_presses);
	memset(xe.open_presents, 0, sizeof xe.open_presents);
	memset(xe.checked, 0, sizeof xe.checked);
	memset(xe.wronged, 0, sizeof xe.wronged);
}

// WALK_WRONG: an item the record holds that no row of the trial table
// names for `statement` -- the wrong answer, whose reply is the
// section's own (a coverage run). -1 when every item has a row.
static int WrongItem(const AaGlobals *g, unsigned statement)
{
	unsigned section = g->section < AA_PRESENT_SECTIONS ? g->section : 0u;
	const AaPresentRange *r = &aa_trial_present_range[section];
	unsigned k, i;

	for (k = 0; k < g->screen->evidence_count && k < AA_RECORD_SLOTS; ++k) {
		unsigned item = g->screen->evidence[k];

		for (i = 0; i < r->count; ++i) {
			const AaTrialPresentRow *row = &aa_trial_present_rows[r->first + i];

			if (row->statement == statement && row->item == item)
				break;
		}
		if (i >= r->count)
			return (int) k;
	}
	return -1;
}

// Where to put the cursor for spot `k` of row `row`: src/aa_drive.c
// (the route player uses the same).
#define XexamSpot(g, row, k, x, y) AaDrive_XexamSpot((g), (row), (k), (x), (y))

// The evidence examine (touch state 0E, mode 3 idle): the cursor steered
// three a frame -- the keys are read held there -- to each of the row's
// two spots and one miss, X once the eased cursor has caught up.
static unsigned XexamPad(AaCtx *ctx, AaGlobals *g, AaTouch *t, AaTouchScreen *s)
{
	unsigned row = g->ui_byte9 < AA_XEXAM_ROWS ? g->ui_byte9 : 0, k;
	unsigned d = t->depth;
	unsigned key = 0;

	(void) ctx;
	if (t->mode[d] != 3 || t->phase[d] != 0 || t->request != 0 || AaTouch_Busy(t))
		return 0;
	if (xe.xx_target < 0) {
		for (k = 0; k < 3; ++k)
			if (!xe.checked[row][k] && XexamSpot(g, row, k, &xe.xx_x, &xe.xx_y) == 0)
				break;
		if (k >= 3) {
			// Everything checked: the miss again, to move on.
			k = 2;
			if (XexamSpot(g, row, k, &xe.xx_x, &xe.xx_y) < 0) {
				xe.xx_x = s->cursor_x;
				xe.xx_y = s->cursor_y;
			}
		}
		xe.xx_target = (int) k;
		xe.xx_stuck = 0;
		xe.xx_last_x = -1;
	}
	key = AaDrive_Steer(s->cursor_x, s->cursor_y, xe.xx_x, xe.xx_y);
	if (key != 0) {
		if (s->cursor_x == xe.xx_last_x && s->cursor_y == xe.xx_last_y) {
			if (++xe.xx_stuck >= 8u) {
				printf("walk: examine row %u spot %d out of the cursor's reach; checked here\n",
				       row, xe.xx_target);
				key = 0;
			}
		} else {
			xe.xx_stuck = 0;
		}
		xe.xx_last_x = s->cursor_x;
		xe.xx_last_y = s->cursor_y;
		if (key != 0)
			return key;
	}
	if (g->ex_x != s->cursor_x || g->ex_y != s->cursor_y)
		return 0;               // the eased cursor catching up
	printf("walk: examine row %u spot %d checked at (%d, %d)\n", row, xe.xx_target,
	       s->cursor_x, s->cursor_y);
	WalkRoute_Line(g, 'E', 0, (unsigned) xe.xx_target, 0, row, 0, 0);
	xe.checked[row][xe.xx_target] = 1;
	xe.xx_checks++;
	xe.xx_target = -1;
	xe.hold = KEY_HOLD;
	return AA_KEY_X;
}

// The evidence index of `item`, or -1: src/aa_drive.c.
#define EvidenceIndex(g, item) AaDrive_EvidenceIndex((g), (item))

// A row of the section's trial table for `statement` whose item the
// record holds and which has not been presented; its evidence index in
// *want. -1 when none.
static int NextXeRow(const AaGlobals *g, unsigned statement, int *want)
{
	unsigned section = g->section < AA_PRESENT_SECTIONS ? g->section : 0u;
	const AaPresentRange *r = &aa_trial_present_range[section];
	unsigned i;

	for (i = 0; i < r->count; ++i) {
		unsigned n = r->first + i;
		const AaTrialPresentRow *row = &aa_trial_present_rows[n];
		int k;

		// Presented already, and the story has not moved since: the
		// same answer again. Once it has moved, again: an answer can
		// end in a choice whose later branches are the way on
		// (section 16's 0x9F and 0xA8, after item 103).
		if (n >= XE_ROWS_MAX)
			continue;
		if (Walk_MessagesSeen() + 1u <= xe.presented_at[n]) {
			if (!WalkInvest_OpenChoice() || xe.open_presents[n] >= XE_OPEN_REPEATS)
				continue;
			xe.open_presents[n]++;
		}
		if (row->statement != statement || row->item >= 0x80)
			continue;
		k = EvidenceIndex(g, row->item);
		if (k < 0)
			continue;
		*want = k;
		return (int) n;
	}
	return -1;
}

int WalkXe_Wants(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned kind = t->state[t->depth];

	if (kind == AA_TS_TEXT2 || kind == AA_TS_XEXAM)
		return 1;
	if ((kind == AA_TS_RECORD || kind == AA_TS_DETAIL) && g->state == 7 && g->state_b3 == 1)
		return 1;
	return 0;
}

unsigned WalkXe_Pad(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	unsigned kind = t->state[d], mode = t->mode[d];

	if (kind != AA_TS_RECORD && kind != AA_TS_DETAIL)
		xe.on_record = 0;
	int busy = AaTouch_Busy(t);

	if (xe.hold) {
		xe.hold--;
		return 0;
	}
	if (kind == AA_TS_XEXAM)
		return XexamPad(ctx, g, t, AaTouch_Screen(t));
	if (kind == AA_TS_TEXT2) {
		unsigned m = ctx->message & 0x1FFu;
		int want, row;

		if (busy)
			return 0;
		// Under the testimony's other sub-states (the record opening, a
		// press playing) nothing. Under game state 3 the plates stay up
		// through the dialogue after a present, and A is the player's
		// key there as anywhere.
		if (g->state == 6 && g->sub_state != 1)
			return 0;
		// While the statement types, A is the tap on the panel that
		// advances its text; the choice below is the halted one's.
		if (g->state != 6 || !(ctx->flags & AA_CF_HALTED))
			return AA_KEY_A;
		if (ctx->word58 != 0 && (Walk_MessagesSeen() + 1u > xe.pressed_at[m]
		                         || (WalkInvest_OpenChoice()
		                             && xe.open_presses[m] < XE_OPEN_REPEATS))) {
			if (Walk_MessagesSeen() + 1u <= xe.pressed_at[m])
				xe.open_presses[m]++;
			xe.pressed_at[m] = (uint16_t) (Walk_MessagesSeen() + 1u);
			xe.presses++;
			xe.hold = KEY_HOLD;
			printf("walk: statement 0x%X pressed\n", ctx->message);
			WalkRoute_Line(g, 'L', 0, 0, ctx->message, 0, 0, 0);
			return AA_KEY_L;
		}
		row = NextXeRow(g, ctx->message, &want);
		if (row >= 0) {
			xe.want = want;
			xe.row = row;
			xe.prompt = 0;
			xe.hold = KEY_HOLD;
			printf("walk: statement 0x%X: to the record for row %d (item %u)\n", ctx->message, row, (unsigned) aa_trial_present_rows[row].item);
			return AA_KEY_R;
		}
		if (getenv("WALK_WRONG") && !xe.wronged[m]
		    && (want = WrongItem(g, ctx->message)) >= 0) {
			xe.wronged[m] = 1;
			xe.want = want;
			xe.row = -1;
			xe.wrong = 1;
			xe.prompt = 0;
			xe.hold = KEY_HOLD;
			printf("walk: statement 0x%X: to the record for a wrong item (%u)\n",
			       ctx->message, g->screen->evidence[want]);
			return AA_KEY_R;
		}
		xe.hold = KEY_HOLD;
		return AA_KEY_A;
	}
	if (kind == AA_TS_DETAIL)
		return AA_KEY_B;
	if (kind == AA_TS_RECORD) {
		int cur;

		if (mode == 6)          // the pop-up's forced show: any key
			return AA_KEY_A;
		if (mode != 2 || busy || t->phase[d] != 0)
			return 0;
		if (!xe.on_record) {
			// Afresh at every entry, as the investigation's.
			xe.on_record = 1;
			xe.stuck = 0;
			xe.last_cursor_item = 0xFFFFu;
		}
		if (xe.row < 0 && !xe.wrong) {
			// Opened by the script (opcode 21): the row for the
			// statement, or the first item to take the put-down.
			int want;

			xe.prompt = 1;
			xe.row = NextXeRow(g, ctx->message, &want);
			xe.want = xe.row >= 0 ? want : 0;
			// WALK_WRONG: first a wrong item, once a prompt; the
			// penalty's message brings the prompt back for the row.
			// Trials only (the even sections): an investigation's
			// prompt ends its conversation on a wrong item, and the
			// talk that asked is not offered again.
			if (getenv("WALK_WRONG") && !(g->section & 1u)
			    && !xe.wronged[ctx->message & 0x1FFu]
			    && (want = WrongItem(g, ctx->message)) >= 0) {
				xe.wronged[ctx->message & 0x1FFu] = 1;
				xe.row = -1;
				xe.want = want;
				xe.wrong = 1;
				printf("walk: statement 0x%X: a wrong item (%u) for the record's prompt\n",
				       ctx->message, g->screen->evidence[want]);
			} else if (xe.row < 0) {
				xe.giveups++;
				printf("walk: statement 0x%X: no row for the record's prompt; "
				       "the first item goes\n", ctx->message);
			}
		}
		if (g->screen->evidence_count == 0) {
			xe.hold = KEY_HOLD;
			return AA_KEY_B;
		}
		cur = EvidenceIndex(g, AaRecord_CursorItem(g));
		if (cur < 0)
			cur = 0;
		if (cur != xe.want) {
			unsigned key = AaDrive_RecordKey((unsigned) cur, (unsigned) xe.want);

			if (AaRecord_CursorItem(g) == xe.last_cursor_item) {
				if (++xe.stuck >= 4u) {
					printf("walk: item %u out of the cursor's reach; the cursor's own goes\n",
					       g->screen->evidence[xe.want]);
					xe.stuck = 0;
					xe.want = cur;
				}
			} else {
				xe.stuck = 0;
			}
			xe.last_cursor_item = AaRecord_CursorItem(g);
			xe.hold = KEY_HOLD;
			return key;
		}
		printf("walk: statement 0x%X: item %u presented%s\n", ctx->message,
		       g->screen->evidence[xe.want], xe.row >= 0 ? "" : " (no row)");
		WalkRoute_Line(g, xe.prompt ? 'Q' : 'R', 0, 0, ctx->message,
		               g->screen->evidence[xe.want], 0, 0);
		if (xe.row >= 0)
			xe.presented_at[xe.row] = (uint16_t) (Walk_MessagesSeen() + 1u);
		xe.presents++;
		xe.row = -1;
		xe.want = -1;
		xe.wrong = 0;
		xe.hold = KEY_HOLD;
		return AA_KEY_X;
	}
	return AA_KEY_A;
}

unsigned WalkXe_Actions(void)
{
	return xe.presses + xe.presents + xe.xx_checks;
}

void WalkXe_Report(void)
{
	if (xe.presses || xe.presents || xe.xx_checks)
		printf("walk: cross-examinations: %u statements pressed, %u presented, "
		       "%u prompts with no row, %u evidence spots checked\n",
		       xe.presses, xe.presents, xe.giveups, xe.xx_checks);
}

