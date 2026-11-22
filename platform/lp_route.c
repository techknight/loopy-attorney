// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The route player on the Loopy** (make ROUTE=<case 1-4>): the host
// walker's decisions for one case, baked by tools/aa_route_gen.py into
// src/aa_gen/aa_route_gen.h and replayed by src/aa_route.c on the pad,
// so the game plays itself from the case's first card to its closing
// card with nobody at the keyboard -- for a capture run that looks at
// every screen of the game (the user, 2026-09-28: draw order, missing
// art, performance, through the whole game with the walkthrough).
//
// What this file adds to the driver: B held wherever the driver allows
// it (the text fast-forwards, AA_SKIP_ALL), released for the frames a
// new screen is held still so a timed screenshot sees it; every event
// (a step taken or skipped, a hold, a penalty) printed to the serial
// port, which LoopyMSE logs under --verbose (tools/aa_serial.py --route
// reads it back); and the strip's readout. Nothing here is in a
// shipping build: LP_GAME_ROUTE is 0 unless ROUTE= is given.
//
// **Footage** (make FOOTAGE=<case>, LP_ROUTE_FOOTAGE): the same steps
// played as a player plays them, for recording the console: from the
// title, the text typed at its own speed and each line left up to be
// read (AaRoute_Pace), no B, no holds for a camera, no readout and
// nothing on the serial port (a millisecond a character inside the
// frame on the console). The penalties stand, as a player's would; the
// routes take two at most in a case. At the case's closing card the pad
// lets go for good, so the case ends as it ends for a player.
#include <stdint.h>
#include <stdio.h>

#include "lp_route.h"

#if LP_GAME_ROUTE

#include "aa_route.h"
#include "aa_gen/aa_route_gen.h"
#include "aa_vm.h"
#include "aa_anim.h"
#include "lp_anim.h"
#include "lp_port.h"
#include "lp_choice.h"

#ifndef LP_ROUTE_CASE
#define LP_ROUTE_CASE 1
#endif
// How long a new screen of the hold set is left alone (frames).
#ifndef LP_ROUTE_HOLD
#ifdef LP_ROUTE_FOOTAGE
#define LP_ROUTE_HOLD 45                // a look at a new screen before acting
#else
#define LP_ROUTE_HOLD 180
#endif
#endif
// The footage's pace (AaRoute_Pace): frames a typed line stays up, and
// frames between a menu's keys.
#ifndef LP_FOOTAGE_READ
#define LP_FOOTAGE_READ 45
#endif
#ifndef LP_FOOTAGE_GAP
#define LP_FOOTAGE_GAP 12
#endif

#define CASE_INDEX ((unsigned) (LP_ROUTE_CASE - 1))

static unsigned printed;                // events already on the wire
static unsigned done_said;

// LP_ROUTE_PART starts the case at a later part: the route's steps
// before it are skipped as late (AA_RK_LATE), so a stretch near a
// case's end is reached in minutes rather than hours.
unsigned LP_RouteFirstPart(void)
{
#ifdef LP_ROUTE_PART
	return LP_ROUTE_PART;
#else
	return aa_route_cases[CASE_INDEX].first_part;
#endif
}

void LP_RouteInit(void)
{
#ifdef LP_ROUTE_FOOTAGE
	AaRoute_Begin(&aa_route_cases[CASE_INDEX], CASE_INDEX, 0, LP_ROUTE_HOLD);
	AaRoute_Pace(LP_FOOTAGE_READ, LP_FOOTAGE_GAP);
#else
	AaRoute_Begin(&aa_route_cases[CASE_INDEX], CASE_INDEX, AA_ROUTE_LIVES,
	              LP_ROUTE_HOLD);
	// LP_ROUTE_SUSPEND=n: suspend and Continue every n steps
	// (AaRoute_SuspendEvery), the save's round trip under the route.
#ifdef LP_ROUTE_SUSPEND
	AaRoute_SuspendEvery(LP_ROUTE_SUSPEND);
#endif
	printf("R begin case %u part %u steps %u %s\n", (unsigned) LP_ROUTE_CASE,
	       LP_RouteFirstPart(), aa_route_cases[CASE_INDEX].count,
	       aa_route_cases[CASE_INDEX].pruned ? "pruned" : "full");
#endif
}

// One line an event, short: the serial port is a millisecond a
// character and the line is printed inside the frame.
static void Say(const AaRouteEvent *e)
{
	static const char kinds[] = "?ASHPN";  // act, skip, hold, penalty, note
	char k = e->kind < sizeof kinds - 1 ? kinds[e->kind] : '?';

	printf("R %c %u %u %u %lu\n", k, (unsigned) e->step, (unsigned) e->situation,
	       (unsigned) e->code, (unsigned long) e->frame);
}

#ifdef LP_ROUTE_MARK
// LP_ROUTE_MARK=n: at the first wait of every message the script shows,
// `R M <mark> <section> <message>` on the serial port and the pad let go
// for n frames, with the mark in the strip's readout, so a run of timed
// shots holds each message's first screen still and says which it is:
// one side of the screen-by-screen comparison with the DS
// (notes/audit-2026-11.md, S5), whose own side jumps to the same
// messages in the same order.
// A new message arms it: the pad let go (no B to fast-forward the text
// past its wait) until the text waits for the player or halts, or for
// MARK_ARMED frames if it does neither.
#define MARK_ARMED 600u
static unsigned mark_n, mark_hold, mark_armed, mark_msg = 0xFFFFu, mark_sec = 0xFFu;

static int MarkHold(const AaCtx *ctx, const AaGlobals *g)
{
	if (mark_hold) {
		mark_hold--;
		return 1;
	}
	if (g->script_on && (ctx->message != mark_msg || g->section != mark_sec)) {
		mark_msg = ctx->message;
		mark_sec = g->section;
		mark_armed = MARK_ARMED;
	}
	if (!mark_armed)
		return 0;
	if (!(ctx->flags & (AA_CF_IN_WAIT | AA_CF_HALTED))) {
		mark_armed--;
		return mark_armed != 0;
	}
	mark_armed = 0;
	printf("R M %u %u %x\n", ++mark_n, (unsigned) g->section, (unsigned) ctx->message);
	mark_hold = LP_ROUTE_MARK;
	return 1;
}
#endif

void LP_RoutePad(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	unsigned sit, n;

#ifdef LP_ROUTE_FOOTAGE
	{
		static int over;

		if (over || AaRoute_Done(g)) {
			over = 1;
			pad->held = 0;
			pad->pressed = 0;
			return;
		}
		AaRoute_Pad(ctx, g, pad, &sit);
		return;
	}
#endif
#ifdef LP_ROUTE_MARK
	if (MarkHold(ctx, g)) {
		pad->held = 0;
		pad->pressed = 0;
		return;
	}
#endif

#ifdef LP_ROUTE_PARK_MSG
	// For a capture of one stretch of a case: once the script reaches
	// message LP_ROUTE_PARK_MSG of section LP_ROUTE_PARK_SECTION, the
	// route lets go, and A comes every second and a half, so each line
	// of the stretch is on screen long enough for a shot.
	{
		static unsigned parked, frames, talking;

#ifdef LP_ROUTE_PARK_JUMP
		// Or sooner: the route takes the section's card and questions,
		// and after five seconds of its talk with the touch machine idle
		// (the save question at a section's start is in the talk, and
		// a jump under it leaves the question waiting) the script is
		// sent there.
		if (!parked && g->section == LP_ROUTE_PARK_SECTION && g->state == 3
		    && !AaTouch_Busy(g->touch) && ++talking == 300u) {
			LP_ChoiceClose();       // a choice the jump leaves behind
			AaVm_GoTo(ctx, g, LP_ROUTE_PARK_MSG);
		}
#endif
		if (!parked && g->section == LP_ROUTE_PARK_SECTION
		    && ctx->message == LP_ROUTE_PARK_MSG) {
			parked = 1;
			printf("R park %u 0x%x\n", (unsigned) g->section, (unsigned) ctx->message);
		}
		if (parked) {
			pad->held = 0;
			pad->pressed = (uint16_t) (++frames % 90u == 0u ? AA_KEY_A : 0u);
			return;
		}
	}
#endif
	AaRoute_Pad(ctx, g, pad, &sit);
	if (!AaRoute_Holding() && AaRoute_SkipOk(g))
		pad->held |= AA_KEY_B;
#ifdef LP_ROUTE_SAVE_MSG
	// For a save file to hand over (a console check that starts deep in
	// a case): once the script reaches message LP_ROUTE_SAVE_MSG of
	// section LP_ROUTE_SAVE_SECTION, Start, Yes to "Save game and suspend
	// play?", and then nothing more. The suspend stays in the battery RAM
	// (LoopyMSE's <rom>.sav), and Continue resumes at that line. Start
	// is pressed again after five seconds with no question, three times
	// at most: a line the game does not take Start on (an examine's
	// prompt) gives up and lets the route go on rather than hold it.
	{
		static unsigned save_phase, save_wait, save_tries;

		if (save_phase == 0 && g->section == LP_ROUTE_SAVE_SECTION
		    && ctx->message == LP_ROUTE_SAVE_MSG && g->state == 3 && sit == AA_RS_TEXT) {
			save_phase = 1;
			save_wait = 300;
			pad->held = 0;
			pad->pressed = AA_KEY_START;
			printf("R save start %u 0x%x\n", (unsigned) g->section, (unsigned) ctx->message);
			return;
		}
		if (save_phase == 1) {
			pad->held = 0;
			pad->pressed = 0;
			if (sit == AA_RS_QUESTION) {
				pad->pressed = g->card_option != 0 ? AA_KEY_LEFT : AA_KEY_A;
				if (g->card_option == 0)
					save_phase = 2;
			} else if (--save_wait == 0) {
				if (++save_tries >= 3) {
					save_phase = 4;         // the route's again
					printf("R save refused\n");
					return;
				}
				save_wait = 300;
				pad->pressed = AA_KEY_START;
			}
			return;
		}
		if (save_phase == 2) {
			pad->held = 0;
			pad->pressed = 0;
			if (sit == AA_RS_TITLE_MENU) {
				save_phase = 3;
				printf("R saved\n");
			}
			return;
		}
		if (save_phase == 3) {
			pad->held = 0;
			pad->pressed = 0;
			return;
		}
	}
#endif
	for (n = printed; n < AaRoute_Events(); ++n) {
		AaRouteEvent e;

		if (AaRoute_Event(n, &e))
			Say(&e);
	}
	printed = n;
	// A stall: the script on the same message and token for 600
	// frames. Says what holds the VM -- the run of 2026-09-28 froze
	// in section 7 with the serial silent and nothing to read.
	{
		static const uint16_t *pc_seen;
		static unsigned msg_seen, stalled;
		const AaTouch *t = g->touch;

		if (ctx->pc == pc_seen && ctx->message == msg_seen) {
			if (++stalled % 600u == 0u) {
				unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;

				printf("R stall m%x pc%lx rs%u mh%x f%u b%u h%u t%u q%x w%x bs%u k%x\n",
				       (unsigned) ctx->message, (unsigned long) (uintptr_t) ctx->pc,
				       (unsigned) ctx->run_state, (unsigned) ctx->mode_hi,
				       (unsigned) g->fade_kind, (unsigned) g->display->brightness,
				       (unsigned) ctx->halt, (unsigned) ctx->trap_op,
				       (unsigned) t->request, (unsigned) t->busy_word,
				       (unsigned) t->busy_byte, (unsigned) ctx->flags);
				// And where the game and the touch machine stand.
				printf("R where g%u.%u.%u.%u d%u k%x m%u p%u b3%u df%lx so%u\n",
				       (unsigned) g->state, (unsigned) g->sub_state,
				       (unsigned) g->state_b2, (unsigned) g->state_b3, d,
				       (unsigned) t->state[d], (unsigned) t->mode[d],
				       (unsigned) t->phase[d], (unsigned) t->state_b3[d],
				       (unsigned long) g->display->flags, (unsigned) g->script_on);
			}
		} else {
			pc_seen = ctx->pc;
			msg_seen = ctx->message;
			stalled = 0;
		}
	}
	// The census the route's runs make on the way: an object the frame
	// left out for want of a palette bank ("R U id|pair picture message"),
	// once for each object and picture; and each port trap kind as its
	// count moves ("R T kind count message"), once a message a kind.
	{
		static uint32_t told[64];
		static uint16_t told_frames[64];
		static unsigned told_n;
		static unsigned trap_seen[LP_PORT_TRAPS], trap_msg[LP_PORT_TRAPS];
		uint32_t u = LP_AnimUnbanked();
		unsigned k;

		if (u != 0xFFFFFFFFu) {
			uint32_t key = u ^ (uint32_t) g->scene->picture << 20;

			for (k = 0; k < told_n && told[k] != key; ++k)
				;
			if (k == told_n) {
				if (told_n < 64u) {
					told[told_n] = key;
					told_frames[told_n++] = 0;
				}
				printf("R U %lx %x %x\n", (unsigned long) u,
				       (unsigned) g->scene->picture, (unsigned) ctx->message);
			}
			// And for how many frames in all, for the totals at the end
			// (R UF): one frame at a screen's change is a flicker, a
			// hundred is a figure missing.
			if (k < told_n && told_frames[k] != 0xFFFFu)
				told_frames[k]++;
		}
		if (!done_said && AaRoute_Done(g))
			for (k = 0; k < told_n; ++k)
				printf("R UF %lx %u\n", (unsigned long) told[k], (unsigned) told_frames[k]);
		for (k = 0; k < LP_PORT_TRAPS; ++k) {
			unsigned c = LP_PortTrapCount(k);

			if (c != trap_seen[k]) {
				trap_seen[k] = c;
				if (trap_msg[k] != ctx->message + 1u) {
					trap_msg[k] = ctx->message + 1u;
					printf("R T %u %u %x\n", k, c, (unsigned) ctx->message);
				}
			}
		}
	}
	if (!done_said && AaRoute_Done(g)) {
		done_said = 1;
		printf("R done frames %lu taken %u skipped %u penalties %u suspends %u\n",
		       (unsigned long) g->frames, AaRoute_Taken(), AaRoute_Skipped(),
		       AaRoute_Penalties(), AaRoute_Suspends());
	}
}

// "R" step(3) sit(1) taken(3) skipped(2) penalties(1), hex.
void LP_RouteReadout(char *db)
{
	static const char hex[] = "0123456789ABCDEF";
	unsigned step = AaRoute_Step(), taken = AaRoute_Taken();
	unsigned skipped = AaRoute_Skipped(), pen = AaRoute_Penalties();

#ifdef LP_ROUTE_MARK
	if (mark_hold) {
		// "M<mark> <section> <message>": the mark in decimal, whose
		// digits are all one width in the strip's font, so a shot reads
		// it from fixed places; the rest in hex.
		db[0] = 'M';
		db[1] = (char) ('0' + mark_n / 1000u % 10u); db[2] = (char) ('0' + mark_n / 100u % 10u);
		db[3] = (char) ('0' + mark_n / 10u % 10u); db[4] = (char) ('0' + mark_n % 10u);
		db[5] = ' ';
		db[6] = hex[(mark_sec >> 4) & 15]; db[7] = hex[mark_sec & 15];
		db[8] = ' ';
		db[9] = hex[(mark_msg >> 8) & 15]; db[10] = hex[(mark_msg >> 4) & 15]; db[11] = hex[mark_msg & 15];
		db[12] = 0;
		return;
	}
#endif
	db[0] = 'R';
	db[1] = hex[(step >> 8) & 15]; db[2] = hex[(step >> 4) & 15]; db[3] = hex[step & 15];
	db[4] = ' ';
	db[5] = hex[AaRoute_Situation() & 15];
	db[6] = ' ';
	db[7] = hex[(taken >> 8) & 15]; db[8] = hex[(taken >> 4) & 15]; db[9] = hex[taken & 15];
	db[10] = ' ';
	db[11] = hex[(skipped >> 4) & 15]; db[12] = hex[skipped & 15];
	db[13] = ' ';
	db[14] = hex[pen & 15];
	db[15] = AaRoute_Holding() ? 'H' : ' ';
	db[16] = 0;
}

#else

unsigned LP_RouteFirstPart(void) { return 0; }
void LP_RouteInit(void) {}
void LP_RoutePad(AaCtx *ctx, AaGlobals *g, AaPad *pad)
{
	(void) ctx; (void) g; (void) pad;
}
void LP_RouteReadout(char *db) { db[0] = 0; }

#endif
