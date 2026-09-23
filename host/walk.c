// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// aahost walk: run a script section through the interpreter, frame by frame
// in the original's order, pressing A to get through the text, and report
// how far it got. It is a coverage tool: it says which opcodes the port
// cannot run yet, not how long anything takes.
//
// An opcode with no handler traps. The walker notes it, steps over it as
// though it had done nothing, and goes on, so that one run lists everything
// the section still needs. Anything the skipped opcode would have done is
// simply missing from the run, so a walk is not a test of behaviour.
//
// Where the rest of the game is not ported yet the walker stands in for it,
// in the simplest way that lets the script go on; each stand-in says so
// below. They are the harness's, not the port's.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aa_anim.h"
#include "aa_sound.h"
#include "aa_vm.h"
#include "aa_state.h"
#include "aa_touch.h"
#include "aa_element.h"
#include "aa_move.h"
#include "aa_ops_gen.h"

#include "port.h"
#include "walk.h"
#include "aa_anim_gen.h"

#define MAX_FRAMES   2000000u
#define QUIET_FRAMES 3000u              // the pointer has not moved for this long: stuck
#define STALE_FRAMES 60000u             // no message not seen before: nothing left to cover

static uint8_t *Load(const char *path, long *size)
{
	FILE *fh = fopen(path, "rb");
	uint8_t *data;

	if (!fh) {
		fprintf(stderr, "walk: cannot open %s\n", path);
		return 0;
	}
	fseek(fh, 0, SEEK_END);
	*size = ftell(fh);
	fseek(fh, 0, SEEK_SET);
	data = malloc((size_t) *size + 8);
	if (!data || fread(data, 1, (size_t) *size, fh) != (size_t) *size) {
		fprintf(stderr, "walk: cannot read %s\n", path);
		fclose(fh);
		free(data);
		return 0;
	}
	fclose(fh);
	return data;
}

static unsigned messages_seen_total;    // distinct messages this walk has entered

// How many of the element pool's slots are taken: a leak shows here.
static unsigned ElementsTaken(const AaElements *e)
{
	unsigned i, n = 0;

	for (i = 0; i < AA_ELEMENTS; ++i)
		if (e->slot[i].flags & 1)
			n++;
	return n;
}

unsigned Walk_MessagesSeen(void)
{
	return messages_seen_total;
}

int Walk(const char *resident_path, const char *section_path, unsigned first_message,
         unsigned invest)
{
	// The walker has no animation data, and the pass steps every object, so
	// the stand-in blob has to be a valid animation wherever a slot's offset
	// lands in it: a frame record of layout 0 that **stops**, repeated.
	// (Zeroes would not do: every record would be over at once and the walk
	// would step off the end of the blob. A looping one would not either:
	// the states that wait for a card to finish -- game state 5's joined
	// banner, 6's title -- waited for ever, 2026-09-23.)
	static uint8_t no_animations[0x10000];
	static AaTouch touch;
	static AaElements elements;
	static AaMove move_list;
	static AaSound sound;
	static AaRecord record;
	static AaScene scene;
	static AaSlide slide;
	static AaDisplay display;
	static AaObject objects[AA_OBJECTS];
	static uint8_t seen[0x200 / 8];
	AaCtx ctx;
	AaGlobals g;
	AaPad pad;
	long rsize, csize;
	uint8_t *resident = Load(resident_path, &rsize);
	uint8_t *current = Load(section_path, &csize);
	unsigned frame, last_progress = 0, last_new = 0, last_actions = 0;
	unsigned messages = 0, choices = 0, resumed = 0;
	unsigned dim_message = 0, dim_picture = 0, dim_frame = 0;
	unsigned skipped[0x80], skipped_subs[0x100], wanted[0x10];
	unsigned op;
	const uint16_t *last_pc = 0;
	const char *why = "frame limit";
	static char section_dir[512];
	size_t section_dir_len;
	unsigned loaded_section;
	unsigned parts_walked = 0;
	unsigned section_number = 1;
	unsigned last_xe_actions = 0;
	uint8_t *retired[8];            // the parts walked through, freed at the end
	unsigned retired_n = 0;
	unsigned request_age = 0, last_request = 0;
	unsigned dropped[0x50];
	int trace = getenv("WALK_TRACE") ? atoi(getenv("WALK_TRACE")) : 0;   /* 2: every frame */
	uint32_t trace_word = ~0u, trace_top = ~0u;

	if (!resident || !current) {
		free(resident);
		free(current);
		return 1;
	}
	// For the next part: its file is the section's neighbour, NN.bin --
	// and NN is the section being walked, which the record's seeding and
	// the trial's tables want (the script walk took 1 for every file
	// until 2026-09-23, and case 1 presented nothing).
	{
		const char *slash = strrchr(section_path, '/');
		const char *bslash = strrchr(section_path, '\\');
		const char *name;

		if (bslash > slash)
			slash = bslash;
		section_dir_len = slash ? (size_t) (slash - section_path + 1) : 0u;
		if (section_dir_len >= sizeof section_dir)
			section_dir_len = 0;
		memcpy(section_dir, section_path, section_dir_len);
		section_dir[section_dir_len] = 0;
		name = section_path + section_dir_len;
		if (name[0] >= '0' && name[0] <= '9' && name[1] >= '0' && name[1] <= '9')
			section_number = (unsigned) ((name[0] - '0') * 10 + (name[1] - '0'));
	}
	memset(&ctx, 0, sizeof ctx);
	memset(&g, 0, sizeof g);
	AaRecord_Clear(&record);
	sound.state = AA_MUS_STOP_PENDING;
	sound.track = AA_NO_TRACK;
	AaTouch_Reset(&touch);
	g.touch = &touch;
	g.elements = &elements;
	g.move = &move_list;
	g.sound = &sound;
	g.record = &record;
	g.screen = &record;          // one block: the lists and the screen
	AaScene_Clear(&scene);
	g.scene = &scene;
	g.slide = &slide;
	g.display = &display;
	g.objects = objects;
	g.character = &objects[AA_OBJECT_CHARACTER];
	// The harness holds whole sections; the cartridge holds a
	// two-chunk window. The VM asks the same three questions of
	// both (aa_vm.h, AaPort_Script*).
	Port_SetSection(0, resident);
	Port_SetSection(1, current);
	g.rng = AA_RNG_SEED;
	g.lives = 5;
	g.section = (uint8_t) section_number;
	g.state = 3;                            // stand-in: the talk state, where waits take input
	g.byte37 = 1;                           // stand-in: the object pass is switched on
	g.script_on = 1;
	// The trial's text screen (touch state 02, src/aa_touch_trial.c)
	// is real: the machine starts at rest and takes the scene's
	// request, as state3_sub0 would have made it, and the script's
	// own opcode 74 brings the text screen up.
	touch.state[0] = 0;
	AaTouch_Request(&touch, SCENE_REQUEST, g.lives);
	// state3_sub0's sub_02031AE8: the record seeded with what the part
	// starts with -- the trial's presents need it (2026-09-23).
	AaRecord_Start(g.record, section_number);
	WalkInvest_Begin(section_number);       // the tried set: choices, in script mode
	loaded_section = invest ? invest : section_number;
	if (invest) {
		// The investigation for real: game state 4's [0] does the
		// section's whole set-up (the rooms, the record, message 0x80,
		// the first room's tree) with the touch machine at rest.
		g.section = (uint8_t) invest;
		g.state = 4;
		g.sub_state = 0;
		g.script_on = 0;                // [0] turns it on at message 0x80
		touch.state[0] = 0;
		WalkInvest_Begin(invest);
	}
	for (op = 0; op < sizeof no_animations; op += 4) {
		no_animations[op] = 0;          // the layout, and
		no_animations[op + 1] = 0;
		no_animations[op + 2] = AA_FRAME_STOP;  // over at once, and it stays
		no_animations[op + 3] = 0;      // no cues
	}
	port_pair_animations = no_animations;
	memset(skipped, 0, sizeof skipped);
	WalkXe_Begin();
	memset(skipped_subs, 0, sizeof skipped_subs);
	memset(wanted, 0, sizeof wanted);
	memset(dropped, 0, sizeof dropped);
	Port_Reset();

	ctx.message = 0xFFFF;
	if (!invest)
		AaVm_GoTo(&ctx, &g, first_message);

	for (frame = 0; frame < MAX_FRAMES; ++frame) {
		g.frames = frame;
		pad.held = 0;
		// A every other frame; B instead while a record screen is up,
		// which is the way straight back out of the trial's record and
		// as good as A to the pop-up's forced show -- but A again on
		// the choice screen, where the choice opcode reads it. The
		// investigation mode plays its own pad (host/walk_inv.c).
		// In a cross-examination the driver in host/walk_inv.c presses
		// every statement, presents every pair the trial table names,
		// and moves on with A.
		if (WalkXe_Wants(&g)) {
			pad.pressed = (uint16_t) WalkXe_Pad(&ctx, &g);
			// The evidence examine reads the direction keys held.
			if (touch.state[touch.depth] == AA_TS_XEXAM)
				pad.held = (uint16_t) (pad.pressed & (AA_KEY_LEFT | AA_KEY_RIGHT |
				                                      AA_KEY_UP | AA_KEY_DOWN));
		}
		else if (invest)
			pad.pressed = (uint16_t) WalkInvest_Pad(&ctx, &g, frame);
		else if (!(frame & 1))
			pad.pressed = 0;
		else if (touch.depth && touch.state[touch.depth] != AA_TS_CHOICE)
			pad.pressed = AA_KEY_B;
		else
			pad.pressed = AA_KEY_A;

		AaVm_Frame(&ctx, &g, &pad);     /* sub_0202513C: the script, then its sprites */
		if (ctx.trap_op == AA_TRAP_MODE && ctx.mode == 0x62) {
			// A sub-command with no handler: as with an opcode, note it
			// and let the script go on as though it had finished at once.
			skipped_subs[ctx.mode_arg]++;
			if ((ctx.mode_hi & 0x0F) == 1)
				ctx.pc += 3;
			ctx.mode_hi = (uint8_t) (ctx.mode_hi & 0xF0);
			ctx.mode = 0x63;
			ctx.trap_op = 0;
		}
		if (ctx.trap_op == AA_TRAP_MODE) {
			why = "a state function that is not ported";
			break;
		}
		if (ctx.trap_op) {            // step over it and go on
			op = ctx.trap_op - 1u;
			skipped[op & 0x7Fu]++;
			ctx.pc += aa_op_words[op & 0x7Fu];
			ctx.trap_op = 0;
		}
		AaFrame_Window(&ctx, &g);
		AaFrame_IconWindow(&ctx, &g);
		AaFrame_Shake(&g);
		AaFrame_SlideStep(&ctx, &g);    // the tail of the frame's update
		AaAnim_Pass(&g, scene.picture); // then the objects, as the loop does
		// The stand-in animations stop; the thirteen that remove
		// themselves on the DS (the shouts: one frame of 60, then
		// 0xFD) are removed here, or a state that waits for one --
		// the text screen's mode 6 for object 2 -- waits for ever.
		for (op = 0; op < AA_OBJECTS; ++op) {
			AaObject *o = &objects[op];

			if ((o->flags & AA_OF_LIVE) && o->id != 0xFF &&
			    o->slot < AA_ANIM_SLOTS && aa_anim_slot_end[o->slot] == 2 &&
			    !(o->flags & AA_OF_PLAYING))
				AaAnim_Remove(o);
		}
		if (g.pass_trap) {
			why = "the object pass met a room object, which is not ported";
			break;
		}

		// Stand-ins for the game state and the touch screen's machine:
		scene.picture_changed = 0;      // the picture is "loaded" at once
		// A halt (opcode 15 / 45) ends a scripted block: the pointer can
		// never leave it (nothing outside the handlers steps it), and the
		// scene code decides where the script goes next, turning it back on
		// (globals + 0x24) and calling the go-to -- as the court record's
		// sub_020311C0 does. The walker stands in for that scene code by
		// taking the 0D that closes every such message: "the next message".
		// Not under game state 6: there the halt is a statement's end,
		// and the testimony's own keys move the script (src/aa_trial.c).
		// Nor under the record (7) or the pop-up (8): the script halts
		// behind them (opcode 21 then 15) and their own return does the
		// go-to; fired there, the stand-in moved the message on before
		// the present, which the table then keyed on the wrong message
		// (2026-09-23).
		if ((ctx.flags & AA_CF_HALTED) && ctx.pc[1] == 0x0D && !invest
		    && g.state != 6 && g.state != 7 && g.state != 8) {
			g.script_on = 1;
			ctx.window_shown = 1;
			ctx.halt = 0;
			AaVm_GoTo(&ctx, &g, ctx.next_message);
			++resumed;
		}
		// The game state, where the frame runs it: after the script and
		// before the fade.
		AaState_Run(&ctx, &g, &pad);
		AaTouch_Frame(&ctx, &g, &pad);            // sub_0203C250, after the game state
		if (trace) {
			// WALK_TRACE in the environment: every change of the touch
			// stack's top or the game state word, one line each.
			uint32_t word = (uint32_t) (g.state | g.sub_state << 8 | g.state_b2 << 16
			                            | g.state_b3 << 24);
			uint32_t top = (uint32_t) (touch.depth << 24 | touch.state[touch.depth] << 16
			                           | touch.mode[touch.depth] << 8 | touch.phase[touch.depth]);

			top ^= (uint32_t) (touch.ex.phase ^ touch.ex.x << 8) << 4;   /* the examine block, folded in */
			if (trace >= 2 || word != trace_word || top != trace_top) {
				if (trace >= 2)
					printf("trace: piece 16 ph%u cd%u y%d fl%02X; 17 ph%u cd%u y%d fl%02X\n",
					       touch.piece[16].phase, touch.piece[16].countdown, touch.piece[16].y,
					       touch.pieces.flags[16], touch.piece[17].phase, touch.piece[17].countdown,
					       touch.piece[17].y, touch.pieces.flags[17]);
				printf("trace: frame %u msg 0x%X: game %08lX touch d%u %02X.%u.%u b3 %u "
				       "req %02X busy %u (w%u b%u bits %u settled %d cleared %d el %u) halt %u ex %u/%u\n",
				       frame, ctx.message,
				       (unsigned long) word, touch.depth, touch.state[touch.depth],
				       touch.mode[touch.depth], touch.phase[touch.depth],
				       touch.state_b3[touch.depth], touch.request, AaTouch_Busy(&touch),
				       (unsigned) touch.busy_word, (unsigned) touch.busy_byte,
				       (unsigned) touch.scr[touch.depth].panel_bits,
				       AaPiece_Settled(&touch.pieces), AaPiece_Cleared(&touch.pieces),
				       ElementsTaken(&elements),
				       ctx.halt, touch.ex.phase, touch.ex.x);
				trace_word = word;
				trace_top = top;
			}
		}
		AaFrame_Scroll(&g);                       // sub_0201F110's tail: the pan
		// Stand-in for the states the port has none of yet. Whatever the
		// script hands the screen over to -- the court record, a testimony,
		// an investigation, the pop-up -- the walker hands it straight back,
		// in the talk state, with the script running: those states are what
		// would otherwise decide where the script goes, and a coverage walk
		// has to keep going.
		if (g.state_trap && invest) {
			// Inside the investigation a stand-in would only lose the
			// place: say where, and stop.
			printf("walk: game state %u.%u (b2 %u, b3 %u) has no code, "
			       "at frame %u in message 0x%X, room %u; touch depth %u, "
			       "screen %02X mode %u phase %u\n",
			       g.state, g.sub_state, g.state_b2, g.state_b3,
			       frame, ctx.message, g.room_index, touch.depth,
			       touch.state[touch.depth], touch.mode[touch.depth],
			       touch.phase[touch.depth]);
			why = "a game state with no code, inside the investigation";
			break;
		}
		if (g.state_trap) {
			g.state_trap = 0;
			if (wanted[g.state & 0x0Fu] == 0)
				printf("walk: game state %u.%u (b2 %u, b3 %u) has no code, "
				       "at frame %u in message 0x%X; touch depth %u, "
				       "screen %02X mode %u phase %u\n",
				       g.state, g.sub_state, g.state_b2, g.state_b3,
				       frame, ctx.message, touch.depth,
				       touch.state[touch.depth], touch.mode[touch.depth],
				       touch.phase[touch.depth]);
			wanted[g.state & 0x0Fu]++;
			g.state = 3;
			g.sub_state = 1;
			g.state_b2 = 0;
			g.state_b3 = 0;
			g.script_on = 1;
		}
		// Stand-in for the court record's screen: opcode 34 asks it to go
		// away, and it is the screen that then moves the script on, to a
		// message of its own choosing. The walker takes the next one.
		if (touch.request == 0x15 && !invest) {
			touch.request = 0;
			AaVm_GoTo(&ctx, &g, ctx.next_message);
			++resumed;
		} else if (touch.request == 8) { // a confirmed choice: the first outcome, at once
			// The choice screen (03) is on the stack, pushed by the
			// text screen's or the dialogue's mode 3, and the resolve
			// pops it as the original's step 3 does. The screen itself
			// is still a stand-in (host/walk_inv.c, and here the pad's
			// A), which is why the request is answered at once.
			touch.request = 0;
			// Every branch in turn, in both modes (host/walk_inv.c);
			// the script walk took the first for ever until 2026-09-23.
			ctx.selection = (uint8_t) WalkInvest_Choose(&ctx, &g);
			AaVm_ChoiceResolve(&ctx, &g);
			++choices;
		} else if (!invest && touch.request != 0) {
			// A request no screen answers would hold the wait for
			// ever: after 240 frames unchanged it is dropped and
			// counted, the way the investigation mode does.
			if (touch.request == last_request && ++request_age > 240u) {
				dropped[touch.request < 0x50 ? touch.request : 0]++;
				touch.request = 0;
				request_age = 0;
			}
		}
		if (touch.request != last_request)
			request_age = 0;
		last_request = touch.request;
		// The choice screen has no machine yet: while it is on top the
		// pad's A is what the choice opcode reads, and its set-up's
		// clearing of the request and the busy word is done here.
		if (!invest && touch.state[touch.depth] == AA_TS_CHOICE) {
			if (touch.request == 7)
				touch.request = 0;
			touch.busy_word = 0;
		}
		if (invest && WalkInvest_Done()) {
			why = WalkInvest_Why();
			break;
		}
		// A case's closing card is up and waiting for the title's
		// touch state (Phase E): the walk has reached the case's end.
		if (g.state == 11 && g.sub_state == 2) {
			why = "the case's closing card is up: the case's end";
			break;
		}
		// The section's ending counts the part up (opcode 16) and
		// game state 10 starts the next one: give it the next file.
		if (invest && g.section != loaded_section && g.section < 100u) {
			char path[560];
			long size;
			uint8_t *next;

			snprintf(path, sizeof path, "%s%02u.bin", section_dir, g.section);
			next = Load(path, &size);
			if (!next) {
				why = "the next part's section file is missing";
				break;
			}
			// The old file stays until the end: the context's pc still
			// points into it until the next part's start moves the
			// script (a use after free at the halt check, 2026-09-23).
			if (retired_n < sizeof retired / sizeof retired[0])
				retired[retired_n++] = current;
			current = next;
			Port_SetSection(1, current);
			loaded_section = g.section;
			parts_walked++;
			printf("walk: part %u: section file %s loaded (game state %u.%u)\n",
			       g.section, path, g.state, g.sub_state);
			WalkInvest_Begin(g.section);
		}
		AaFrame_Fade(&g);
		AaFrame_PaletteFx(&g);          // 0x02000F08, right after it
		// Where the banner first darkens the scene, and over what.
		// A bring-up ROM has to be pointed at a message to show an
		// effect, and guessing one wastes an emulator run.
		if (port_trace.dims && !dim_message) {
			dim_message = ctx.message;
			dim_picture = scene.picture;
			dim_frame = frame;
		}

		if (ctx.message >= 0x80 && ctx.message < 0x80 + 0x200) {
			unsigned bit = ctx.message - 0x80u;

			if (!(seen[bit >> 3] & (1u << (bit & 7)))) {
				seen[bit >> 3] |= (uint8_t) (1u << (bit & 7));
				messages_seen_total++;
				++messages;
				last_new = frame;
			}
		}
		// Progress is the pointer moving -- or, in the investigation,
		// the walker doing something: the script stands still for as
		// long as the player wanders the rooms.
		// A press, a present or a spot checked in a cross-examination is
		// progress too, and keeps the coverage clock: the driver goes
		// round the statements again for each, seeing no new message
		// until it has done them all.
		if (WalkXe_Actions() != last_xe_actions) {
			last_xe_actions = WalkXe_Actions();
			last_new = frame;
		}
		if (ctx.pc != last_pc || (invest && WalkInvest_Actions() != last_actions)) {
			last_pc = ctx.pc;
			last_actions = WalkInvest_Actions();
			last_progress = frame;
		} else if (frame - last_progress > QUIET_FRAMES) {
			why = (ctx.flags & AA_CF_HALTED) ? "the script halted (opcode 15 / 45): "
			                                   "something not ported moves it on"
			                                 : "no progress";
			break;
		}
		if (frame - last_new > STALE_FRAMES) {
			why = "no message not seen before: as far as a walk reaches";
			break;
		}
	}

	if (invest)
		WalkInvest_Report();
	WalkXe_Report();
	printf("walk: %u frames, %u messages of %u visited, %u choices taken, "
	       "%u halts resumed, %u glyphs typed, %u effects\n",
	       frame, messages, ctx.message_count, choices, resumed,
	       port_trace.glyphs, port_trace.effects);
	// What a scene asks the screen for, which is what the Loopy backend
	// has to answer one call at a time (platform/lp_port.c's tally is
	// the same question asked on the hardware).
	printf("walk: screen: %u backgrounds, %u fades, %u dims (deepest %u, "
	       "what %u), %u banners, %u gavels, %u transfers, %u presets\n",
	       port_trace.backgrounds, port_trace.fades, port_trace.dims,
	       port_trace.dim_level_max, port_trace.dim_what_seen,
	       port_trace.banner_arts, port_trace.gavel_loads,
	       port_trace.transfers, port_trace.display_presets);
	if (port_trace.overlays)
		printf("walk: %u overlays, the last of them %u\n",
		       port_trace.overlays, port_trace.overlay);
	if (port_trace.dims)
		printf("walk: the first dim was in message 0x%X, over picture "
		       "0x%X, at frame %u\n", dim_message, dim_picture,
		       dim_frame);
	{
		unsigned total = 0;

		printf("walk: opcodes with no handler, skipped:");
		for (op = 0; op < 0x80; ++op)
			if (skipped[op]) {
				printf(" %02X:%u", op, skipped[op]);
				total += skipped[op];
			}
		printf(total ? "\n" : " none\n");
		printf("walk: game states with no code, stood in for:");
		total = 0;
		for (op = 0; op < 0x10; ++op)
			if (wanted[op]) {
				printf(" %u:%u", op, wanted[op]);
				total += wanted[op];
			}
		printf(total ? "\n" : " none\n");
		printf("walk: requests dropped unanswered:");
		total = 0;
		for (op = 0; op < 0x50; ++op)
			if (dropped[op]) {
				printf(" %02X:%u", op, dropped[op]);
				total += dropped[op];
			}
		printf(total ? "\n" : " none\n");
		printf("walk: sub-commands of 69 with no handler, skipped:");
		total = 0;
		for (op = 0; op < 0x100; ++op)
			if (skipped_subs[op]) {
				printf(" %02X:%u", op, skipped_subs[op]);
				total += skipped_subs[op];
			}
		printf(total ? "\n" : " none\n");
	}
	printf("walk: stopped in message 0x%X at token +%ld: %s",
	       ctx.message, (long) (ctx.pc - ctx.msg), why);
	if (ctx.trap_op == AA_TRAP_MODE)
		printf(" (state function %u, mode %02X, sub-command %02X)",
		       ctx.mode_index, ctx.mode, ctx.mode_arg);
	else if (ctx.trap_op)
		printf(" (opcode %02X)", ctx.trap_op - 1);
	printf("\n");
	printf("walk: token %02X, flags %08lX, halt %u, run state %u, mode %02X; "
	       "game state %u.%u, fade %u, script %s, request %u, busy %d; "
	       "touch depth %u, screen %02X mode %u phase %u; examine block %u/%u\n",
	       ctx.token, (unsigned long) ctx.flags, ctx.halt, ctx.run_state, ctx.mode,
	       g.state, g.sub_state, g.fade_kind, g.script_on ? "on" : "off",
	       touch.request, AaTouch_Busy(&touch), touch.depth,
	       touch.state[touch.depth], touch.mode[touch.depth],
	       touch.phase[touch.depth], touch.ex.phase, touch.ex.x);
	{
		unsigned i, any = 0;

		for (i = 0; i < AA_PIECES; ++i) {
			unsigned f = touch.pieces.flags[i];

			if ((f & AA_PIECE_WANTED) && !(f & AA_PIECE_ARRIVED)) {
				if (!any++)
					printf("walk: pieces wanted and not arrived:");
				printf(" %u(%02X ph%u cd%u at %d,%d d%d)", i, f, touch.piece[i].phase, touch.piece[i].countdown, touch.piece[i].x, touch.piece[i].y, touch.piece[i].dx);
			}
		}
		if (any)
			printf("\n");
	}
	free(resident);
	free(current);
	while (retired_n)
		free(retired[--retired_n]);
	return 0;
}
