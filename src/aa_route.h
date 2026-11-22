// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The route player**: the walker's decisions, baked, replayed on the
// pad. tools/aa_route_gen.py runs the host walker over each case with
// WALK_ROUTE set, keeps the actions that moved the story, and writes
// them as steps (src/aa_gen/aa_route_gen.h); this driver takes a case's
// steps in order and, each frame, reads what the game is showing and
// answers it: the next step's key when the screen it applies to is at
// rest, A through the text otherwise. Every decision is keyed on the
// game's own state -- the message, the room, the touch machine's screen
// -- never on frame counts, so the same table plays on the host
// (`aahost route`, host/route.c) and on the Loopy (platform/, under
// LP_GAME_ROUTE), whose animations take different numbers of frames.
//
// It is a test driver, not the game: it reads nothing the player could
// not see and presses nothing the player could not press, with one
// stand-in -- AA_ROUTE_LIVES puts the penalty count back to five as the
// walker does (host/walk.c), so an unattended run cannot end at a game
// over. For a capture only; a shipping build has none of this.
//
// Hardware-free: the platform wraps it (the hold for a screenshot, B
// held for the fast-forward, the strip's readout, the serial trace) by
// the queries at the bottom.

#ifndef __AA_ROUTE_H__
#define __AA_ROUTE_H__

#include <stdint.h>

#include "aa_vm.h"

// One step. `section` is the part it belongs to (g->section), `room`
// the investigation's room (g->room_index; 0 in a trial).
//   AA_RT_CHOICE    key the message, a the answer, b the answer count;
//                   x 1 when the investigation action before it asked
//                   it (bound: given up once a later action is taken),
//                   0 when the trial asks it by itself (free)
//   AA_RT_EXAMINE   key the message the examine plays, b the hotspot
//                   table, a the hotspot, x y the cursor's point in the
//                   picture's coordinates
//   AA_RT_TALK      key the topic's message, b the talk record, a the topic
//   AA_RT_MOVE      b the place, a the exit slot
//   AA_RT_PRESENT   key the character, b the item
//   AA_RT_PRESS     key the statement
//   AA_RT_XPRESENT  key the statement, b the item (R, then X on it)
//   AA_RT_PROMPT    key the message that opened the record (opcode 21),
//                   b the item
//   AA_RT_XEXAM     b the evidence-examine row, a the spot (0 quad a,
//                   1 quad b, 2 a miss)
typedef struct AaRouteStep {
	uint8_t kind, section, room, a;
	uint16_t key, b;
	int16_t x, y;
} AaRouteStep;

#define AA_RT_CHOICE   1
#define AA_RT_EXAMINE  2
#define AA_RT_TALK     3
#define AA_RT_MOVE     4
#define AA_RT_PRESENT  5
#define AA_RT_PRESS    6
#define AA_RT_XPRESENT 7
#define AA_RT_PROMPT   8
#define AA_RT_XEXAM    9

// A case's steps, as the generated header lists them.
typedef struct AaRouteCase {
	const AaRouteStep *steps;
	uint16_t count;
	uint8_t pruned;                 // 1 the pruned route, 0 the whole sweep
	uint8_t first_part;             // the section the case starts in
} AaRouteCase;

// The largest table a whole sweep makes is under 3000 steps (case 4);
// the bitmap of steps taken is this many bits of work RAM.
#define AA_ROUTE_MAX_STEPS 4096

// The situations the driver tells apart, one a frame (AaRoute_Pad's
// *situation). The ones that make a screen worth a picture are the
// hold set (AaRoute_Holding).
enum {
	AA_RS_TEXT,             // text, or nothing at rest: A reads on
	AA_RS_WAIT,             // a screen moving: nothing
	AA_RS_CHOICE,           // the answers at rest
	AA_RS_MENU,             // the command menu at rest
	AA_RS_EXAMINE,
	AA_RS_TALK,
	AA_RS_MOVE,
	AA_RS_RECORD_INV,       // the record's list, Present from the investigation
	AA_RS_RECORD_TRIAL,     // the record's list against a statement or a prompt
	AA_RS_RECORD_OTHER,     // the record opened for a look: back out
	AA_RS_DETAIL,           // an item's detail or Check: back out
	AA_RS_POPUP,            // "added to the court record": any key
	AA_RS_STATEMENT,        // a cross-examination's statement, halted
	AA_RS_XEXAM,            // the evidence examine's cursor
	AA_RS_CARD,             // the part's card, waiting for A
	AA_RS_QUESTION,         // the save question
	AA_RS_CLOSING,          // the case's closing card: the route's end
	AA_RS_REVEAL,           // the case-end reveal's line, typed
	AA_RS_SELECT,           // the episode select
	AA_RS_TITLE_MENU,       // New Game / Continue
	AA_RS_CONTINUE,         // Continue's LOAD panel, waiting for A
	AA_RS_COUNT
};

// Flags for AaRoute_Begin.
#define AA_ROUTE_LIVES 0x01u    // the penalty count kept at five (a stand-in)

// Start `c`'s steps from the first. `case_index` is 0-3 (the episode
// select's plate); `hold_frames` is how long a new situation of the
// hold set is left alone before the driver acts (0 on the host).
void AaRoute_Begin(const AaRouteCase *c, unsigned case_index, unsigned flags,
                   unsigned hold_frames);

// Every `steps` steps taken (0: never), at the next line or command menu
// at rest, the route suspends the game as a player would -- Start, Yes,
// and at the title Continue -- and goes on from where it resumed: a test
// of the suspended game's save and restore, which a wrong restore fails
// by leaving the route (skips, stalls). Call after AaRoute_Begin.
void AaRoute_SuspendEvery(unsigned steps);
unsigned AaRoute_Suspends(void);        // round trips completed

// A player's pace, for footage (make FOOTAGE=): a line that has typed
// out is left up `read_frames`, and a frame more for every four it took
// to type, before A; a card, a statement, the reveal and the record's
// pop-up likewise; and `gap` frames after any other key instead of the
// walker's two. 0 read_frames (the default) is the walker's pace: A
// every other frame. Call after AaRoute_Begin.
void AaRoute_Pace(unsigned read_frames, unsigned gap);

// One frame: the pad filled in (pressed and held), the situation
// answered. Call before AaVm_Frame, as the walker and the platform
// read their pads.
void AaRoute_Pad(AaCtx *ctx, AaGlobals *g, AaPad *pad, unsigned *situation);

// The queries.
int AaRoute_Holding(void);              // a hold is running: release B, take the picture
int AaRoute_SkipOk(const AaGlobals *g); // B may be held this frame
int AaRoute_Done(const AaGlobals *g);   // the closing card is up
unsigned AaRoute_Step(void);            // the first step not yet taken
unsigned AaRoute_Taken(void);
unsigned AaRoute_Skipped(void);
unsigned AaRoute_Penalties(void);
unsigned AaRoute_Situation(void);

// What happened, for a trace: a ring of the last events, counted.
enum { AA_RE_ACT = 1, AA_RE_SKIP, AA_RE_HOLD, AA_RE_PENALTY, AA_RE_NOTE };
// Why a step was skipped, or a note's subject.
enum {
	AA_RK_LATE = 1,         // its section is behind the game's
	AA_RK_ORPHAN,           // a choice that never came
	AA_RK_NOCHAR,           // Talk or Present with nobody in the room
	AA_RK_TABLE,            // the hotspot table is not the one recorded
	AA_RK_OFFSCREEN,        // the hotspot is off every pan
	AA_RK_NOTOPIC,          // the topic is not live
	AA_RK_NOEXIT,           // the exit or the room cannot be reached
	AA_RK_NOITEM,           // the item is not in the record
	AA_RK_STUCK,            // a cursor that would not move
	AA_RK_LOOPED,           // the statement never came round
	AA_RK_MISMATCH,         // (note) the examine's message is not the recorded one
	AA_RK_NOSTEP,           // (note) a screen with no step for it: the default went
	AA_RK_SUSPEND,          // (note) Start pressed for a suspend
	AA_RK_NOSUSPEND,        // (note) no question came: Start refused here
	AA_RK_RESUMED           // (note) Continue taken: the game resumed
};
typedef struct AaRouteEvent {
	uint8_t kind, code, situation;
	uint16_t step;
	uint32_t frame;
} AaRouteEvent;
unsigned AaRoute_Events(void);
int AaRoute_Event(unsigned n, AaRouteEvent *out);  // 0 when n has left the ring

#endif
