// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Selftest of the interpreter's loop (src/aa_vm.c). The token streams are
// made up, not the game's.

#include <string.h>

#include "aa_vm.h"
#include "aa_sound.h"
#include "aa_anim.h"
#include "aa_state.h"
#include "aa_gen/aa_present_gen.h"
#include "aa_gen/aa_xexam_gen.h"
#include "aa_section.h"
#include "aa_touch.h"
#include "aa_spot.h"
#include "aa_element.h"
#include "aa_pointer.h"
#include "aa_slots.h"
#include "aa_move.h"
#include "aa_talk.h"
#include "aa_list.h"
#include "aa_text_gen.h"
#include "aa_anim_gen.h"
#include "aa_picture_gen.h"
#include "aa_slide_gen.h"
#include "aa_sprite_gen.h"
#include "aa_room_gen.h"

#include "check.h"
#include "aa_title.h"
#include "aa_settings.h"
#include "aa_save.h"
#include "port.h"

#define G(n) ((uint16_t) (0x80 + (n)))

static const AaPad idle = { 0, 0 };
#define idle_pad idle

static AaTouch touch;
static AaElements elements;
static AaMove move_list;
static AaSound sound;
static AaRecord record;
static AaScene scene;
static AaSlide slide;
static AaDisplay display;
static AaObject objects[AA_OBJECTS];
#define the_character objects[AA_OBJECT_CHARACTER]

static void Start(AaCtx *ctx, AaGlobals *g, const uint16_t *tokens)
{
	memset(ctx, 0, sizeof *ctx);
	memset(g, 0, sizeof *g);
	AaTouch_Reset(&touch);
	memset(&elements, 0, sizeof elements);
	memset(&move_list, 0, sizeof move_list);
	g->touch = &touch;
	g->elements = &elements;
	g->move = &move_list;
	memset(&sound, 0, sizeof sound);
	sound.state = AA_MUS_STOP_PENDING;      // nothing playing
	sound.track = AA_NO_TRACK;
	g->sound = &sound;
	AaRecord_Clear(&record);
	g->record = &record;
	g->screen = &record;         // one block: the lists and the screen
	memset(&scene, 0, sizeof scene);
	AaScene_Clear(&scene);
	g->scene = &scene;
	memset(&slide, 0, sizeof slide);
	g->slide = &slide;
	memset(&display, 0, sizeof display);
	g->display = &display;
	memset(objects, 0, sizeof objects);
	the_character.slot = 0xFFFF;
	g->objects = objects;
	g->character = &the_character;
	port_pair_animations = 0;               // no animation data: only the slot asked for is looked at
	ctx->pc = ctx->msg = tokens;
	ctx->message = 0x81;
	ctx->margin = 9;
	ctx->speed = 3;
	ctx->blip_hold = 2;
	g->section = 1;
	Port_Reset();
}

// Frames until the script pointer reaches `stop` (or a trap, or 1000).
static unsigned RunTo(AaCtx *ctx, AaGlobals *g, const AaPad *pad, const uint16_t *stop)
{
	unsigned frames = 0;

	while (ctx->pc != stop && !ctx->trap_op && frames < 1000) {
		AaVm_Run(ctx, g, pad);
		++frames;
	}
	return frames;
}

static void test_flags(void)
{
	AaGlobals g;
	unsigned group;

	memset(&g, 0, sizeof g);
	for (group = 0; group < AA_FLAG_GROUPS; ++group) {
		unsigned top = (group == 0) ? 255 : (group == 1) ? 31 : (group == 2) ? 383 : 159;

		CHECK(!AaGlobals_Flag(&g, group, top));
		AaGlobals_FlagSet(&g, group, top, 1);
		AaGlobals_FlagSet(&g, group, 0, 1);
		CHECK(AaGlobals_Flag(&g, group, top) && AaGlobals_Flag(&g, group, 0));
		CHECK(!AaGlobals_Flag(&g, group, 1));
		AaGlobals_FlagSet(&g, group, top, 0);
		CHECK(!AaGlobals_Flag(&g, group, top) && AaGlobals_Flag(&g, group, 0));
	}
	// Group 1 is the word handlers also set bits in directly.
	CHECK(g.flags1 == 1);
}

static void test_list(void)
{
	// The court record's list (src/aa_list.c): the cursor's grid, the
	// page, and what happens off an end.
	AaCtx ctx;
	AaGlobals g;
	AaListCursor c;

	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	memset(&c, 0, sizeof c);
	record.evidence_count = 20;
	record.profile_count = 3;

	// **column + row * 8**, and the tab picks which pair.
	c.row = 1;
	c.col = 3;
	c.profile_row = 0;
	c.profile_col = 2;
	CHECK(AaList_Selected(&c) == 11);
	c.profiles = 1;
	CHECK(AaList_Selected(&c) == 2);
	c.profiles = 0;

	// The page holds min(count - row * 8, 8): row 0 and 1 are full, row
	// 2 has the remaining four.
	c.row = 0;
	CHECK(AaList_OnPage(&record, &c) == 8);
	c.row = 2;
	CHECK(AaList_OnPage(&record, &c) == 4);
	c.row = 9;                              // past the count
	CHECK(AaList_OnPage(&record, &c) == 0);

	// A one-page list: off either end runs to that page's own ends
	// rather than turning. Three profiles, so columns 0..2.
	c.profiles = 1;
	c.profile_row = 0;
	c.profile_last_row = 0;
	c.profile_col = 1;
	CHECK(AaList_Step(&record, &c, 1) == 2);
	c.profile_col = 2;
	CHECK(AaList_Step(&record, &c, 1) == 0);        // to the first
	c.profile_col = 0;
	CHECK(AaList_Step(&record, &c, -1) == 2);       // to the last
	c.profiles = 0;

	// **A list with pages turns instead.** 20 items is rows 0, 1, 2.
	c.last_row = 2;
	c.row = 1;
	c.col = 7;
	CHECK(AaList_Step(&record, &c, 1) == AA_LIST_PAGE_ON);
	c.col = 0;
	CHECK(AaList_Step(&record, &c, -1) == AA_LIST_PAGE_BACK);
	// ...and the two wraps, at the ends of the whole list.
	c.row = 0;
	CHECK(AaList_Step(&record, &c, -1) == AA_LIST_WRAP_END);
	c.row = 2;
	c.col = 3;                              // the last of the four
	CHECK(AaList_Step(&record, &c, 1) == AA_LIST_WRAP_START);
	// An ordinary step in the middle is just the column.
	c.row = 1;
	c.col = 4;
	CHECK(AaList_Step(&record, &c, 1) == 5);
	CHECK(AaList_Step(&record, &c, -1) == 3);

	// sub_02083CB4: after a turn the cursor goes one further in the
	// turn's direction and wraps round the **whole list**, not the page.
	c.row = 0;
	c.col = 0;
	CHECK(AaList_AfterTurn(&record, &c, 1) == 19);  // 0 -> the last
	c.col = 5;
	CHECK(AaList_AfterTurn(&record, &c, 1) == 4);
	c.row = 2;
	c.col = 3;                              // item 19, the last
	CHECK(AaList_AfterTurn(&record, &c, -1) == 0);
	c.col = 2;                              // item 18
	CHECK(AaList_AfterTurn(&record, &c, -1) == 19);

	// An empty list answers 0 rather than wrapping off the bottom.
	record.evidence_count = 0;
	c.row = 0;
	c.col = 0;
	CHECK(AaList_AfterTurn(&record, &c, 1) == 0);
	CHECK(AaList_OnPage(&record, &c) == 0);

	// **The grid is eight per page, four across by two down**, from the
	// screen's own rectangle table at 0x020B12E4 and checked against
	// the live element pool (notes\docs\input.md). The numbers have to
	// hang together, and a row that does not fit the screen is the
	// mistake this catches.
	CHECK(AA_LIST_ACROSS == AA_LIST_ROW * 2);
	CHECK(AA_LIST_ROW == 4);
	// The row's own geometry: four 44-wide slots at 34, 82, 130, 178 --
	// 48 apart -- ends at 222 and fits the touch screen's 256.
	CHECK(34 + 3 * 48 + AA_LIST_SLOT_W == 222);
	CHECK(34 + 3 * 48 + AA_LIST_SLOT_W <= 256);
	// And a fifth would not, which is why the row is four and not eight.
	CHECK(34 + 4 * 48 + AA_LIST_SLOT_W > 256);
	// Two rows, 48 apart like the columns, inside the 192.
	CHECK(62 + 48 + AA_LIST_SLOT_H <= 192);

	// **0x02094FF4: the consumer, which shows the four codes are a
	// bitfield.** Each of the four bits moves the row its own way, and
	// the low bits of AA_LIST_PAGE_BACK and AA_LIST_WRAP_END are the
	// column to land on rather than part of the code.
	record.evidence_count = 20;
	c.last_row = 2;
	c.row = 1;
	CHECK(AaList_TurnRow(&c, AA_LIST_PAGE_BACK) == 0);
	CHECK(AaList_TurnRow(&c, AA_LIST_PAGE_ON) == 2);
	CHECK(AaList_TurnRow(&c, AA_LIST_WRAP_START) == 0);
	CHECK(AaList_TurnRow(&c, AA_LIST_WRAP_END) == 2);      // last_row
	// The low bits really are a column and not part of the test: 0x17
	// and 0x87 differ from 0x10 and 0x80 by them alone.
	CHECK((AA_LIST_PAGE_BACK & AA_LIST_TURN_COL) == 7);
	CHECK((AA_LIST_WRAP_END & AA_LIST_TURN_COL) == 7);
	CHECK(AaList_TurnRow(&c, AA_LIST_TURN_BACK) == 0);
	CHECK(AaList_TurnRow(&c, AA_LIST_TURN_END) == 2);
	// A plain column leaves the row alone.
	CHECK(AaList_TurnRow(&c, 5) == 1);
	// **The order of the tests is the original's**, and a code with two
	// bits proves it: back wins over on, and on over start.
	CHECK(AaList_TurnRow(&c, AA_LIST_TURN_BACK | AA_LIST_TURN_ON) == 0);
	CHECK(AaList_TurnRow(&c, AA_LIST_TURN_ON | AA_LIST_TURN_START) == 2);
	// And the tab picks which cursor it reads, the profile half being
	// the same decode through +3 and +4.
	c.profiles = 1;
	c.profile_row = 0;
	c.profile_last_row = 5;
	CHECK(AaList_TurnRow(&c, AA_LIST_PAGE_ON) == 1);
	CHECK(AaList_TurnRow(&c, AA_LIST_WRAP_END) == 5);
	c.profiles = 0;
}

static void test_talk(void)
{
	// The Talk screen's record search (src/aa_talk.c), which is the
	// first thing sub_0205548C does.
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	memset(scene.talk, 0, sizeof scene.talk);
	g.room_index = 6;

	// Three records: the wrong room, the right room with the wrong key,
	// and the right one. The search is linear from the front.
	scene.talk[0][AA_TALK_ROOM] = 2;
	scene.talk[0][AA_TALK_KEY] = 1;
	scene.talk[0][AA_TALK_FLAG] = AA_TALK_LIVE;
	scene.talk[1][AA_TALK_ROOM] = 6;
	scene.talk[1][AA_TALK_KEY] = 9;
	scene.talk[1][AA_TALK_FLAG] = AA_TALK_LIVE;
	scene.talk[2][AA_TALK_ROOM] = 6;
	scene.talk[2][AA_TALK_KEY] = 1;
	scene.talk[2][AA_TALK_FLAG] = AA_TALK_LIVE;
	scene.talk[2][AA_TALK_FIRST + 0] = 0x11;
	scene.talk[3][AA_TALK_ROOM] = AA_TALK_NONE;
	CHECK(AaTalk_Find(&g, 1) == 2);
	CHECK(scene.talk[2][AA_TALK_FIRST] == 0x11);

	// **The flag matters**: opcode 37 is what sets it, and a record
	// that is not live is skipped even when room and key match.
	scene.talk[2][AA_TALK_FLAG] = 0;
	CHECK(AaTalk_Find(&g, 1) == -1);
	scene.talk[2][AA_TALK_FLAG] = AA_TALK_LIVE;

	// **The first match wins**, so the order in the table is meaningful.
	scene.talk[1][AA_TALK_KEY] = 1;
	CHECK(AaTalk_Find(&g, 1) == 1);
	scene.talk[1][AA_TALK_KEY] = 9;

	// The terminator stops the search before a later match.
	scene.talk[1][AA_TALK_ROOM] = AA_TALK_NONE;
	CHECK(AaTalk_Find(&g, 1) == -1);
	scene.talk[1][AA_TALK_ROOM] = 6;

	// No match at all, and the wrong room.
	CHECK(AaTalk_Find(&g, 5) == -1);
	g.room_index = 7;
	CHECK(AaTalk_Find(&g, 1) == -1);

	// A table with no terminator at all answers -1 rather than walking
	// off the array. The ROM has no such table -- aa_room_gen.py checks
	// that the in-scope sections terminate inside AA_TALK_RECORDS --
	// but the port does not lean on it.
	{
		unsigned i;

		for (i = 0; i < AA_TALK_RECORDS; ++i) {
			scene.talk[i][AA_TALK_ROOM] = 3;
			scene.talk[i][AA_TALK_KEY] = 0;
			scene.talk[i][AA_TALK_FLAG] = 0;
		}
		g.room_index = 9;
		CHECK(AaTalk_Find(&g, 0) == -1);
	}

	// **The count, and the cursor's half** (D16). 0x0205558C walks the
	// record's +4..+7, skips 0xFF, and counts the rest -- which is what
	// the layout table is indexed by.
	{
		AaPointerTarget t[AA_TALK_TOPICS];
		uint8_t *p = scene.talk[2];
		unsigned n;

		p[AA_TALK_FIRST + 0] = 10;
		p[AA_TALK_FIRST + 1] = AA_TALK_NONE;
		p[AA_TALK_FIRST + 2] = 12;
		p[AA_TALK_FIRST + 3] = 13;
		CHECK(AaTalk_Count(&g, 2) == 3);

		n = AaTalk_Targets(&g, 2, t, AA_TALK_TOPICS);
		CHECK(n == 3);
		// Three live, so the three-deep layout -- and at **Talk's**
		// x, which is the only thing separating it from Move.
		CHECK(t[0].y == 0x28 && t[1].y == 0x50 && t[2].y == 0x78);
		CHECK(t[0].x == AA_SLOT_TALK_X + AA_SLOT_X_BIAS);
		CHECK(t[0].w == AA_SLOT_W && t[0].h == AA_SLOT_H);
		// **A dead topic takes no row and the ones after it move
		// up**: the ids are the record's own slots, so slot 1 is
		// missing and 2 and 3 follow it.
		CHECK(t[0].id == 0 && t[1].id == 2 && t[2].id == 3);

		// All four live is the four-deep layout.
		p[AA_TALK_FIRST + 1] = 11;
		CHECK(AaTalk_Count(&g, 2) == 4);
		CHECK(AaTalk_Targets(&g, 2, t, AA_TALK_TOPICS) == 4);
		CHECK(t[0].y == 0x20 && t[3].y == 0x80);
		CHECK(t[1].id == 1);

		// None live answers nothing rather than a zero-count layout.
		for (unsigned i = 0; i < AA_TALK_TOPICS; ++i)
			p[AA_TALK_FIRST + i] = AA_TALK_NONE;
		CHECK(AaTalk_Count(&g, 2) == 0);
		CHECK(AaTalk_Targets(&g, 2, t, AA_TALK_TOPICS) == 0);

		// And a record past the table is refused rather than read.
		CHECK(AaTalk_Count(&g, AA_TALK_RECORDS) == 0);
	}
}

static void test_move(void)
{
	// The Move screen's core (src/aa_move.c): which places a room
	// offers, and what taking one does.
	AaCtx ctx;
	AaGlobals g;
	AaMove m;

	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");

	// A room with two exits and two empty slots. Section 1's room 3 is
	// exactly that in the ROM -- exits 0 and 2 -- but the test builds
	// its own so it does not move when the map is regenerated.
	memset(g.room, 0xFF, sizeof g.room);
	g.room_index = 3;
	g.room[3][4] = 0;
	g.room[3][5] = 2;
	AaMove_List(&g, &m);
	CHECK(m.count == 2 && m.cursor == 0);
	CHECK(m.place[0] == 0 && m.place[1] == 2);
	CHECK(m.place[2] == AA_MOVE_NONE && m.place[3] == AA_MOVE_NONE);

	// A gap in the exits: the count is a count, not the last index plus
	// one. The ROM has no such room -- aa_room_gen.py refuses one -- but
	// the port does not lean on that, and this is what says so.
	memset(g.room, 0xFF, sizeof g.room);
	g.room[3][5] = 5;
	AaMove_List(&g, &m);
	CHECK(m.count == 1);
	CHECK(m.place[0] == AA_MOVE_NONE && m.place[1] == 5);

	// A stale list refuses even when the room has grown an exit there:
	// the list is what the player is looking at.
	m.cursor = 0;
	g.room[3][4] = 7;
	CHECK(AaMove_Choose(&g, &m) == 0);

	memset(g.room, 0xFF, sizeof g.room);
	// **The fold.** A room at or above 21 loses one, because room 21 is
	// an unused slot in every table the ROM carries (aa_room_gen.py
	// refuses one where it is not).
	g.room[3][4] = 20;
	g.room[3][5] = 22;
	AaMove_List(&g, &m);
	CHECK(m.place[0] == 20 && m.place[1] == 21);

	// The list walks a "just chosen" place back down to "seen", and
	// leaves the other two values alone.
	g.room[3][4] = 5;
	g.room[3][5] = 7;
	g.place[5] = 2;
	g.place[7] = 0;
	AaMove_List(&g, &m);
	CHECK(g.place[5] == 1);
	CHECK(g.place[7] == 0);
	AaMove_MarkFixed(&g, &m);
	CHECK(g.place[7] == 0);         // only rooms 0, 1 and 6

	// sub_020569FC marks an exit to room 0, 1 or 6 seen as the screen
	// opens: the office never shows static once offered.
	memset(g.room, 0xFF, sizeof g.room);
	g.room[3][4] = 0;
	g.room[3][5] = 1;
	g.room[3][6] = 6;
	g.room[3][7] = 2;
	g.place[0] = g.place[1] = g.place[6] = g.place[2] = 0;
	AaMove_List(&g, &m);
	CHECK(g.place[0] == 0);         // the list alone leaves them
	AaMove_MarkFixed(&g, &m);
	CHECK(g.place[0] == 1 && g.place[1] == 1 && g.place[6] == 1);
	CHECK(g.place[2] == 0);

	// The pictures by story progress.
	g.section = 1;
	AaGlobals_FlagSet(&g, 0, 0x2F, 0);
	CHECK(AaMove_Picture(&g, 0) == 0);
	AaGlobals_FlagSet(&g, 0, 0x2F, 1);
	CHECK(AaMove_Picture(&g, 0) == 6);
	AaGlobals_FlagSet(&g, 0, 0x2F, 0);
	g.section = 2;
	CHECK(AaMove_Picture(&g, 0) == 6);
	CHECK(AaMove_Picture(&g, 3) == 3);
	g.section = 3;
	CHECK(AaMove_Picture(&g, 3) == 0x1B);
	CHECK(AaMove_Picture(&g, 0x11) == 0x11);
	g.section = 0xB;
	CHECK(AaMove_Picture(&g, 0x11) == 0x1C);
	CHECK(AaMove_Picture(&g, 0x15) == 0x15);    // room 0x16
	CHECK(AaMove_Picture(&g, 5) == 5);
	g.section = 1;
	memset(g.room, 0xFF, sizeof g.room);
	g.room[3][4] = 5;
	g.room[3][5] = 6;
	AaMove_List(&g, &m);

	// Choosing: the room, the music, the state, and the mark.
	g.place[6] = 0;
	m.cursor = 1;
	g.sound->state = AA_MUS_PLAYING;
	g.state = 4;
	g.sub_state = 1;
	g.state_b2 = 7;
	CHECK(AaMove_Choose(&g, &m) == 1);
	CHECK(g.room_index == 6);
	CHECK(g.state == 4 && g.sub_state == 5);        // **0x504**
	CHECK(g.state_b2 == 0 && g.state_b3 == 0);
	CHECK(g.place[6] == 2);                         // 0 -> 2
	CHECK(g.sound->status == 4 && g.sound->status_fade == 0x14);

	// A place already seen is not marked new again. The room has to go
	// back first: moving made the list stale, and AaMove_Choose reads
	// the room it is in now -- which is itself worth a check.
	CHECK(AaMove_Choose(&g, &m) == 0);              // stale: room 6 has no exits
	g.room_index = 3;
	g.place[6] = 1;
	CHECK(AaMove_Choose(&g, &m) == 1);
	CHECK(g.place[6] == 1);

	// And the cursor on an empty slot, or past the end, does nothing.
	g.room_index = 3;
	AaMove_List(&g, &m);
	g.state = 7;
	m.cursor = 2;
	CHECK(AaMove_Choose(&g, &m) == 0);
	m.cursor = AA_MOVE_SLOTS;
	CHECK(AaMove_Choose(&g, &m) == 0);
	CHECK(g.state == 7);                            // nothing moved

	// **The cursor's half** (D16): the list's own rectangles, from the
	// table Move shares with Talk, and mapping what the pointer landed
	// on back to a slot.
	{
		AaPointerTarget t[AA_MOVE_SLOTS];
		unsigned n;

		g.room_index = 3;
		AaMove_List(&g, &m);
		CHECK(m.count == 2);
		n = AaMove_Targets(&m, t, AA_MOVE_SLOTS);
		CHECK(n == 2);
		// Two entries, so the two-deep layout: y 0x34 and 0x6C, at
		// **Move's** x and 144 x 32 each.
		CHECK(t[0].y == 0x34 && t[1].y == 0x6C);
		CHECK(t[0].x == AA_SLOT_MOVE_X + AA_SLOT_X_BIAS);
		CHECK(t[0].w == AA_SLOT_W && t[0].h == AA_SLOT_H);
		// Each carries its slot, so a landing maps straight back.
		CHECK(t[0].id == 0 && t[1].id == 1);

		m.cursor = 0;
		AaMove_Point(&m, t, n, 1);
		CHECK(m.cursor == 1);
		// **On nothing leaves the list alone**, which is the frame a
		// free cursor spends between targets.
		AaMove_Point(&m, t, n, -1);
		CHECK(m.cursor == 1);
		AaMove_Point(&m, t, n, (int) n);        // past the end
		CHECK(m.cursor == 1);

		// A one-entry list is centred, which is the layout table's
		// whole point.
		g.room[3][5] = 0xFF;
		AaMove_List(&g, &m);
		CHECK(m.count == 1);
		CHECK(AaMove_Targets(&m, t, AA_MOVE_SLOTS) == 1);
		CHECK(t[0].y == 0x50);
		// And the cap is honoured rather than overrun.
		CHECK(AaMove_Targets(&m, t, 0) == 0);
	}

	// **The whole chain, end to end** -- which is what D16 is for, and
	// the first time any screen in this port is driven from the pad
	// through to its outcome:
	//
	//     AaMove_List -> AaMove_Targets -> AaPointer_Step
	//                 -> AaMove_Point   -> AaMove_Choose
	//
	// Nothing here is new code; it is the check that the pieces meet.
	{
		AaPointerTarget t[AA_MOVE_SLOTS];
		AaPointerState ptr;
		AaElements el;
		unsigned n;

		memset(&el, 0, sizeof el);
		g.room_index = 3;
		g.room[3][4] = 5;
		g.room[3][5] = 6;
		g.place[5] = 0;
		g.place[6] = 0;
		AaMove_List(&g, &m);
		CHECK(m.count == 2);

		AaPointer_Reset(&ptr, AA_POINTER_SNAP);
		n = AaMove_Targets(&m, t, AA_MOVE_SLOTS);

		// The cursor starts on the first entry, and the pointer the
		// elements would see is on that row's middle.
		AaPointer_Step(&ptr, t, n, 0, 0, AA_KEY_A, 0, 0, &el.pointer);
		AaMove_Point(&m, t, n, AaPointer_On(&ptr));
		CHECK(m.cursor == 0);
		CHECK(el.pointer.y == 0x34 + AA_SLOT_H / 2);

		// Down moves to the second place -- 0x34 to 0x6C -- and the
		// cursor follows it.
		AaPointer_Step(&ptr, t, n, 0, AA_KEY_DOWN, AA_KEY_A, 0, 0,
		               &el.pointer);
		AaMove_Point(&m, t, n, AaPointer_On(&ptr));
		CHECK(m.cursor == 1);
		CHECK(el.pointer.y == 0x6C + AA_SLOT_H / 2);

		// Down again has nowhere to go and stays, rather than
		// wrapping: two entries, and the DS's lists do not wrap.
		AaPointer_Step(&ptr, t, n, 0, AA_KEY_DOWN, AA_KEY_A, 0, 0,
		               &el.pointer);
		AaMove_Point(&m, t, n, AaPointer_On(&ptr));
		CHECK(m.cursor == 1);

		// A presses, and the press phase is what the two tap-or-press
		// tests read.
		AaPointer_Step(&ptr, t, n, AA_KEY_A, AA_KEY_A, AA_KEY_A, 0, 0,
		               &el.pointer);
		CHECK(el.pointer.phase == AA_POINTER_PRESS);

		// And choosing does what state 4's sub-state 5 expects.
		g.sound->state = AA_MUS_PLAYING;
		g.state = 7;
		CHECK(AaMove_Choose(&g, &m) == 1);
		CHECK(g.room_index == 6);
		CHECK(g.state == 4 && g.sub_state == 5);

		// **A gapped room, which is what tells a row from a slot.**
		// The chain above cannot: with no gap the cursor's row and
		// the list's slot are the same number, so mapping one to the
		// other wrongly still passes. A room whose first exit is
		// empty separates them -- rows 0 and 1 are slots 1 and 2 --
		// and AaMove_Choose reads the *slot*.
		g.room_index = 3;
		g.room[3][4] = AA_MOVE_NONE;
		g.room[3][5] = 6;
		g.room[3][6] = 5;
		AaMove_List(&g, &m);
		CHECK(m.count == 2);
		CHECK(m.place[0] == AA_MOVE_NONE);
		n = AaMove_Targets(&m, t, AA_MOVE_SLOTS);
		CHECK(n == 2);
		CHECK(t[0].id == 1 && t[1].id == 2);    // **not 0 and 1**

		AaPointer_Reset(&ptr, AA_POINTER_SNAP);
		AaPointer_Step(&ptr, t, n, 0, 0, AA_KEY_A, 0, 0, &el.pointer);
		AaMove_Point(&m, t, n, AaPointer_On(&ptr));
		CHECK(m.cursor == 1);                   // the slot, not row 0
		AaPointer_Step(&ptr, t, n, 0, AA_KEY_DOWN, AA_KEY_A, 0, 0,
		               &el.pointer);
		AaMove_Point(&m, t, n, AaPointer_On(&ptr));
		CHECK(m.cursor == 2);                   // the slot, not row 1
	}
}

static void test_elements(void)
{
	// The interface element engine (src/aa_element.c): the pool behind
	// the record, Move, Talk and choice screens.
	static AaElements e;
	unsigned n;

	memset(&e, 0, sizeof e);

	// **The pieces**: the 69-bit wish list that is the whole drawing
	// model. A layout is remember / want-nothing / want-these.
	{
		static AaPieces pieces;

		memset(&pieces, 0, sizeof pieces);
		AaPiece_Want(&pieces, 5);
		AaPiece_Want(&pieces, 2);
		CHECK(pieces.flags[5] & AA_PIECE_WANTED);
		CHECK(!(pieces.flags[5] & AA_PIECE_BEFORE));

		// Remember copies bit 0 into bit 1 -- **both ways**: a piece
		// that is no longer wanted loses BEFORE too, which is how the
		// engine sees a newly unwanted one.
		AaPiece_Remember(&pieces);
		CHECK(pieces.flags[5] & AA_PIECE_BEFORE);
		AaPiece_WantNone(&pieces);
		CHECK(!(pieces.flags[5] & AA_PIECE_WANTED));
		CHECK(pieces.flags[5] & AA_PIECE_BEFORE);       // still last frame
		AaPiece_Remember(&pieces);
		CHECK(!(pieces.flags[5] & AA_PIECE_BEFORE));

		// Settled: wanted and not arrived is what holds it back.
		memset(&pieces, 0, sizeof pieces);
		CHECK(AaPiece_Settled(&pieces) == 1);
		AaPiece_Want(&pieces, 68);
		CHECK(AaPiece_Settled(&pieces) == 0);
		pieces.flags[68] |= AA_PIECE_ARRIVED;
		CHECK(AaPiece_Settled(&pieces) == 1);
		// Arrived but not wanted does not hold it back either.
		pieces.flags[7] = AA_PIECE_ARRIVED;
		CHECK(AaPiece_Settled(&pieces) == 1);

		// **The other settle test**, sub_02037B00: a piece that was
		// wanted, is not now, and has not gone holds it back. That is
		// what stops anything arriving while anything is still
		// leaving.
		memset(&pieces, 0, sizeof pieces);
		CHECK(AaPiece_Cleared(&pieces) == 1);
		pieces.flags[3] = AA_PIECE_WANTED;
		AaPiece_Remember(&pieces);              // BEFORE now set
		CHECK(AaPiece_Cleared(&pieces) == 1);   // still wanted: fine
		AaPiece_WantNone(&pieces);
		CHECK(AaPiece_Cleared(&pieces) == 0);   // leaving, not gone
		pieces.flags[3] |= AA_PIECE_GONE;
		CHECK(AaPiece_Cleared(&pieces) == 1);
		// And the two tests are independent: one direction settling
		// says nothing about the other.
		memset(&pieces, 0, sizeof pieces);
		pieces.flags[9] = AA_PIECE_BEFORE;      // leaving, not gone
		pieces.flags[10] = AA_PIECE_WANTED;     // coming, not arrived
		CHECK(AaPiece_Cleared(&pieces) == 0);
		CHECK(AaPiece_Settled(&pieces) == 0);
		pieces.flags[9] |= AA_PIECE_GONE;
		CHECK(AaPiece_Cleared(&pieces) == 1);
		CHECK(AaPiece_Settled(&pieces) == 0);
		pieces.flags[10] |= AA_PIECE_ARRIVED;
		CHECK(AaPiece_Settled(&pieces) == 1);

		memset(&pieces, 0, sizeof pieces);
		AaPiece_Want(&pieces, 68);
		pieces.flags[68] |= AA_PIECE_ARRIVED;
		pieces.flags[7] = AA_PIECE_ARRIVED;
		// Clearing bits, which layouts 6, 7, 23 and 24 do.
		AaPiece_Bits(&pieces, 68, AA_PIECE_ARRIVED, 1);
		CHECK(!(pieces.flags[68] & AA_PIECE_ARRIVED));
		CHECK(AaPiece_Settled(&pieces) == 0);

		// And the guard the original has not got: out of range
		// scribbles on nothing at all.
		{
			unsigned i;

			memset(&pieces, 0, sizeof pieces);
			AaPiece_Want(&pieces, AA_PIECES);
			AaPiece_Bits(&pieces, AA_PIECES + 40, 0xFF, 0);
			for (i = 0; i < AA_PIECES; ++i)
				CHECK(pieces.flags[i] == 0);
		}
	}

	// Taking and freeing, and the two refusals sub_02036A64 makes.
	CHECK(AaElement_Take(&e, 3, 1, 2, 3, 4, 0x12345678u, 5) == 1);
	CHECK(e.slot[3].flags & AA_ELEMENT_TAKEN);
	CHECK(e.slot[3].x == 1 && e.slot[3].h == 4);
	CHECK(e.slot[3].tag == 0x12345678u && e.slot[3].kind == 5);
	CHECK(AaElement_Take(&e, 3, 9, 9, 9, 9, 0, 9) == 0);    // already taken
	CHECK(e.slot[3].x == 1);                                // and untouched
	CHECK(AaElement_Take(&e, AA_ELEMENTS, 0, 0, 0, 0, 0, 0) == 0);
	CHECK(AaElement_Free(&e, 3) == 1);
	CHECK(AaElement_Free(&e, 3) == 0);              // sub_0203699C's answer
	CHECK(AaElement_Free(&e, AA_ELEMENTS) == 0);

	// The first free one, and what happens when there is none.
	memset(&e, 0, sizeof e);
	CHECK(AaElement_TakeFirst(&e, 0, 0, 0, 0, 0, 0) == 0);
	CHECK(AaElement_TakeFirst(&e, 0, 0, 0, 0, 0, 0) == 1);
	CHECK(AaElement_Free(&e, 0) == 1);
	CHECK(AaElement_TakeFirst(&e, 0, 0, 0, 0, 0, 0) == 0);  // 0 again
	for (n = 0; n < AA_ELEMENTS; ++n)
		e.slot[n].flags = AA_ELEMENT_TAKEN;
	CHECK(AaElement_TakeFirst(&e, 0, 0, 0, 0, 0, 0) == -1);

	// The rectangle, and **that it is open at both ends**: the original
	// wants x < px < x + w, strictly, so the edges miss. This is the
	// test that would notice a tidied-up transcription.
	memset(&e, 0, sizeof e);
	e.pointer.phase = AA_POINTER_RELEASE;
	e.pointer.press_x = 10;
	e.pointer.press_y = 20;
	CHECK(AaElement_Hit(&e, AA_HIT_TAP, 5, 15, 10, 10) == 1);
	CHECK(AaElement_Hit(&e, AA_HIT_TAP, 10, 15, 10, 10) == 0);  // left edge
	CHECK(AaElement_Hit(&e, AA_HIT_TAP, 5, 20, 10, 10) == 0);   // top edge
	CHECK(AaElement_Hit(&e, AA_HIT_TAP, 0, 15, 10, 10) == 0);   // right edge
	CHECK(AaElement_Hit(&e, AA_HIT_TAP, 5, 10, 10, 10) == 0);   // bottom edge

	// And the phases each kind takes. A tap is release only; a press is
	// release or press; a drag is held only, and reads the other pair of
	// coordinates.
	CHECK(AaElement_Hit(&e, AA_HIT_PRESS, 5, 15, 10, 10) == 1);
	CHECK(AaElement_Hit(&e, AA_HIT_DRAG, 5, 15, 10, 10) == 0);
	e.pointer.phase = AA_POINTER_PRESS;
	CHECK(AaElement_Hit(&e, AA_HIT_TAP, 5, 15, 10, 10) == 0);
	CHECK(AaElement_Hit(&e, AA_HIT_PRESS, 5, 15, 10, 10) == 1);
	e.pointer.phase = AA_POINTER_HELD;
	CHECK(AaElement_Hit(&e, AA_HIT_TAP, 5, 15, 10, 10) == 0);
	CHECK(AaElement_Hit(&e, AA_HIT_PRESS, 5, 15, 10, 10) == 0);
	CHECK(AaElement_Hit(&e, AA_HIT_DRAG, 5, 15, 10, 10) == 0);  // x, y are 0
	e.pointer.x = 10;
	e.pointer.y = 20;
	CHECK(AaElement_Hit(&e, AA_HIT_DRAG, 5, 15, 10, 10) == 1);
	// The drag's pair is signed, which the press pair is not.
	e.pointer.x = -4;
	e.pointer.y = -4;
	CHECK(AaElement_Hit(&e, AA_HIT_DRAG, -8, -8, 10, 10) == 1);
	// An unknown kind answers nought rather than trapping.
	CHECK(AaElement_Hit(&e, 9, -8, -8, 10, 10) == 0);

	// Game state 7's own question -- "is the pointer anywhere on this
	// screen" -- misses at x = 0 exactly, because of the open edge.
	memset(&e, 0, sizeof e);
	e.pointer.phase = AA_POINTER_PRESS;
	e.pointer.press_x = 0;
	e.pointer.press_y = 1;
	CHECK(AaElement_Hit(&e, AA_HIT_PRESS, 0, 0, 0x100, 0xC0) == 0);
	e.pointer.press_x = 1;
	CHECK(AaElement_Hit(&e, AA_HIT_PRESS, 0, 0, 0x100, 0xC0) == 1);

	// **The pool's own walk** (sub_02036E18), which is what makes the
	// pool a display list of touch targets rather than a bag of slots.
	{
		AaPointerTarget t[AA_ELEMENTS];
		unsigned got;

		memset(&e, 0, sizeof e);
		e.pointer.phase = AA_POINTER_RELEASE;
		e.pointer.press_x = 50;
		e.pointer.press_y = 50;

		CHECK(AaElement_Poll(&e) == -1);        // nothing taken
		// Slot 7 covers the pointer, slot 2 does not.
		AaElement_Take(&e, 2, 0, 0, 10, 10, 0xAAu, AA_HIT_TAP);
		AaElement_Take(&e, 7, 40, 40, 30, 30, 0xBBu, AA_HIT_TAP);
		CHECK(AaElement_Poll(&e) == 7);
		CHECK(e.slot[7].tag == 0xBBu);

		// **First in slot order wins, not topmost or nearest.** Slot
		// 4 covers the same point and is taken later, and the walk
		// still answers 4 because it comes first.
		AaElement_Take(&e, 4, 45, 45, 20, 20, 0xCCu, AA_HIT_TAP);
		CHECK(AaElement_Poll(&e) == 4);

		// A slot's own kind decides, not the caller's: slot 4 as a
		// drag does not answer a release.
		AaElement_Free(&e, 4);
		AaElement_Take(&e, 4, 45, 45, 20, 20, 0xCCu, AA_HIT_DRAG);
		CHECK(AaElement_Poll(&e) == 7);

		// And the targets a cursor snaps between are the live ones,
		// each carrying its slot.
		got = AaElement_Targets(&e, t, AA_ELEMENTS);
		CHECK(got == 3);
		CHECK(t[0].id == 2 && t[1].id == 4 && t[2].id == 7);
		CHECK(t[2].x == 40 && t[2].y == 40 && t[2].w == 30
		      && t[2].h == 30);

		// A zero-sized element can never be hit -- the rectangle is
		// open at both ends -- so it is not a target either.
		AaElement_Take(&e, 9, 80, 80, 0, 10, 0xDDu, AA_HIT_TAP);
		CHECK(AaElement_Targets(&e, t, AA_ELEMENTS) == 3);

		// The cap is honoured rather than overrun.
		CHECK(AaElement_Targets(&e, t, 2) == 2);
	}
}

static void test_record_screen(void)
{
	// Game state 7's [1], [2] and [3] -- the screen waiting, leaving and
	// sliding. All the original's: the list screen above it
	// (test_record_flow) is what B and the Back plate reach.
	AaCtx ctx;
	AaGlobals g;
	AaPad pad;

	memset(&pad, 0, sizeof pad);

	// [2] puts back the **whole** packed word, not the state alone: the
	// sub-state, b2 and b3 come back with it, which is why the screen
	// returns to the frame it took over rather than the top of it.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 7;
	g.sub_state = 2;
	g.return_state = 0x02030403u;           // state 3, sub 4, b2 3, b3 2
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 3 && g.sub_state == 4);
	CHECK(g.state_b2 == 3 && g.state_b3 == 2);
	CHECK(!g.state_trap);

	// [1]: A hands over to the touch screen -- sub-state 8, the empty
	// one, and request 0x1A for the list to open the detail. B does
	// nothing here: it is the list's (0x020957E4).
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 7;
	g.sub_state = 1;
	g.touch->state[0] = AA_TS_RECORD;
	pad.pressed = AA_KEY_B;
	AaState_Run(&ctx, &g, &pad);
	CHECK(g.sub_state == 1 && !g.state_trap);
	pad.pressed = AA_KEY_A;
	AaState_Run(&ctx, &g, &pad);
	CHECK(g.sub_state == 8 && !g.state_trap && g.touch->request == 0x1A);
	g.touch->request = 0;
	g.touch->state[0] = 0;

	// ...but not while the touch screen is busy, which is the first
	// thing the original tests.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 7;
	g.sub_state = 1;
	CHECK(AaTouch_Request(g.touch, 0x18, g.lives) >= 0);
	CHECK(AaTouch_Busy(g.touch));
	AaState_Run(&ctx, &g, &pad);
	CHECK(g.sub_state == 1);

	// [1]'s penalty panel: drawn while b3 is 1, and **not** when the
	// state the record interrupted is 4, the investigation. The bar is a
	// trial thing, and this is the test that says so.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 7;
	g.sub_state = 1;
	g.state_b3 = 1;
	g.flags1 |= AA_GF1_BIT10;               // opcode 43 turned the bar on
	g.ui2_word4 = 0xB8;
	g.return_state = 3;                     // the trial
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.ui2_word4 == 0xB4);             // it moved: the panel ran
	g.sub_state = 1;
	g.return_state = 4;                     // the investigation
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.ui2_word4 == 0xB4);             // it did not

	// [3]: the slide runs, and when it stops the marks come on, the
	// sliding bit goes off and the screen hands to rec->next_state.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 7;
	g.sub_state = 3;
	record.shown = 2;                       // more than one item: marks wanted
	record.flags0c = AA_SCREEN_SLIDING;
	record.next_state = 6;
	record.slide = 0;                       // not moving
	record.step = -4;                       // ...but not yet arrived
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 3);                // still sliding
	CHECK(!(record.flags0c & AA_SCREEN_MARKS));
	CHECK(port_trace.marks == 2 && !port_trace.mark_shown[0]);
	record.step = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(record.flags0c & AA_SCREEN_MARKS);
	CHECK(!(record.flags0c & AA_SCREEN_SLIDING));
	CHECK(g.sub_state == 6);

	// The marks are where sub_02030C68 puts them, and they are drawn
	// only while the record holds more than one item.
	record.flags0c = AA_SCREEN_MARKS;
	port_trace.marks = 0;
	AaScreen_Marks(&g, &record);
	CHECK(port_trace.marks == 2);
	CHECK(port_trace.mark_shown[0] && port_trace.mark_shown[1]);
	CHECK(port_trace.mark_x[0] == 0x00 && port_trace.mark_x[1] == 0xE0);
	CHECK(port_trace.mark_y[0] == 0x30 && port_trace.mark_y[1] == 0x30);
	record.shown = 1;
	AaScreen_Marks(&g, &record);
	CHECK(!port_trace.mark_shown[0] && !port_trace.mark_shown[1]);

	// Sub-states 4, 5 and 8 are `bx lr` in the original: they return,
	// they do not trap. Eight is where the original's A sends the screen
	// to wait for its own code, which is M6's.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 7;
	g.sub_state = 4;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 4 && !g.state_trap);
	g.sub_state = 5;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 5 && !g.state_trap);
	g.sub_state = 8;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 8 && !g.state_trap);
	g.sub_state = 9;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_trap);
	g.state_trap = 0;
}

static void test_rooms(void)
{
	// Opcodes 32 and 33 edit the investigation's map: the scene of a
	// room, and its four exits. The largest section's table is 28
	// records (0xE0 bytes, tools/aa_room_gen.py), and the guard used to
	// stop at 21 -- so a script opening one of the last seven places
	// wrote nothing at all. Room 27 is the case the old number dropped.
	static const uint16_t s[] = {
		0x32, 27, 0x75, 0x33, 27, 6, 2, 0xFF, 0xFF, 0x7F,
	};
	AaCtx ctx;
	AaGlobals g;
	unsigned i, j, n;

	Start(&ctx, &g, s);
	RunTo(&ctx, &g, &idle, s + sizeof s / sizeof s[0] - 1);
	CHECK(g.room[27][0] == 0x75);
	CHECK(g.room[27][4] == 6 && g.room[27][5] == 2);
	CHECK(g.room[27][6] == 0xFF && g.room[27][7] == 0xFF);

	// And the guard still holds one past the end, without writing over
	// whatever follows the array.
	{
		static const uint16_t t[] = { 0x32, AA_ROOM_RECORDS, 0x11, 0x7F };

		Start(&ctx, &g, t);
		memset(g.room, 0, sizeof g.room);
		RunTo(&ctx, &g, &idle, t + 3);
		for (i = 0; i < AA_ROOM_RECORDS; ++i)
			for (j = 0; j < 8; ++j)
				CHECK(g.room[i][j] == 0);
	}

	// The generated map: every exit names a room of the same section,
	// and the Move screen's fold is one-to-one over the rooms that
	// exist -- which is only true because room AA_ROOM_FOLD_HOLE never
	// does (tools/aa_room_gen.py asserts that from the ROM; this asserts
	// the consequence the port relies on).
	for (n = 0; n < AA_ROOM_SECTIONS; ++n) {
		const AaRoomSection *sec = &aa_room_sections[n];
		unsigned seen[AA_ROOM_LOCATIONS];

		if (sec->count == 0)
			continue;
		CHECK(sec->count <= AA_ROOM_MAX);
		CHECK(sec->start < sec->count);
		CHECK(aa_rooms[sec->first + sec->start].scene != AA_ROOM_NONE);
		for (i = 0; i < AA_ROOM_LOCATIONS; ++i)
			seen[i] = 0;
		for (i = 0; i < sec->count; ++i) {
			const AaRoom *room = &aa_rooms[sec->first + i];

			if (room->scene == AA_ROOM_NONE)
				continue;
			CHECK(i != AA_ROOM_FOLD_HOLE);
			CHECK(seen[AaRoom_Location(i)] == 0);
			seen[AaRoom_Location(i)] = 1;
			CHECK(room->pan <= 2);
			for (j = 0; j < 4; ++j) {
				unsigned e = room->exit[j];

				if (e == AA_ROOM_NONE)
					continue;
				CHECK(e < sec->count);
				CHECK(aa_rooms[sec->first + e].scene
				      != AA_ROOM_NONE);
			}
		}
	}
}

static void test_opcodes(void)
{
	// colour 2, speed 1, flag 0x25 of group 2 set, blips off, centring 1,
	// voice 2, then a trap on an opcode that is not ported.
	static const uint16_t s[] = {
		0x03, 2, 0x0B, 1, 0x10, 0x8000 | (2 << 8) | 0x25, 0x42, 0, 0x5D, 1,
		0x30, 2, 0x0F, 0x1234, 0x56, 0x6B, 7, 8, 9, 0x26, 1, 0x00, 0x7F,
	};
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, s);
	ctx.blip_hold = 2;
	CHECK(RunTo(&ctx, &g, &idle, s + sizeof s / sizeof s[0]) == 1);
	CHECK(ctx.colour == 2 && ctx.speed == 1 && ctx.centre == 1);
	CHECK(AaGlobals_Flag(&g, 2, 0x25) && !AaGlobals_Flag(&g, 0, 0x25));
	CHECK(ctx.flags2 & AA_CF2_NO_BLIPS);
	CHECK(ctx.voice == 2 && ctx.blip_hold == 0);
	CHECK(ctx.word58 == 0x1234 && ctx.byte5a == 0x56);
	CHECK(ctx.word8a == 7 && ctx.word8c == 8 && ctx.word8e == 9);
	CHECK(g.flags1 & AA_GF1_BIT4);
	CHECK(ctx.trap_op == 0x7F + 1);         // stopped at it, stepping over nothing
	CHECK(ctx.pc == s + sizeof s / sizeof s[0] - 1);
	CHECK(ctx.mode == 0x63);                // the state function's one-time reset

	// Speed 0xFF means 3; a centring argument above 2 changes nothing.
	{
		static const uint16_t t[] = { 0x0B, 0xFF, 0x5D, 2, 0x5D, 9, 0x7F };

		Start(&ctx, &g, t);
		ctx.speed = 9;
		RunTo(&ctx, &g, &idle, t + 6);
		CHECK(ctx.speed == 3 && ctx.centre == 2);
	}
}

static void test_delay(void)
{
	static const uint16_t s[] = { 0x0C, 5, 0x00, 0x0C, 1, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	// A delay of n: loaded on the first frame, counted down on the next n;
	// the script goes on in the frame the counter reaches zero.
	Start(&ctx, &g, s);
	CHECK(RunTo(&ctx, &g, &idle, s + 5) == 6 + 1);  // 5 + the second delay's 1
	CHECK(ctx.trap_op == 0x7F + 1);

	// Fast-forward cuts a delay short only when text follows it and a glyph
	// has been typed since the last opcode change.
	{
		static const uint16_t t[] = { G(1), 0x0C, 60, G(2), 0x7F };
		static const AaPad hold_b = { AA_KEY_B, 0 };

		Start(&ctx, &g, t);
		ctx.flags = AA_CF_SKIP_OK;
		CHECK(RunTo(&ctx, &g, &hold_b, t + 4) == 1);
		Start(&ctx, &g, t);
		CHECK(RunTo(&ctx, &g, &hold_b, t + 4) > 60);    // not allowed: full wait
	}
}

static void test_new_line(void)
{
	static const uint16_t s[] = { G(1), G(2), 0x01, G(3), 0x7F };
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, s);
	ctx.speed = 1;
	RunTo(&ctx, &g, &idle, s + 4);
	CHECK(port_trace.glyphs == 3);
	CHECK(port_trace.glyph[1].line == 0 && port_trace.glyph[1].pen_x > 0);
	CHECK(port_trace.glyph[2].line == 1 && port_trace.glyph[2].pen_x == 0);
	CHECK(ctx.line == 1 && ctx.column == 1);
}

static void test_gates(void)
{
	static const uint16_t s[] = { 0x12, (2 << 8) | 1, 1, 0x1F, 0x03, 1, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	// The fade opcode returns 0, but the loop stops at the next token while
	// the fade runs, unless the context may run through fades.
	Start(&ctx, &g, s);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(g.fade_kind == 2 && g.fade_period == 1 && g.fade_step == 1 &&
	      g.fade_layers == 0x1F && g.fade_counter == 0);
	CHECK(ctx.pc == s + 4 && ctx.colour == 0);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s + 4);
	g.fade_kind = 0;                        // the frame's fade step finished it
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.colour == 1);

	Start(&ctx, &g, s);
	ctx.flags = AA_CF_RUN_IN_FADE;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.colour == 1 && g.fade_kind == 2);

	// The other gates: the run state, the mode nibble, the halt byte.
	Start(&ctx, &g, s);
	ctx.run_state = 1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s);
	ctx.run_state = 4;
	ctx.mode_hi = 0x01;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s);
	ctx.mode_hi = 0;
	ctx.halt = 3;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s);

	// The fifth case's state function is not ported: a trap, not a guess.
	Start(&ctx, &g, s);
	ctx.mode_index = 4;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.trap_op == AA_TRAP_MODE && ctx.pc == s);
}

// A made-up section in the game's layout: a u32 count, u32 table entries
// (message offsets from the section's start, then one label), then tokens.
// Message 0 of the current section is number 0x80.
#define SEC_ENTRIES 4
#define SEC_WORDS   (1 + SEC_ENTRIES)
#define TOKENS_AT   (4 * SEC_WORDS)

static uint32_t section[SEC_WORDS + 16];

static uint16_t *Tokens(void)
{
	return (uint16_t *) (void *) ((uint8_t *) section + TOKENS_AT);
}

// Three messages of 8 tokens each; label 3 -> message 2, byte offset 4.
static void BuildSection(void)
{
	uint16_t *t = Tokens();
	unsigned m;

	memset(section, 0, sizeof section);
	section[0] = SEC_ENTRIES;
	for (m = 0; m < 3; ++m)
		section[1 + m] = TOKENS_AT + 2 * 8 * m;
	section[1 + 3] = (2u << 16) | 4;
	for (m = 0; m < 3 * 8; ++m)
		t[m] = 0x7F;                    // unported: a run stops wherever it lands
}

static void StartSection(AaCtx *ctx, AaGlobals *g)
{
	Start(ctx, g, Tokens());
	Port_SetSection(0, (const uint8_t *) section);
	Port_SetSection(1, (const uint8_t *) section);
}

// The investigation's room trees go to first-visit messages as high as
// 0x12D (`tools/aa_section_gen.py --dump`), so their tests want a
// section with that many: 0x140 messages of eight unported tokens, no
// labels.
#define BIG_ENTRIES 0x140
#define BIG_WORDS   (1 + BIG_ENTRIES)
#define BIG_TOKENS_AT (4 * BIG_WORDS)

static uint32_t big_section[BIG_WORDS + BIG_ENTRIES * 4];

static void StartBig(AaCtx *ctx, AaGlobals *g)
{
	uint16_t *t = (uint16_t *) (void *) ((uint8_t *) big_section + BIG_TOKENS_AT);
	unsigned m;

	memset(big_section, 0, sizeof big_section);
	big_section[0] = BIG_ENTRIES;
	for (m = 0; m < BIG_ENTRIES; ++m)
		big_section[1 + m] = BIG_TOKENS_AT + 2 * 8 * m;
	for (m = 0; m < BIG_ENTRIES * 8; ++m)
		t[m] = 0x7F;
	Start(ctx, g, t);
	Port_SetSection(0, (const uint8_t *) big_section);
	Port_SetSection(1, (const uint8_t *) big_section);
}

static void test_messages(void)
{
	AaCtx ctx;
	AaGlobals g;
	uint16_t *t;

	BuildSection();
	t = Tokens();

	// Go to a message: the pointer lands past its first token, the next
	// message defaults to the one after, and the text state starts clean.
	StartSection(&ctx, &g);
	ctx.message = 0xFFFF;                   // none yet: nothing to mark
	ctx.colour = 3;
	ctx.speed = 9;
	AaVm_GoTo(&ctx, &g, 0x81);
	CHECK(ctx.message == 0x81 && ctx.msg == t + 8 && ctx.pc == t + 9);
	CHECK(ctx.next_message == 0x82 && ctx.colour == 0 && ctx.speed == 3);
	CHECK(ctx.blip_hold == 2 && ctx.margin == 9 && ctx.text_y == 0x86);
	CHECK(ctx.message_count == SEC_ENTRIES && port_trace.text_clears == 1);
	CHECK(!(ctx.flags & AA_CF_SKIP_OK));

	// Leaving it marks it read; coming back, fast-forward is allowed.
	AaVm_GoTo(&ctx, &g, 0x80);
	CHECK(AaGlobals_WasRead(&g, 0x81) && !AaGlobals_WasRead(&g, 0x80));
	AaVm_GoTo(&ctx, &g, 0x81);
	CHECK(ctx.flags & AA_CF_SKIP_OK);
	CHECK(AaGlobals_WasRead(&g, 0x80));

	// Resident messages (below 0x80) and 0xFFFF are never marked.
	AaGlobals_MarkRead(&g, 0x10);
	AaGlobals_MarkRead(&g, 0xFFFF);
	CHECK(!AaGlobals_WasRead(&g, 0x10) && !AaGlobals_WasRead(&g, 0xFFFF));

	// 0D goes to the next-message field; 2C and 2A set it.
	BuildSection();
	StartSection(&ctx, &g);
	ctx.message = 0x80;
	g.anim_idle = 0x44;
	t[0] = 0x2C; t[1] = 0x82; t[2] = 0x0D;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.message == 0x82 && ctx.pc == t + 17 && ctx.trap_op == 0x7F + 1);
	CHECK(the_character.slot == 0x44);

	BuildSection();
	StartSection(&ctx, &g);
	ctx.message = 0x80;
	t[0] = 0x2A; t[1] = 5; t[2] = 0x81; t[3] = 0x82; t[4] = 0x0D;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.message == 0x82);             // flag 5 clear: the third argument
	StartSection(&ctx, &g);
	ctx.message = 0x80;
	AaGlobals_FlagSet(&g, 0, 5, 1);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.message == 0x81);
}

static void test_jumps(void)
{
	AaCtx ctx;
	AaGlobals g;
	uint16_t *t;

	// 35, near: taken when the flag's state is not the one named in bit 0.
	BuildSection();
	t = Tokens();
	t[0] = 0x35; t[1] = (7 << 8) | 0; t[2] = 10;   // to byte offset 10 of the message
	StartSection(&ctx, &g);
	ctx.message = 0x80;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t + 5);                 // flag clear, sense 0: taken
	StartSection(&ctx, &g);
	AaGlobals_FlagSet(&g, 0, 7, 1);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t + 3);                 // flag set: steps over both arguments
	t[1] = (7 << 8) | 1;
	StartSection(&ctx, &g);
	AaGlobals_FlagSet(&g, 0, 7, 1);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t + 5);                 // sense 1: taken when set

	// 35 far and 36 go through the label: message 2, byte offset 4.
	t[1] = (7 << 8) | 0x80;
	t[2] = 3;
	StartSection(&ctx, &g);
	ctx.message = 0x80;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.message == 0x82 && ctx.msg == t + 16 && ctx.pc == t + 18);
	CHECK(AaGlobals_WasRead(&g, 0x80));

	t[0] = 0x36; t[1] = 3;
	StartSection(&ctx, &g);
	ctx.message = 0x81;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t + 18 && AaGlobals_WasRead(&g, 0x81));
	CHECK(!(ctx.flags & AA_CF_NO_MARK));

	// 78: the same, and the message jumped to is not marked when left.
	t[0] = 0x78;
	StartSection(&ctx, &g);
	ctx.message = 0x81;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t + 18 && (ctx.flags & AA_CF_NO_MARK));
	ctx.trap_op = 0;
	AaVm_GoTo(&ctx, &g, 0x80);
	CHECK(!AaGlobals_WasRead(&g, 0x82) && !(ctx.flags & AA_CF_NO_MARK));
}

static int Ask(unsigned request, unsigned state, unsigned depth, int lives)
{
	AaTouch t;
	int ok;

	memset(&t, 0, sizeof t);
	t.depth = (uint8_t) depth;
	t.state[depth] = (uint8_t) state;
	ok = AaTouch_Request(&t, request, lives);
	// Accepted means stored; refused means nothing stored, except 0x42.
	// (Request 0 is "none", so for it stored and not stored look alike.)
	if (request != 0)
		CHECK((t.request == request) == (ok || request == 0x42));
	else
		CHECK(t.request == 0);
	return ok;
}

static void test_touch(void)
{
	AaTouch t;
	unsigned r;

	memset(&t, 0, sizeof t);
	CHECK(!AaTouch_Busy(&t));
	t.request = 7;
	CHECK(AaTouch_Busy(&t));
	t.request = 0;
	t.busy_byte = 1;
	CHECK(AaTouch_Busy(&t));
	t.busy_byte = 0;
	t.busy_word = 0x100;
	CHECK(AaTouch_Busy(&t));

	CHECK(Ask(0x01, 0, 0, 3) && !Ask(0x01, 0, 1, 3));      // only on an empty stack
	CHECK(Ask(0x04, 1, 0, 3) && !Ask(0x04, 2, 0, 3));
	CHECK(Ask(0x05, 0, 0, 3) && Ask(0x0D, 0x1B, 0, 3) && Ask(0x05, 0x10, 0, 3));
	CHECK(!Ask(0x05, 2, 0, 3) && !Ask(0x0D, 4, 0, 3));
	CHECK(Ask(0x07, 2, 0, 3) && Ask(0x07, 5, 0, 3) && Ask(0x07, 10, 0, 3) &&
	      Ask(0x07, 0x10, 0, 3) && !Ask(0x07, 3, 0, 3));
	CHECK(Ask(0x09, 2, 0, 1) && !Ask(0x09, 2, 0, 0) && !Ask(0x0A, 3, 0, 5));
	CHECK(Ask(0x0B, 4, 0, 3) && Ask(0x0C, 4, 0, 3) && !Ask(0x0C, 2, 0, 3));
	CHECK(Ask(0x10, 5, 0, 3) && !Ask(0x11, 4, 0, 3));
	CHECK(Ask(0x18, 2, 0, 3) && !Ask(0x18, 0x0B, 0, 3));
	CHECK(Ask(0x19, 0x0B, 0, 3) && Ask(0x1B, 0x0D, 0, 3) && !Ask(0x1A, 0x0E, 0, 3));
	CHECK(Ask(0x1D, 0x0E, 0, 3) && Ask(0x1D, 2, 0, 3) && !Ask(0x1D, 3, 0, 3));
	CHECK(!Ask(0x42, 2, 0, 3));                             // stored all the same
	CHECK(!Ask(0x00, 2, 0, 3) && !Ask(0x0E, 2, 0, 3) && !Ask(0x12, 2, 0, 3));
	CHECK(!Ask(0x4A, 2, 0, 3));
	// The rest are accepted in any state; the state read is the top record's.
	for (r = 0x21; r <= 0x49; ++r)
		if (r != 0x42)
			CHECK(Ask(r, 0x0B, 2, 0));
	CHECK(Ask(0x02, 9, 0, 0) && Ask(0x15, 9, 0, 0) && Ask(0x1E, 9, 0, 0) && Ask(0x20, 9, 0, 0));
}

static void test_wait(void)
{
	static const uint16_t s[] = { G(1), 0x02, G(2), 0x7F };
	static const AaPad press_a = { 0, AA_KEY_A };
	static const AaPad hold_b = { AA_KEY_B, 0 };
	AaCtx ctx;
	AaGlobals g;
	unsigned i;

	// Type a glyph, then wait. First waiting frame: the idle animation.
	Start(&ctx, &g, s);
	g.state = 3;
	g.anim_idle = 0x11;
	g.anim_talk = 0x22;
	ctx.speed = 1;
	AaVm_Run(&ctx, &g, &idle);              // the glyph
	AaVm_Run(&ctx, &g, &idle);              // the wait's first frame
	CHECK(ctx.pc == s + 1 && the_character.slot == 0x11);
	CHECK(ctx.flags & AA_CF_IN_WAIT);
	// It waits for ever, showing the arrow every frame, bobbing 0..3 pixels
	// to the right on an 18-frame cycle from x = 243 at the text's y + 36.
	ctx.text_y = 0x86;
	for (i = 0; i < 40; ++i) {
		static const unsigned bob[6] = { 0, 1, 2, 3, 2, 1 };

		g.frames = i;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(port_trace.arrow_x == 243 + bob[(i / 3) % 6] && port_trace.arrow_y == 170);
	}
	CHECK(ctx.pc == s + 1 && port_trace.arrows == 40);
	// A: the advance effect, the talking animation, a clean text state.
	AaVm_Run(&ctx, &g, &press_a);
	CHECK(ctx.pc == s + 2 && the_character.slot == 0x22);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x2F);
	CHECK(ctx.column == 0 && ctx.pen_x == 0 && !(ctx.flags & AA_CF_IN_WAIT));
	CHECK(port_trace.text_clears == 1);

	// Outside game states 3-6 the wait takes no input and shows no arrow.
	Start(&ctx, &g, s + 1);
	g.state = 2;
	for (i = 0; i < 5; ++i)
		AaVm_Run(&ctx, &g, &press_a);
	CHECK(ctx.pc == s + 1 && port_trace.arrows == 0);

	// Nor while the touch screen's machine is busy: not even its first frame.
	Start(&ctx, &g, s + 1);
	g.state = 3;
	touch.request = 7;
	AaVm_Run(&ctx, &g, &press_a);
	CHECK(ctx.pc == s + 1 && the_character.slot == 0xFFFF && !(ctx.flags & AA_CF_IN_WAIT));

	// Fast-forward: the wait still lasts until its counter reaches 8.
	Start(&ctx, &g, s + 1);
	g.state = 3;
	ctx.flags = AA_CF_SKIP_OK;
	for (i = 1; ctx.pc == s + 1 && i < 50; ++i)
		AaVm_Run(&ctx, &g, &hold_b);
	CHECK(i - 1 == 8 && touch.skipped == 1);

	// 0A goes to a message on the advance; 07 asks the touch screen for 7,
	// fixes the text's speed and lets the script run on in the same frame.
	BuildSection();
	{
		uint16_t *t = Tokens();

		t[0] = 0x0A; t[1] = 0x82;
		StartSection(&ctx, &g);
		ctx.message = 0x80;
		g.state = 3;
		AaVm_Run(&ctx, &g, &idle);
		AaVm_Run(&ctx, &g, &press_a);
		CHECK(ctx.message == 0x82 && ctx.pc == t + 17);

		t[0] = 0x07; t[1] = 0x03; t[2] = 2;
		StartSection(&ctx, &g);
		g.state = 3;
		touch.state[0] = 2;
		AaVm_Run(&ctx, &g, &idle);
		AaVm_Run(&ctx, &g, &idle);          // 07 advances without a key
		CHECK(touch.request == 7 && (ctx.flags & AA_CF_FIXED_SPEED));
		CHECK(ctx.colour == 2 && ctx.pc == t + 3 && port_trace.arrows == 0);
	}
}

static void test_choice(void)
{
	static const AaPad up = { 0, AA_KEY_UP };
	static const AaPad down = { 0, AA_KEY_DOWN };
	static const AaPad press_a = { 0, AA_KEY_A };
	AaCtx ctx;
	AaGlobals g;
	uint16_t *t;

	BuildSection();
	t = Tokens();
	t[0] = 0x09; t[1] = 0x80; t[2] = 0x81; t[3] = 0x82;

	// The cursor wraps both ways, with the move effect each time.
	StartSection(&ctx, &g);
	ctx.message = 0x80;
	g.state = 3;
	touch.state[0] = 3;
	AaVm_Run(&ctx, &g, &up);
	CHECK(ctx.selection == 2 && port_trace.effect[0] == 0x2A);
	AaVm_Run(&ctx, &g, &down);
	CHECK(ctx.selection == 0);
	AaVm_Run(&ctx, &g, &down);
	AaVm_Run(&ctx, &g, &down);
	CHECK(ctx.selection == 2 && ctx.pc == t);

	// A: the confirm effect and request 8; the opcode stays put while the
	// touch screen's machine is busy with it.
	AaVm_Run(&ctx, &g, &press_a);
	CHECK(touch.request == 8 && port_trace.effect[port_trace.effects - 1] == 0x2B);
	AaVm_Run(&ctx, &g, &down);
	CHECK(ctx.selection == 2 && ctx.pc == t);

	// The touch screen's choice state, done with its blink and slide, takes
	// the selection's outcome: message 0x82, the saved speed, its state popped.
	touch.request = 0;
	touch.depth = 1;
	ctx.speed = 9;
	ctx.speed_saved = 5;
	ctx.flags |= AA_CF_FIXED_SPEED;
	AaVm_ChoiceResolve(&ctx, &g);
	CHECK(ctx.message == 0x82 && ctx.pc == t + 17 && touch.depth == 0);
	CHECK(ctx.speed == 3 && !(ctx.flags & AA_CF_FIXED_SPEED));     // go-to's own reset came first
	CHECK(ctx.chosen_wait == 10 && ctx.text_y == 0x86);

	// With two options the cursor wraps at 1; no input outside states 3-6.
	t[0] = 0x08;
	StartSection(&ctx, &g);
	g.state = 3;
	AaVm_Run(&ctx, &g, &up);
	CHECK(ctx.selection == 1);
	AaVm_Run(&ctx, &g, &down);
	CHECK(ctx.selection == 0);
	g.state = 2;
	AaVm_Run(&ctx, &g, &down);
	CHECK(ctx.selection == 0);

	// The hold-off, and the tail once the flag is set: idle, then step over
	// the opcode and its outcomes.
	StartSection(&ctx, &g);
	g.state = 3;
	ctx.choice_hold = 2;
	AaVm_Run(&ctx, &g, &down);
	AaVm_Run(&ctx, &g, &down);
	CHECK(ctx.selection == 0 && ctx.choice_hold == 0);
	ctx.flags |= AA_CF_CHOSEN;
	ctx.chosen_wait = 1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t + 3 && !(ctx.flags & AA_CF_CHOSEN));
}

static void test_halt(void)
{
	static const uint16_t s[] = { 0x15, 0x7F };
	static const uint16_t u[] = { 0x45, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, s);
	g.anim_idle = 0x33;
	ctx.flags = AA_CF_SKIPPING;
	AaVm_Run(&ctx, &g, &idle);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s && (ctx.flags & AA_CF_HALTED) && !(ctx.flags & AA_CF_SKIPPING));
	CHECK(the_character.slot == 0x33);

	Start(&ctx, &g, u);                     // 45: the same without the animation
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == u && (ctx.flags & AA_CF_HALTED) && the_character.slot == 0xFFFF);
}

static void test_sound_opcodes(void)
{
	// music 7 over 60 frames; effect 0x51 (a voice clip in English); stop
	// effect 9; fade out over 40; pause; resume; stop.
	static const uint16_t s[] = {
		0x05, 7, 60, 0x06, 0x51, 1, 0x06, 9, 0, 0x22, 0, 40, 0x7F,
	};
	static const uint16_t u[] = { 0x23, 0, 0, 0x23, 0, 1, 0x22, 0, 0, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, s);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.trap_op == 0x7F + 1);
	CHECK(port_trace.music_starts == 1 && port_trace.music_number == 7);
	CHECK(port_trace.effect[0] == 400);             // 0x51's English sequence
	CHECK(port_trace.effect_stops == 1 && port_trace.effect_stopped == 9);
	CHECK(port_trace.volume_target == 0 && port_trace.volume_frames == 40);
	CHECK(sound.state == (AA_MUS_PLAYING | AA_MUS_FADING) && sound.status == 4);

	Start(&ctx, &g, u);
	AaSound_Music(&sound, 0, 3);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(port_trace.pause_calls == 3);             // on, off, and the stop's on
	CHECK(port_trace.music_stops == 1 && sound.track == AA_NO_TRACK);
	CHECK(sound.state == AA_MUS_STOP_PENDING && sound.status == 0);
}

static void test_record(void)
{
	// evidence 5 (shown), profile 9, evidence 5 again, evidence 6; then
	// replace 5 by 7 (shown); remove profile 9 with its effect; remove
	// evidence 0x20, which is not there.
	static const uint16_t s[] = {
		0x17, 0x4005, 0x17, 0x8009, 0x17, 0x0005, 0x17, 0x0006,
		0x19, 0x0005, 0x4007, 0x18, 0xC009, 0x18, 0x0020, 0x7F,
	};
	AaCtx ctx;
	AaGlobals g;
	unsigned frames;

	Start(&ctx, &g, s);
	g.state = 3;
	g.sub_state = 1;
	AaVm_Run(&ctx, &g, &idle);
	// 17 ends the frame's run, and asked for the pop-up: game state 8, with
	// the state word to come back to.
	CHECK(ctx.pc == s + 2 && record.evidence_count == 1 && record.evidence[0] == 5);
	CHECK(g.state == 8 && g.sub_state == 0 && g.return_state == 0x0103 && g.popup_item == 5);
	for (frames = 1; !ctx.trap_op && frames < 20; ++frames)
		AaVm_Run(&ctx, &g, &idle);
	CHECK(frames == 5);                     // one frame for each of the four 17s
	CHECK(record.profile_count == 0);       // 9 was removed again...
	CHECK(record.evidence_count == 2 && record.evidence[0] == 7 && record.evidence[1] == 6);
	CHECK(g.popup_item == 7 && record.evidence[2] == AA_RECORD_EMPTY);
	CHECK(port_trace.effects == 1 && port_trace.effect[0] == 0x0F);

	// Removing from the middle closes the gap and keeps the order.
	AaRecord_Clear(&record);
	record.evidence[0] = 1; record.evidence[1] = 2; record.evidence[2] = 3;
	record.evidence_count = 3;
	CHECK(AaRecord_Find(&record, 0, 2) == 1 && AaRecord_Find(&record, 1, 2) == -1);
	record.evidence[1] = AA_RECORD_EMPTY;
	CHECK(AaRecord_FreeSlot(&record, 0) == 1);
	AaRecord_Compact(&record);
	CHECK(record.evidence_count == 2 && record.evidence[0] == 1 && record.evidence[1] == 3);
	CHECK(AaRecord_FreeSlot(&record, 0) == 2 && AaRecord_FreeSlot(&record, 1) == 0);

	// A full list takes no more, silently, as the original.
	{
		static const uint16_t full[] = { 0x17, 0x0030, 0x7F };
		unsigned i;

		Start(&ctx, &g, full);
		for (i = 0; i < AA_RECORD_SLOTS; ++i)
			record.evidence[i] = (uint8_t) i;
		record.evidence_count = AA_RECORD_SLOTS;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(record.evidence_count == AA_RECORD_SLOTS && AaRecord_Find(&record, 0, 0x30) == -1);
	}

	// **The screen shows the list the record holds**, which is only true
	// because they are one block. state7_sub0 opens on the evidence at
	// rec + 0x18 and state7_sub6 loads rec[0x14][rec[0x0D]] out of it, so
	// with part 0 seeded the record opens on item 23, the Attorney's
	// Badge -- what every part in the game begins with.
	//
	// Declared as two structs, the seeding filled one object and the
	// screen read another, and the screen loaded item 0 out of cleared
	// memory. This is the check that fails if they are ever parted again.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	CHECK(AaRecord_Start(&record, 0) == 1);
	CHECK(record.evidence_count == 2 && record.evidence[0] == 23);
	CHECK(record.profile_count == 3 && record.profile[0] == 0
			&& record.profile[1] == 2);
	g.state = 7;
	g.sub_state = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 1 && record.selected == 0);
	CHECK(record.profiles == 0);            // rec[0x14] = rec + 0x18
	CHECK(record.shown == record.evidence_count);
	port_trace.item_arts = 0;
	g.sub_state = 6;
	AaState_Run(&ctx, &g, &idle);
	CHECK(port_trace.item_arts == 1 && port_trace.item_art == 23);
	CHECK(g.sub_state == 3);

	// And the profiles when those are the list on show: rec + 0x38, which
	// is the other value the four sites that move the cursor write.
	record.profiles = 1;
	record.selected = 1;
	g.sub_state = 6;
	AaState_Run(&ctx, &g, &idle);
	CHECK(port_trace.item_arts == 2 && port_trace.item_art == 2);

	// An empty slot loads nothing rather than art for item 0xFF.
	record.selected = 7;
	g.sub_state = 6;
	AaState_Run(&ctx, &g, &idle);
	CHECK(port_trace.item_arts == 2);

	// **Sub-state 7 is the record presenting an item.** Case 0 of its
	// switch on globals + 0x0A creates animation object 4 -- **"Take
	// That!"**, red letters on a white star, twelve pieces over the
	// whole 256 x 192 (slot 0x214, pair 164) -- fires an effect and
	// takes the answer banner and its arrows down. The one site in the
	// ARM9 that asks for this sub-state, `0x02047508`, is the record's
	// list screen answering **B**, and it sets that byte to 0 in the
	// same breath.
	//
	// It was read as the record's *panel* for a while, on the strength
	// of the piece extents: full screen, made by the record's own state,
	// while the record is up. Extents do not say what a picture is.
	// `aa_anim.py --sheet 0x214` does, and took one command.
	// An object cannot be made without an animation blob to read: the
	// host's AaPort_PairAnimations hands back whatever this is set to,
	// and a null one makes Load() fail and the object go straight back.
	// Zeroes are enough -- only the slot's offset into it is followed.
	{
		static const uint8_t no_animations[0x10000];

		port_pair_animations = no_animations;
	}
	AaAnim_Object(&g, 0x45, 0);
	AaAnim_Object(&g, 0x46, 0);
	CHECK(AaAnim_Find(&g, 0x45) && AaAnim_Find(&g, 0x46));
	CHECK(AaAnim_Find(&g, 0x04) == 0);
	g.state_b2 = 0;
	g.sub_state = 7;
	AaState_Run(&ctx, &g, &idle);
	CHECK(!g.state_trap);
	CHECK(AaAnim_Find(&g, 0x04) != 0);      // "Take That!" is in the pool
	CHECK(AaAnim_Find(&g, 0x45) == 0 && AaAnim_Find(&g, 0x46) == 0);

	// **And it is drawable**, which is a different question: the port
	// puts an object in its draw list only when LIVE and DRAWN are both
	// set, SECOND is not, and it has a layout. Being in the pool is not
	// enough.
	{
		AaObject *o = AaAnim_Find(&g, AA_ANIM_TAKE_THAT);

		CHECK(o != 0);
		CHECK((o->flags & AA_OF_LIVE) != 0);
		CHECK((o->flags & AA_OF_DRAWN) != 0);
		CHECK((o->flags & AA_OF_SECOND) == 0);
		CHECK(o->layout != 0);
	}

	// Cases 1 and 2 (src/aa_trial.c, whole since 2026-09-23): eight
	// frames counted on globals +0x245, then a flash from white with a
	// step of six, and the next case.
	{
		unsigned k;

		g.state_b2 = 1;
		g.sub_state = 7;
		g.byte245 = 0;
		g.fade_kind = 0;
		for (k = 0; k < 8; ++k)
			AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 1 && g.byte245 == 8 && g.fade_kind == 0);
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 2 && g.fade_kind == 3 && g.fade_step == 6);
		CHECK(g.byte245 == 0 && !g.state_trap);
	}
}

static void test_scene_requests(void)
{
	static const uint16_t s[] = { 0x1B, 0x12, 0x1B, 0x34, 0x7F };
	AaCtx ctx;
	AaGlobals g;
	unsigned speaker;

	// A background request is a note for the scene code, and ends the run.
	Start(&ctx, &g, s);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s + 2 && scene.picture == 0x12 && scene.picture_changed == 1);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(scene.picture == 0x34 && scene.picture_before == 0x12);

	// The speaker sets the blip voice from the game's table; the name tag is
	// drawn only while the window is shown; a non-zero low byte puts it on
	// the right and is remembered in bit 7.
	for (speaker = 0; speaker < AA_TEXT_VOICES; ++speaker) {
		uint16_t t[] = { 0x0E, (uint16_t) (speaker << 8), 0x7F };

		Start(&ctx, &g, t);
		ctx.blip_hold = 2;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(ctx.speaker == speaker && ctx.voice == aa_text_voice[speaker]);
		CHECK(port_trace.name_tags == 0);
		CHECK(ctx.blip_hold == (aa_text_voice[speaker] == 2 ? 0 : 2));
	}
	{
		static const uint16_t t[] = { 0x0E, (3 << 8) | 1, 0x7F };

		Start(&ctx, &g, t);
		ctx.window_shown = 1;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(port_trace.name_tags == 1 && port_trace.tag_speaker == 3 && port_trace.tag_right);
		CHECK(ctx.speaker == (0x80 | 3));
	}

	// Shake: the layers' positions are remembered only by the first of
	// overlapping shakes.
	{
		static const uint16_t t[] = { 0x27, 30, 1, 0x27, 12, 2, 0x7F };

		Start(&ctx, &g, t);
		AaVm_Run(&ctx, &g, &idle);
		CHECK(port_trace.shake_begins == 1 && (g.flags1 & AA_GF1_SHAKING));
		CHECK(g.shake_frames == 12 && g.shake_size == 2);
	}
}

static void test_character_opcode(void)
{
	// A blob of nothing but zeroes is a valid animation wherever a slot's
	// offset lands in it: one frame of layout 0 and duration 0, for ever.
	static const uint16_t zeroes[0x10000];
	AaCtx ctx;
	AaGlobals g;
	unsigned talk = 0, idle_slot = 1;
	uint16_t s[] = { 0x1E, 0x2002, 0, 1, 0x02, 0x1E, 0, 0, 0, 0x7F };

	s[2] = (uint16_t) talk;
	s[3] = (uint16_t) idle_slot;
	Start(&ctx, &g, s);
	g.state = 3;
	port_pair_animations = (const unsigned char *) zeroes;
	AaVm_Run(&ctx, &g, &idle_pad);
	// The character appears talking, mirrored by bit 13 of its word; the
	// wait's first frame then puts it in its idle animation.
	CHECK(g.anim_talk == talk && g.anim_idle == idle_slot && g.character_shown == 1);
	CHECK((the_character.flags & AA_OF_LIVE) && (the_character.flags & AA_OF_MIRRORED));
	CHECK(the_character.character == 0x2002 && the_character.slot == idle_slot && ctx.pc == s + 4);
	{
		static const AaPad press_a = { 0, AA_KEY_A };

		AaVm_Run(&ctx, &g, &idle_pad);
		AaVm_Run(&ctx, &g, &press_a);   // advance: talking again
		CHECK(the_character.slot == talk);
	}
	AaVm_Run(&ctx, &g, &idle_pad);          // character word 0 removes it
	CHECK(!(the_character.flags & AA_OF_LIVE) && g.character_shown == 0);
	CHECK(ctx.trap_op == 0x7F + 1);
}

static void test_window(void)
{
	static const uint16_t s[] = { 0x1C, 2, 0x03, 1, 0x1C, 1, 0x1C, 0, 0x1C, 8, 0x7F };
	AaCtx ctx;
	AaGlobals g;
	unsigned frames;

	// Mode 2: the window slides in. The script is switched off meanwhile
	// (the top-level loop does not run it), the halt byte says why, and the
	// character leaves in game state 3.
	Start(&ctx, &g, s);
	g.state = 3;
	g.script_on = 1;
	g.character_shown = 1;
	the_character.flags = AA_OF_LIVE;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(g.script_on == 0 && ctx.halt == AA_HALT_SLIDE_IN && ctx.window_shown == 0);
	CHECK(display.text_scroll_y == AA_WINDOW_AWAY && (display.flags & AA_DF_TEXT_LAYER));
	CHECK(!(the_character.flags & AA_OF_LIVE) && g.character_shown == 0 && g.ui_bytec == 3);
	// 1C returned 0, but the loop stops at the halt byte: the next opcode
	// has not run.
	CHECK(ctx.pc == s + 2 && ctx.colour == 0);

	// 21 frames, four lines a frame, then the script is on again.
	for (frames = 0; ctx.halt != 0 && frames < 100; ++frames)
		AaFrame_Window(&ctx, &g);
	CHECK(frames == 21 && display.text_scroll_y == 0);
	CHECK(g.script_on == 1 && ctx.window_shown == 1);

	// On it goes: colour; mode 1 clears and hides; mode 0 shows at once.
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.colour == 1 && port_trace.window_clears == 1 && port_trace.window_shows == 1);
	CHECK(ctx.window_shown == 0 || ctx.halt != 0);  // mode 8 came last, below
	// Mode 8 slid in again and ended the run, stepping over itself first.
	CHECK(ctx.halt == AA_HALT_SLIDE_IN && ctx.pc == s + 10 && g.script_on == 0);

	// A slide out: from in place to put away in 21 frames, the layer off.
	Start(&ctx, &g, s);
	display.flags = AA_DF_TEXT_LAYER;
	ctx.halt = AA_HALT_SLIDE_OUT;
	for (frames = 0; ctx.halt == AA_HALT_SLIDE_OUT && frames < 100; ++frames)
		AaFrame_Window(&ctx, &g);
	CHECK(frames == 21 && display.text_scroll_y == AA_WINDOW_AWAY);
	CHECK(ctx.halt == AA_HALT_PUT_AWAY && !(display.flags & AA_DF_TEXT_LAYER));

	// Mode 3 puts the window away at once; in game state 4, sub-state 8, it
	// also leaves two bytes for the investigation's interface.
	{
		static const uint16_t t[] = { 0x1C, 3, 0x7F };

		Start(&ctx, &g, t);
		g.state = 4;
		g.sub_state = 8;
		g.script_on = 1;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(ctx.halt == AA_HALT_PUT_AWAY && g.script_on == 0 && g.byte244 == 1);
		CHECK(g.ui_bytec == 4 && g.ui_byted == 0xE0 && ctx.pc == t + 2);
	}

	// No slide in progress: the slide's frame does nothing.
	Start(&ctx, &g, s);
	display.text_scroll_y = 7;
	AaFrame_Window(&ctx, &g);
	CHECK(display.text_scroll_y == 7);
}

// Opcode 69 and the sub-commands of sub_0205AF68.
static void test_fx(void)
{
	AaCtx ctx;
	AaGlobals g;
	unsigned frames, blows[3], hidden = 0, n = 0;

	// The high byte of the second argument at 8 or more only sets +0x72's
	// high nibble.
	{
		static const uint16_t t[] = { 0x69, 0, 0x2000, 0x69, 0, 0x1000, 0x7F };

		Start(&ctx, &g, t);
		ctx.mode_hi = 0x02;
		ctx.mode = 0x63;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(ctx.pc == t + 6 && ctx.mode_hi == 0x0A && ctx.mode == 0x63);
	}

	// The gavel, one blow: the script waits on the opcode; on the 23rd frame
	// the effect, a 10-frame shake and the picture's layer, and on it goes.
	{
		static const uint16_t t[] = { 0x6B, 0, 0, 0, 0x69, 0x0062, 0x0111, 0x7F };

		Start(&ctx, &g, t);
		ctx.mode = 0x63;
		ctx.mode_hi = 0x10;
		g.flags1 = AA_GF1_SHAKING;      // a shake in progress is ended first
		g.shake_frames = 50;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(ctx.pc == t + 4 && port_trace.gavel_loads == 1 && port_trace.shake_ends == 1);
		CHECK(!(g.flags1 & AA_GF1_SHAKING) && g.shake_frames == 0);
		for (frames = 1; port_trace.effects == 0 && frames < 100; ++frames)
			AaVm_Run(&ctx, &g, &idle);
		CHECK(frames == 23 && port_trace.effect[0] == 0x3A);
		CHECK(g.shake_frames == 10 && g.shake_size == 1 && (g.flags1 & AA_GF1_SHAKING));
		CHECK(port_trace.shake_begins == 1);
		CHECK((display.flags & AA_DF_LAYER_2) && (scene.flags & AA_SF_BIT2));
		CHECK(display.blend_control == 0x1946 && display.blend_alpha == 0x0F18);
		CHECK(ctx.mode == 0x63 && ctx.mode_hi == 0x10 && ctx.mode_words[7] == 0xFFFE);
		CHECK(ctx.mode_words[0] == 0 && ctx.mode_words[1] == 0);
		CHECK(ctx.pc == t + 7 && ctx.trap_op == 0x7F + 1);     // the same run went on
	}

	// Three blows, at frames 23, 45 and 68; the layer hidden in between. The
	// other effect when opcode 6B's first argument is not 0.
	{
		static const uint16_t t[] = { 0x6B, 1, 0, 0, 0x69, 0x0062, 0x0113, 0x7F };

		Start(&ctx, &g, t);
		ctx.mode = 0x63;
		ctx.mode_hi = 0x10;
		for (frames = 1; !ctx.trap_op && frames < 200; ++frames) {
			AaVm_Run(&ctx, &g, &idle);
			if (port_trace.effects > n && n < 3)
				blows[n++] = frames;
			if (n > 0 && !(display.flags & AA_DF_LAYER_2))
				++hidden;
		}
		CHECK(n == 3 && blows[0] == 23 && blows[1] == 45 && blows[2] == 68);
		CHECK(port_trace.effect[2] == 0x6F);
		CHECK(hidden == (0x2C - 0x20) + (0x43 - 0x36));
		CHECK(ctx.mode_hi == 0 && ctx.mode_words[7] == 0xFFFE && ctx.pc == t + 7);
	}

	// The sub-commands that are done at once, started with 2.
	{
		static const uint16_t t[] = {
			0x69, 0x0062, 0x0243,
			0x6B, 4, 1, 0x1F, 0x69, 0x0062, 0x0272,
			0x6B, 2, 0, 0, 0x69, 0x0062, 0x0274,
			0x6B, 5, 0, 0, 0x69, 0x0062, 0x0271,
			0x6B, 2, 0, 0, 0x69, 0x0062, 0x0220,
			0x7F,
		};

		Start(&ctx, &g, t);
		ctx.mode = 0x63;
		ctx.icon_level = 9;
		touch.byte6ec = 7;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(ctx.trap_op == 0x7F + 1 && ctx.pc == t + 31);
		CHECK(port_trace.box_clears == 1 && ctx.icon_phase == 2 && ctx.icon_level == 0);
		CHECK(g.fade2_kind == 2 && g.fade2_period == 4 && g.fade2_step == 1);
		CHECK(g.fade2_layers == 0x1F && g.fade_kind == 0);
		CHECK(g.byte23a == 2);
		CHECK(port_trace.second_pictures == 1 && port_trace.second_picture == 0xFFF);
		CHECK(touch.byte6ec == 0);
		CHECK(ctx.mode == 0x63 && ctx.mode_words[6] == 2 && ctx.mode_words[7] == 0xFFFF);
		CHECK((ctx.mode_hi & 0x0F) == 2);       // nothing clears a "2"
	}

	// 3A sets or clears a bit and never goes idle: it runs again every frame.
	// 73 fades the second screen in.
	{
		static const uint16_t t[] = { 0x6B, 1, 0, 0, 0x69, 0x0062, 0x023A, 0x7F };
		static const uint16_t u[] = { 0x6B, 2, 1, 0x1F, 0x69, 0x0062, 0x0273, 0x7F };

		Start(&ctx, &g, t);
		AaVm_Run(&ctx, &g, &idle);
		CHECK((g.flags1 & AA_GF1_BIT11) && ctx.mode == 0x62);
		ctx.word8a = 0;
		ctx.trap_op = 0;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(!(g.flags1 & AA_GF1_BIT11));
		Start(&ctx, &g, u);
		AaVm_Run(&ctx, &g, &idle);
		CHECK(g.fade2_kind == 1 && g.fade2_period == 2 && g.fade2_step == 1);
	}

	// Opcode 74: requests to the touch screen. 2 asks by the game state.
	{
		static const uint16_t t[] = { 0x74, 1, 0, 0x7F };
		static const uint16_t u[] = { 0x74, 2, 0, 0x7F };
		static const uint16_t v[] = { 0x74, 9, 0, 0x7F };

		Start(&ctx, &g, t);
		touch.state[0] = 4;             // the state that takes request 0B
		AaVm_Run(&ctx, &g, &idle);
		CHECK(touch.request == 0x0B && ctx.pc == t + 3);
		Start(&ctx, &g, u);
		g.state = 3;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(touch.request == 0x05);
		Start(&ctx, &g, u);
		g.state = 4;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(touch.request == 0x0D);
		Start(&ctx, &g, u);
		g.state = 5;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(touch.request == 0 && ctx.pc == u + 3);
		Start(&ctx, &g, v);             // not one cases 1-4 use
		AaVm_Run(&ctx, &g, &idle);
		CHECK(ctx.trap_op == 0x74 + 1 && ctx.pc == v);
	}

	// The answer banner: the text rises 24 lines in 24 frames with the banner
	// under it, the scene darkening to level 0x12; then the arrows; the script
	// goes on on the 26th frame. The go-to that follows takes it all down.
	{
		static const uint8_t no_animations[0x10000];
		static const uint16_t t[] = { 0x6B, 0, 1, 0, 0x69, 0x0062, 0x0165, 0x7F };
		AaObject *banner;

		Start(&ctx, &g, t);
		port_pair_animations = no_animations;
		Port_SetSection(0, (const uint8_t *)
		                "\1\0\0\0\x08\0\0\0\0\0\0\0\0\0\0\0");
		g.flags1 = AA_GF1_SHAKING;
		the_character.flags = AA_OF_LIVE;
		the_character.id = 0xFF;
		g.anim_idle = 7;
		scene.picture = 4;
		display.flags = AA_DF_WINDOW;
		AaVm_Run(&ctx, &g, &idle);
		banner = AaAnim_Find(&g, 0x45);
		CHECK(banner && banner->y == 0x78 && (g.flags23c & 1) && !(g.flags1 & AA_GF1_SHAKING));
		CHECK(!(display.flags & AA_DF_WINDOW) && (the_character.flags & AA_OF_PAUSED));
		CHECK(the_character.slot == 7 && port_trace.dim_level == 0);
		CHECK(port_trace.dim_what == (AA_DIM_PICTURE | AA_DIM_CHARACTER | AA_DIM_EXTRA));
		for (frames = 1; ctx.pc == t + 4 && frames < 100; ++frames) {
			AaVm_Run(&ctx, &g, &idle);
			// The bar and the dim are the original's own numbers;
			// **the rise is not** -- decisions D13 and D14 take
			// the box and its text 120 lines instead of 24,
			// because the port's one screen also has to hold the
			// answers (src/aa_fx.c, DIFFERENCES.md).
			//
			// **And the register is the only mover**: `text_y`
			// does not move at all, because the port's canvas
			// already takes the layer's offset while the box is
			// up. Moving both put the question's first line off
			// the top of the view (m5-choice-d13_3.png).
			if (frames == 10)
				CHECK(ctx.text_y == 0x86 &&
				      display.text_scroll_y == 10 * 120 / 0x18 &&
				      banner->y == 0x78 - 10 && port_trace.dim_level == 10);
		}
		CHECK(frames == 26 && ctx.text_y == 0x86 && banner->y == 0x78 - 0x18);
		// **D14, stated as the screen sees it.** The box is drawn at
		// 128 + dy and dy is -text_scroll_y, so a full rise puts its
		// top at 8 and its foot at 71; the text keeps its six lines
		// inside the box at 0x86 - 120 = 14; and the first answer
		// starts at 72, clear of both.
		CHECK(display.text_scroll_y == 120);
		CHECK(128 - (int) display.text_scroll_y == 8);
		CHECK((int) ctx.text_y - (int) display.text_scroll_y == 14);
		// **And the arrows are never made** (D13): on the DS object
		// 0x46 points off the bottom edge at the touch screen, which
		// the port has not got.
		CHECK(port_trace.dim_level == 0x12 && AaAnim_Find(&g, 0x46) == 0);
		CHECK(ctx.mode_words[7] == 0xFFFC && ctx.mode == 0x63 && (ctx.mode_hi & 0x0F) == 0);

		ctx.trap_op = 0;
		AaVm_GoTo(&ctx, &g, 0);
		CHECK(ctx.trap_op == 0 && ctx.mode_words[7] == 0 && !(g.flags23c & 1));
		CHECK(AaAnim_Find(&g, 0x45) == 0 && AaAnim_Find(&g, 0x46) == 0);
		CHECK(ctx.text_y == 0x86 && display.text_scroll_y == 0 && (display.flags & AA_DF_WINDOW));
		CHECK(!(the_character.flags & AA_OF_PAUSED));
		CHECK(g.palfx_kind == 4 && g.palfx_level == 1 && g.palfx_period == 1 && g.palfx_mode == 3);
		// Its one step (level 1, a period of 1) clears the **character's**
		// flag 0x400 (0x0201716C) and leaves BG2 -- the gavel's picture,
		// opcode 46's overlay -- as it was.
		display.flags |= AA_DF_LAYER_2;
		the_character.flags |= AA_OF_LIVE | 0x400u;
		AaFrame_PaletteFx(&g);
		CHECK(g.palfx_kind == 0 && (display.flags & AA_DF_LAYER_2));
		CHECK(!(the_character.flags & 0x400u));
	}

	// After the gavel: its picture's weight runs down over 24 frames, then a
	// fade to black at the period and step given (4 and 1: 64 frames), and the
	// hammer and block are gone.
	{
		static const uint8_t no_animations[0x10000];
		static const uint16_t t[] = { 0x6B, 4, 1, 0, 0x69, 0x0062, 0x010F, 0x7F };

		Start(&ctx, &g, t);
		port_pair_animations = no_animations;
		CHECK(AaAnim_Object(&g, 0x95, 0) && AaAnim_Object(&g, 0x96, 0));
		display.flags = AA_DF_LAYER_2;
		scene.flags = AA_SF_BIT2;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(display.blend_alpha == 0x0F18 && g.fade_period == 4 && g.fade_step == 1);
		for (frames = 1; (display.flags & AA_DF_LAYER_2) && frames < 100; ++frames) {
			AaVm_Run(&ctx, &g, &idle);
			if (frames == 12)
				CHECK(display.blend_alpha == 0x0F18 - 12);
		}
		CHECK(frames == 26 && display.blend_alpha == 0x071F && port_trace.gavel_clears == 1);
		CHECK(!(scene.flags & AA_SF_BIT2) && AaAnim_Find(&g, 0x95) != 0);
		for (frames = 0; ctx.pc == t + 4 && frames < 200; ++frames)
			AaVm_Run(&ctx, &g, &idle);
		CHECK(frames == 64 && display.brightness == 0x10 && g.fade_counter == 0xFFFF);
		CHECK(display.blend_control == 0xDF);
		CHECK(AaAnim_Find(&g, 0x95) == 0 && AaAnim_Find(&g, 0x96) == 0);
	}

	// A sub-command that is not ported stops the walk.
	{
		static const uint16_t t[] = { 0x69, 0x0062, 0x0134, 0x7F };

		Start(&ctx, &g, t);
		ctx.mode = 0x63;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(ctx.trap_op == AA_TRAP_MODE && ctx.pc == t);
	}
}

// Opcode 2F and the objects made by animation ID.
static void test_objects(void)
{
	// A blob of zeroes is a one-frame animation wherever a slot's offset
	// lands in it.
	static const uint8_t no_animations[0x10000];
	static const uint16_t s[] = { 0x2F, 0x45, 1, 0x2F, 0x45, 1, 0x2F, 0x45, 0, 0x7F };
	static const uint8_t shifted[] = { 0x0D, 0x1B, 0x27, 0x43, 0x51 };
	static const uint8_t in_place[] = { 0x0C, 0x1C, 0x26, 0x44, 0x45, 0x50 };
	AaCtx ctx;
	AaGlobals g;
	AaObject *obj;
	unsigned i;

	// Made in the pool's last object, from its record; made again in place
	// (the timer then starts at -1); removed.
	Start(&ctx, &g, s);
	port_pair_animations = no_animations;
	obj = AaAnim_Object(&g, 0x45, 0);
	CHECK(obj == &objects[AA_OBJECTS - 1] && AaAnim_Find(&g, 0x45) == obj);
	CHECK(obj->slot == aa_anim_record[0x45].slot && obj->x == aa_anim_record[0x45].x);
	CHECK(obj->y == aa_anim_record[0x45].y && obj->timer == 0);
	CHECK((obj->flags & aa_anim_record[0x45].flags) == aa_anim_record[0x45].flags);
	CHECK(AaAnim_Object(&g, 0x45, 0) == obj && obj->timer == -1);
	AaAnim_Remove(obj);
	CHECK(AaAnim_Find(&g, 0x45) == 0 && obj->flags == 0);
	AaAnim_Remove(0);                       // nothing to remove: nothing happens

	// The character's object is never given out: 31 fit.
	for (i = 0; i < AA_OBJECTS - 1; ++i)
		CHECK(AaAnim_Object(&g, 0x60 + i, 0) != 0);
	CHECK(AaAnim_Object(&g, 0x30, 0) == 0);
	CHECK(!(the_character.flags & AA_OF_LIVE) && (objects[0].flags & AA_OF_LIVE));

	// With the picture scrolled to its far side, a screen to the left, but
	// for the IDs the original lists.
	Start(&ctx, &g, s);
	port_pair_animations = no_animations;
	scene.flags22 = 0x10;
	for (i = 0; i < sizeof shifted; ++i) {
		obj = AaAnim_Object(&g, shifted[i], 0);
		CHECK(obj && obj->x == aa_anim_record[shifted[i]].x - 0x100);
	}
	for (i = 0; i < sizeof in_place; ++i) {
		obj = AaAnim_Object(&g, in_place[i], 0);
		CHECK(obj && obj->x == aa_anim_record[in_place[i]].x);
	}

	// The opcode: make, make again, remove.
	Start(&ctx, &g, s);
	port_pair_animations = no_animations;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s + 9 && ctx.trap_op == 0x7F + 1 && AaAnim_Find(&g, 0x45) == 0);
	ctx.trap_op = 0;
	ctx.pc = s + 6;                         // removing what is not there
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == s + 9);
}

// Opcode 1D (the background's scroll) and 31 (blending an object in or out).
// Opcode 46, the overlay. No walk reaches one -- they all park first --
// so its whole transcription is pinned here instead: which of the two
// overlays, the scroll, and the layers.
//
// The layers are the part that was wrong once. op_46 turns BG2 on
// (AA_DF_LAYER_2) and **only bit 5 of its argument** turns BG3 off
// (AA_DF_LAYER_1) -- which is what says an overlay's transparent middle
// normally has the rest of the background behind it, and is why
// platform/lp_layer2.c composites rather than replacing.
static void test_overlay(void)
{
	// arg: low nibble picks the overlay, bit 4 stops the scroll,
	// bit 5 takes the layer below away.
	static const uint16_t right[] = { 0x46, 0x0002, 0x7F };
	static const uint16_t left[] = { 0x46, 0x0001, 0x7F };
	static const uint16_t still[] = { 0x46, 0x0012, 0x7F };
	static const uint16_t alone[] = { 0x46, 0x0022, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	// Low nibble != 1: overlay 0, scrolling right (+14).
	Start(&ctx, &g, right);
	display.flags = AA_DF_LAYER_1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(port_trace.overlays == 1 && port_trace.overlay == 0);
	CHECK(scene.scroll_dx == 14 && (scene.flags15 & 2));
	CHECK(ctx.pc == right + 2);
	// BG2 on, BG3 left alone, and the layer's scroll zeroed.
	CHECK((display.flags & AA_DF_LAYER_2) && (display.flags & AA_DF_LAYER_1));
	CHECK(display.layer2_x == 0 && display.layer2_y == 0);
	// 0x0202BC30: the overlay kept through the next load, and picture
	// 0x42 (table bit 24, the speed lines) starts BG3's scroll there
	// (0x0201D674); any other picture does not.
	CHECK(scene.flags15 & 4);
	AaScene_SetPicture(&scene, 6);
	CHECK(!scene.scrolling);
	AaScene_SetPicture(&scene, 0x42);
	CHECK(scene.scrolling);
	// 0x0201D4A4: a load puts BG3's offsets at 8 -- but not 0x4A/0x4B's.
	display.layer1_x = display.layer1_y = 0x55;
	AaScene_PictureShow(&g, 0x4A);
	CHECK(display.layer1_x == 0x55 && display.layer1_y == 0x55);
	AaScene_PictureShow(&g, 0x42);
	CHECK(display.layer1_x == 8 && display.layer1_y == 8);
	// 0x0201F62C: BG3's offset goes on by +0x24 a frame, nine bits.
	{
		unsigned k;

		display.layer1_x = 8;
		AaFrame_Scroll(&g);
		CHECK(display.layer1_x == 22);
		for (k = 1; k < 40u; ++k)
			AaFrame_Scroll(&g);
		CHECK(display.layer1_x == ((8u + 14u * 40u) & 0x1FFu));
		CHECK(scene.scrolling);
	}

	// Low nibble == 1: the other overlay, scrolling the other way.
	Start(&ctx, &g, left);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(port_trace.overlays == 1 && port_trace.overlay == 1);
	CHECK(scene.scroll_dx == -14);

	// Bit 4: no scroll at all.
	Start(&ctx, &g, still);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(scene.scroll_dx == 0 && !(scene.flags15 & 2));

	// Bit 5: **and the layer below goes**, which is the only time an
	// overlay has nothing behind it.
	Start(&ctx, &g, alone);
	display.flags = AA_DF_LAYER_1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK((display.flags & AA_DF_LAYER_2) && !(display.flags & AA_DF_LAYER_1));
}

static void test_scroll_and_blend(void)
{
	static const uint8_t no_animations[0x10000];
	static const uint16_t s[] = { 0x1D, 0x0102, 0x1D, 0x0201, 0x7F };
	static const uint16_t u[] = { 0x1D, 0x0003, 0x1D, 0x0304, 0x7F };
	static const uint16_t in[] = { 0x31, 3, 1, 0x7F };
	static const uint16_t out[] = { 0x31, 4, 2, 0x7F };
	static const uint16_t out_object[] = { 0x31, 0x9504, 2, 0x7F };
	AaCtx ctx;
	AaGlobals g;
	unsigned wide, narrow;

	for (wide = 0; wide < AA_PICTURES && !(aa_picture_flags[wide] & 0xF); ++wide)
		;
	for (narrow = 0; narrow < AA_PICTURES && (aa_picture_flags[narrow] & 0xF); ++narrow)
		;
	CHECK(wide < AA_PICTURES && narrow < AA_PICTURES);

	Start(&ctx, &g, s);
	scene.picture = (uint16_t) wide;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(scene.scrolling == 1 && scene.scroll_dx == 2 && scene.scroll_dy == -1 && ctx.pc == s + 4);
	Start(&ctx, &g, u);
	scene.picture = (uint16_t) narrow;
	scene.scrolling = 1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(scene.scrolling == 0 && scene.scroll_dx == -3 && scene.scroll_dy == 4);

	// In: from level 16 (all background) down; out: from 0 up, ending hidden.
	Start(&ctx, &g, in);
	the_character.flags = AA_OF_LIVE | AA_OF_FADE_OUT | AA_OF_FADE_HIDE;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == in + 3 && (the_character.flags & AA_OF_FADING));
	CHECK(!(the_character.flags & (AA_OF_FADE_OUT | AA_OF_FADE_HIDE)));
	CHECK(g.fade_step == 0x10 && g.fade_period == 1 && g.fade_counter == 0);
	CHECK(display.blend_control == 0x0940 && display.blend_alpha == 0x1000);
	g.fade_counter = 5;                     // asked again while it runs: nothing
	g.fade_step = 9;
	ctx.pc = in;
	ctx.trap_op = 0;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(g.fade_counter == 5 && g.fade_step == 9);

	Start(&ctx, &g, out);
	the_character.flags = AA_OF_LIVE;
	AaVm_Run(&ctx, &g, &idle);
	CHECK((the_character.flags & AA_OF_FADING) && (the_character.flags & AA_OF_FADE_OUT));
	CHECK((the_character.flags & AA_OF_FADE_HIDE) && g.fade_step == 0 && g.fade_period == 2);
	CHECK(display.blend_alpha == 0x0010);

	// Nothing on a black screen, nor for an object that is not there.
	Start(&ctx, &g, out);
	the_character.flags = AA_OF_LIVE;
	display.brightness = 0x10;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(!(the_character.flags & AA_OF_FADING) && ctx.pc == out + 3);
	Start(&ctx, &g, out);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(!(the_character.flags & AA_OF_FADING) && display.blend_control == 0);

	// An object by its ID.
	Start(&ctx, &g, out_object);
	port_pair_animations = no_animations;
	CHECK(AaAnim_Object(&g, 0x95, 0) != 0);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(AaAnim_Find(&g, 0x95)->flags & AA_OF_FADE_OUT);
	CHECK(!(the_character.flags & AA_OF_FADING));
}

// Opcodes 13 and 14: the court-record item's icon window.
static void test_icon_window(void)
{
	static const uint16_t t[] = { 0x13, 0x0025, 0x7F };
	static const uint16_t u[] = { 0x14, 0x7F };
	static const uint16_t v[] = { 0x13, 0x0125, 0x7F };
	AaCtx ctx;
	AaGlobals g;
	unsigned frames, shown = 0;

	// The opcode parks the script (run state 3) and asks for the window. The
	// machine loads the icon and grows the box 0 to 8, a step a frame; the
	// icon's sprite appears when the box is full. The script runs again from
	// run state 4, and the opcode lets it past after 16 counted frames.
	Start(&ctx, &g, t);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.run_state == 3 && ctx.icon_item == 0x25 && ctx.icon_style == 0);
	CHECK(port_trace.effects == 1 && port_trace.effect[0] == 0x33 && ctx.pc == t);
	frames = 0;
	while (ctx.pc == t && frames < 100) {
		++frames;
		if (ctx.run_state == 0 || ctx.run_state == 4)
			AaVm_Run(&ctx, &g, &idle);      // the gate script_run applies
		AaFrame_IconWindow(&ctx, &g);
		if (frames == 1) {
			CHECK(port_trace.icon_loads == 1 && port_trace.icon_item == 0x25);
			CHECK(port_trace.icon_style == 0 && ctx.run_state == 4);
			CHECK(ctx.icon_phase == 3 && ctx.icon_level == 1);
		}
		if (ctx.icon_phase == 1 && !shown)
			shown = frames;
	}
	CHECK(shown == 9 && port_trace.icon_shown == 1 && ctx.icon_level == 8);
	CHECK(frames == 17 && ctx.pc == t + 2);

	// 14 shrinks it away: the script is parked (run state 1, then 2) for the
	// eight frames back down and the corners are cleared, and only then does
	// the opcode count its 16.
	Start(&ctx, &g, u);
	ctx.icon_phase = 1;
	ctx.icon_level = 8;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.run_state == 1 && ctx.pc == u && port_trace.effect[0] == 0x33);
	frames = 0;
	while (ctx.pc == u && frames < 100) {
		++frames;
		if (ctx.run_state == 0 || ctx.run_state == 4)
			AaVm_Run(&ctx, &g, &idle);
		AaFrame_IconWindow(&ctx, &g);
		if (frames == 1)
			CHECK(ctx.icon_phase == 4 && ctx.icon_level == 7 && !port_trace.icon_shown);
		if (frames == 9)
			CHECK(ctx.icon_phase == 2 && ctx.icon_level == 0 && ctx.run_state == 0 &&
			      port_trace.icon_corners == 1);
	}
	CHECK(frames == 25 && ctx.pc == u + 1);

	// A high byte of 1 is the window that grows from the right.
	Start(&ctx, &g, v);
	AaVm_Run(&ctx, &g, &idle);
	AaFrame_IconWindow(&ctx, &g);
	CHECK(ctx.icon_style == 1 && ctx.icon_phase == 5 && port_trace.icon_style == 1);
	CHECK(port_trace.icon_box_style == 1 && port_trace.icon_box_clears == 1);

	// Game state 10 puts the window away itself: the machine steps aside and
	// loads the icon again when that state is over.
	g.state = 10;
	AaFrame_IconWindow(&ctx, &g);
	CHECK(ctx.run_state == 6);
	g.state = 3;
	AaFrame_IconWindow(&ctx, &g);
	CHECK(ctx.run_state == 5);
	AaFrame_IconWindow(&ctx, &g);
	CHECK(ctx.run_state == 4 && port_trace.icon_shown == 1 && port_trace.icon_loads == 2);
}

// Opcode 1A: the character's slide on and off.
static void test_slide(void)
{
	static const uint8_t no_animations[0x10000];
	static const uint16_t t[] = { 0x1A, 0, 0, 0x0102, 7, 0x7F };
	static const uint16_t u[] = { 0x1A, 1, 1, 0x0102, 7, 0x7F };
	AaCtx ctx;
	AaGlobals g;
	unsigned frames;
	int x0, placed = 0;

	// It yields one frame, then fills the block and goes on. Kind 0 = arg1
	// doubled plus bit 0 of arg2; the counter starts at 0.
	Start(&ctx, &g, t);
	port_pair_animations = no_animations;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t && slide.running == 0);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t + 5 && slide.running == 0 && ctx.trap_op == 0x7F + 1);
	CHECK(slide.kind == 0 && slide.character == 0x102 && slide.slot == 7);
	CHECK(slide.counter == 0 && slide.limit == 0x1F && port_trace.slide_graphics == 1);

	// Wait: arg2 is zero here, so nothing runs. With arg2 = 1 the counter
	// starts at 0x1E and counts down, and kind is 3.
	Start(&ctx, &g, u);
	port_pair_animations = no_animations;
	AaVm_Run(&ctx, &g, &idle);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(slide.kind == 3 && slide.running == 1 && slide.counter == 0x1E);

	// The character moves by the profile every frame, is dropped at x 0x166
	// on counter 0x0F, and the slide ends when the counter runs below zero.
	the_character.flags = AA_OF_LIVE;
	the_character.x = 0x80;
	x0 = the_character.x;
	// An opcode 3E armed through the slide, and the strip's bits of the
	// context's second word set: the end clears the second word's alone
	// (0x02017EC4), and 3F stays armed.
	ctx.flags |= AA_CF_BITS79;
	ctx.flags4 |= AA_CF4_STRIP_BLACK | AA_CF4_STRIP_WHITE;
	for (frames = 0; slide.running && frames < 200; ++frames) {
		int before = slide.counter;

		AaAnim_Slide(&the_character, &g);
		if (before == 0x0F)
			placed = the_character.x == 0x166 && g.anim_idle == 7 && g.anim_talk == 7;
		AaFrame_SlideStep(&ctx, &g);
	}
	CHECK(frames == 0x1F && slide.counter < 0 && placed);
	// Both directions land the character on the default x, 0x80: the drop
	// and the profile's remaining steps add up to it.
	CHECK(the_character.x == 0x80 && x0 == 0x80);
	CHECK((ctx.flags & AA_CF_BITS79) == AA_CF_BITS79 && ctx.flags4 == 0);
	ctx.flags &= ~AA_CF_BITS79;

	// Kind 0 counts up to the limit instead.
	Start(&ctx, &g, t);
	port_pair_animations = no_animations;
	AaVm_Run(&ctx, &g, &idle);
	AaVm_Run(&ctx, &g, &idle);
	slide.running = 2;                      // any non-zero with bit 0 clear
	the_character.flags = AA_OF_LIVE;
	the_character.x = 0x200;
	for (frames = 0; slide.running && frames < 200; ++frames) {
		AaAnim_Slide(&the_character, &g);
		AaFrame_SlideStep(&ctx, &g);
	}
	CHECK(frames == 0x1F && slide.counter == 0x1F && the_character.x == 0x80);
}

// The frame's object pass (sub_02020B1C).
static void test_object_pass(void)
{
	static uint8_t anims[0x2000];
	AaCtx ctx;
	AaGlobals g;
	AaObject *a, *b;
	unsigned i, draws;
	uint16_t rng;

	for (i = 0; i < sizeof anims; i += 4) {         // a frame that loops
		anims[i + 2] = AA_FRAME_LOOP;
		anims[i + 3] = 0;
	}
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	port_pair_animations = anims;
	g.byte37 = 1;

	// Nothing happens while the gate is clear.
	g.byte37 = 0;
	CHECK(AaAnim_Object(&g, 0x45, 0) != 0);
	objects[AA_OBJECTS - 1].picture = 0x99;
	scene.picture = 0x11;
	AaAnim_Pass(&g, 0x11);
	CHECK(AaAnim_Find(&g, 0x45) != 0);
	g.byte37 = 1;

	// An object whose background has gone is removed; one of the high IDs is
	// judged against the caller's picture instead.
	AaAnim_Pass(&g, 0x11);
	CHECK(AaAnim_Find(&g, 0x45) == 0);
	CHECK(AaAnim_Object(&g, 0x95, 0) != 0);         // 0x95 is in 0x90-0xB7
	AaAnim_Find(&g, 0x95)->picture = 0x11;
	scene.picture = 0x22;
	AaAnim_Pass(&g, 0x11);                          // the caller's picture agrees
	CHECK(AaAnim_Find(&g, 0x95) != 0);
	AaAnim_Pass(&g, 0x22);                          // now it does not
	CHECK(AaAnim_Find(&g, 0x95) == 0);

	// **The gavel's hammer**, as the script puts it up: made over the
	// courtroom (6), then the glow asked for (0x1B). The frame's call
	// skips the pass while the picture is asked for, then keeps the
	// hammer for the picture before (6) -- and steps it, as any object.
	scene.picture = 6;
	CHECK((a = AaAnim_Object(&g, 0x95, 0)) != 0);
	scene.picture_before = scene.picture;           /* opcode 1B */
	scene.picture = 0x1B;
	scene.picture_changed = 1;
	AaAnim_Frame(&g);
	CHECK(AaAnim_Find(&g, 0x95) == a);
	CHECK(a->passed == 0);                          /* not on the screen yet */
	scene.picture_changed = 0;                      /* the picture loaded */
	a->timer = 0;
	a->flags |= AA_OF_PLAYING;
	AaAnim_Frame(&g);
	CHECK(AaAnim_Find(&g, 0x95) == a && a->timer != 0);
	CHECK(a->passed == 1);
	scene.picture_before = 0x1B;                    /* the next 1B */
	scene.picture = 8;
	AaAnim_Frame(&g);
	CHECK(AaAnim_Find(&g, 0x95) == 0);

	// The list's order: highest priority first, oldest first among equals.
	// The jitter draws two random numbers an object, so the order shows in
	// the generator's state.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	port_pair_animations = anims;
	g.byte37 = 1;
	g.rng = AA_RNG_SEED;
	a = AaAnim_Object(&g, 0x01, 0);                 // both are jitter IDs
	b = AaAnim_Object(&g, 0x02, 0);
	CHECK(a && b && a->order < b->order);
	a->picture = b->picture = scene.picture;
	rng = g.rng;
	AaAnim_Pass(&g, scene.picture);
	CHECK(g.rng != rng);                            // four draws happened
	CHECK(a->jitter == 1 && b->jitter == 1);
	CHECK(a->aux == 0x80 && b->aux == 0x80);        // each saved its x

	// The jitter parks itself after 0x1E frames.
	for (i = 0; i < 0x40; ++i)
		AaAnim_Pass(&g, scene.picture);
	CHECK(a->jitter == 0x28 && b->jitter == 0x28);

	// A room object is not ported and says so.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	port_pair_animations = anims;
	g.byte37 = 1;
	a = AaAnim_Object(&g, 0x45, 0);
	CHECK(a != 0);
	a->id = 0x0E;                                   // 0x0D-0x13: a room's
	AaAnim_Pass(&g, scene.picture);
	CHECK(g.pass_trap == 1);

	// The character is never removed by the picture test, whatever it is.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	port_pair_animations = anims;
	g.byte37 = 1;
	AaAnim_Character(&the_character, &g, 0x0102, 7);
	CHECK((the_character.flags & AA_OF_LIVE) && the_character.prio == 1);
	scene.picture = 0x33;
	the_character.picture = 0x44;
	for (draws = 0; draws < 4; ++draws)
		AaAnim_Pass(&g, 0x55);
	CHECK(the_character.flags & AA_OF_LIVE);
}

// The script's own sprites: opcodes 39, 3A, 3B, 3C, 3D, 40 and 4B.
static void test_script_sprites(void)
{
	static const uint16_t up[]   = { 0x39, 0x0101, 0x7F };
	static const uint16_t down[] = { 0x39, 0x0100, 0x7F };
	static const uint16_t place[] = { 0x3A, 1, 0x1234, 0x5678, 0x7F };
	static const uint16_t busy[] = { 0x3B, 0x0122, 0x3344, 0x3D, 0x0100, 0x7F };
	static const uint16_t flip[] = { 0x4B, 1, 3, 0x7F };
	static const uint16_t odd[]  = { 0x39, 0x1F01, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	// Up: a free record is taken, the art is fetched to the VRAM cursor,
	// which then moves on, and the OAM entry is 0x29 above the record's.
	Start(&ctx, &g, up);
	ctx.vram = 0x1000;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == up + 2 && scene.sprite[0].id == 1);
	CHECK(port_trace.sprite_arts == 1 && port_trace.sprite_art_dest == 0x1000);
	CHECK(port_trace.sprite_art_offset == aa_sprite_art[1].offset);
	CHECK(port_trace.sprite_art_size == aa_sprite_art[1].size);
	CHECK(scene.sprite[0].oam == 0x29 && port_trace.sprite_oam_slot == 0x29);
	CHECK(scene.sprite[0].attr0 == aa_sprite_art[1].attr0);
	CHECK(scene.sprite[0].attr2 == ((0x1000 >> 7) + 0x6800));
	CHECK(ctx.vram == 0x1000 + ((aa_sprite_art[1].size + 0x7F) & ~0x7Fu));

	// Its place: nine bits of x, a byte of y, the rest of the words kept.
	Start(&ctx, &g, place);
	scene.sprite[0].id = 1;
	scene.sprite[0].attr0 = 0xAA00;
	scene.sprite[0].attr1 = 0xC000;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(scene.sprite[0].attr1 == (0xC000 | 0x034));
	CHECK(scene.sprite[0].attr0 == (0xAA00 | 0x78) && ctx.pc == place + 4);

	// 4B is the flip pair, bits 12 and 13.
	Start(&ctx, &g, flip);
	scene.sprite[0].id = 1;
	scene.sprite[0].attr1 = 0xC123;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(scene.sprite[0].attr1 == 0xF123 && scene.sprite[0].byte2 == 0);

	// 3B marks it busy and 3D waits while it is.
	Start(&ctx, &g, busy);
	scene.sprite[0].id = 1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == busy + 3 && (scene.sprite[0].flags & AA_SPF_BUSY));
	CHECK(scene.sprite[0].byte4 == 0x22 && scene.sprite[0].byte3 == 0x33);
	CHECK(scene.sprite[0].byte6 == 0x44 && scene.sprite[0].byte7 == 0);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == busy + 3);              // still waiting
	scene.sprite[0].flags &= (uint8_t) ~AA_SPF_BUSY;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == busy + 5);

	// Down only hides it; up again puts its words back without fetching art.
	Start(&ctx, &g, down);
	scene.sprite[0].id = 1;
	AaVm_Run(&ctx, &g, &idle);
	CHECK((scene.sprite[0].flags & AA_SPF_HIDDEN) && port_trace.sprite_arts == 0);
	Start(&ctx, &g, up);
	scene.sprite[0].id = 1;
	scene.sprite[0].flags = AA_SPF_HIDDEN;
	scene.sprite[0].oam = 0x2A;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(port_trace.sprite_arts == 0 && port_trace.sprite_oam_slot == 0x2A);
	CHECK(!(scene.sprite[0].flags & AA_SPF_HIDDEN));

	// 40 hides ID 0x1F in its record (0x0202BF64: 0x200 into +0x8), so
	// the sprites' pass keeps its entry hidden frame after frame. Hiding
	// the entry alone, the next pass put the evidence examine's mark back.
	{
		static const uint16_t t[] = { 0x40, 0x7F };
		unsigned hidden;

		Start(&ctx, &g, t);
		scene.sprite[2].id = 0x1F;
		scene.sprite[2].attr0 = 0x0040;         // shown, at y 0x40
		ctx.flags = AA_CF_BIT10;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(scene.sprite[2].attr0 == 0x200);
		CHECK(!(ctx.flags & AA_CF_BIT10) && ctx.pc == t + 1);
		// The rest free, so each pass hides all eight entries: sixteen in
		// two passes only if the mark's stays hidden as well.
		{
			unsigned i;

			for (i = 0; i < AA_SCRIPT_SPRITES; ++i)
				if (i != 2)
					scene.sprite[i].id = AA_SPRITE_FREE;
		}
		hidden = port_trace.sprites_hidden;
		ctx.flags &= ~AA_CF_FIXED_SPEED;
		AaSprite_Pass(&ctx, &g);
		AaSprite_Pass(&ctx, &g);
		CHECK(port_trace.sprites_hidden == hidden + 2u * AA_SCRIPT_SPRITES);
	}

	// ID 0x1F (the evidence examine's mark) goes up as any other does
	// (sub_02028F38: its attr words are the table's by ID).
	Start(&ctx, &g, odd);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.trap_op != 0x39 + 1 && ctx.pc == odd + 2);   // the 0x7F stop's trap, not 39's
	CHECK(AaSprite_Find(&g, 0x1F) != 0);
}

// Opcode 65 (the touch screen's controls) and sub-command 66 (a background
// put up at once).
static void test_controls_and_66(void)
{
	static const uint16_t t[] = { 0x65, 0, 1, 0x65, 1, 1, 0x65, 2, 1, 0x65, 0, 0, 0x7F };
	static const uint16_t u[] = { 0x6B, 3, 0, 0, 0x69, 0x0062, 0x0266, 0x7F };
	static const uint16_t v[] = { 0x6B, 1, 0, 0, 0x69, 0x0062, 0x0266, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	Start(&ctx, &g, t);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.trap_op == 0x7F + 1 && ctx.pc == t + 12);
	CHECK(port_trace.controls == 4 && port_trace.control_arts == 3);
	CHECK(port_trace.control_which == 0 && port_trace.control_on == 0);
	CHECK(g.byte240 == 0x00);               // the last pair, a nibble each

	{
		static const uint16_t third[] = { 0x65, 2, 1, 0x7F };

		Start(&ctx, &g, third);
		AaVm_Run(&ctx, &g, &idle);
	}
	CHECK(g.byte240 == 0x21 && port_trace.control_which == 2);
	CHECK(port_trace.control_x == 0x30 && port_trace.control_y == 0x90);
	CHECK(port_trace.control_art == 1 && port_trace.control_on == 1);

	// Sub-command 66 with 3: picture 0x0C loaded and shown at once.
	Start(&ctx, &g, u);
	ctx.mode = 0x63;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(port_trace.pictures_now == 1 && port_trace.picture_now == 0x0C);
	CHECK(port_trace.picture_shows == 1 && port_trace.picture_show == 0x800C);
	CHECK(ctx.mode == 0x63 && ctx.pc == u + 7);

	// With 1 it pastes the fixed block instead of loading anything.
	Start(&ctx, &g, v);
	ctx.mode = 0x63;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(port_trace.picture_blocks == 1 && port_trace.pictures_now == 0);
	CHECK(port_trace.picture_show == 0x8000);
}

// Opcode 34: the court record's screen asked to go away.
static void test_record_away(void)
{
	static const uint16_t t[] = { 0x34, 0x7F };
	AaCtx ctx;
	AaGlobals g;

	// It asks once and then waits, never stepping the pointer.
	Start(&ctx, &g, t);
	AaVm_Run(&ctx, &g, &idle);
	CHECK(touch.request == 0x15 && ctx.pc == t && (ctx.scratch & 0xFF) == 1);
	touch.busy_word = 1;                    // the screen took it up
	touch.request = 0;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.pc == t && touch.request == 0 && ctx.trap_op == 0);

	// The screen going idle without moving the script is the port's own
	// fault, and says so rather than spinning as the original would.
	touch.busy_word = 0;
	AaVm_Run(&ctx, &g, &idle);
	CHECK(ctx.trap_op == 0x34 + 1 && ctx.pc == t);
}


// Game state 4, the investigation, and the per-section room code it
// runs (src/aa_section.c): every sub-state, and the tree interpreter
// against a tree of its own and against the baked ones.
static void test_investigation(void)
{
	static const AaPad start_key = { 0, AA_KEY_START };
	static const AaPad r_key = { 0, AA_KEY_R };
	static const AaPad l_key = { 0, AA_KEY_L };
	AaCtx ctx;
	AaGlobals g;
	unsigned i, count;
	int wide_scene = -1;

	// -- the interpreter on a tree of its own: TEST, then MSG in the
	// then-branch, CLEAR and SPOTS in the else.
	{
		static const uint8_t tree[] = {
			AA_SEC_TEST, 0, 5, 5, 0,        /* if flag(0, 5), 5 bytes then */
			AA_SEC_MSG, 0x82, 0x00, 0x40,
			AA_SEC_END,
			AA_SEC_CLEAR,
			AA_SEC_SPOTS, 3, 0,
			AA_SEC_MUSIC, 0x0C,
			AA_SEC_SETFLAG, 2, 0x6D, 1,
			AA_SEC_END,
		};
		static const uint8_t bad[] = { 0x7F };

		StartBig(&ctx, &g);
		g.spot_table = 9;
		CHECK(AaSection_Run(&ctx, &g, tree) == 1);
		CHECK(g.spot_table == 3);               // the else-branch
		CHECK(port_trace.music_starts == 1 && port_trace.music_number == 0x0C);
		CHECK(AaGlobals_Flag(&g, 2, 0x6D) == 1);
		CHECK(!AaGlobals_Flag(&g, 0, 0x40) && ctx.message == 0x81);
		AaGlobals_FlagSet(&g, 0, 5, 1);
		g.spot_table = 9;
		port_trace.music_starts = 0;
		sound.state = AA_MUS_PLAYING;
		CHECK(AaSection_Run(&ctx, &g, tree) == 1);
		CHECK(g.spot_table == 9);               // the then-branch: untouched
		CHECK(AaGlobals_Flag(&g, 0, 0x40) == 1);        // sub_02028878's flag
		CHECK(ctx.message == 0x82);                     // and its go-to
		CHECK(sound.state & AA_MUS_STOP_PENDING);       // and the music stopped
		CHECK(port_trace.music_starts == 0);
		CHECK(AaSection_Run(&ctx, &g, bad) == 0);
	}

	// -- the baked trees, against the ROM's own routines. (The test
	// section holds three messages, so the branches taken are the ones
	// that do not go to one; the go-to itself is checked above.)
	//
	// sec01_b room 1 (0x02031BC8, case 1): flag 0x41 set plays music
	// 0x0C and installs the table of 0xF0 bytes -- twelve hotspots.
	// sec01_b room 0 with flags 0x53 and 0x4F set: the 100-byte table
	// (five), nothing else. Room 0 with 0x53 clear, 0x48 and 0x4A set:
	// character 0x14 with slot 0x8C, music 0x19, the same five.
	StartBig(&ctx, &g);
	g.section = 1;
	AaGlobals_FlagSet(&g, 0, 0x41, 1);
	CHECK(AaSection_Room(&ctx, &g, 1, 1) == 1);
	CHECK(ctx.message == 0x81 && port_trace.music_starts == 1
	      && port_trace.music_number == 0x0C);
	CHECK(AaSpot_Table(g.spot_table, &count) != 0 && count == 12);
	CHECK(g.spot_table == 5);                       // what spot_test leans on
	StartBig(&ctx, &g);
	AaGlobals_FlagSet(&g, 0, 0x53, 1);
	AaGlobals_FlagSet(&g, 0, 0x4F, 1);
	CHECK(AaSection_Room(&ctx, &g, 1, 0) == 1);
	CHECK(ctx.message == 0x81 && port_trace.music_starts == 0);
	CHECK(AaSpot_Table(g.spot_table, &count) != 0 && count == 5);
	StartBig(&ctx, &g);
	AaGlobals_FlagSet(&g, 0, 0x48, 1);
	AaGlobals_FlagSet(&g, 0, 0x4A, 1);
	CHECK(AaSection_Room(&ctx, &g, 1, 0) == 1);
	CHECK(port_trace.music_starts == 1 && port_trace.music_number == 0x19);
	CHECK(g.anim_talk == 0x8C && g.anim_idle == 0x8C && g.character_shown == 1);
	CHECK(the_character.character == 0x14);
	CHECK(AaSpot_Table(g.spot_table, &count) != 0 && count == 5);
	// A section with no investigation, or a room past the table, is
	// nothing rather than somebody else's room.
	CHECK(AaSection_Room(&ctx, &g, 2, 0) == 0);
	CHECK(AaSection_Room(&ctx, &g, 1, 6) == 0);
	// sec03_c room 4: nothing until flag 0x70, then the 100-byte table
	// once, and flag 0x71 says it has happened.
	StartBig(&ctx, &g);
	g.spot_table = AA_SPOT_NONE;
	CHECK(AaSection_Frame(&ctx, &g, 3, 4) == 1 && g.spot_table == AA_SPOT_NONE);
	AaGlobals_FlagSet(&g, 0, 0x70, 1);
	CHECK(AaSection_Frame(&ctx, &g, 3, 4) == 1);
	CHECK(g.spot_table != AA_SPOT_NONE && AaGlobals_Flag(&g, 0, 0x71));
	CHECK(AaSpot_Table(g.spot_table, &count) != 0 && count == 5);
	CHECK(AaSection_Frame(&ctx, &g, 1, 0) == 1);   // the shared bx lr

	// -- the A routine: rooms, Talk records, the start room.
	StartBig(&ctx, &g);
	CHECK(AaSection_Enter(&g, 2) == 0);             // no investigation
	CHECK(AaSection_Enter(&g, 1) == 1);
	CHECK(g.room_index == 0);                       // sec01_a: room 0
	CHECK(g.room[0][0] == 9 && g.room[0][1] == 0xFF && g.room[0][4] == 1);
	CHECK(g.room[6][0] == 0);                       // past the six: zero
	CHECK(scene.talk[0][0] != 0xFF);                // records copied in
	CHECK(AaSection_Enter(&g, 3) == 1 && g.room_index == 2);
	CHECK(AaSection_Enter(&g, 5) == 1 && g.room_index == 6);

	// -- sub_02035138, the scene folded to a place, against the map:
	// from section 5 on the room index *is* the place, so the fold of
	// a room's scene must be the Move screen's fold of its index.
	for (i = 5; i <= 15; i += 2) {
		const AaRoomSection *sec = &aa_room_sections[i];
		unsigned r;

		for (r = 0; r < sec->count; ++r) {
			const AaRoom *room = &aa_rooms[sec->first + r];

			if (room->scene == AA_ROOM_NONE)
				continue;
			StartBig(&ctx, &g);
			AaSection_Enter(&g, i);
			g.room_index = (uint8_t) r;
			g.state = 4;
			g.sub_state = 5;
			ctx.halt = 1;
			AaState_Run(&ctx, &g, &idle);           // [5]'s first frame marks it seen
			CHECK(g.place[AaRoom_Location(r)] == 1);
			if (room->pan == 1 && wide_scene < 0)
				wide_scene = room->scene;
		}
	}
	CHECK(wide_scene >= 0);

	// -- [0]: entering the investigation.
	StartBig(&ctx, &g);
	g.section = 1;
	g.state = 4;
	g.sub_state = 0;
	g.flags1 = 0xFFFF;
	touch.restore_cursor = 1;
	AaState_Run(&ctx, &g, &idle);
	CHECK(!g.state_trap);
	CHECK(port_trace.oam_clears == 1 && port_trace.display_presets == 8);
	CHECK(port_trace.text_layers == 1 && port_trace.transfers == 2);
	CHECK(port_trace.scene_texts == 1 && port_trace.scene_text_part == 1);
	CHECK(g.room_index == 0 && g.room[0][0] == 9);
	CHECK(port_trace.pictures_now == 1 && port_trace.picture_now == 9);
	CHECK(port_trace.picture_shows == 2 && scene.picture == 0xFFF);
	CHECK(touch.request == 0x42);                   // section 1's menu
	CHECK(g.flags1 == 0 && touch.restore_cursor == 0);
	// globals[0x24] = 1 and ctx[0x2D] = 1, and then sub_0201C4B0(3)
	// takes both down again until the slide in arrives -- the same
	// order the original has them in.
	CHECK(g.script_on == 0 && ctx.window_shown == 0);
	CHECK(ctx.halt == AA_HALT_SLIDE_IN && display.text_scroll_y == AA_WINDOW_AWAY);
	CHECK(ctx.message == 0x80);                     // the go-to, after +0x4A = 0xFFFF
	CHECK(g.fade_kind == 1 && display.brightness == 0x10 && g.lives == 5);
	CHECK(g.state == 4 && g.sub_state == 1 && g.state_b2 == 0);
	CHECK(g.scene_start_partial == 0);
	CHECK(display.flags & AA_DF_TEXT_LAYER);
	// Section 11 turns the text layer off at the end.
	StartBig(&ctx, &g);
	g.section = 11;
	g.state = 4;
	g.sub_state = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(!g.state_trap && touch.request == 0x42 && g.room_index == 6);
	CHECK(!(display.flags & AA_DF_TEXT_LAYER));
	StartBig(&ctx, &g);
	g.section = 3;
	g.state = 4;
	g.sub_state = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(!g.state_trap && touch.request == 0x0D && g.room_index == 2);
	// A section with no investigation traps rather than running on.
	StartBig(&ctx, &g);
	g.section = 2;
	g.state = 4;
	g.sub_state = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_trap);

	// -- [1]: the two keys under the first gate (the script waiting).
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 1;
	ctx.halt = 3;                                   // still running
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4 && port_trace.effects == 0); // not waiting: nothing
	ctx.flags |= AA_CF_IN_WAIT;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 7 && g.return_state == 0x0104 && port_trace.effect[0] == 0x31);
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 1;
	ctx.flags |= AA_CF_IN_WAIT;
	g.flags1 = AA_GF1_BIT4;                         // both keys behind one flag here
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4);
	AaState_Run(&ctx, &g, &start_key);
	CHECK(g.state == 4);
	g.flags1 = 0;
	AaState_Run(&ctx, &g, &start_key);
	CHECK(g.state == 10 && port_trace.state_saves == 1);
	// The second gate: the script idle, the box away, the countdown out.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 1;
	ctx.halt = 1;
	g.script_on = 0;
	ctx.window_shown = 0;
	g.byte244 = 2;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4 && g.byte244 == 1);
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4 && g.byte244 == 0);
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 7 && g.return_state == 0x0104);
	// A fade, or a busy touch screen, has the frame.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 1;
	ctx.flags |= AA_CF_IN_WAIT;
	g.fade_kind = 1;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4);
	g.fade_kind = 0;
	touch.busy_word = 1;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4);

	// -- [1] and [3]: the pan. A wide room at rest 0, L, and the view
	// slides right; the wait ends at 0x100 and the idle state returns.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 1;
	ctx.halt = 1;
	g.script_on = 0;
	ctx.window_shown = 0;
	scene.picture = 1;                              // not a wide picture
	AaState_Run(&ctx, &g, &l_key);
	CHECK(g.sub_state == 1 && !scene.scrolling);
	scene.picture = (uint16_t) wide_scene;
	scene.scroll_x = 7;                             // not at a rest position
	AaState_Run(&ctx, &g, &l_key);
	CHECK(g.sub_state == 1 && !scene.scrolling);
	scene.scroll_x = 0;
	AaState_Run(&ctx, &g, &l_key);
	CHECK(g.sub_state == 3 && scene.scrolling && scene.scroll_dx == 6);
	CHECK(port_trace.effect[0] == 0x2B && g.return_state == 0x0104);
	CHECK(g.ui_bytec == 3);
	// [3] waits while the view is between rests (the renderer moves it).
	scene.scroll_x = 0x60;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 3 && g.state_b2 == 0);
	scene.scroll_x = 0x80;                          // the 384-wide rest: not this room's
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 3 && g.state_b2 == 0);
	scene.scroll_x = 0x100;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 3 && g.state_b2 == 1 && g.ui_bytec == 1);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 4 && g.sub_state == 1 && g.state_b2 == 0);
	// From the far rest the pan runs back, at -6.
	scene.scroll_x = 0x100;
	scene.scrolling = 0;
	AaState_Run(&ctx, &g, &l_key);
	CHECK(g.sub_state == 3 && scene.scroll_dx == -6);
	// The one barred room: scene 0x73 in section 0x12 with flag 0x45.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 1;
	ctx.halt = 1;
	g.script_on = 0;
	ctx.window_shown = 0;
	g.section = 0x12;
	scene.picture = 0x73;
	AaGlobals_FlagSet(&g, 0, 0x45, 1);
	AaState_Run(&ctx, &g, &l_key);
	CHECK(g.sub_state == 1);

	// -- [4]: wait for the halt.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 4;
	ctx.halt = 3;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 4);
	ctx.halt = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 1);

	// -- [5]: a room entered over two frames.
	StartBig(&ctx, &g);
	g.section = 1;
	AaSection_Enter(&g, 1);
	g.room_index = 1;                               // scene 0 -- and RoomDetail's flag 0x49
	g.state = 4;
	g.sub_state = 5;
	ctx.halt = 3;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 0 && port_trace.pictures_now == 0); // the script must halt first
	ctx.halt = 1;
	sound.state = AA_MUS_STOP_PENDING;
	sound.track = 5;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 1 && port_trace.pictures_now == 1 && port_trace.picture_now == 0);
	CHECK(sound.track == 0xFE && sound.volume == 0x7F);    // sub_020259A0
	CHECK(g.place[0] == 1);                         // sub_02035138(0) is 0
	CHECK(port_trace.picture_shows == 0);           // not yet shown
	AaGlobals_FlagSet(&g, 0, 0x49, 1);
	AaGlobals_FlagSet(&g, 0, 0x41, 1);              // the tree's music branch
	the_character.flags = AA_OF_LIVE;
	g.character_shown = 1;
	AaState_Run(&ctx, &g, &idle);
	CHECK(port_trace.scene_pastes == 1 && port_trace.scene_paste == 3);
	CHECK(port_trace.picture_shows == 1 && port_trace.picture_show == 0 && scene.picture == 0);
	CHECK(port_trace.sprites_hidden == 8 && port_trace.sprite_hidden == 45);
	CHECK(port_trace.sprite_places == 4 && port_trace.sprite_place_slot == 52);
	CHECK(port_trace.sprite_place_attr[0] == 0x40E0
	      && port_trace.sprite_place_attr[1] == 0xC000 + 3 * 0x3C);
	CHECK(g.ui_byted == 0xE0 && g.ui_bytef == 8 && g.ui_bytec == 1);
	CHECK(!(the_character.flags & AA_OF_LIVE) && g.character_shown == 0);
	CHECK(g.spot_table == 5);                       // sec01_b room 1's tree ran
	CHECK(g.fade_kind == 1 && g.state == 4 && g.sub_state == 1 && g.state_b2 == 0);
	// A room whose scene has no detail routine pastes nothing.
	StartBig(&ctx, &g);
	AaSection_Enter(&g, 1);
	g.room_index = 2;                               // scene 0x1E
	g.state = 4;
	g.sub_state = 5;
	g.state_b2 = 1;
	ctx.halt = 1;
	AaState_Run(&ctx, &g, &idle);
	CHECK(port_trace.scene_pastes == 0 && g.sub_state == 1);

	// -- [6]: the keys under the loose gate.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 6;
	ctx.halt = 3;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4);                            // neither idle nor waiting
	ctx.halt = 1;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 7 && g.return_state == 0x0604);
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 6;
	ctx.halt = 3;
	ctx.flags |= AA_CF_IN_WAIT;
	g.byte244 = 1;
	AaState_Run(&ctx, &g, &start_key);
	CHECK(g.state == 4 && g.byte244 == 0);
	AaState_Run(&ctx, &g, &start_key);
	CHECK(g.state == 10);

	// -- [8]: only while b2 is 3, and the clear once the script halts.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 8;
	ctx.flags |= AA_CF_IN_WAIT;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 4);
	g.state_b2 = 3;
	g.state_b3 = 9;
	ctx.halt = 3;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 3);
	ctx.halt = 1;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 0 && g.state_b3 == 0);
	g.state_b2 = 3;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 7 && g.return_state == 0x00030804);

	// -- [9]: the visit to the record.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 9;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 7 && g.sub_state == 0 && g.state_b2 == 1 && g.state_b3 == 2);
	CHECK(g.return_state == 0x0904);
	g.state = 4;
	g.sub_state = 9;
	g.state_b2 = 1;
	ctx.halt = 3;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 4 && g.sub_state == 9);
	ctx.halt = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 1);
	g.sub_state = 9;
	g.state_b2 = 3;
	touch.request = 0;
	touch.state[0] = 9;                             // where 0x17 is accepted (aa_touch.c)
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 1 && touch.request == 0x17);

	// -- [2]: the end. The globals put by; then the menu, or once the
	// interlude after sections 1, 5 and 11.
	StartBig(&ctx, &g);
	g.section = 1;
	g.state = 4;
	g.sub_state = 2;
	g.progress = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(port_trace.global_saves == 1);
	CHECK(g.state == 11 && g.sub_state == 0 && g.state_b2 == 0 && g.state_b3 == 1);
	g.state = 4;
	g.sub_state = 2;
	g.progress = 2;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 10 && g.state_b3 == 1);
	g.state = 4;
	g.sub_state = 2;
	g.section = 11;
	g.progress = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 11 && g.state_b3 == 3);
	g.state = 4;
	g.sub_state = 2;
	g.section = 3;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 10 && g.state_b3 == 1);

	// -- [7] is bx lr; a sub-state off the table traps.
	StartBig(&ctx, &g);
	g.state = 4;
	g.sub_state = 7;
	AaState_Run(&ctx, &g, &idle);
	CHECK(!g.state_trap && g.sub_state == 7);
	g.sub_state = 10;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_trap);
}


// The touch machine over the investigation (src/aa_touch_inv.c): the
// command menu from a halt, Examine, Move, Talk and Present in turn, and
// the returns, each transition bounded and read from the game's own
// state words.
static unsigned touch_frames;

// The touch machine's frame and the second screen's fade after it, as
// the frame's tail has them, for tests that step the machine alone.
static void TouchFade2(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch_Frame(ctx, g, pad);
	AaFrame_Fade2(g);
}

static void TouchFrame(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaState_Run(ctx, g, pad);
	AaTouch_Frame(ctx, g, pad);
	AaFrame_Fade(g);
	AaFrame_Fade2(g);
	AaSound_Frame(g->sound);
	touch_frames++;
}

// Run frames until `cond` holds or `max` have gone by; answers how many.
#define TOUCH_UNTIL(cond, max, pad) do { \
		unsigned n_ = 0; \
		while (!(cond) && n_ < (max)) { TouchFrame(&ctx, &g, (pad)); ++n_; } \
		touch_last = n_; \
	} while (0)

static void test_touch_flow(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	static const AaPad b_key = { 0, AA_KEY_B };
	static const AaPad right_key = { 0, AA_KEY_RIGHT };
	static const AaPad down_key = { 0, AA_KEY_DOWN };
	static const AaPad left_key = { 0, AA_KEY_LEFT };
	static const AaPad up_key = { 0, AA_KEY_UP };
	static const AaPad hold_right = { AA_KEY_RIGHT, 0 };
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0, menu_frames, n_ease;

	StartBig(&ctx, &g);
	g.section = 1;
	AaSection_Enter(&g, 1);
	AaSection_Room(&ctx, &g, 1, 0);         // no flags: no message, the 100-byte table
	g.state = 4;
	g.sub_state = 1;
	g.character_shown = 1;
	the_character.character = 4;            // the Talk record's key
	the_character.flags = AA_OF_LIVE;
	ctx.halt = 3;                           // the script running
	scene.picture = 0x1E;                   // a room that does not pan

	// -- state 00 turns request 0x0D into the panel screen.
	CHECK(AaTouch_Request(&touch, 0x0D, g.lives) == 1);
	TouchFrame(&ctx, &g, &idle);
	// b3 0: the 4 state 00 writes is byte +4, the art's slot base.
	CHECK(touch.state[0] == AA_TS_PANEL && touch.state_b3[0] == 0);
	CHECK(touch.busy_word == 1);

	// -- the panel comes up: layout 2, the art, and mode 2 waiting.
	TOUCH_UNTIL(touch.mode[0] == 2 && touch.phase[0] == 0, 40, &idle);
	CHECK(touch.mode[0] == 2 && port_trace.touch_layout == 2);
	CHECK(port_trace.touch_arts >= 1 && port_trace.touch_art == 0);
	// It waits there while the script runs: no menu, no request.
	TouchFrame(&ctx, &g, &idle);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[0] == 2 && touch.phase[0] == 0);

	// -- the script halts: the menu, with four plates for a room with a
	// character in it.
	ctx.halt = 1;
	touch_frames = 0;
	TOUCH_UNTIL(touch.mode[0] == 4, 80, &idle);
	menu_frames = touch_frames;
	CHECK(touch.mode[0] == 4);
	TouchFrame(&ctx, &g, &idle);           // one frame in the menu
	if (port_trace.touch_layout != 5 || port_trace.touch_button_set != 0x3C)
		fprintf(stderr, "menu: layout %u buttons %#x\n",
		        port_trace.touch_layout, port_trace.touch_button_set);
	CHECK(port_trace.touch_layout == 5 && port_trace.touch_button_set == 0x3C);
	CHECK(port_trace.command_menus > 0 && port_trace.command_count == 4);
	CHECK(port_trace.command_on == 1 && port_trace.command_cursor == 0);
	// (The original shows it about 26 frames after the halt; the
	// panel's exit is a stand-in here, so this is what the model gives.)
	CHECK(menu_frames > 10 && menu_frames < 40);

	// -- the pad: Left and Right along the strip's one row, round at
	// its ends; Up and Down, the DS's other row, do nothing (DIFFERENCES).
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 1 && port_trace.effect[port_trace.effects - 1] == 0x2A);
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.ui_bytea == 1);
	TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 3);
	TouchFrame(&ctx, &g, &left_key);
	CHECK(g.ui_bytea == 2);
	TouchFrame(&ctx, &g, &up_key);
	CHECK(g.ui_bytea == 2);
	TouchFrame(&ctx, &g, &left_key);
	TouchFrame(&ctx, &g, &left_key);
	CHECK(g.ui_bytea == 0);
	TouchFrame(&ctx, &g, &left_key);
	CHECK(g.ui_bytea == 3);                 /* round the row's start */
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 0);                 /* and its end */
	// With no character only two plates, and Left or Right toggles.
	g.character_shown = 0;
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 1 && port_trace.command_count == 2);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 0);
	g.character_shown = 1;

	// -- Examine: A on plate 0. The flip runs its 56 frames after the
	// ten-frame hold, then game state 4 is at sub-state 6 and the
	// Examine screen is above the panel.
	TouchFrame(&ctx, &g, &a_key);
	CHECK(touch.mode[0] == 5 && port_trace.effect[port_trace.effects - 1] == 0x2B);
	TOUCH_UNTIL(touch.depth == 1, 120, &idle);
	CHECK(touch.depth == 1 && touch.state[1] == AA_TS_EXAMINE);
	CHECK(g.state == 4 && g.sub_state == 6 && g.state_b2 == 0);
	CHECK(touch.leaving == 1);
	CHECK(touch_last >= 50 && touch_last < 80);
	// The panel's record is parked at mode 2 phase 2: the menu again
	// when Examine pops.
	CHECK(touch.mode[0] == 2 && touch.phase[0] == 2);

	// Its entry: the room zooms in, the cursor eases to the middle.
	TOUCH_UNTIL(touch.mode[1] == 2, 200, &idle);
	CHECK(touch.mode[1] == 2);
	CHECK(touch.scr[1].cursor_x == 0x80 && touch.scr[1].cursor_y == 0x60);
	CHECK(port_trace.touch_layout == 6);
	// The pad moves the cursor three a frame, and it is clamped.
	TouchFrame(&ctx, &g, &hold_right);
	CHECK(touch.scr[1].cursor_x == 0x83);
	CHECK(port_trace.examine_cursors > 0 && port_trace.examine_shown == 1);
	{
		unsigned n;

		for (n = 0; n < 100; ++n)
			TouchFrame(&ctx, &g, &hold_right);
	}
	CHECK(touch.scr[1].cursor_x == 0xF9);
	// Nothing examinable there without flag 0x41: the first-visit
	// message 0x8D is what the hit test answers, and that is "nothing"
	// in section 1.
	CHECK(port_trace.examinable == 0);
	// A jump of the target (the mouse puts it at the pointer): the eased
	// cursor goes a quarter of the way, rounded toward zero
	// (0x02058BB8): 0xF9 + (0x40 - 0xF9) / 4 = 0xCB, not floor's 0xCA.
	// The hit test reads this one, the cursor drawn (sub_020353D8).
	CHECK(g.ex_x == 0xF9);
	touch.scr[1].cursor_x = 0x40;
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.scr[1].cursor_x == 0x40 && g.ex_x == 0xCB);
	for (n_ease = 0; n_ease < 40 && g.ex_x != 0x40; ++n_ease)
		TouchFrame(&ctx, &g, &idle);
	CHECK(g.ex_x == 0x40);
	touch.scr[1].cursor_x = 0xF9;
	for (n_ease = 0; n_ease < 40 && g.ex_x != 0xF9; ++n_ease)
		TouchFrame(&ctx, &g, &idle);
	CHECK(g.ex_x == 0xF9);

	// A: the wipe (25 frames of scroll, then the character's 16-frame
	// blend), the go-to, and the dialogue screen above.
	TouchFrame(&ctx, &g, &a_key);
	CHECK(touch.mode[1] == 5);
	ctx.halt = 3;
	TOUCH_UNTIL(touch.depth == 2, 120, &idle);
	CHECK(touch.depth == 2 && touch.state[2] == AA_TS_DIALOGUE);
	CHECK(ctx.message == 0x8D);             // sub_020353D8 before flag 0x41
	CHECK(g.ui_byte6 == 1);
	CHECK(touch_last > 40 && touch_last < 60);
	CHECK(touch.state[1] == AA_TS_EXAMINE && touch.mode[1] == 0
	      && touch.state_b3[1] == 1);
	// The dialogue runs; when it halts, the screen pops to Examine's
	// mode 6, which brings the cursor back.
	TOUCH_UNTIL(touch.mode[2] == 2, 30, &idle);
	CHECK(touch.mode[2] == 2 && port_trace.touch_layout == 10);
	ctx.halt = 1;
	TOUCH_UNTIL(touch.depth == 1, 30, &idle);
	// The record was put back as 0x01000006: mode 0 with b3 1, the quick
	// re-entry without the blend.
	CHECK(touch.depth == 1 && touch.mode[1] == 0 && touch.state_b3[1] == 1);
	TOUCH_UNTIL(touch.mode[1] == 2, 80, &idle);
	// The zoom's 24 frames, no blend -- and the second screen's fade in
	// (1, 1, 8, 8) from level 0 (0x02053AA8), four steps phase 3 waits
	// for (0x02053AC0).
	CHECK(touch.mode[1] == 2 && touch_last < 66);

	// B: leaving over the fade, back to the panel and the idle
	// sub-state, and the menu comes back.
	TouchFrame(&ctx, &g, &b_key);
	CHECK(touch.mode[1] == 4 && g.sub_state == 1);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x2C);
	TOUCH_UNTIL(touch.depth == 0, 60, &idle);
	CHECK(touch.depth == 0 && touch_last > 10);
	TOUCH_UNTIL(touch.mode[0] == 4, 80, &idle);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[0] == 4 && port_trace.command_count == 4);
	// Start from the menu: the question goes above and the strip's row
	// goes with the plates, so a quit to the title leaves none for the
	// next case (perf34). Put back as it was for the walk on.
	{
		AaTouch keep_touch = touch;
		AaGlobals keep_g = g;
		AaCtx keep_ctx = ctx;

		g.state = 10;
		touch.request = 0x22;
		AaTouch_Frame(&ctx, &g, &idle);
		CHECK(touch.depth == 1 && touch.state[1] == AA_TS_MENU);
		CHECK(port_trace.command_on == 0);
		touch = keep_touch;
		g = keep_g;
		ctx = keep_ctx;
	}

	// -- Move: plate 1. Room 0 of section 1 has one exit (room 1).
	TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.depth == 1, 120, &idle);
	CHECK(touch.state[1] == AA_TS_MOVE && g.sub_state == 7);
	TOUCH_UNTIL(touch.mode[1] == 2, 100, &idle);
	CHECK(touch.mode[1] == 2 && touch.scr[1].count == 1);
	CHECK(port_trace.touch_layout == 7 && port_trace.touch_vram == 8);
	// A: the chosen plate flips for 60 frames and the room is entered.
	TouchFrame(&ctx, &g, &a_key);
	CHECK(touch.mode[1] == 3);
	TOUCH_UNTIL(g.state == 4 && g.sub_state == 5, 120, &idle);
	CHECK(g.sub_state == 5 && g.room_index == 1);
	CHECK(touch_last >= 60);
	// Game state 4's [5] takes two frames once the script halts, and
	// then the Move screen pops itself.
	ctx.halt = 1;
	g.fade_kind = 0;
	TOUCH_UNTIL(touch.depth == 0, 30, &idle);
	CHECK(touch.depth == 0 && g.sub_state == 1);
	CHECK(touch.state[0] == AA_TS_PANEL && touch.mode[0] == 0);
	// Room 1's tree ran: flag 0x41 was clear, so message 0xB4.
	CHECK(ctx.message == 0xB4 && AaGlobals_Flag(&g, 0, 0x41));

	// -- Talk, from the new room's menu. Section 1's first talk record
	// is room 0's; room 1 has none for character 4, so put the player
	// back in room 0 for it.
	ctx.halt = 1;
	g.room_index = 0;
	g.character_shown = 1;                  // room 1's tree placed nobody; put one back
	the_character.flags = AA_OF_LIVE;
	TOUCH_UNTIL(touch.mode[0] == 4, 80, &idle);
	CHECK(touch.mode[0] == 4);
	g.ui_bytea = 0;
	TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 2);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.depth == 1, 120, &idle);
	CHECK(touch.state[1] == AA_TS_TALK && g.sub_state == 8);
	TOUCH_UNTIL(touch.mode[1] == 2, 100, &idle);
	CHECK(touch.mode[1] == 2 && touch.scr[1].count == 2);
	CHECK(port_trace.touch_layout == 8 && port_trace.touch_vram == 9);
	// Down, then A on the second topic: its message, its mark, game
	// state 4 at sub-state 8 with b2 3, and the dialogue above.
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.menu_cursor == 1);
	TouchFrame(&ctx, &g, &a_key);
	CHECK(touch.mode[1] == 3);
	ctx.halt = 3;
	TOUCH_UNTIL(touch.depth == 2, 120, &idle);
	CHECK(touch.depth == 2 && touch.state[2] == AA_TS_DIALOGUE);
	CHECK(ctx.message == 0x90);             // record 0's second message
	CHECK(AaGlobals_Flag(&g, 2, scene.talk[0][8 + 1]));
	CHECK(g.state_b2 == 3 && g.sub_state == 8);
	CHECK(touch.mode[1] == 6);
	TOUCH_UNTIL(touch.mode[2] == 2, 30, &idle);
	ctx.halt = 1;
	TOUCH_UNTIL(touch.depth == 1, 30, &idle);
	CHECK(touch.depth == 1 && touch.mode[1] == 6);
	TOUCH_UNTIL(touch.mode[1] == 2, 60, &idle);
	CHECK(touch.mode[1] == 2);
	// B leaves Talk: the labels fall, and the idle sub-state.
	TouchFrame(&ctx, &g, &b_key);
	CHECK(touch.mode[1] == 4);
	TOUCH_UNTIL(touch.depth == 0, 80, &idle);
	CHECK(touch.depth == 0 && g.sub_state == 1);

	// -- Present: plate 3. The panel goes to its mode 6 and waits for
	// the record's request, which game state 4's [9] makes through
	// state 7's entry.
	TOUCH_UNTIL(touch.mode[0] == 4, 80, &idle);
	g.ui_bytea = 0;                         // the cursor persists; start it over
	TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 3);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.mode[0] == 6, 120, &idle);
	CHECK(touch.mode[0] == 6 && touch.depth == 0);
	CHECK(g.sub_state == 9 && g.state_b3 == 2);
	TOUCH_UNTIL(touch.depth == 1, 10, &idle);
	CHECK(touch.depth == 1 && touch.state[1] == AA_TS_RECORD);
	CHECK(g.state == 7);
}

// **The court record's two screens** (src/aa_touch_record.c), from the
// pad: R from the menu opens the list, the directions walk the grid and
// turn a page, R flips the tab, A opens the detail, Left and Right
// step it, B goes back twice, and X presents from the Present command.
static void test_record_flow(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	static const AaPad b_key = { 0, AA_KEY_B };
	static const AaPad r_key = { 0, AA_KEY_R };
	static const AaPad x_key = { 0, AA_KEY_X };
	static const AaPad right_key = { 0, AA_KEY_RIGHT };
	static const AaPad left_key = { 0, AA_KEY_LEFT };
	static const AaPad down_key = { 0, AA_KEY_DOWN };
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0, i;

	StartBig(&ctx, &g);
	g.section = 1;
	AaSection_Enter(&g, 1);
	AaSection_Room(&ctx, &g, 1, 0);
	g.state = 4;
	g.sub_state = 1;
	g.character_shown = 1;
	the_character.character = 4;
	the_character.flags = AA_OF_LIVE;
	scene.picture = 0x1E;
	// Ten items of evidence -- two pages -- and one profile. The
	// present table for section 1 in room 0 with character 4 names
	// items 27, 28 and 30 (messages 146, 147, 148) and 145 for the rest.
	g.screen->evidence_count = 10;
	for (i = 0; i < 10; ++i)
		g.screen->evidence[i] = (uint8_t) (20 + i);
	g.screen->evidence[7] = 27;
	g.screen->profile_count = 1;
	g.screen->profile[0] = 1;

	// The menu, then R: game state 7 with the state to come back to
	// saved, and the list pushed over the panel.
	ctx.halt = 1;
	CHECK(AaTouch_Request(&touch, 0x0D, g.lives) == 1);
	TOUCH_UNTIL(touch.mode[0] == 4, 120, &idle);
	CHECK(touch.mode[0] == 4);
	TouchFrame(&ctx, &g, &r_key);
	CHECK(g.state == 7 && g.return_state == 0x0104);
	TOUCH_UNTIL(touch.depth == 1, 150, &idle);
	CHECK(touch.depth == 1 && touch.state[1] == AA_TS_RECORD);
	// The entry: the plates rise and the tab flips (mode 1), then the
	// list waits at mode 2 on the evidence, cursor at nought.
	TOUCH_UNTIL(touch.mode[1] == 2, 80, &idle);
	CHECK(touch.mode[1] == 2 && touch_last > 8);
	CHECK(touch.cursor.profiles == 0 && touch.cursor.row == 0 && touch.cursor.col == 0);
	CHECK(touch.cursor.last_row == 1 && touch.cursor.profile_last_row == 0);
	CHECK(port_trace.item_art == 20 && port_trace.touch_layout == 0x0B);
	CHECK(touch.pieces.flags[7] & AA_PIECE_WANTED);     // the Profiles plate
	CHECK(!(touch.pieces.flags[0x14] & AA_PIECE_WANTED));
	CHECK(touch.scr[1].taken == 8 * 2 + 2);             // eight items twice, two arrows

	// Right, three times: column 3; Down: column 7 (the row below);
	// Right again runs off the page, which turns it.
	for (i = 0; i < 3; ++i)
		TouchFrame(&ctx, &g, &right_key);
	CHECK(touch.cursor.col == 3 && port_trace.item_art == 23);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x2A);
	TouchFrame(&ctx, &g, &down_key);
	CHECK(touch.cursor.col == 7 && port_trace.item_art == 27);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(touch.mode[1] == 4 && touch.scr[1].byteb8 == 0x24);
	TOUCH_UNTIL(touch.mode[1] == 2, 60, &idle);
	CHECK(touch.mode[1] == 2 && touch_last >= 16);
	// 0x02084790: a page of fewer than five lands on column 0.
	CHECK(touch.cursor.row == 1 && touch.cursor.col == 0);
	CHECK(port_trace.item_art == 28);
	CHECK(touch.scr[1].taken == 2 * 2 + 2);
	// Left: back a page. **The pad's own landing** (0x02084EB4 writes
	// 0x13 and 0x83, not the detail's 0x17): the first row's last
	// column, 3, not the page's last slot.
	TouchFrame(&ctx, &g, &left_key);
	CHECK(touch.mode[1] == 4 && touch.scr[1].byteb8 == 0x13);
	TOUCH_UNTIL(touch.mode[1] == 2, 60, &idle);
	CHECK(touch.cursor.row == 0 && touch.cursor.col == 3 && port_trace.item_art == 23);

	// **A tap** (the mouse's click; 0x02083950): straight to slot 6 on
	// the second row, the page kept -- the Right a walk would press from
	// column 3 turns it (the user, perf44). Then the arrows' taps: a page
	// on (+0xE33 3, 0x020839DC) and back (2, 0x02083A94).
	AaRecord_TapSlot(&g, 6);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 2 && touch.cursor.row == 0 && touch.cursor.col == 6);
	CHECK(port_trace.item_art == 26 && touch.tap_verdict == 0);
	AaRecord_TapSlot(&g, 6);                    // the slot it is on: nothing
	CHECK(touch.tap_verdict == 0);
	AaRecord_TapArrow(&g, 1);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 4 && touch.scr[1].byteb8 == 0x20);
	TOUCH_UNTIL(touch.mode[1] == 2, 60, &idle);
	CHECK(touch.mode[1] == 2 && touch.cursor.row == 1);
	AaRecord_TapArrow(&g, 0);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 4 && touch.scr[1].byteb8 == 0x10);
	TOUCH_UNTIL(touch.mode[1] == 2, 60, &idle);
	CHECK(touch.mode[1] == 2 && touch.cursor.row == 0);
	AaRecord_TapSlot(&g, 3);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.cursor.row == 0 && touch.cursor.col == 3 && port_trace.item_art == 23);

	// R: the tab flips over eighteen frames and the profiles list is
	// up, at its own cursor.
	TouchFrame(&ctx, &g, &r_key);
	CHECK(touch.mode[1] == 5 && port_trace.effect[port_trace.effects - 1] == 0x31);
	TOUCH_UNTIL(touch.mode[1] == 2, 80, &idle);
	CHECK(touch.mode[1] == 2 && touch_last >= 18);
	CHECK(touch.cursor.profiles == 1 && port_trace.item_art == 1);
	CHECK(touch.pieces.flags[0x14] & AA_PIECE_WANTED);
	CHECK(!(touch.pieces.flags[7] & AA_PIECE_WANTED));
	// One profile: the directions do nothing.
	TouchFrame(&ctx, &g, &right_key);
	CHECK(touch.mode[1] == 2 && touch.cursor.profile_col == 0);
	TouchFrame(&ctx, &g, &r_key);
	TOUCH_UNTIL(touch.mode[1] == 2, 80, &idle);
	CHECK(touch.cursor.profiles == 0 && touch.cursor.col == 3 && port_trace.item_art == 23);

	// A: state 7 hands over with request 0x1A; the list slides into
	// the detail and pushes it, parked at mode 8 for the way back.
	TouchFrame(&ctx, &g, &a_key);
	CHECK(g.sub_state == 8 && touch.mode[1] == 7);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x33);
	TOUCH_UNTIL(touch.depth == 2, 60, &idle);
	CHECK(touch.depth == 2 && touch.state[2] == AA_TS_DETAIL);
	CHECK(touch.mode[1] == 8 && touch_last >= 12);
	TOUCH_UNTIL(touch.mode[2] == 1, 30, &idle);
	CHECK(touch.mode[2] == 1 && touch.scr[2].taken == 2);
	CHECK(!(touch.pieces.flags[0x0C] & AA_PIECE_WANTED));       // item 23 has no Check
	// Right: the next item slides in over sixteen frames.
	TouchFrame(&ctx, &g, &right_key);
	CHECK(touch.mode[2] == 2 && touch.scr[2].byteb8 == 4);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x36);
	TOUCH_UNTIL(touch.mode[2] == 1, 60, &idle);
	CHECK(touch.mode[2] == 1 && touch_last >= 16);
	CHECK(touch.cursor.row == 0 && touch.cursor.col == 4 && port_trace.item_art == 24);
	// B: the detail pops, the list comes back over its slide and
	// waits again at mode 2 on the same item.
	TouchFrame(&ctx, &g, &b_key);
	CHECK(touch.depth == 1 && g.sub_state == 1);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x2C);
	TOUCH_UNTIL(touch.mode[1] == 2, 100, &idle);
	CHECK(touch.mode[1] == 2 && touch_last >= 8);
	CHECK(touch.cursor.row == 0 && touch.cursor.col == 4);
	// B: the list leaves -- seven frames of plates dropping -- and the
	// saved word is back whole: game state 4, sub-state 1.
	TouchFrame(&ctx, &g, &b_key);
	CHECK(touch.mode[1] == 3 && g.state == 4 && g.sub_state == 1);
	TOUCH_UNTIL(touch.depth == 0, 30, &idle);
	CHECK(touch.depth == 0 && touch_last >= 7);
	CHECK(touch.state[0] == AA_TS_PANEL);

	// **Present**: the command menu's fourth plate opens the record
	// with b3 2 and the cursor at nought; X on item 27 presents it,
	// and the answer is the present table's -- message 146 in the
	// dialogue screen, with the cursor saved for the record's return.
	TOUCH_UNTIL(touch.mode[0] == 4, 120, &idle);
	CHECK(touch.mode[0] == 4);
	g.ui_bytea = 0;
	TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(g.ui_bytea == 3);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.depth == 1 && touch.state[1] == AA_TS_RECORD, 130, &idle);
	CHECK(touch.depth == 1 && g.state == 7 && g.state_b3 == 2);
	TOUCH_UNTIL(touch.mode[1] == 2, 80, &idle);
	CHECK(touch.mode[1] == 2 && touch.cursor.row == 0 && touch.cursor.col == 0);
	// R does not flip the tab while presenting; the directions move.
	TouchFrame(&ctx, &g, &r_key);
	CHECK(touch.mode[1] == 2 && touch.cursor.profiles == 0);
	for (i = 0; i < 3; ++i)
		TouchFrame(&ctx, &g, &right_key);
	TouchFrame(&ctx, &g, &down_key);
	CHECK(touch.cursor.row == 0 && touch.cursor.col == 7 && port_trace.item_art == 27);
	// While the script asks for a present (flags1 bit 8) X waits for the
	// answer banner, +0x82 = 0xFFFC (0x02095968): no banner, no present.
	g.flags1 |= AA_GF1_BIT8;
	ctx.mode_words[7] = 0;
	TouchFrame(&ctx, &g, &x_key);
	CHECK(g.state == 7 && touch.request != 0x1B);
	g.flags1 &= ~AA_GF1_BIT8;
	TouchFrame(&ctx, &g, &x_key);
	CHECK(g.state == 4 && g.sub_state == 1 && touch.request == 0x1B);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 9 && touch.state_b3[1] == 2);
	// The list's slot becomes the dialogue, in place (0x02093B8C's
	// case 2 pops nothing): the panel stays under it at depth 0.
	TOUCH_UNTIL(touch.state[1] == AA_TS_DIALOGUE, 80, &idle);
	CHECK(touch.depth == 1 && touch_last >= 18);
	CHECK(touch.state[1] == AA_TS_DIALOGUE && touch.mode[1] == 0);
	CHECK(touch.state[0] == AA_TS_PANEL);
	CHECK(ctx.message == 146 && touch.restore_cursor == 1);
	CHECK(touch.cursor.saved_row == 0 && touch.cursor.saved_col == 7);
	CHECK(!g.state_trap);
	// The answer runs: the box slides in (sub_0201C4B0(5)), the script
	// comes back on, and the dialogue screen holds at its mode 2 with
	// the record not yet back.
	CHECK(ctx.halt == AA_HALT_SLIDE_IN && g.script_on == 0);
	// (TouchFrame does not step the window; the frame loop does.)
	for (i = 0; i < 60 && ctx.halt != 0; ++i) {
		TouchFrame(&ctx, &g, &idle);
		AaFrame_Window(&ctx, &g);
	}
	CHECK(ctx.halt == 0 && g.script_on == 1 && ctx.window_shown == 1);
	CHECK(touch.state[1] == AA_TS_DIALOGUE && touch.depth == 1);
	CHECK(!g.state_trap);
	// When the answer halts, the dialogue's mode 3 turns its slot back
	// into the list, in Present mode (0x020512EC: state 7 with b3 2),
	// with the cursor where the present left it.
	TOUCH_UNTIL(touch.mode[1] == 2, 40, &idle);
	CHECK(touch.mode[1] == 2);
	ctx.halt = 1;
	TOUCH_UNTIL(touch.state[1] == AA_TS_RECORD, 40, &idle);
	CHECK(touch.state[1] == AA_TS_RECORD && touch.depth == 1);
	CHECK(g.state == 7 && g.state_b3 == 2);
	TOUCH_UNTIL(touch.mode[1] == 2, 80, &idle);
	CHECK(touch.mode[1] == 2 && touch.cursor.row == 0 && touch.cursor.col == 7);
	CHECK(AaRecord_CursorItem(&g) == 27);
	// The Back plate's request: the saved word rewritten as the
	// investigation's [9] at b2 3, which hands back to the menu.
	CHECK(AaTouch_Request(&touch, 0x19, g.lives) == 1);
	TOUCH_UNTIL(touch.mode[1] == 3, 5, &idle);
	CHECK(touch.mode[1] == 3);
	TOUCH_UNTIL(g.state == 4 && g.sub_state == 1, 5, &idle);
	CHECK(g.state == 4 && g.sub_state == 1);
	TOUCH_UNTIL(touch.depth == 0, 40, &idle);
	CHECK(touch.depth == 0 && touch.state[0] == AA_TS_PANEL);
	CHECK(!g.state_trap);
}

// **The Check** (the detail's mode 4, sub_020905B8): item 26's three
// pages -- pictures 45, 46 and 48, the rows after the first other row
// with picture 45 -- turned by Right and wrapped by Left, and B back to
// the detail with the room's picture loaded again.
// Game state 8's pop-up: an item added. The pop-up rides up, asks for
// the record, and the list opens on the item as a forced show (b3 3):
// the cursor blinks on it, a key sends the tilemap on round the ring,
// the list leaves, and the screen under it hands the pop-up on to its
// way down. The screen under it is the trial's text state (02), which
// the port has not got: the test does its two lines (as host/walk.c
// does), citing 0x020528F4 and 0x0205287C.
static void test_record_popup(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0, i, up;

	StartBig(&ctx, &g);
	g.section = 1;
	AaSection_Enter(&g, 1);
	AaSection_Room(&ctx, &g, 1, 0);
	g.screen->evidence_count = 10;
	for (i = 0; i < 10; ++i)
		g.screen->evidence[i] = (uint8_t) (20 + i);
	g.screen->evidence[7] = 27;
	g.screen->profile_count = 1;
	g.screen->profile[0] = 1;
	touch.state[0] = 3;             // the walker's stand-in screen
	ctx.flags |= AA_CF_IN_WAIT;     // the script at its wait, as it is

	g.state = 8;
	g.sub_state = 0;
	g.return_state = 0x0104;        // the investigation's [1]
	g.popup_item = 27;
	g.lives = 5;
	g.sound->volume = 0x7F;         /* sub_020259A0's +0x3A */
	g.sound->state = AA_MUS_PLAYING;        /* a part's music, playing */

	// [0]: up. The slide starts from row 0 at twelve a frame with the
	// sprites at 0x110, the request goes out with b3 3 in the game
	// state -- the penalty count untouched -- and [3] waits. The music
	// ducks to (0x7F >> 1) halved: 0x1F, not to nothing.
	port_trace.volume_target = 0xFFu;
	TouchFrame(&ctx, &g, &idle);
	CHECK(port_trace.volume_target == 0x1F);
	CHECK(g.sub_state == 3 && g.state_b3 == 3 && g.lives == 5);
	CHECK(touch.request == 0x18);
	CHECK(g.screen->slide == 1 && g.screen->step == 12 && g.screen->ring == 0);
	CHECK(g.screen->x == 0x110 && g.screen->twin == 0);
	up = port_trace.tilemap_scrolls;        // nothing has stepped it yet
	// 0x020528F4: the trial's text state pushes the list.
	touch.request = 0;
	AaTouch_Push(&touch, AA_TS_RECORD);
	// [3] sees the list at mode 0 phase 1 and goes to [1]; the list
	// has put the cursor on the item and raised the forced flag.
	TOUCH_UNTIL(g.sub_state == 1, 10, &idle);
	CHECK(g.sub_state == 1 && touch.depth == 1);
	CHECK(touch.cursor.row == 0 && touch.cursor.col == 7);
	CHECK(touch.byte_ea8 == 1 && touch.state_b3[1] == 3);
	CHECK(port_trace.touch_layout == 0x0B);
	// The entry, then mode 6: forty-five frames of blink, with the
	// slide parking meanwhile (33 rows at twelve a frame, to ring 0x21:
	// sub_0201B04C) and [1]
	// bringing the music back once it has.
	TOUCH_UNTIL(touch.mode[1] == 6, 80, &idle);
	CHECK(touch.mode[1] == 6 && port_trace.item_art == 27);
	// A forced show has no way out but the key: no Back plate, no
	// Profiles tab (0x02095DE0 clears both).
	CHECK(!(touch.pieces.flags[2] & AA_PIECE_WANTED));
	CHECK(!(touch.pieces.flags[7] & AA_PIECE_WANTED));
	TOUCH_UNTIL(touch.phase[1] == 3, 80, &idle);
	CHECK(touch.phase[1] == 3 && touch_last >= 45);
	CHECK(g.screen->step == 0 && g.screen->ring == 0x21 && g.screen->x == 8);
	CHECK(g.state_b2 == 1);
	CHECK(port_trace.tilemap_scrolls == up + 33);
	up += 33;
	// A: the wipe on round the ring at fourteen a frame, 33 rows.
	TouchFrame(&ctx, &g, &a_key);
	CHECK(touch.phase[1] == 4 && g.screen->slide == 3 && g.screen->step == 14);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x2B);
	TOUCH_UNTIL(g.screen->step == 0, 40, &idle);
	CHECK(g.screen->step == 0 && g.screen->ring == 0x20);
	CHECK(port_trace.tilemap_scrolls == up + 33);
	// The list leaves: mode 3, the plates down, the pop, the wait
	// told to advance and the screen under it given b3 3.
	TOUCH_UNTIL(touch.depth == 0, 60, &idle);
	CHECK(touch.depth == 0 && touch.state[0] == 3);
	CHECK((ctx.flags & AA_CF_ADVANCE) && touch.state_b3[0] == 3);
	CHECK(touch.byte_ea8 == 1 && g.sub_state == 1);
	// 0x0205287C: the text state's mode 4 sends the pop-up on (and
	// marks the machine busy for its own next mode to clear).
	if (g.state == 8)
		g.sub_state = 2;
	touch.byte_ea8 = 0;
	// [2]: the slide is parked already, so it comes down at once and
	// the saved state word comes back whole; the investigation's own
	// reload spares the transfers.
	TouchFrame(&ctx, &g, &idle);
	CHECK(g.state == 4 && g.sub_state == 1 && g.state_b2 == 0 && g.state_b3 == 0);
	CHECK(!(g.scene->flags & 0x04));
}

// **The section's ending** (state3_sub2) and the menu's way to the next
// part (game state 10's [5]): part 0 ending closes case 1 -- the
// progress byte up, the backup written, the prompt answered, game state
// 11 with the case in b3 and request 0x31; part 1 ending goes on to part
// 2 -- the backup, the prompt, game state 10 for 0x3C frames, then the
// part table's state at sub-state 0 with message 0x80 and request 0x24.
static void test_section_end(void)
{
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0, i, saves;

	// Case 1's one part has just ended: opcode 16 counted the section
	// to 1 and put game state 3 at sub-state 2.
	StartBig(&ctx, &g);
	g.section = 1;
	g.progress = 0x10;
	g.place[0] = 7;
	g.state = 3;
	g.sub_state = 2;
	g.state_b2 = 0;
	g.state_b3 = 0;
	saves = port_trace.save_locks;
	TouchFrame(&ctx, &g, &idle);
	CHECK(g.progress == 0x20 && port_trace.save_locks == saves + 1);
	CHECK(g.place[0x1E] == 7);
	CHECK(g.state == 3 && g.sub_state == 2 && g.state_b2 == 1 && g.state_b3 == 1);
	TouchFrame(&ctx, &g, &idle);
	CHECK(g.state == 11 && g.state_b3 == 1 && touch.request == 0x31);
	CHECK(sound.track == 0x10);

	// Part 1 (case 2's first day) has ended: the section is 2 now.
	StartBig(&ctx, &g);
	g.section = 2;
	g.progress = 0x20;
	g.state = 3;
	g.sub_state = 2;
	g.state_b2 = 0;
	g.state_b3 = 0;
	saves = port_trace.save_locks;
	TouchFrame(&ctx, &g, &idle);
	// sub_02028098: part 2 is case 2's index 2, and the progress is not
	// past it, so the byte becomes 0x22 (0x0202821C) and the backup is
	// written.
	CHECK(g.progress == 0x22 && port_trace.save_locks == saves + 1);
	CHECK(g.state_b2 == 1 && g.state_b3 == 0xFF);
	TouchFrame(&ctx, &g, &idle);
	CHECK(g.state == 10 && g.sub_state == 0 && g.state_b2 == 1 && g.state_b3 == 1);

	// The same end in a replay, the progress already at part 4: nothing
	// written and no backup, straight to the question's state with its
	// track (0x0202F348).
	StartBig(&ctx, &g);
	g.section = 2;
	g.progress = 0x24;
	g.state = 3;
	g.sub_state = 2;
	g.state_b2 = 0;
	g.state_b3 = 0;
	saves = port_trace.save_locks;
	TouchFrame(&ctx, &g, &idle);
	CHECK(g.progress == 0x24 && port_trace.save_locks == saves);
	CHECK(g.state == 10 && g.sub_state == 0 && g.state_b2 == 1 && g.state_b3 == 1);
	CHECK(sound.track == 0x10);
	// What follows is the save question's (test_save).
	(void) touch_last;
	(void) i;
}

// **The save question, the erase, the reveal** (src/aa_save.c, the
// reveal in src/aa_title.c; notes\docs\menu.md). The frame runs the
// script too, since the questions are typed and the plates wait for the
// halt, and stands in for the screen under the question: the text
// screens push 0F on request 0x22 (src/aa_touch_trial.c and others).
static void SaveFrame(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned top = touch.state[touch.depth];

	AaVm_Frame(ctx, g, pad);
	if (touch.request == 0x22 && top != AA_TS_MENU && top != AA_TS_TITLE)
		AaTouch_Push(&touch, AA_TS_MENU);
	TouchFrame(ctx, g, pad);
}

#define SAVE_UNTIL(cond, max, pad) do { \
		unsigned n_ = 0; \
		while (!(cond) && n_ < (max)) { SaveFrame(&ctx, &g, (pad)); ++n_; } \
		touch_last = n_; \
	} while (0)

#define TOP_MODE(m) (touch.state[touch.depth] == AA_TS_MENU && touch.mode[touch.depth] == (m))

static void SaveStart(AaCtx *ctx, AaGlobals *g, unsigned part, uint32_t word)
{
	uint16_t *t;
	unsigned m;

	StartBig(ctx, g);
	// The questions and the other resident lines (0-6) typed and halted,
	// as the part card's test does: {45} then {0D}.
	t = (uint16_t *) (void *) ((uint8_t *) big_section + BIG_TOKENS_AT);
	for (m = 0; m <= 6u; ++m) {
		t[m * 8 + 1] = 0x45;
		t[m * 8 + 2] = 0x0D;
	}
	ctx->pc = &t[1];                /* the dialogue waits on a halt */
	memset(&port_trace, 0, sizeof port_trace);
	memset(&port_save, 0, sizeof port_save);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_TEXT;
	g->section = (uint8_t) part;
	g->progress = 0x20;
	g->place[0x1E] = 9;
	g->fade_kind = 0;
	g->state = (uint8_t) word;
	g->sub_state = (uint8_t) (word >> 8);
	g->state_b2 = (uint8_t) (word >> 16);
	g->state_b3 = (uint8_t) (word >> 24);
}

static void test_save(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	static const AaPad b_key = { 0, AA_KEY_B };
	static const AaPad left_key = { 0, AA_KEY_LEFT };
	static const AaPad right_key = { 0, AA_KEY_RIGHT };
	static const AaPad chord = { AA_KEY_B | AA_KEY_R, 0 };
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0, frames;

	// A section's end (part 2 reached), Yes: the default. The question
	// is message 0; the end came from a dialogue (b2 1), so the top
	// screen keeps its picture with the sprites gone; B does nothing.
	SaveStart(&ctx, &g, 2, 0x0101000Au);
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	CHECK(TOP_MODE(2) && g.card_option == 0 && ctx.message == 0);
	CHECK(port_save.menu_screen == AA_MENU_SCREEN_KEEP && touch.request == 0);
	CHECK(port_trace.title_menu == AA_TITLE_MENU_QUESTION);
	CHECK((port_trace.title_count & 7u) == (AA_SAVE_SHOW_YES | AA_SAVE_SHOW_NO));
	CHECK(!(port_trace.title_count & AA_SAVE_SHOW_B));
	SaveFrame(&ctx, &g, &b_key);
	CHECK(TOP_MODE(2) && g.sub_state == 3 && g.state_b2 == 0);
	SaveFrame(&ctx, &g, &a_key);
	CHECK(g.state_b2 == 1);
	SAVE_UNTIL(g.state != 10, 600, &idle);
	CHECK(port_save.valid && port_save.part == 2 && !port_save.suspended);
	CHECK(port_save.header && port_save.progress == 0x20 && port_save.place[0] == 9);
	CHECK(g.state == AaSection_PartState(2) && ctx.message == 0x80);
	CHECK(touch.request == 0x24);
	// 0F answers it once "Saving..." has turned away: 0x24 is left
	// standing until then, as the DS leaves it.
	for (frames = 0; frames < 20 && touch.depth != 0; ++frames)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.depth == 0 && touch.state[0] == AA_TS_REST2 && frames < 12);

	// No: Right and A. Nothing is written; the next part all the same,
	// after the 60 frames.
	SaveStart(&ctx, &g, 2, 0x0101000Au);
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	SaveFrame(&ctx, &g, &right_key);
	CHECK(g.card_option == 1);
	SaveFrame(&ctx, &g, &a_key);
	CHECK(g.sub_state == 7);
	SAVE_UNTIL(g.sub_state != 7, 100, &idle);
	CHECK(g.sub_state == 5 && touch_last == 0x3C);
	SAVE_UNTIL(g.state != 10, 50, &idle);
	CHECK(port_save.slot_writes == 0 && port_save.header_writes == 0);
	CHECK(g.state == AaSection_PartState(2) && touch.request == 0x24);

	// From Start: the question is message 1 with the cursor on No, and B
	// is No. The restore puts the context, the text and the state back
	// and 0F pops.
	SaveStart(&ctx, &g, 3, 0x00000103u);
	g.script_on = 1;
	ctx.message = 0x85;
	g.display->text_scroll_y = 0x78;        /* a choice's risen box */
	{
		static const uint8_t blob[0x2000];

		port_pair_animations = blob;
		CHECK(AaAnim_Object(&g, 0x45, 0) != 0);  /* "Select your answer" */
		// What opcode 65 leaves once the banner is up (+0x82). The
		// question's jump must not take the banner down (the DS types
		// the question in its second context).
		ctx.mode = 0x63;                /* idle, as the rise ends it */
		ctx.mode_words[7] = 0xFFFC;
	}
	// A script sprite up at Start is put by and comes back on No
	// (0x02027BA4, 0x020273CC), and flags1 as Start left it (0x020273F4):
	// a bit changed under the question goes back. (A shake running at
	// Start is ended by Start itself, sub_02025C24, before the put-by.)
	g.scene->sprite[0].id = 5;
	g.scene->sprite[0].attr2 = 0x6812;
	g.flags1 |= AA_GF1_BIT10;
	AaState_Suspend(&ctx, &g);
	CHECK(g.state == 10 && g.sub_state == 0 && g.state_b3 == 0);
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	CHECK(g.card_option == 1 && ctx.message == 1);
	CHECK(AaSprite_Find(&g, 5) == 0);       /* put by, the slot freed */
	g.flags1 &= ~AA_GF1_BIT10;
	CHECK(g.display->text_scroll_y == 0);   /* the box down for the question */
	CHECK((g.byte37 & 3) == 0);             /* the object pass off */
	CHECK(port_save.menu_screen == AA_MENU_SCREEN_BLANK);  /* faded: b2 0 */
	CHECK(AaAnim_Find(&g, 0x45) != 0);      /* the question left the banner */
	CHECK(port_trace.title_count & AA_SAVE_SHOW_B);
	SaveFrame(&ctx, &g, &b_key);
	SAVE_UNTIL(g.state != 10, 600, &idle);
	CHECK(g.state == 3 && g.sub_state == 1 && ctx.message == 0x85 && g.script_on == 1);
	CHECK(port_save.restores == 1 && port_save.menu_screen == 0);
	CHECK(g.display->text_scroll_y == 0x78);        /* the display record back */
	CHECK((g.byte37 & 3) == 3);                     /* and the pass on */
	CHECK(AaAnim_Find(&g, 0x45) != 0);              /* and the objects */
	CHECK(AaSprite_Find(&g, 5) != 0 && g.scene->sprite[0].attr2 == 0x6812);
	CHECK((g.flags1 & AA_GF1_BIT10) && !(g.flags1 & AA_GF1_SHAKING));
	port_pair_animations = 0;
	// 0F, waiting since its No, pops in the frame the request is made.
	CHECK(port_save.slot_writes == 0);
	CHECK(touch.depth == 0 && touch.state[0] == AA_TS_TEXT && touch.request == 0);

	// From Start, Yes: Left, A. Written as suspended, "Suspending
	// game.", and the title -- never back to the part.
	SaveStart(&ctx, &g, 3, 0x00000103u);
	AaState_Suspend(&ctx, &g);
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	SaveFrame(&ctx, &g, &left_key);
	CHECK(g.card_option == 0);
	SaveFrame(&ctx, &g, &a_key);
	SAVE_UNTIL(g.sub_state == 7, 400, &idle);
	CHECK(ctx.message == 6 && port_save.valid && port_save.suspended && port_save.part == 3);
	SAVE_UNTIL(g.state != 10, 200, &idle);
	CHECK(g.state == 1 && g.sub_state == 0);
	SaveFrame(&ctx, &g, &idle);
	CHECK(touch.depth == 0 && g.script_on == 0 && g.sub_state == 1);

	// From Start with an item's icon window up (run state 4): the icon
	// window parks the context at 6 while game state 10 is up, and the
	// port types the question in that context -- the question has to
	// come all the same (it did not: case 2, Start after presenting the
	// photograph to Grossberg, the question never typed). The put-by
	// keeps the icon's run state for No and the save.
	{
		unsigned n;

		SaveStart(&ctx, &g, 3, 0x00000104u);
		ctx.run_state = 4;
		AaState_Suspend(&ctx, &g);
		for (n = 0; n < 400 && !TOP_MODE(2); ++n) {
			AaFrame_IconWindow(&ctx, &g);
			SaveFrame(&ctx, &g, &idle);
		}
		CHECK(TOP_MODE(2));
		CHECK(AaSave_KeptContext()->run_state == 6);
	}

	// From Start taken in the frame a dialogue screen (0A) was still
	// settling: its mode 1 clears the request as it finishes, and state
	// 10's REQ_AWAY (0x22) has to survive it, or the question never
	// comes (case 2, Start after a talk's choice).
	{
		SaveStart(&ctx, &g, 3, 0x00000104u);
		AaTouch_Reset(&touch);
		touch.depth = 1;
		touch.state[1] = AA_TS_DIALOGUE;
		touch.mode[1] = 1;
		AaTouch_Screen(&touch)->panel_bits = 1;         /* arrived */
		AaTouch_Screen(&touch)->panel_phase = 2;
		touch.busy_byte = 0;
		g.state = 10;
		touch.request = 0x22;
		AaTouch_State0A(&ctx, &g, &idle);
		CHECK(touch.mode[1] == 2 && touch.request == 0x22);
		AaTouch_State0A(&ctx, &g, &idle);
		CHECK(touch.depth == 2 && touch.state[2] == AA_TS_MENU);
	}

	// A write that fails: "Save failed.", A, the question again with the
	// cursor on Yes, and this time it is written.
	SaveStart(&ctx, &g, 2, 0x0101000Au);
	port_save.fail = 1;
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	SaveFrame(&ctx, &g, &a_key);
	SAVE_UNTIL(g.sub_state == 6, 400, &idle);
	CHECK(g.sub_state == 6 && ctx.message == 3 && !port_save.valid);
	// The cartridge's SRAM fails at once where the DS's backup takes its
	// time; A is only read once 0F's "Saving..." is waiting for the
	// answer (its phase 7), as it always is on the DS.
	SAVE_UNTIL(touch.mode[touch.depth] == 4 && touch.phase[touch.depth] == 7, 200, &idle);
	SAVE_UNTIL(ctx.flags & AA_CF_HALTED, 50, &idle);
	SaveFrame(&ctx, &g, &a_key);
	CHECK(g.sub_state == 3 && ctx.message == 0 && g.card_option == 0);
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	CHECK(TOP_MODE(2) && touch.request == 0);
	SaveFrame(&ctx, &g, &a_key);
	SAVE_UNTIL(g.state != 10, 600, &idle);
	CHECK(port_save.valid && port_save.header && port_save.slot_writes == 2);

	// The erase: B and R held at power-on, No highlighted, Left and A.
	SaveStart(&ctx, &g, 0, 0x00000300u);
	AaTouch_Reset(&touch);
	port_save.valid = 1;
	port_save.header = 1;
	port_save.progress = 0x30;
	SaveFrame(&ctx, &g, &chord);
	CHECK(g.state == 14 && g.sub_state == 0);
	SAVE_UNTIL(touch.state[touch.depth] == AA_TS_ERASE && touch.mode[touch.depth] == 2,
	           400, &idle);
	CHECK(touch.mode[touch.depth] == 2 && g.card_option == 1 && ctx.message == 4);
	CHECK(port_trace.title_count & AA_SAVE_SHOW_B);
	SaveFrame(&ctx, &g, &left_key);
	SaveFrame(&ctx, &g, &a_key);
	SaveFrame(&ctx, &g, &idle);
	CHECK(g.sub_state >= 3 && g.card_option == 0);
	SAVE_UNTIL(g.state != 14, 600, &idle);
	CHECK(g.state == 0 && g.sub_state == 4);
	CHECK(!port_save.valid && !port_save.header && port_save.erases == 1);
	CHECK(touch.depth == 0 && touch.state[0] == AA_TS_REST2);

	// ... and B: nothing erased, the logo all the same.
	SaveStart(&ctx, &g, 0, 0x00000300u);
	AaTouch_Reset(&touch);
	port_save.valid = 1;
	SaveFrame(&ctx, &g, &chord);
	SAVE_UNTIL(touch.state[touch.depth] == AA_TS_ERASE && touch.mode[touch.depth] == 2,
	           400, &idle);
	SaveFrame(&ctx, &g, &b_key);
	SAVE_UNTIL(g.state != 14, 600, &idle);
	CHECK(g.state == 0 && g.sub_state == 4 && port_save.valid && port_save.erases == 0);

	// **The reveal** after case 1 (part 1 reached): the carousel walks
	// to case 2, the plate turns, message 5 once the window stops; A
	// takes it to the question (in the reveal's own record), and the
	// answer to the episode select at rest on the newest case.
	SaveStart(&ctx, &g, 1, 0x0100020Bu);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_TITLE;
	touch.mode[0] = 5;
	if (AA_ALL_EPISODES) {
		/* Every case offered: no walk and no message; the logo held
		   three seconds, then the question. g[0x34] is phase 0's 1, so
		   the answer leaves the music playing. */
		port_trace.logo_levels = 0;
		SAVE_UNTIL(g.state == 10, 600, &idle);
		CHECK(g.reveal == 1 && ctx.message != 5);
		CHECK(touch_last > 170);
		// The logo from sepia to colour: levels 0x20 down to 0, one a
		// frame, the phase moving on at 0 (0x02048DB0-0x02048E34).
		CHECK(port_trace.logo_levels == 33 && port_trace.logo_level == 0);
	} else {
	SAVE_UNTIL(ctx.message == 5, 400, &idle);
	CHECK(ctx.message == 5 && g.reveal == 1);
	frames = touch_last;
	SAVE_UNTIL(touch.phase[0] == 1, 400, &idle);
	CHECK(touch.phase[0] == 1 && g.card_option == 1);
	CHECK(port_trace.title_menu == AA_TITLE_MENU_REVEAL && port_trace.title_count == 1);
	// 43 frames to centre case 1, then 70 at 3 a frame to case 2, then
	// the turn's 30 + 29: well past the window's stop.
	CHECK(frames + touch_last > 150);
	SAVE_UNTIL(ctx.flags & AA_CF_HALTED, 50, &idle);
	SaveFrame(&ctx, &g, &a_key);
	SAVE_UNTIL(g.state == 10, 200, &idle);
	}
	CHECK(g.state == 10 && g.state_b2 == 2 && g.state_b3 == 1);
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	CHECK(TOP_MODE(2) && touch.depth == 0 && g.card_option == 0 && ctx.message == 0);
	SaveFrame(&ctx, &g, &a_key);
	SAVE_UNTIL(g.state == 12, 600, &idle);
	CHECK(g.state == 12 && g.state_b3 == 1 && port_save.part == 1);
	SAVE_UNTIL(touch.state[0] == AA_TS_TITLE && touch.mode[0] == 3 && touch.phase[0] == 1,
	           300, &idle);
	CHECK(touch.mode[0] == 3 && touch.phase[0] == 1 && g.card_option == 1);
	// No logo: the top black until the case's art (0x0204B254), and the
	// input only once the quick fade in is done (0x0204B350).
	CHECK(port_trace.title_art == AA_TITLE_ART_NONE && g.fade_kind == 0);
	// The select at rest puts g[0x34] back (0x0204B3A4): the next case's
	// save question leaves the music alone.
	CHECK(g.reveal == 0);
}

// **The suspend's resume, then Start again.** The slot keeps the touch
// machine as it is at the write -- the question's screen on top, parked
// at mode 4 phase 6 -- and 13 [8] pops it directly (0x0202641C). Posted
// as request 0x23 instead, nothing answered it: the game refused A until
// the platform's watchdog dropped it, and Start's question never typed
// (the user, on the console: a black screen and a hang).
static void test_save_resume(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	static const AaPad left_key = { 0, AA_KEY_LEFT };
	AaCtx ctx, ck;
	AaGlobals g, gk;
	AaDisplay dk;
	AaTouch tk;
	unsigned touch_last = 0, i, busy = 0;

	SaveStart(&ctx, &g, 3, 0x00000103u);
	g.script_on = 1;
	ctx.message = 0x85;
	AaState_Suspend(&ctx, &g);
	SAVE_UNTIL(TOP_MODE(2), 400, &idle);
	SaveFrame(&ctx, &g, &left_key);
	SaveFrame(&ctx, &g, &a_key);
	SAVE_UNTIL(port_save.slot_writes != 0, 400, &idle);
	CHECK(port_save.slot_writes != 0);
	// What the platform's suspend keeps (LP_GameSuspendWrite).
	AaSave_KeptGlobals(&g, &gk);
	ck = *AaSave_KeptContext();
	dk = *AaSave_KeptDisplay();
	tk = touch;
	SAVE_UNTIL(g.state != 10, 200, &idle);

	// Its read, and 13 [8].
	g = gk;
	ctx = ck;
	*g.display = dk;
	touch = tk;
	// The item icon window up at the write: its art comes back
	// (0x02026834). No overlay is reloaded for this character.
	ctx.run_state = 4;
	ctx.icon_item = 0x25;
	port_trace.icon_loads = 0;
	port_trace.overlays = 0;
	AaSave_Resume(&ctx, &g);
	CHECK(touch.request == 0 && touch.depth == 0);
	CHECK(port_trace.icon_loads == 1 && port_trace.icon_item == 0x25);
	CHECK(port_trace.overlays == 0);
	// Under opcode 46's overlay (the character 0x1D, its scroll's bit
	// set): sub_02027C88(0) again, the scroll at 0x0E, layer 2 on at 0, 0.
	{
		uint16_t was = g.character->character;
		AaGlobals gs = g;
		AaCtx cs = ctx;

		g.character->character = 0x201D;        /* the byte, under a flag bit */
		g.scene->flags15 |= 2;
		g.display->layer2_x = 0x33;
		AaSave_Resume(&ctx, &g);
		CHECK(port_trace.overlays == 1 && port_trace.overlay == 0);
		CHECK(g.scene->scroll_dx == 0x0E && g.display->layer2_x == 0);
		CHECK(g.display->flags & AA_DF_LAYER_2);
		g = gs;
		ctx = cs;
		g.character->character = was;
		g.scene->flags15 &= (uint8_t) ~2u;
	}
	for (i = 0; i < 60; ++i) {
		if (AaTouch_Busy(&touch))
			busy++;
		SaveFrame(&ctx, &g, &idle);
	}
	CHECK(busy == 0);
	// Start: the question comes up and types its first message.
	AaState_Suspend(&ctx, &g);
	SAVE_UNTIL(TOP_MODE(2), 600, &idle);
	CHECK(TOP_MODE(2) && ctx.message == 1);
}

// **The choice screen** (touch state 03, src/aa_touch_choice.c): its
// set-up slides the plates in and frees the machine, and then Start's
// save question and R's court record, asked for while it waits, each
// take it away and bring it back to mode 2 with the machine free --
// where before this screen had no machine and both requests stood for
// ever. Only the touch machine runs here; the question and the record
// are popped by hand, as their own answers would.
static unsigned ChoiceFrames(AaCtx *ctx, AaGlobals *g, unsigned mode, unsigned max)
{
	unsigned n = 0;

	while (!(touch.depth == 1 && touch.mode[1] == mode) && n < max) {
		AaTouch_Frame(ctx, g, &idle);
		++n;
	}
	return n;
}

static void test_choice_screen(void)
{
	AaCtx ctx;
	AaGlobals g;
	unsigned n, away, shapes;

	SaveStart(&ctx, &g, 3, 0x00000103u);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_TEXT;
	touch.mode[0] = 4;
	AaTouch_Push(&touch, AA_TS_CHOICE);
	touch.request = 7;
	ctx.token = 0x09;               /* three answers */
	ctx.selection = 2;
	shapes = port_trace.choice_shapes;
	n = ChoiceFrames(&ctx, &g, 2, 200);
	CHECK(touch.mode[1] == 2 && port_trace.choice_shapes == shapes + 1);
	CHECK(touch.state_b3[1] == 1 && ctx.selection == 0);
	CHECK(AaChoice_PlateY(0) == 44 && AaChoice_PlateY(1) == 88 && AaChoice_PlateY(2) == 132);
	// -100 by 8 to within 8 of 132 is 28 frames, and one to snap.
	CHECK(n >= 29 && n < 60);
	CHECK(!AaTouch_Busy(&touch) && !AaChoice_Away(&touch) && port_trace.touch_art == 0x0B);

	// Start: game state 10's request 0x22 parks this record at mode 6
	// and pushes the question; the busy word holds the script.
	g.state = 10;
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.busy_word == 3 && touch.depth == 1);
	touch.request = 0x22;
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.depth == 2 && touch.state[2] == AA_TS_MENU && touch.state_b3[2] == 0);
	CHECK(touch.mode[1] == 6 && touch.phase[1] == 0 && touch.highlight == 3);
	CHECK(AaChoice_Away(&touch));
	// No: the question restores the state and pops.
	AaTouch_Pop(&touch);
	touch.request = 0;
	g.state = 3;
	g.fade_kind = 1;
	// A second screen's fade running as well: the return waits for
	// both (0x02039C9C).
	g.fade2_kind = 2;
	for (n = 0; n < 20; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 6 && touch.busy_word == 3);  /* the fade holds it */
	g.fade_kind = 0;
	for (n = 0; n < 5; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 6 && touch.busy_word == 3);  /* and the second's */
	g.fade2_kind = 0;
	n = ChoiceFrames(&ctx, &g, 2, 100);
	CHECK(touch.mode[1] == 2 && touch.busy_word == 0 && touch.request == 0);
	CHECK(!AaTouch_Busy(&touch) && touch.byte_e2a == 1);

	// R: game state 7's request 0x18 slides the plates up to -50 and
	// pushes the record above this record, parked at mode 5.
	g.state = 7;
	touch.request = 0x18;
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 4 && touch.busy_word == 3 && AaChoice_Away(&touch));
	for (n = 0; n < 40 && touch.depth == 1; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	// 132 by 16 to -50: twelve steps, and one frame to find them there.
	CHECK(n == 13 && touch.depth == 2 && touch.state[2] == AA_TS_RECORD);
	CHECK(touch.mode[1] == 5 && touch.phase[1] == 0 && AaChoice_PlateY(2) == -50);
	// Back: the record pops; the plates slide down at 16 and the choice
	// is up again.
	AaTouch_Pop(&touch);
	touch.request = 0;
	g.state = 3;
	for (away = n = 0; n < 100 && !(touch.mode[1] == 2); ++n) {
		AaTouch_Frame(&ctx, &g, &idle);
		away += (unsigned) AaChoice_Away(&touch);
	}
	CHECK(touch.mode[1] == 2 && !AaTouch_Busy(&touch));
	CHECK(AaChoice_PlateY(0) == 44 && AaChoice_PlateY(2) == 132);
	CHECK(away >= 11 && away < 16);
}

// **The trial's text screen** (touch state 02, src/aa_touch_trial.c):
// the scene's request rests the machine at 1B, opcode 74's request 05
// brings the text screen up, a choice request sends its panel down and
// pushes the choice with the text screen parked at mode 4, and the
// choice's pop brings it back through mode 1; the record's request
// pushes the list the same way.
static void test_trial_text(void)
{
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0;

	StartBig(&ctx, &g);
	g.state = 3;
	g.sub_state = 1;
	ctx.halt = 3;
	CHECK(AaTouch_Request(&touch, 0x42, g.lives) == 0);   /* stored, reported refused */
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.state[0] == AA_TS_REST2);
	TouchFrame(&ctx, &g, &idle);
	CHECK(AaTouch_Request(&touch, 0x05, g.lives) == 1);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.state[0] == AA_TS_TEXT && touch.mode[0] == 0);
	TOUCH_UNTIL(touch.mode[0] == 2, 120, &idle);
	CHECK(touch.mode[0] == 2 && port_trace.touch_layout == 2);
	CHECK(!AaTouch_Busy(&touch));
	// A choice: request 7, the panel down, the choice pushed.
	CHECK(AaTouch_Request(&touch, 7, g.lives) == 1);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[0] == 3 && touch.scr[0].byteb8 == 1);
	TOUCH_UNTIL(touch.depth == 1, 120, &idle);
	CHECK(touch.depth == 1 && touch.state[1] == AA_TS_CHOICE);
	CHECK(touch.state[0] == AA_TS_TEXT && touch.mode[0] == 4);
	CHECK(touch.request == 0);
	// The choice resolved pops it; the text screen comes back through
	// its mode 4 -- which writes 0x00010002, mode 0 at phase 1 (the
	// pieces' clearing waited for) -- and mode 1 to the wait.
	AaTouch_Pop(&touch);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.depth == 0 && touch.mode[0] == 0 && touch.phase[0] == 1);
	TOUCH_UNTIL(touch.mode[0] == 1, 60, &idle);
	CHECK(touch.mode[0] == 1);
	TOUCH_UNTIL(touch.mode[0] == 2, 120, &idle);
	CHECK(touch.mode[0] == 2);
	// The court record from the script (opcode 21's request 0x18).
	CHECK(AaTouch_Request(&touch, 0x18, g.lives) == 1);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.mode[0] == 3 && touch.scr[0].byteb8 == 4);
	TOUCH_UNTIL(touch.depth == 1, 120, &idle);
	CHECK(touch.depth == 1 && touch.state[1] == AA_TS_RECORD);
	(void) touch_last;
}

// **Power-on to the first line** (src/aa_title.c): game state 0 shows
// the CAPCOM logo and holds it, state 1 the title's logo and the touch
// state 01; with no save the menu offers New Game alone, A takes it to
// the episode select, which offers case 1 alone on a fresh cartridge,
// and A there starts part 0 in game state 3 with the touch record 1B.
// With a save, Up takes the cursor to Continue, and A reads the slot
// and starts the saved part (here 5, an investigation: state 4).
static void test_title(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	static const AaPad down_key = { 0, AA_KEY_DOWN };
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0;

	StartBig(&ctx, &g);
	memset(&port_trace, 0, sizeof port_trace);
	memset(&port_save, 0, sizeof port_save);
	AaTouch_Reset(&touch);
	g.state = 0;
	g.sub_state = 0;
	g.fade_kind = 0;
	g.progress = 0;
	TOUCH_UNTIL(g.state == 1, 400, &idle);
	CHECK(g.state == 1 && port_trace.picture_now == 0x2F);
	CHECK(touch_last > 120);                    /* the logo's 120 frames */
	// sub_02018A84 clears the globals (0x2CC bytes) and the two blocks
	// beside them: a case quit to the title leaves the next one no flag,
	// read bit or cursor of its own (perf34). The wiring stays.
	{
		struct AaTouch *wired = g.touch;
		AaScene *scene_at = g.scene;

		g.flags1 = 0x10u;
		g.flags3[2] = 0x80u;
		g.flags2[0] = 1u;
		g.read_msgs[3] = 4u;
		g.ui_bytea = 2;
		g.character_shown = 1;
		g.ui2_word4 = 0x100;
		g.place[0] = 1;
		g.rng = 0x1234;
		g.byte_df10 = 1;
		ctx.message = 0x1A3;
		ctx.flags2 |= AA_CF2_NO_BLIPS;
		/* and the blocks beside them (2026-10-26): the scene record and
		   its sprites, the slide, the record's lists */
		g.scene->picture = 0x42;
		g.scene->scroll_x = 0x80;
		g.scene->sprite[2].id = 7;
		g.slide->running = 3;
		g.screen->evidence_count = 4;
		g.screen->evidence[0] = 9;
		CHECK(AaElement_TakeFirst(g.elements, 0, 0, 8, 8, 0, AA_HIT_TAP) >= 0);
		AaPort_CommandMenu(1, 4, 1);
		port_trace.effects_stopped_all = 0;
		port_trace.title_resets = 0;
		AaState_Title(&ctx, &g);
		CHECK(ctx.message == AA_TITLE_NO_MESSAGE && !(ctx.flags2 & AA_CF2_NO_BLIPS));
		{
			unsigned n, taken = 0;

			for (n = 0; n < AA_ELEMENTS; ++n)
				taken += (g.elements->slot[n].flags & AA_ELEMENT_TAKEN) != 0;
			CHECK(taken == 0 && port_trace.command_on == 0);
		}
		CHECK(port_trace.effects_stopped_all == 1 && port_trace.title_resets == 1);
		CHECK(g.flags1 == 0 && g.flags3[2] == 0 && g.flags2[0] == 0);
		CHECK(g.read_msgs[3] == 0 && g.ui_bytea == 0 && g.character_shown == 0);
		CHECK(g.ui2_word4 == 0 && g.place[0] == 0);
		CHECK(g.rng == AA_RNG_SEED && g.byte_df10 == 1);
		CHECK(g.scene->picture == 0 && g.scene->scroll_x == 0);
		CHECK(g.scene->sprite[2].id == AA_SPRITE_FREE && g.slide->running == 0);
		CHECK(g.screen->evidence_count == 0 && g.screen->evidence[0] == AA_RECORD_EMPTY);
		CHECK(g.touch == wired && g.scene == scene_at && g.state == 1 && g.sub_state == 1);
		CHECK(g.progress == 0x10 && g.section == 0);
		g.sub_state = 0;                    /* and the title from its start */
	}
	TOUCH_UNTIL(touch.state[0] == AA_TS_TITLE && touch.mode[0] == 1
	            && touch.phase[0] == 2, 200, &idle);
	CHECK(touch.state[0] == AA_TS_TITLE && touch.phase[0] == 2);
	CHECK(g.progress == 0x10 && port_trace.title_art == AA_TITLE_ART_LOGO);
	CHECK(port_trace.title_menu == AA_TITLE_MENU_NEW && port_trace.title_count == 1);
	CHECK(g.card_option == 0);
	// No save: Down goes from New Game to Settings and back, past no
	// Continue.
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.card_option == AA_TITLE_SETTINGS);
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.card_option == 0);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.mode[0] == 3 && touch.phase[0] == 1, 200, &idle);
	CHECK(touch.mode[0] == 3 && touch.phase[0] == 1);
	CHECK(port_trace.title_menu == AA_TITLE_MENU_EPISODE
	      && port_trace.title_count == (AA_ALL_EPISODES ? 4u : 1u));
	/* 0x0204ABF0 (D23): case 1 in play, so the DS would show the
	   courthouse (0xE3); the port shows the case's own art, 0xCE
	   (AA_SELECT_ART_ALL), at rest with no slide (AA_SELECT_SCROLL_BY_HAND)
	   -- the hold lets go after 4 frames, and the fade out, the load,
	   the show and the fade in are over within the plates' slide in. */
	CHECK(port_trace.picture_now == 0xCEu && port_trace.picture_show == 0xCEu);
	CHECK(g.scene->picture == 0xCEu);
	CHECK(g.scene->scrolling == 0 && g.scene->scroll_y == 0);
	CHECK(g.fade_kind == 0 && g.display->brightness == 0);
	/* The art fitted to the view (AA_SELECT_ART_FIT): at rest, and Up
	   and Down leave it there. */
	CHECK(!AaTitle_TopArt(&g));
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.scene->scroll_y == 0 && g.scene->scrolling == 0);
	TouchFrame(&ctx, &g, &a_key);
	{
		// The case banner (AaTitle_Banner): first shown as "now" reaches
		// y 0 (the banner at 0xC0), rising 8 a frame to rest at 0x40,
		// x 0x20, then blinking; gone before the part starts.
		unsigned ep = 9, shown = 0, gaps = 0, n;
		int bx = 0, by = 0, first = -1, last = 0x100, rising = 1, rested = 0;

		for (n = 0; n < 400 && g.state == 1; ++n) {
			if (AaTitle_Banner(&g, &ep, &bx, &by)) {
				if (first < 0)
					first = by;
				if (by > last || (by < last && by != last - 8 && last != 0x100))
					rising = 0;
				rested |= by == 0x40;
				last = by;
				shown++;
			} else if (shown) {
				gaps++;
			}
			TouchFrame(&ctx, &g, &idle);
		}
		if (AA_CASE_BANNER) {
			CHECK(first == 0xC0 && rising && rested && bx == 0x20 && ep == 0);
			CHECK(shown > 30 && gaps > 0 && !AaTitle_Banner(&g, &ep, &bx, &by));
		} else {
			CHECK(shown == 0);
		}
	}
	TOUCH_UNTIL(g.state != 1, 400, &idle);
	CHECK(g.state == 3 && g.sub_state == 0 && g.section == 0);
	CHECK(touch.state[0] == AA_TS_REST2 && touch.mode[0] == 0);
	CHECK(port_trace.title_art == AA_TITLE_ART_NONE);

	// Continue: a save of part 5 at case 2's progress.
	StartBig(&ctx, &g);
	memset(&port_trace, 0, sizeof port_trace);
	AaTouch_Reset(&touch);
	port_save.valid = 1;
	port_save.part = 5;
	port_save.progress = 0x21;
	port_save.place[3] = 7;
	g.state = 1;
	g.sub_state = 0;
	g.fade_kind = 0;
	g.display->flags |= AA_DF_TEXT_LAYER;       /* the suspend's box, up */
	TOUCH_UNTIL(touch.state[0] == AA_TS_TITLE && touch.mode[0] == 1
	            && touch.phase[0] == 2, 400, &idle);
	/* 0x0201A508: the title's display word, the text layer off. */
	CHECK(g.display->flags == 0x00211910u);
	CHECK(!(g.display->flags & AA_DF_TEXT_LAYER));
	CHECK(g.progress == 0x21 && g.card_option == 1);
	CHECK(port_trace.title_count == 2);
	{
		// Down goes round New Game, Continue and the port's Settings,
		// Up back (the core's keys: the platform hands it Left and
		// Right as Up and Down); A on Settings opens the settings
		// screen, where A and Right step "Fast Forward Text" on and
		// Left back, round, and B goes back, writing it.
		static const AaPad up_key = { 0, AA_KEY_UP };
		static const AaPad b_key = { 0, AA_KEY_B };
		static const AaPad left_key = { 0, AA_KEY_LEFT };
		static const AaPad right_key = { 0, AA_KEY_RIGHT };

		TouchFrame(&ctx, &g, &down_key);
		CHECK(g.card_option == AA_TITLE_SETTINGS);
		TouchFrame(&ctx, &g, &down_key);
		CHECK(g.card_option == 0);
		TouchFrame(&ctx, &g, &up_key);
		CHECK(g.card_option == AA_TITLE_SETTINGS);
		CHECK(AaVm_FastForward() == AA_FF_READ);
		unsigned row = 9;

		TouchFrame(&ctx, &g, &a_key);
		CHECK(touch.phase[0] == 5 && port_trace.title_menu == AA_TITLE_MENU_SETTINGS);
		CHECK(AaTitle_SettingsUp(&g, &row) && row == 0 && AaSettings_Value(AA_SETTING_FF) == AA_FF_READ);
		CHECK(!strcmp(AaSettings_Name(AA_SETTING_FF), "Fast Forward Text"));
		CHECK(!strcmp(AaSettings_ValueName(AA_SETTING_FF), "Read Only"));
		CHECK(!strcmp(AaSettings_Help(AA_SETTING_FF),
		              "If enabled, use B to quickly skip through text sequences"));
		CHECK(!strcmp(AaSettings_Help(AA_SETTINGS), ""));
		CHECK(AaSettings_Count(AA_SETTING_FF) == 3 && AaSettings_Count(AA_SETTINGS) == 0);
		CHECK(!strcmp(AaSettings_ValueNameOf(AA_SETTING_FF, AA_FF_OFF), "Off"));
		CHECK(!strcmp(AaSettings_ValueNameOf(AA_SETTING_FF, 3), ""));
		TouchFrame(&ctx, &g, &a_key);
		CHECK(AaVm_FastForward() == AA_FF_ALL);
		CHECK(!strcmp(AaSettings_ValueName(AA_SETTING_FF), "All Text"));
		TouchFrame(&ctx, &g, &right_key);
		CHECK(AaVm_FastForward() == AA_FF_OFF);
		CHECK(!strcmp(AaSettings_ValueName(AA_SETTING_FF), "Off"));
		TouchFrame(&ctx, &g, &right_key);
		CHECK(AaVm_FastForward() == AA_FF_READ);
		TouchFrame(&ctx, &g, &left_key);
		CHECK(AaVm_FastForward() == AA_FF_OFF);
		TouchFrame(&ctx, &g, &left_key);
		CHECK(AaVm_FastForward() == AA_FF_ALL && port_save.settings_writes == 0);
		TouchFrame(&ctx, &g, &down_key);        // one setting: Down stays on it
		CHECK(AaTitle_SettingsUp(&g, &row) && row == AA_SETTING_FF);
		CHECK(AaVm_FastForward() == AA_FF_ALL);
		TouchFrame(&ctx, &g, &b_key);
		CHECK(touch.phase[0] == 2 && port_trace.title_menu == AA_TITLE_MENU_NEW);
		CHECK(port_save.settings_writes == 1 && port_save.settings_skip == (int) AA_FF_ALL);
		CHECK(port_save.settings_byte == 0x01u);
		CHECK(!AaTitle_SettingsUp(&g, &row));
		CHECK(g.card_option == AA_TITLE_SETTINGS);
		// The byte read back. perf56's and 57's (bit 0 the skip) read
		// as they were; perf58's box bits (1-2, and 4-5 after) are
		// passed over.
		AaSettings_FromByte(0);
		CHECK(AaVm_FastForward() == AA_FF_READ && AaSettings_Byte() == 0);
		AaSettings_FromByte(1u | 3u << 1);
		CHECK(AaVm_FastForward() == AA_FF_ALL && AaSettings_Byte() == 0x01u);
		AaSettings_FromByte(0x08u | 2u << 4);
		CHECK(AaVm_FastForward() == AA_FF_OFF && AaSettings_Byte() == 0x08u);
		CHECK(!strcmp(AaSettings_Name(AA_SETTINGS), ""));
		AaSettings_FromByte(0);         // the DS's rule for the tests after
		TouchFrame(&ctx, &g, &down_key);
		CHECK(g.card_option == 0);
		TouchFrame(&ctx, &g, &down_key);
		CHECK(g.card_option == 1);
	}
	TouchFrame(&ctx, &g, &a_key);
	{
		// The LOAD panel (0x0204A2EC): b3 0 puts it at 0x100, b3 1
		// reads the slot and plays 0x31, b3 2 slides it in twelve a
		// frame and types the details where it stops (the 22nd).
		int px;
		unsigned k;

		TOUCH_UNTIL(touch.mode[0] == 4 && touch.state_b3[0] == 2, 200, &idle);
		CHECK(touch.state_b3[0] == 2 && port_trace.effects > 0
		      && port_trace.effect[port_trace.effects - 1] == 0x31);
		CHECK(!AaTitle_ContinuePanel(&g, &px));
		TouchFrame(&ctx, &g, &idle);
		CHECK(AaTitle_ContinuePanel(&g, &px) && px == 0x100 - 12);
		for (k = 1; k < 40 && touch.state_b3[0] == 2; ++k)
			TouchFrame(&ctx, &g, &idle);
		CHECK(k == 22 && touch.state_b3[0] == 3);
		CHECK(AaTitle_ContinuePanel(&g, &px) && px == 0);
	}
	TOUCH_UNTIL(touch.mode[0] == 4 && touch.phase[0] == 1, 200, &idle);
	CHECK(touch.mode[0] == 4 && touch.phase[0] == 1 && g.section == 5);
	CHECK(port_trace.title_menu == AA_TITLE_MENU_CONTINUE);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(g.state != 1, 400, &idle);
	CHECK(g.state == 4 && g.sub_state == 0 && g.section == 5);
	CHECK(g.place[3] == 7);

	// Continue from a save at an investigation's end: it names the trial
	// after it, part 2, and the part table (0x020AAAE8) starts a trial
	// in game state 3, not 4.
	StartBig(&ctx, &g);
	memset(&port_trace, 0, sizeof port_trace);
	AaTouch_Reset(&touch);
	port_save.valid = 1;
	port_save.part = 2;
	port_save.progress = 0x11;
	g.state = 1;
	g.sub_state = 0;
	g.fade_kind = 0;
	TOUCH_UNTIL(touch.state[0] == AA_TS_TITLE && touch.mode[0] == 1
	            && touch.phase[0] == 2, 400, &idle);
	CHECK(g.card_option == 1);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.mode[0] == 4 && touch.phase[0] == 1, 200, &idle);
	CHECK(touch.mode[0] == 4 && g.section == 2);
	{
		// B: the panel slides back out eight a frame from the second
		// frame (0x02049CA8), off at 0x100 as mode 1 comes back.
		static const AaPad b_key = { 0, AA_KEY_B };
		int px;

		TouchFrame(&ctx, &g, &b_key);
		CHECK(touch.phase[0] == 3 && AaTitle_ContinuePanel(&g, &px) && px == 0);
		TouchFrame(&ctx, &g, &idle);
		CHECK(AaTitle_ContinuePanel(&g, &px) && px == 0);
		TouchFrame(&ctx, &g, &idle);
		CHECK(AaTitle_ContinuePanel(&g, &px) && px == 8);
		TOUCH_UNTIL(touch.mode[0] != 4, 60, &idle);
		CHECK(touch.mode[0] == 1 && !AaTitle_ContinuePanel(&g, &px));
		TOUCH_UNTIL(touch.mode[0] == 1 && touch.phase[0] == 2, 200, &idle);
		TouchFrame(&ctx, &g, &a_key);
		TOUCH_UNTIL(touch.mode[0] == 4 && touch.phase[0] == 1, 200, &idle);
		CHECK(touch.mode[0] == 4 && g.section == 2);
	}
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(g.state != 1, 400, &idle);
	CHECK(g.state == 3 && g.sub_state == 0 && g.section == 2);
	memset(&port_save, 0, sizeof port_save);

	// A suspended game: Continue offers both rows, "From save point."
	// (0, the cursor's start) and "From chapter start." (1); Down toggles
	// (0x0204A15C, effect 0x2A), and row 1 starts the part over, its
	// state from the part table rather than state 13's resume.
	StartBig(&ctx, &g);
	memset(&port_trace, 0, sizeof port_trace);
	AaTouch_Reset(&touch);
	port_trace.save_suspended = 1;
	port_save.valid = 1;
	port_save.part = 2;
	port_save.progress = 0x11;
	g.state = 1;
	g.sub_state = 0;
	g.fade_kind = 0;
	TOUCH_UNTIL(touch.state[0] == AA_TS_TITLE && touch.mode[0] == 1
	            && touch.phase[0] == 2, 400, &idle);
	CHECK(g.card_option == 1);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.mode[0] == 4 && touch.phase[0] == 1, 200, &idle);
	CHECK(touch.mode[0] == 4 && g.card_option == 0);
	CHECK(port_trace.title_menu == AA_TITLE_MENU_CONTINUE && port_trace.title_count == 2);
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.card_option == 1 && port_trace.effect[port_trace.effects - 1] == 0x2A);
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.card_option == 0);
	TouchFrame(&ctx, &g, &down_key);
	CHECK(g.card_option == 1);
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(g.state != 1, 400, &idle);
	CHECK(g.state == 3 && g.sub_state == 0 && g.section == 2);
	memset(&port_save, 0, sizeof port_save);
	port_trace.save_suspended = 0;

	// And the episode select's count: case 3 reached offers three.
	g.progress = 0x30;
	CHECK(AaTitle_Episodes(&g) == (AA_ALL_EPISODES ? 4u : 3u));
	g.progress = 0x5F;
	CHECK(AaTitle_Episodes(&g) == 4);          /* never the fifth */
}

// **The part's start** (game state 13, src/aa_part.c): the card's
// message runs from the resident section (8 + part; here message 8 is
// a halt), the blend runs its 16 levels down, A fades out and the part
// table's state follows at sub-state 0; B goes to the title; "Load
// failed." goes through 0x1E to the title.
static void test_part_start(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	static const AaPad b_key = { 0, AA_KEY_B };
	AaCtx ctx;
	AaGlobals g;
	uint16_t *t;
	unsigned n;

	StartBig(&ctx, &g);
	t = (uint16_t *) (void *) ((uint8_t *) big_section + BIG_TOKENS_AT);
	t[7 * 8 + 1] = 0x45;                    /* {45}: the card's halt */
	t[7 * 8 + 2] = 0x0D;
	t[8 * 8 + 1] = 0x45;
	t[8 * 8 + 2] = 0x0D;
	memset(&port_trace, 0, sizeof port_trace);
	g.section = 0;
	g.state = 13;
	g.sub_state = 0;
	g.fade_kind = 0;
	for (n = 0; n < 4 && g.sub_state < 2; ++n) {
		AaState_Run(&ctx, &g, &idle);
		AaFrame_Fade(&g);
	}
	CHECK(g.sub_state == 2 && g.script_on == 0);
	CHECK(port_trace.picture_now == 0x43 && g.scene->picture == 0x43);
	for (n = 0; n < 200 && g.sub_state == 2; ++n) {
		AaState_Run(&ctx, &g, &idle);
		AaFrame_Fade(&g);
	}
	CHECK(g.sub_state == 3 && g.script_on == 1 && ctx.message == 8);
	CHECK(g.display->blend_control == 0x0840 && g.display->blend_alpha == 0x1000);
	for (n = 0; n < 40 && g.fade_step != 0; ++n) {
		if (g.script_on)
			AaVm_Run(&ctx, &g, &idle);
		AaState_Run(&ctx, &g, &idle);
	}
	CHECK(g.fade_step == 0 && g.display->blend_alpha == 0x0010);
	CHECK(ctx.flags & AA_CF_HALTED);
	AaState_Run(&ctx, &g, &a_key);
	CHECK(g.sub_state == 5 && g.fade_kind == 2 && g.script_on == 0);
	for (n = 0; n < 200 && g.fade_kind != 0; ++n)
		AaFrame_Fade(&g);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == AaSection_PartState(0) && g.sub_state == 0);

	// B: the title.
	StartBig(&ctx, &g);
	t = (uint16_t *) (void *) ((uint8_t *) big_section + BIG_TOKENS_AT);
	t[8 * 8 + 1] = 0x45;
	t[8 * 8 + 2] = 0x0D;
	g.section = 0;
	g.state = 13;
	g.sub_state = 0;
	g.fade_kind = 0;
	for (n = 0; n < 240 && g.sub_state != 3; ++n) {
		AaState_Run(&ctx, &g, &idle);
		AaFrame_Fade(&g);
	}
	for (n = 0; n < 8; ++n)
		AaVm_Run(&ctx, &g, &idle);
	AaState_Run(&ctx, &g, &b_key);
	CHECK(g.sub_state == 6);
	for (n = 0; n < 200 && g.fade_kind != 0; ++n)
		AaFrame_Fade(&g);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 1 && g.sub_state == 0);

	// The backup missing: "Load failed." (message 7), then the title.
	StartBig(&ctx, &g);
	t = (uint16_t *) (void *) ((uint8_t *) big_section + BIG_TOKENS_AT);
	t[7 * 8 + 1] = 0x45;
	t[7 * 8 + 2] = 0x0D;
	port_trace.save_missing = 1;
	g.section = 0;
	g.state = 13;
	g.sub_state = 0;
	g.fade_kind = 0;
	for (n = 0; n < 240 && g.sub_state != 0x1E; ++n) {
		AaState_Run(&ctx, &g, &idle);
		AaFrame_Fade(&g);
	}
	CHECK(g.sub_state == 0x1E && ctx.message == 7);
	for (n = 0; n < 8; ++n)
		AaVm_Run(&ctx, &g, &idle);
	AaState_Run(&ctx, &g, &a_key);
	CHECK(g.sub_state == 6 && g.fade_kind == 2);
	port_trace.save_missing = 0;
}

// **The testimony's banner** (game state 5, src/aa_trial.c): the two
// halves part to the middle, the flash, the joined card, the two halves
// again from the centre parting faster and faster, then the marker's
// blink under the script and R to the record.
static void test_testimony(void)
{
	static const uint8_t no_animations[0x10000];
	static const AaPad r_key = { 0, AA_KEY_R };
	AaCtx ctx;
	AaGlobals g;
	AaObject *left, *right, *joined;
	unsigned steps, n;
	int x0;

	StartBig(&ctx, &g);
	port_pair_animations = no_animations;
	memset(&port_trace, 0, sizeof port_trace);
	g.state = 5;
	g.sub_state = 0;
	g.state_b2 = 0;
	g.fade_kind = 0;
	g.ui2_byte1 = 7;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 3 && g.ui2_byte1 == 0);
	AaState_Run(&ctx, &g, &idle);
	left = AaAnim_Find(&g, 0x16);
	right = AaAnim_Find(&g, 0x17);
	CHECK(left && right && g.state_b2 == 1 && g.ui2_byte6 == 0);
	x0 = left->x;
	for (steps = 0; g.state_b2 == 1 && steps < 100; ++steps)
		AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 2 && (int) steps == (0x80 - x0 + 9) / 10);
	CHECK(AaAnim_Find(&g, 0x16) == 0 && AaAnim_Find(&g, 0x14) != 0);
	CHECK(g.fade_kind == 3 && g.fade_step == 8 && g.fade_period == 1);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 2);                 // the fade has the frame
	g.fade_kind = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 3);
	joined = AaAnim_Find(&g, 0x14);
	CHECK(joined != 0);
	joined->flags |= AA_OF_PLAYING;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_b2 == 3 && AaAnim_Find(&g, 0x14) == joined);
	joined->flags &= ~AA_OF_PLAYING;
	AaState_Run(&ctx, &g, &idle);
	left = AaAnim_Find(&g, 0x16);
	right = AaAnim_Find(&g, 0x17);
	CHECK(g.state_b2 == 4 && AaAnim_Find(&g, 0x14) == 0);
	CHECK(left && right && left->x == 0x80 && left->y == 0x3A && right->x == 0x80);
	// The parting: 0, 1, 2 ... 12 a frame, then 12: past 0x12C on the
	// twenty-first frame.
	for (steps = 0; g.sub_state == 3 && steps < 100; ++steps)
		AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 1 && steps == 21 && g.ui2_byte6 == 12);
	CHECK(AaAnim_Find(&g, 0x16) == 0 && AaAnim_Find(&g, 0x17) == 0);
	// The marker blinks: shown for 0x50 frames, hidden to 0x64, again.
	for (n = 0; n < 0x50; ++n)
		AaState_Run(&ctx, &g, &idle);
	CHECK(g.ui2_byte1 == 0x50 && port_trace.sprites_hidden == 0);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.ui2_byte1 == 0x51 && port_trace.sprites_hidden == 1);
	for (n = 0; n < 0x14; ++n)
		AaState_Run(&ctx, &g, &idle);
	CHECK(g.ui2_byte1 == 0 && port_trace.sprites_hidden == 0x14);
	// R while the script waits: the record, with the way back.
	ctx.flags |= AA_CF_IN_WAIT;
	touch.request = 0;
	touch.busy_word = 0;
	touch.busy_byte = 0;
	g.flags1 = 0;                           /* the key gates: nothing off */
	g.scene->scrolling = 0;
	AaState_Run(&ctx, &g, &r_key);
	// The word to come back to keeps b2 as the card left it (4): the
	// original writes only the sub-state when the card is done.
	CHECK(g.state == 7 && g.sub_state == 0 && g.return_state == 0x00040105);
	CHECK(g.ui2_byte1 == 0);
	// Opcode 28's zero steps sub-state 1 on to 2, which is the way out.
	g.state = 5;
	g.sub_state = 2;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 3 && g.sub_state == 1);
}

// **The cross-examination's screen** (touch state 04, src/aa_touch_xe.c),
// driven by hand through its interlock with game state 6: the title's
// level, the tap panel, the plates, a next-statement request eaten by
// the plates, and a present that empties the stack to the text screen.
static void test_xe_screen(void)
{
	AaCtx ctx;
	AaGlobals g;
	AaTouchScreen *s;
	unsigned n;

	StartBig(&ctx, &g);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_TEXT;
	touch.mode[0] = 4;
	AaTouch_Push(&touch, AA_TS_TEXT2);
	s = AaTouch_Screen(&touch);
	g.state = 6;
	g.sub_state = 3;
	g.state_b2 = 0;
	g.fade_kind = 0;
	g.testimony_first = 0x82;
	ctx.message = 0x83;
	ctx.flags = 0;
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 0 && touch.phase[1] == 1);   /* the busy byte is the pump's */
	CHECK(s->slot[0].x == -0x100 && s->slot[2].x == 0x100);
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 1 && touch.phase[1] == 0 && touch.state_b3[1] == 0);
	AaTouch_Frame(&ctx, &g, &idle);
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.state_b3[1] == 2 && s->slot[0].byte18 == 0x19 && s->plate[0].hidden == 1);
	// No flash yet: the level races to 0xDD and holds.
	for (n = 0; n < 20; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(s->slot[1].size == 0xDD && s->slot[0].delay == 0x18 && touch.state_b3[1] == 2);
	CHECK(s->slot[0].y == 0x32 - 0x18 && s->slot[1].y == 0x32 - 0x18 + 0x30 + 4);
	// The flash: the frame it starts still adds the 0x19 (0xF6), then
	// one level every sixth frame from frame 8 (0xF7) to 0x100 at
	// frame 62, then 0x14 frames counted there: b3 3 at frame 81, for
	// the game's card.
	g.fade_kind = 3;
	for (n = 0; n < 200 && touch.state_b3[1] == 2; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.state_b3[1] == 3 && n == 81);
	CHECK(s->slot[1].size == 0x100);
	// The game's words rise (b2 4): the phase steps, the second
	// screen's fade to white and back (4, 1, 1 then 3, 1, 1: sixteen
	// levels each, 0x020520B8 and 0x02052100 wait), and the pieces of
	// layout 0xF0 settle at once: mode 3.
	g.state_b2 = 4;
	for (n = 0; n < 60 && touch.mode[1] == 1; ++n)
		TouchFade2(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 3 && touch.phase[1] == 0 && n > 32 && n < 40);
	// The tap panel comes in; arrived, the busy word clears.
	touch.busy_word = 1;
	for (n = 0; n < 60 && touch.phase[1] < 2; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.phase[1] == 2 && touch.busy_word == 0);
	// The statement halts: the panel goes, the plates come, mode 4.
	g.sub_state = 1;
	ctx.flags |= AA_CF_HALTED;
	for (n = 0; n < 200 && touch.mode[1] == 3; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 4 && touch.phase[1] == 0 && touch.busy_word == 0);
	CHECK(s->plate[0].x == 0x10 && s->plate[1].x == 0x86 && s->plate[0].pressed == 3);
	// Next statement: the request lingers while halted, is eaten once
	// the new statement types, and the plate presses and grows back.
	CHECK(AaTouch_Request(&touch, 0x47, g.lives) == 1);
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.request == 0x47);
	ctx.flags &= ~AA_CF_HALTED;
	ctx.message = 0x84;
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.request == 0 && s->panel_phase == 4 && s->plate[1].pressed == 1);
	for (n = 0; n < 40 && s->panel_phase == 4; ++n) {
		if (n == 20)
			ctx.flags |= AA_CF_HALTED;
		AaTouch_Frame(&ctx, &g, &idle);
	}
	CHECK(s->panel_phase == 2 && s->plate[1].pressed == 0 && s->plate[1].size == 100);
	CHECK(s->plate[0].pressed == 0);    /* not the first statement any more */
	// Present: mode 5, the plates out, the stack emptied to the text
	// screen at mode 1 with layout 2.
	CHECK(AaTouch_Request(&touch, 0x0C, g.lives) == 1);
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 5 && s->byteb8 == 2 && touch.busy_word == 3);
	for (n = 0; n < 60 && touch.depth == 1; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.depth == 0 && touch.state[0] == AA_TS_TEXT && touch.mode[0] == 1);
	CHECK(port_trace.touch_layout == 2);

	// Back from a press (the record 0x0204): mode 2 lays the screen out
	// again and brings the plates; arrived, mode 4.
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_TEXT;
	touch.mode[0] = 4;
	AaTouch_Push(&touch, AA_TS_TEXT2);
	touch.mode[1] = 2;
	s = AaTouch_Screen(&touch);
	g.state = 6;
	g.sub_state = 1;
	ctx.flags = 0;
	for (n = 0; n < 200 && touch.mode[1] == 2; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	if (touch.mode[1] != 4)
		printf("xe mode 2: phase %u bits %u settled %d cleared %d busy_byte %u\n",
		       touch.phase[1], s->panel_bits, AaPiece_Settled(&touch.pieces),
		       AaPiece_Cleared(&touch.pieces), touch.busy_byte);
	CHECK(touch.mode[1] == 4 && touch.busy_word == 0);
}

// **The trial's present** (sub_02031514, src/aa_trial.c) on the
// generated table's first section: the wrong item goes to one of the
// four resident put-downs with the statement to come back to, the right
// one to the row's message with the dialogue to come back to, both
// through the testimony's ending; after opcode 21 the record presents
// the item itself.
static void test_trial_present(void)
{
	static const AaPad x_key = { 0, AA_KEY_X };
	static const uint8_t no_animations[0x10000];
	AaCtx ctx;
	AaGlobals g;
	const AaTrialPresentRow *row;

	if (aa_trial_present_range[0].count == 0)
		return;                 /* no table baked: nothing to test */
	row = &aa_trial_present_rows[aa_trial_present_range[0].first];
	StartBig(&ctx, &g);
	port_pair_animations = no_animations;
	memset(&port_trace, 0, sizeof port_trace);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_RECORD;  /* request 0x1B needs the record up */
	g.section = 0;
	g.state = 7;
	g.sub_state = 1;
	g.state_b3 = 1;
	g.flags1 = 0;
	ctx.message = row->statement;
	g.screen->profiles = 0;
	g.screen->selected = 0;
	g.screen->evidence[0] = (uint8_t) (row->item + 1);     /* a wrong one */
	touch.request = 0;
	AaState_TrialPresent(&ctx, &g, &idle);
	CHECK(g.state == 7 && touch.request == 0);              /* X not pressed */
	AaState_TrialPresent(&ctx, &g, &x_key);
	CHECK(touch.request == 0x1B && g.state == 6 && g.sub_state == 5);
	CHECK(ctx.message >= 0x2D && ctx.message <= 0x30 && ctx.next_message == row->statement);
	CHECK(g.return_state == 0x0106 && g.fade_kind == 3 && g.fade_step == 4);
	CHECK(g.shake_frames == 0x1E && (g.flags1 & AA_GF1_SHAKING) && g.script_on == 0);
	CHECK(g.ui2_byte1 == 10 && !(g.display->flags & AA_DF_TEXT_LAYER));
	CHECK(AaAnim_Find(&g, 2) != 0);

	StartBig(&ctx, &g);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_RECORD;
	g.section = 0;
	g.state = 7;
	g.sub_state = 1;
	g.state_b3 = 1;
	g.flags1 = 0;
	ctx.message = row->statement;
	g.screen->profiles = 0;
	g.screen->selected = 2;
	g.screen->evidence[2] = (uint8_t) row->item;            /* the right one */
	touch.request = 0;
	AaState_TrialPresent(&ctx, &g, &x_key);
	CHECK(g.state == 6 && g.sub_state == 5 && ctx.message == row->hit);
	CHECK(g.return_state == 0x0103 && ctx.byte5f == (row->window == 0));

	// After opcode 21 (bits 8 and 9): the record presents it itself.
	StartBig(&ctx, &g);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_RECORD;
	g.section = 0;
	g.state = 7;
	g.sub_state = 1;
	g.state_b3 = 1;
	g.flags1 = AA_GF1_BITS89;
	ctx.message = row->statement;
	AaState_TrialPresent(&ctx, &g, &x_key);
	CHECK(g.state == 7 && g.sub_state == 7 && ctx.window_shown == 0);
	CHECK((g.flags1 & AA_GF1_BITS89) == 0);
}

// **The script sprites' frame** (sub_02023E58, src/aa_sprite.c): a move
// of opcode 3B's kind climbs byte 7 by byte 3 to byte 6 and lands
// exactly; opcode 6B's kind moves the entry by its words for its count;
// both clear the busy bit opcode 3D waits on. Blinking hides the entry
// for the low half of a 32-frame count.
static void test_sprite_pass(void)
{
	AaCtx ctx;
	AaGlobals g;
	AaSprite *sp;
	unsigned n;

	StartBig(&ctx, &g);
	memset(&port_trace, 0, sizeof port_trace);
	AaScene_Clear(g.scene);
	sp = &g.scene->sprite[0];
	sp->id = 1;
	sp->oam = 0x29;
	sp->attr0 = 0x0050;             /* y 0x50 */
	sp->attr1 = 0x0040;             /* x 0x40 */
	sp->attr2 = 0x6800;
	sp->byte4 = 1;                  /* down */
	sp->byte3 = 5;                  /* five a frame */
	sp->byte6 = 12;                 /* twelve in all */
	sp->byte7 = 0;
	sp->flags = AA_SPF_BUSY;
	ctx.flags = 0;
	AaSprite_Pass(&ctx, &g);
	CHECK((sp->attr0 & 0xFF) == 0x55 && (sp->flags & AA_SPF_BUSY) && sp->byte7 == 5);
	CHECK(port_trace.sprite_oam_slot == 0x29 && port_trace.sprite_oam_attr[0] == 0x55);
	AaSprite_Pass(&ctx, &g);
	CHECK((sp->attr0 & 0xFF) == 0x5A && (sp->flags & AA_SPF_BUSY));
	AaSprite_Pass(&ctx, &g);                /* 15 > 12: the last step trimmed to 2 */
	CHECK((sp->attr0 & 0xFF) == 0x5C && !(sp->flags & AA_SPF_BUSY) && sp->byte3 == 2);
	// Opcode 6B's kind: the words move the entry, the record only at the end.
	sp->byte4 = 4;
	sp->flags = AA_SPF_BUSY;
	ctx.word8e = 2;
	ctx.word8c = 3;
	ctx.word8a = 5;
	AaSprite_Pass(&ctx, &g);
	CHECK((sp->flags & AA_SPF_BUSY) && (sp->attr0 & 0xFF) == 0x5C);
	CHECK(port_trace.sprite_oam_attr[0] == 0x5F && port_trace.sprite_oam_attr[1] == 0x45);
	AaSprite_Pass(&ctx, &g);
	CHECK(!(sp->flags & AA_SPF_BUSY) && (sp->attr0 & 0xFF) == 0x5F && (sp->attr1 & 0x1FF) == 0x45);
	// At rest: the context's offsets shift the entry, and a blink hides it.
	ctx.sprite_dx = 3;
	ctx.sprite_dy = 2;
	AaSprite_Pass(&ctx, &g);
	CHECK(port_trace.sprite_oam_attr[0] == 0x61 && port_trace.sprite_oam_attr[1] == 0x48);
	// (The seven free records hide their entries 0x2A-0x30 every pass,
	// so the last hide is theirs; what shows the blink is that no
	// entry is written for 0x29 while the count is below 16.)
	sp->byte1 = 1;
	sp->byte2 = 0;
	port_trace.sprite_oam_slot = 0;
	for (n = 0; n < 15; ++n)
		AaSprite_Pass(&ctx, &g);
	CHECK(sp->byte2 == 15 && port_trace.sprite_oam_slot == 0);
	AaSprite_Pass(&ctx, &g);
	CHECK(sp->byte2 == 16 && port_trace.sprite_oam_slot == 0x29);
	// The context's flag 4 stops the pass whole.
	ctx.flags = AA_CF_FIXED_SPEED;
	port_trace.sprite_oam_slot = 0;
	AaSprite_Pass(&ctx, &g);
	CHECK(port_trace.sprite_oam_slot == 0);
}

// **The evidence examine** (touch state 0E, src/aa_touch_xexam.c): the
// picture slides up over 24 frames, the banner comes in, the cursor
// eases to the middle, the pad's held keys move it three a frame within
// the clamps, X closes the box and answers by the row's quads, and the
// screen pops with the script on its message.
static void test_xexam_screen(void)
{
	static const uint8_t no_animations[0x10000];
	static const AaPad hold_right = { AA_KEY_RIGHT, 0 };
	static const AaPad hold_up = { AA_KEY_UP, 0 };
	AaCtx ctx;
	AaGlobals g;
	AaTouchScreen *s;
	const AaXexamRow *row = &aa_xexam_rows[0];
	unsigned n;
	int cx, cy;

	StartBig(&ctx, &g);
	port_pair_animations = no_animations;
	memset(&port_trace, 0, sizeof port_trace);
	AaTouch_Reset(&touch);
	touch.state[0] = AA_TS_TEXT;
	touch.mode[0] = 4;
	AaTouch_Push(&touch, AA_TS_XEXAM);
	s = AaTouch_Screen(&touch);
	g.state = 3;
	g.sub_state = 1;
	g.ui_byte9 = 0;
	g.scene->picture = 3;
	g.scene->scroll_x = 0;
	g.scene->scroll_y = 0;
	ctx.flags = 0;
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 1 && s->cursor_x == 0x80 && s->cursor_y == 0x60 && s->flag21 == 1);
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.picture == 3 && touch.phase[1] == 1);
	// Phase 1 waits for the second screen's fade out (2, 1, 2, 9) from
	// level 0: eight steps (0x02050050), then goes on the ninth frame.
	AaFrame_Fade2(&g);
	for (n = 1; n < 20 && touch.phase[1] == 1; ++n)
		TouchFade2(&ctx, &g, &idle);
	CHECK(n == 9);
	/* The DS's top screen shows the bench (0x70) here; the port's one
	   view keeps the examined picture (XX_TOUCH_PROMPT 0). */
	CHECK(touch.phase[1] == 2 && port_trace.picture_show != 0x70 && (g.display->flags & AA_DF_LAYER_2));
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.phase[1] == 3 && port_trace.picture_show == 3 && ctx.sprite_dy == 8);
	for (n = 0; n < 40 && touch.mode[1] == 1; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	// From 0 the nine-bit y goes 0x1F8, 0x1F0 ... 0x140 (all past 0x13F)
	// and stops on the frame it would reach 0x138: 25 frames.
	CHECK(n == 25 && touch.mode[1] == 2 && g.display->layer2_y == 0x13F);
	CHECK(ctx.sprite_dy == 8 * 25 && ctx.window_shown == 1 && !(g.display->flags & AA_DF_LAYER_2));
	// The banner's count, 0x18 frames up -- its touch-screen prompt and
	// arrows not made on the port (XX_TOUCH_PROMPT 0), the box left at
	// rest; then the eased cursor from (0, 0x18) to the middle.
	for (n = 0; n < 60 && touch.phase[1] == 0; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.phase[1] == 1 && !AaAnim_Find(&g, 0x44) && !AaAnim_Find(&g, 0x46));
	CHECK(g.display->text_scroll_y == 0);
	CHECK(s->flag21 == 0 && g.ex_x == 0 && g.ex_y == 0x18);
	for (n = 0; n < 60 && touch.mode[1] == 2; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 3 && g.ex_x == 0x80 && g.ex_y == 0x60 && touch.busy_word == 0);
	// Held Right: three a frame; Up is clamped at 0x20 in the middle.
	AaTouch_Frame(&ctx, &g, &hold_right);
	CHECK(s->cursor_x == 0x83);
	for (n = 0; n < 40; ++n)
		AaTouch_Frame(&ctx, &g, &hold_up);
	CHECK(s->cursor_y == 0x20 && g.ex_y == 0x20);
	// The answer: the cursor put on quad a's middle by hand, then X's
	// request (0x1E) closes the box (10 frames), flashes (0x29), and
	// the pop lands the script on the quad's message.
	cx = (row->ax[0] + row->ax[1] + row->ax[2] + row->ax[3]) / 4;
	cy = (row->ay[0] + row->ay[1] + row->ay[2] + row->ay[3]) / 4;
	s->cursor_x = (int16_t) cx;
	s->cursor_y = (int16_t) cy;
	g.ex_x = (int16_t) cx;
	g.ex_y = (int16_t) cy;
	touch.state_b3[1] = 0;
	CHECK(AaTouch_Request(&touch, 0x1E, g.lives) == 1);
	AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 4 && touch.busy_word == 3);
	AaTouch_Frame(&ctx, &g, &idle);         /* mode 4's phase 0: "Take That!" */
	CHECK(AaAnim_Find(&g, 4) != 0 && touch.phase[1] == 1 && s->byte1f == 10);
	// Ten frames closing and the one that flashes, then 0x29 and the
	// one that moves on: 53 more.
	for (n = 0; n < 100 && touch.mode[1] == 4; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.mode[1] == 5 && n == 11 + 0x2A);
	for (n = 0; n < 60 && touch.depth == 1; ++n)
		AaTouch_Frame(&ctx, &g, &idle);
	CHECK(touch.depth == 0 && ctx.message == row->hit_a && g.script_on == 1);
	CHECK(ctx.sprite_dy == 0 && g.display->layer2_y == 0);
}

// **A case's closing card** (game state 11, src/aa_part.c): the script
// off, the card put up with its display word and a fade in, then the
// wait for the title.
static void test_case_closing(void)
{
	AaCtx ctx;
	AaGlobals g;

	StartBig(&ctx, &g);
	memset(&port_trace, 0, sizeof port_trace);
	g.state = 11;
	g.sub_state = 0;
	g.state_b3 = 2;
	g.fade_kind = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 1 && g.script_on == 0 && ctx.window_shown == 0);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 2 && port_trace.closing_cards == 1);
	// Its colours at sub_0201C288's level 0x20: full sepia (0x02026F34).
	CHECK(port_trace.logo_levels == 1 && port_trace.logo_level == 0x20);
	CHECK(g.display->flags == (0x00211910u | AA_DF_LAYER_2) && g.scene->flags == 9);
	CHECK(g.fade_kind == 1 && g.fade_period == 0 && g.fade_step == 1);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 2 && g.state == 11 && !g.state_trap);
}

// Presenting from the item's detail: the detail looks **two** down its
// stack, past the list, at what the record was opened over (0x02091F64,
// `sub r3, r3, #2`; 0x02092000 tests the same r3). One down found the
// list, never answered request 0x1B, and the record stayed up over the
// objection (the user, on the console).
static void test_detail_present_depth(void)
{
	AaCtx ctx;
	AaGlobals g;

	StartBig(&ctx, &g);
	g.section = 1;
	AaSection_Enter(&g, 1);
	g.state = 7;
	g.state_b3 = 1;
	g.screen->evidence_count = 1;
	g.screen->evidence[0] = 20;
	// A testimony (touch state 04) under the list and the detail.
	touch.depth = 2;
	touch.state[0] = AA_TS_TEXT2;
	touch.state[1] = AA_TS_RECORD;
	touch.state[2] = AA_TS_DETAIL;
	touch.mode[2] = 1;
	touch.phase[2] = 0;
	touch.request = 0x1B;
	AaTouch_State0C(&ctx, &g, &idle);
	CHECK(touch.depth == 0 && touch.mode[0] == 6 && touch.phase[0] == 0);
	// Over a plain message (touch state 02): the detail's own mode 5,
	// with b3 1.
	touch.depth = 2;
	touch.state[0] = AA_TS_TEXT;
	touch.mode[2] = 1;
	touch.phase[2] = 0;
	touch.state_b3[2] = 0;
	touch.request = 0x1B;
	AaTouch_State0C(&ctx, &g, &idle);
	CHECK(touch.depth == 2 && touch.mode[2] == 5 && touch.state_b3[2] == 1);
	// And its leaving with b3 1 (0x020904B8): the depth set to 0, back
	// to the message.
	touch.phase[2] = 3;
	AaTouch_State0C(&ctx, &g, &idle);
	CHECK(touch.depth == 0 && touch.state[0] == AA_TS_TEXT);
	// b3 2, presenting from the detail: the dialogue takes the list's
	// slot, one down, not the detail's over the list.
	g.state_trap = 0;
	touch.depth = 2;
	touch.state[1] = AA_TS_RECORD;
	touch.state[2] = AA_TS_DETAIL;
	touch.mode[2] = 5;
	touch.phase[2] = 3;
	touch.state_b3[2] = 2;
	AaTouch_State0C(&ctx, &g, &idle);
	CHECK(touch.depth == 1 && touch.state[1] == AA_TS_DIALOGUE);
	CHECK(touch.state[2] == AA_TS_DETAIL);
}

static void test_record_check(void)
{
	static const AaPad a_key = { 0, AA_KEY_A };
	static const AaPad b_key = { 0, AA_KEY_B };
	static const AaPad r_key = { 0, AA_KEY_R };
	static const AaPad right_key = { 0, AA_KEY_RIGHT };
	static const AaPad left_key = { 0, AA_KEY_LEFT };
	AaCtx ctx;
	AaGlobals g;
	unsigned touch_last = 0;

	StartBig(&ctx, &g);
	g.section = 1;
	AaSection_Enter(&g, 1);
	AaSection_Room(&ctx, &g, 1, 0);
	g.state = 4;
	g.sub_state = 1;
	g.character_shown = 1;
	the_character.character = 4;
	the_character.flags = AA_OF_LIVE;
	scene.picture = 0x1E;
	g.screen->evidence_count = 2;
	g.screen->evidence[0] = 26;             // the paged one
	g.screen->evidence[1] = 23;             // the badge, no Check
	g.screen->profile_count = 1;
	g.screen->profile[0] = 1;

	ctx.halt = 1;
	CHECK(AaTouch_Request(&touch, 0x0D, g.lives) == 1);
	TOUCH_UNTIL(touch.mode[0] == 4, 120, &idle);
	TouchFrame(&ctx, &g, &r_key);
	TOUCH_UNTIL(touch.depth == 1 && touch.mode[1] == 2, 200, &idle);
	CHECK(touch.depth == 1 && touch.mode[1] == 2);
	// Into the detail: item 26 has a Check, so its plate is wanted.
	TouchFrame(&ctx, &g, &a_key);
	TOUCH_UNTIL(touch.depth == 2 && touch.mode[2] == 1, 80, &idle);
	CHECK(touch.depth == 2 && touch.mode[2] == 1);
	CHECK(touch.pieces.flags[0x0C] & AA_PIECE_WANTED);
	CHECK(AaRecord_HasCheck(&g) && AaRecord_CheckPaged(&g));
	// A: the Check. Its first page is loaded and shown, and the
	// arrow is up while it waits.
	port_trace.pictures_now = 0;
	port_trace.arrows = 0;
	TouchFrame(&ctx, &g, &a_key);
	CHECK(touch.mode[2] == 4 && touch.phase[2] == 0);
	// The view fades with the second screen: phase 0 starts it, and it
	// has made one step by the frame's end.
	CHECK(AaRecord_CheckLevel(&g) == 0);
	TouchFrame(&ctx, &g, &idle);
	CHECK(touch.phase[2] == 1 && display.brightness2 == 1 && AaRecord_CheckLevel(&g) == 1);
	TOUCH_UNTIL(touch.phase[2] == 3, 60, &idle);
	CHECK(touch.phase[2] == 3 && AaRecord_CheckUp(&g));
	CHECK(port_trace.pictures_now == 1 && port_trace.picture_now == 45);
	CHECK(port_trace.picture_show == 45 && port_trace.touch_layout == 0x1C);
	CHECK(touch.scr[2].taken == 1);         // the page element
	// Phase 3 waits for the second screen's fade in (0x02090A2C).
	TOUCH_UNTIL(g.fade2_kind == 0, 40, &idle);
	CHECK(g.fade2_kind == 0 && touch_last > 0 && AaRecord_CheckLevel(&g) == 0);
	TouchFrame(&ctx, &g, &idle);
	CHECK(port_trace.arrows >= 1 && port_trace.arrow_y == 0xA0);
	// Right: page 2, picture 46; Right: 48; Right wraps to 45; Left
	// wraps back to 48.
	TouchFrame(&ctx, &g, &right_key);
	CHECK(touch.scr[2].byte2f == 1 && port_trace.picture_now == 46);
	CHECK(port_trace.effect[port_trace.effects - 1] == 0x2B);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(touch.scr[2].byte2f == 2 && port_trace.picture_now == 48);
	TouchFrame(&ctx, &g, &right_key);
	CHECK(touch.scr[2].byte2f == 0 && port_trace.picture_now == 45);
	TouchFrame(&ctx, &g, &left_key);
	CHECK(touch.scr[2].byte2f == 2 && port_trace.picture_now == 48);
	// B: down again, the room's picture back, the detail waiting.
	TouchFrame(&ctx, &g, &b_key);
	CHECK(touch.phase[2] == 4 && port_trace.effect[port_trace.effects - 1] == 0x2C);
	CHECK(AaRecord_CheckUp(&g) && AaRecord_CheckLevel(&g) == 1);
	// The picture goes once the screen is black; the detail fades in.
	TOUCH_UNTIL(touch.phase[2] == 5, 40, &idle);
	CHECK(touch.phase[2] == 5 && !AaRecord_CheckUp(&g) && AaRecord_CheckLevel(&g) == 0x10);
	TOUCH_UNTIL(touch.mode[2] == 1, 80, &idle);
	CHECK(touch.mode[2] == 1 && touch.phase[2] == 0);
	CHECK(port_trace.picture_now == 0x1E && !AaRecord_CheckUp(&g));
	CHECK(AaRecord_CheckLevel(&g) == 0 && display.brightness2 == 0);
	CHECK(touch.scr[2].taken == 2);         // two items: the arrows again
	CHECK(!g.state_trap);
	// The badge has none: Right to it, and A does nothing.
	TouchFrame(&ctx, &g, &right_key);
	TOUCH_UNTIL(touch.mode[2] == 1, 60, &idle);
	CHECK(touch.cursor.col == 1 && !AaRecord_HasCheck(&g));
	TouchFrame(&ctx, &g, &a_key);
	CHECK(touch.mode[2] == 1 && !g.state_trap);
	(void) touch_last;
}

// The game state: the talk state's two keys and the penalty bar.
static void test_game_state(void)
{
	static const AaPad start_key = { 0, AA_KEY_START };
	static const AaPad r_key = { 0, AA_KEY_R };
	AaCtx ctx;
	AaGlobals g;
	unsigned frames;

	// R opens the court record, keeping the state to come back to, but only
	// while the script waits for the player.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 3;
	g.sub_state = 1;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 3 && port_trace.effects == 0);         // not waiting: nothing
	ctx.flags |= AA_CF_IN_WAIT;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 7 && g.return_state == 0x0103 && port_trace.effect[0] == 0x31);

	// **Game state 12 starts a real fade.** `sub_02017E54` is
	// `(kind, period, step, layers)` -- it writes globals +0x46, +0x4A,
	// +0x4B and +0x44 and zeroes the counter -- and the original here is
	// `sub_02017E54(2, 0, 1, 0x1F)`. `AaPort_Fade` is only the backend's
	// notice, so calling it without setting those left `fade_kind` at 0:
	// `AaFrame_Fade` did nothing, the screen never went to black, and
	// sub-state 1's wait fell straight through. This is what fails if
	// the five lines go missing again.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 12;
	g.sub_state = 0;
	display.brightness = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.sub_state == 1);
	CHECK(g.fade_kind == 2 && g.fade_period == 0 && g.fade_step == 1);
	CHECK(g.fade_counter == 0 && g.fade_layers == 0x1F);
	// And the wait is a wait: it does not ask the touch screen until the
	// fade has run its course.
	touch.request = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(touch.request == 0);
	for (frames = 0; g.fade_kind != 0 && frames < 200; ++frames)
		AaFrame_Fade(&g);
	CHECK(frames > 0 && frames < 200 && display.brightness == 0x10);
	// ... and the second screen's (2, 0, 1, 0x1F) beside it, from 0 up
	// to 0x10: it waits for that one too (0x02026E00).
	CHECK(g.fade2_kind == 2);
	AaState_Run(&ctx, &g, &idle);
	CHECK(touch.request == 0);
	for (frames = 0; g.fade2_kind != 0 && frames < 200; ++frames)
		AaFrame_Fade2(&g);
	CHECK(frames == 16 && display.brightness2 == 0x10);
	AaState_Run(&ctx, &g, &idle);
	CHECK(touch.request == 0x36);           // REQUEST_AFTER

	// Game state 2, the game over (state_02): the doors a column a
	// frame from 0 to 16, effect 0x56 as they meet, 120 frames held,
	// the fade out, and the title. Opcode 24 is the way in.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x24\x00\x15\x00");
	AaVm_Run(&ctx, &g, &idle);
	CHECK(g.state == 2 && g.sub_state == 0 && !g.script_on);
	port_trace.game_over_doors = 0;
	port_trace.effects = 0;
	AaState_Run(&ctx, &g, &idle);           // [0]: the tiles, the map cleared
	CHECK(g.sub_state == 1 && g.state_b2 == 0 && !g.state_trap);
	CHECK(port_trace.tilemap_clears > 0 && (display.flags & AA_DF_LAYER_2));
	for (frames = 0; g.sub_state == 1 && frames < 40; ++frames)
		AaState_Run(&ctx, &g, &idle);
	CHECK(frames == 17 && port_trace.game_over_doors == 17);
	CHECK(port_trace.game_over_columns == 16 && g.state_b2 == 0);
	CHECK(port_trace.effects == 1 && port_trace.effect[0] == 0x56);
	for (frames = 0; g.sub_state == 2 && frames < 200; ++frames)
		AaState_Run(&ctx, &g, &idle);
	CHECK(frames == 0x79 && g.sub_state == 3);
	CHECK(g.fade_kind == 2 && g.fade_period == 3 && g.fade_step == 1);
	touch.state[touch.depth] = AA_TS_PANEL;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 2 && g.sub_state == 3);        // the fade still running
	for (frames = 0; g.fade_kind != 0 && frames < 400; ++frames)
		AaFrame_Fade(&g);
	CHECK(frames > 0 && frames < 400);
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state == 1 && g.sub_state == 0 && !g.state_trap);
	CHECK(touch.state[touch.depth] == 0 && touch.mode[touch.depth] == 0);

	// Its own flag, and a scrolling background, hold it off.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 3;
	g.sub_state = 1;
	ctx.flags |= AA_CF_IN_WAIT;
	g.flags1 = AA_GF1_BIT4;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 3);
	g.flags1 = 0;
	scene.scrolling = 1;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 3);
	scene.flags15 = 2;                      // unless the scene says otherwise
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 7);

	// Start puts the game by and hands over to state 10, and tells the wait
	// to let a frame go by when it comes back.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 3;
	g.sub_state = 1;
	ctx.flags |= AA_CF_IN_WAIT;
	g.flags1 = AA_GF1_SHAKING;
	AaState_Run(&ctx, &g, &start_key);
	CHECK(g.state == 10 && port_trace.state_saves == 1 && g.return_state == 0x0103);
	CHECK(sound.state & AA_MUS_STOP_PENDING);       // nothing was playing to pause
	CHECK((ctx.scratch & 0x80) && !(g.flags1 & AA_GF1_SHAKING));

	// A fade has the frame to itself.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 3;
	g.sub_state = 1;
	ctx.flags |= AA_CF_IN_WAIT;
	g.fade_kind = 1;
	AaState_Run(&ctx, &g, &r_key);
	CHECK(g.state == 3);

	// The penalty bar: the word slides to 0xB0 four at a time, the five
	// marks are placed, and the one going plays ten frames, three apart.
	Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
	g.state = 3;
	g.sub_state = 1;
	g.flags1 = AA_GF1_BIT10;
	g.ui2_word4 = 0x100;
	g.lives = 4;
	g.penalty_from = 5;
	g.penalty_frame = 1;
	g.penalty_tick = 3;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.ui2_word4 == 0xFC && port_trace.sprite_oams >= 5);
	CHECK(port_trace.penalty_frames == 1 && port_trace.penalty_frame == 1);
	CHECK(g.penalty_frame == 2 && g.penalty_tick == 0 && port_trace.penalty_spins == 1);
	for (frames = 0; g.penalty_from != 0xFF && frames < 100; ++frames)
		AaState_Run(&ctx, &g, &idle);
	CHECK(frames == 24 && port_trace.penalty_frames == 8);  // frames 1 to 8, three apart
	CHECK(g.ui2_word4 == 0xB0);             // 0x100 down to 0xB0, four a frame

	// A state the port has not got says so rather than doing nothing.
	// **This used to be state 6**, then 4, then 14; all are transcribed
	// now. There is no state 15.
	g.state = 15;
	g.state_trap = 0;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_trap == 1);

	// **Game state 6, the cross-examination.** Its entry saves the
	// message the testimony began on -- which is what makes the first
	// statement the first -- and goes to the title card, `[3]`.
	StartSection(&ctx, &g);
	g.state = 6;
	g.sub_state = 0;
	g.state_trap = 0;
	ctx.message = 0x91;
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.testimony_first == 0x91 && g.sub_state == 3);
	CHECK(g.ui2_word4 == 0x100 && g.ui2_byte2 == 0xE0 && g.ui2_byte3 == 0xE0);

	// **The title card.** It waits for the touch record's byte 0 to read
	// 4, then brings "Cross" in from the left and "Examination" from the
	// right, ten pixels a frame each, until the left one reaches the
	// middle -- and then they are replaced by the joined card with a
	// fade from white.
	{
		static const uint8_t no_animations[0x10000];
		AaObject *left, *right;
		unsigned steps;

		port_pair_animations = no_animations;
		touch.state[touch.depth] = 0;
		AaState_Run(&ctx, &g, &idle);
		CHECK(AaAnim_Find(&g, 0x18) == 0);      // not yet
		touch.state[touch.depth] = 4;
		AaState_Run(&ctx, &g, &idle);
		left = AaAnim_Find(&g, 0x18);
		right = AaAnim_Find(&g, 0x19);
		CHECK(left && right && g.state_b2 == 1);
		CHECK(left->x == 0 && right->x == 256); // the records' own x
		for (steps = 0; g.state_b2 == 1 && steps < 100; ++steps)
			AaState_Run(&ctx, &g, &idle);
		// 0 to 0x80 at ten a frame is thirteen steps, and the last one
		// is the frame the card joins on.
		CHECK(steps == 13 && g.state_b2 == 2);
		CHECK(AaAnim_Find(&g, 0x18) == 0 && AaAnim_Find(&g, 0x15) != 0);
		CHECK(g.fade_kind == 3 && g.fade_step == 8 && g.fade_layers == 0x1F);
	}

	// The testimony: A steps to the next statement, B to the previous --
	// **but not past the first**, which is the saved message's whole job.
	{
		static const AaPad a_key = { 0, AA_KEY_A };
		static const AaPad b_key = { 0, AA_KEY_B };
		static const AaPad l_key = { 0, AA_KEY_L };
		unsigned f;

		g.state = 6;
		g.sub_state = 1;
		g.state_trap = 0;
		// The title card left a fade running, and the testimony's
		// first guard is the original's `globals + 0x46`: nothing at
		// all happens while one is going.
		CHECK(g.fade_kind != 0);
		AaState_Run(&ctx, &g, &a_key);
		CHECK(touch.request == 0);
		g.fade_kind = 0;
		// **The keys are read only once the statement has halted**
		// (context flag 8; the first reading took the wait flags),
		// and not on the halt's own first frame (the opcode counter's
		// bit 0). The entry's message is the testimony's head, so the
		// first statement is the one after it, and the test the
		// original makes is `message - 1 == testimony_first`.
		// The keys run the script's frame at once (sub_0202513C), so
		// the fixture's three messages have to be real ones.
		BuildSection();
		ctx.flags = AA_CF_HALTED;
		ctx.scratch = 0;
		g.testimony_first = 0x80;       // the fixture's head; its statements 0x81, 0x82
		ctx.message = 0x81;             // the first statement
		touch.request = 0;
		AaState_Run(&ctx, &g, &b_key);
		CHECK(touch.request == 0);      // refused: there is no previous
		ctx.flags = AA_CF_IN_WAIT;      // still typing: nothing at all
		ctx.message = 0x82;
		AaState_Run(&ctx, &g, &b_key);
		CHECK(touch.request == 0 && ctx.message == 0x82);
		ctx.flags = AA_CF_HALTED;
		ctx.scratch = 1;                // the halt's first frame: refused
		AaState_Run(&ctx, &g, &b_key);
		CHECK(touch.request == 0);
		ctx.scratch = 0;
		AaState_Run(&ctx, &g, &b_key);
		CHECK(touch.request == 0x46 && ctx.message == 0x81);

		ctx.message = 0x81;
		ctx.next_message = 0x82;
		ctx.flags = AA_CF_HALTED;
		ctx.scratch = 0;
		touch.request = 0;
		AaState_Run(&ctx, &g, &a_key);
		CHECK(touch.request == 0x47 && ctx.message == 0x82);

		// **Press needs opcode 0F to have given the statement a
		// message.** Without one, L does nothing at all.
		ctx.flags = AA_CF_HALTED;
		ctx.scratch = 0;
		touch.request = 0;
		ctx.word58 = 0;
		AaState_Run(&ctx, &g, &l_key);
		CHECK(touch.request == 0 && g.sub_state == 1);

		ctx.word58 = 0x82;
		ctx.flags = AA_CF_HALTED;
		ctx.scratch = 0;
		touch.request = 0;
		AaState_Run(&ctx, &g, &l_key);
		CHECK(g.sub_state == 4 && g.state_b2 == 0 && touch.request == 0x0C);
		// Kind 3 is the fade **from white**, a step of four every
		// frame -- the original's sub_02017E54(3, 1, 4, 0x1F).
		CHECK(g.fade_kind == 3 && g.fade_step == 4 && g.fade_period == 1);
		CHECK(g.fade_layers == 0x1F && g.fade_counter == 0);
		CHECK(g.script_on == 0 && ctx.window_shown == 0 && g.ui2_byte1 == 0x39);

		// `[4]`: 0x39 frames of "Hold it!", then the slide's set-up;
		// once the slide has stopped it takes 0F's pair: the window
		// goes away when the flag is clear, and the go-to lands on
		// word58.
		touch.request = 0;
		for (f = 0; f < 0x39; ++f)
			AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 0 && g.ui2_byte1 == 0);
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 1 && g.slide->kind == 1 && g.slide->character == 2);
		// sub_02017F44 starts the slide itself (0x02017F7C): the test
		// used to set running here, and so never saw that the port did
		// not (2026-10-26).
		CHECK(g.slide->running == 1 && g.slide->counter == 0x1E && g.slide->limit == 0x1F);
		ctx.byte5a = 0;
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 1);         // the slide still running
		g.slide->running = 0;
		AaState_Run(&ctx, &g, &idle);
		CHECK(ctx.message == 0x82 && g.sub_state == 1 && g.state_b2 == 0);

		// **`[5]`, the testimony's ending**: a fade, then 0x2E frames
		// counted off the block's byte 1, then the character slide is
		// set up and the window put away. Case 3 branches on a field
		// that has not been read, so it traps rather than guess.
		g.sub_state = 5;
		g.state_b2 = 0;
		g.ui2_byte1 = 2;
		g.fade_kind = 0;
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.ui2_byte1 == 1 && g.state_b2 == 0);     // still counting
		AaState_Run(&ctx, &g, &idle);
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 1 && g.ui2_byte1 == 0x2E);
		CHECK(g.fade_kind == 3 && g.fade_step == 4);
		for (; g.ui2_byte1 != 0; )
			AaState_Run(&ctx, &g, &idle);
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 2 && slide.kind == 1);
		CHECK(slide.character == 2 && slide.slot == 0x0B);
		CHECK(slide.running == 1 && slide.counter == 0x1E);     /* sub_02017F44's */
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 2);         // [2] waits on the slide block's +4
		slide.running = 0;              // as the frame's slide ends it
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.state_b2 == 3 && g.ui2_byte1 == 0x14);
		// Case 3: the panel numbers go back, the window is slid in
		// when ctx + 0x5F is clear, and **the state the
		// cross-examination interrupted comes back** out of
		// globals + 0x0C.
		g.state_trap = 0;
		ctx.byte5f = 0;
		g.return_state = 0x0203;        // state 3, sub-state 2
		for (; g.ui2_byte1 != 0; )
			AaState_Run(&ctx, &g, &idle);
		AaState_Run(&ctx, &g, &idle);
		CHECK(!g.state_trap && g.state == 3 && g.sub_state == 2);
		CHECK(g.ui2_word4 == 0x100 && g.ui2_byte0 == 0);
	}

	// **state3_sub0, the scene's set-up**, which used to be the trap
	// above it. A section has to be loaded, because it ends by going to
	// message 0x80.
	StartSection(&ctx, &g);
	g.state = 3;
	g.sub_state = 0;
	g.state_trap = 0;
	g.section = 2;                          // a part whose record is seeded
	AaState_Run(&ctx, &g, &idle);
	CHECK(g.state_trap == 0);               // it runs now
	// The order the original's routine has: OAM, the eight presets, the
	// text layer, four transfers, then the part's text.
	CHECK(port_trace.oam_clears == 1 && port_trace.display_presets == 8);
	CHECK(port_trace.text_layers == 1 && port_trace.transfers == 4);
	CHECK(port_trace.scene_texts == 1 && port_trace.scene_text_part == 2);
	// Picture 1 loaded and shown, then the scene left showing none.
	CHECK(port_trace.pictures_now == 1 && port_trace.picture_now == 1);
	CHECK(port_trace.picture_shows == 2 && port_trace.picture_show == 0xFFF);
	CHECK(scene.picture == 0xFFF);
	// The court record seeded from the part's own list, not merely
	// cleared: part 2 begins with seven profiles and seven items, and
	// every part in the game begins with item 23, the badge.
	CHECK(record.profile_count == 7 && record.evidence_count == 7);
	CHECK(record.evidence[0] == 23 && record.profile[0] == 10);
	// The part is above 1, so it starts with flag 0x41: Examine answers.
	CHECK(AaGlobals_Flag(&g, 0, 0x41));
	// It ends by fading in, at message 0x80, in the talk state.
	CHECK(port_trace.fades == 1 && port_trace.fade_kind == 1);
	CHECK(g.fade_kind == 1 && display.brightness == 0x10);
	CHECK(g.lives == 5 && g.penalty_from == 0xFF && g.script_on == 1);
	CHECK(ctx.message == 0x80 && ctx.window_shown == 1);
	CHECK(g.state == 3 && g.sub_state == 1);
	// And nothing of it is left out now.
	CHECK(g.scene_start_partial == 0);

	// **Opcode 2B, a penalty** (0x020299B4). It takes a life, starts the
	// mark's ten-frame break on the one being lost, and plays effect
	// 0x4C -- and **the last one sends the next message to the
	// section's game-over one**, which is the whole of what "game over"
	// is in this game: a message like any other.
	{
		static const uint16_t pen[] = { 0x2B, 0x7F };
		unsigned i;

		Start(&ctx, &g, pen);
		g.lives = 5;
		g.section = 0;
		port_trace.effects = 0;
		ctx.next_message = 0x123;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(g.lives == 4 && g.penalty_from == 5);
		CHECK(g.penalty_frame == 1 && g.penalty_tick == 3);
		CHECK(port_trace.effect[port_trace.effects - 1] == 0x4C);
		// Four lives left, so the message it was going to is untouched.
		CHECK(ctx.next_message == 0x123);

		// Down to the last: now it routes.
		for (i = 0; i < 3; ++i) {
			Start(&ctx, &g, pen);
			g.lives = (uint8_t) (4 - i);
			g.section = 0;
			ctx.next_message = 0x123;
			AaVm_Run(&ctx, &g, &idle);
			CHECK(ctx.next_message == 0x123);
		}
		Start(&ctx, &g, pen);
		g.lives = 1;
		g.section = 0;
		ctx.next_message = 0x123;
		AaVm_Run(&ctx, &g, &idle);
		CHECK(g.lives == 0 && ctx.next_message != 0x123);
	}

	// **Game state 9, the verdict.** "Guilty" is six letters, each after
	// its own delay -- ten frames apart -- and each **zooming** from
	// 0x200 to 0x100 over ten steps while its x and y stay put.
	{
		unsigned frames, seen;

		Start(&ctx, &g, (const uint16_t *) (const void *) "\x7F\x00");
		g.state = 9;
		g.sub_state = 0;
		g.state_b3 = 0;                 /* the word's fourth byte: Guilty */
		port_trace.verdict_clears = 0;
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.sub_state == 1 && g.verdict_count == 6);
		CHECK(port_trace.verdict_clears == 1);
		// and the flash from white the word comes up through (0x0202D964)
		CHECK(g.fade_kind == 3 && g.fade_period == 1 && g.fade_step == 8);
		CHECK(g.fade_layers == 0x1F && g.fade_counter == 0);
		// The first letter's delay is ten, so nothing is drawn until
		// the frame it is due.
		for (frames = 0; frames < 10; ++frames) {
			port_trace.verdict_letters = 0;
			AaState_Run(&ctx, &g, &idle);
			CHECK(port_trace.verdict_letters == 0);
		}
		// Now it draws, and at **double size** on its first step.
		port_trace.verdict_letters = 0;
		AaState_Run(&ctx, &g, &idle);
		CHECK(port_trace.verdict_letters == 1);
		CHECK(port_trace.verdict_scale[0] == 0x200);
		// Ten steps later it is at its own size (0x0202DD44's cmp
		// with 0xA, and a divide by ten). It lands at the ninth: a
		// shake of 4 frames at size 1 and effect 0x56 (0x0202DD58),
		// on that frame alone.
		g.flags1 &= ~AA_GF1_SHAKING;
		for (frames = 0; frames < 10; ++frames) {
			port_trace.verdict_letters = 0;
			port_trace.effects = 0;
			AaState_Run(&ctx, &g, &idle);
			if (frames == 7) {
				CHECK(port_trace.effects == 1 && port_trace.effect[0] == 0x56);
				CHECK((g.flags1 & AA_GF1_SHAKING) && g.shake_size == 1);
			} else {
				CHECK(port_trace.effects == 0);
			}
		}
		CHECK(port_trace.verdict_scale[0] == 0x100);
		// And by the time every letter has had its delay and its five
		// steps, the word is whole and the state has gone to its hold.
		for (frames = 0, seen = 0; g.sub_state == 1 && frames < 400;
		     ++frames) {
			port_trace.verdict_letters = 0;
			AaState_Run(&ctx, &g, &idle);
			if (port_trace.verdict_letters > seen)
				seen = port_trace.verdict_letters;
		}
		CHECK(seen == 6 && g.sub_state == 2);
		// The hold is 0x3C frames, **the whole word up at rest through
		// it** (the DS's OAM entries stay), and then "Guilty" puts
		// back the state it interrupted.
		g.return_state = 0x0103;
		port_trace.verdict_letters = 0;
		AaState_Run(&ctx, &g, &idle);
		CHECK(port_trace.verdict_letters == 6 && port_trace.verdict_scale[5] == 0x100);
		for (frames = 1; g.sub_state == 2 && frames < 100; ++frames)
			AaState_Run(&ctx, &g, &idle);
		CHECK(frames == 0x3C + 1);
		CHECK(g.state == 3 && g.sub_state == 1);

		// "NotGuilty" is nine letters and goes on to the confetti.
		g.state = 9;
		g.sub_state = 0;
		g.state_b3 = 1;                 /* NotGuilty */
		AaState_Run(&ctx, &g, &idle);
		CHECK(g.verdict_count == 9);

		// **The confetti, and the thing that matters about it is how
		// many times it asks for a random number and when.** Seeding
		// is three draws for each of 31 pieces; drifting is three more
		// each, every frame, for 240 frames. 31 * 3 * (1 + 240) is
		// 22,413 -- and if that count is wrong the port's random
		// numbers diverge from the original's for the rest of the
		// scene, which is the whole reason docs\frame.md says to step
		// the generator in exactly the original's places.
		{
			unsigned before, seeds, drifts;

			g.sub_state = 6;
			g.state_b2 = 0;
			port_trace.sprite_oams = 0;
			before = g.rng_draws;
			AaState_Run(&ctx, &g, &idle);
			seeds = g.rng_draws - before;
			CHECK(seeds == 31 * 3 && g.sub_state == 7);
			CHECK(port_trace.sprite_oams == 31);

			before = g.rng_draws;
			AaState_Run(&ctx, &g, &idle);
			drifts = g.rng_draws - before;
			CHECK(drifts == 31 * 3 && g.state_b2 == 1);

			// It runs for 240 frames and then hides all 31 and
			// goes to 8, which puts the state back.
			for (frames = 0; g.sub_state == 7 && frames < 500;
			     ++frames)
				AaState_Run(&ctx, &g, &idle);
			CHECK(g.state_b2 == 0xF0 && g.sub_state == 8);
			g.return_state = 0x0103;
			AaState_Run(&ctx, &g, &idle);
			CHECK(g.state == 3 && g.sub_state == 1);
		}
	}

	// **The progress byte, and with it the game's own division of itself
	// into cases** (sub_02025CE4). Reached through the scene's set-up, so
	// the numbers here are what a scene actually writes.
	{
		static const struct { unsigned part, progress; } division[] = {
			{ 0x00, 0x10 },         // case 1: one part
			{ 0x01, 0x20 }, { 0x04, 0x20 },         // case 2: four
			{ 0x05, 0x30 }, { 0x0A, 0x30 },         // case 3: six
			{ 0x0B, 0x40 }, { 0x10, 0x40 },         // case 4: six
		};
		unsigned k;

		for (k = 0; k < sizeof division / sizeof division[0]; ++k) {
			StartSection(&ctx, &g);
			g.section = (uint8_t) division[k].part;
			AaState_PartReached(&ctx, &g);
			CHECK(g.progress == division[k].progress);
		}
		// 1 + 4 + 6 + 6 = 17, which is sections 0..0x10 -- the same
		// split M1 reached from the script's opcodes, from the other
		// end entirely.

		// It never goes backwards: an earlier part leaves it alone.
		// But an earlier part is a replay (sub_02025CE4's tail): every
		// message read, so B skips any of them, and the running
		// message at once.
		StartSection(&ctx, &g);
		g.progress = 0x42;
		g.section = 0;
		ctx.message = 0x80;
		ctx.flags &= ~AA_CF_SKIP_OK;
		AaState_PartReached(&ctx, &g);
		CHECK(g.progress == 0x42);
		CHECK(g.read_msgs[0] == 0xFFFFFFFFu && g.read_msgs[11] == 0xFFFFFFFFu);
		CHECK(ctx.flags & AA_CF_SKIP_OK);
		// The port's "Fast Forward Text" Off: the replay marks them read
		// all the same, and B takes none, not the running message and
		// not one gone to.
		AaVm_SetFastForward(AA_FF_OFF);
		StartSection(&ctx, &g);
		g.progress = 0x42;
		g.section = 0;
		ctx.message = 0x80;
		ctx.flags &= ~AA_CF_SKIP_OK;
		AaState_PartReached(&ctx, &g);
		CHECK(g.read_msgs[0] == 0xFFFFFFFFu && !(ctx.flags & AA_CF_SKIP_OK));
		AaVm_GoTo(&ctx, &g, 0x81);
		CHECK(!(ctx.flags & AA_CF_SKIP_OK));
		// All Text: a message never read is taken.
		AaVm_SetFastForward(AA_FF_ALL);
		memset(g.read_msgs, 0, sizeof g.read_msgs);
		AaVm_GoTo(&ctx, &g, 0x82);
		CHECK(ctx.flags & AA_CF_SKIP_OK);
		// A context whose flags came from a save made under another
		// setting (the resume): the setting now decides. Saved under All
		// Text and skipping, resumed under Off: neither flag stays; under
		// All Text it is taken; under Read Only the saved flag stands.
		ctx.flags |= AA_CF_SKIP_OK | AA_CF_SKIPPING;
		AaVm_SetFastForward(AA_FF_OFF);
		AaVm_FastForwardApply(&ctx);
		CHECK(!(ctx.flags & (AA_CF_SKIP_OK | AA_CF_SKIPPING)));
		AaVm_SetFastForward(AA_FF_ALL);
		AaVm_FastForwardApply(&ctx);
		CHECK(ctx.flags & AA_CF_SKIP_OK);
		AaVm_SetFastForward(AA_FF_READ);
		AaVm_FastForwardApply(&ctx);
		CHECK(ctx.flags & AA_CF_SKIP_OK);
		ctx.flags &= ~AA_CF_SKIP_OK;
		AaVm_FastForwardApply(&ctx);
		CHECK(!(ctx.flags & AA_CF_SKIP_OK));
		// A part reached for the first time marks nothing.
		StartSection(&ctx, &g);
		g.progress = 0x10;
		g.section = 1;
		ctx.message = 0x80;
		ctx.flags &= ~AA_CF_SKIP_OK;
		AaState_PartReached(&ctx, &g);
		CHECK(g.read_msgs[0] == 0 && !(ctx.flags & AA_CF_SKIP_OK));

		// The two places cases 1-4 unlock, and no others.
		StartSection(&ctx, &g);
		g.section = 3;
		AaState_PartReached(&ctx, &g);
		CHECK(g.place[2] == 1 && g.place[3] == 0 && g.place[4] == 0);
		StartSection(&ctx, &g);
		g.section = 0x0C;
		AaState_PartReached(&ctx, &g);
		CHECK(g.place[2] == 1 && g.place[3] == 1 && g.place[4] == 0);
		// And part 0 unlocks neither, which is why the episode select
		// offers Episode 1 alone at the start.
		StartSection(&ctx, &g);
		g.section = 0;
		AaState_PartReached(&ctx, &g);
		CHECK(g.place[2] == 0 && g.place[3] == 0);
	}

	// A part past cases 1-4 gets an empty record rather than whatever
	// follows the generated array.
	StartSection(&ctx, &g);
	g.state = 3;
	g.sub_state = 0;
	g.section = 0x40;
	AaState_Run(&ctx, &g, &idle);
	CHECK(record.profile_count == 0 && record.evidence_count == 0);
}

void test_vm(void)
{
	test_game_state();
	test_investigation();
	test_touch_flow();
	test_record_flow();
	test_record_check();
	test_detail_present_depth();
	test_record_popup();
	test_section_end();
	test_part_start();
	test_title();
	test_save();
	test_save_resume();
	test_choice_screen();
	test_testimony();
	test_xe_screen();
	test_trial_present();
	test_sprite_pass();
	test_xexam_screen();
	test_case_closing();
	test_trial_text();
	test_record_away();
	test_controls_and_66();
	test_script_sprites();
	test_object_pass();
	test_slide();
	test_icon_window();
	test_scroll_and_blend();
	test_overlay();
	test_objects();
	test_fx();
	test_window();
	test_character_opcode();
	test_scene_requests();
	test_record();
	test_sound_opcodes();
	test_choice();
	test_halt();
	test_wait();
	test_touch();
	test_messages();
	test_jumps();
	test_flags();
	test_list();
	test_talk();
	test_move();
	test_elements();
	test_record_screen();
	test_rooms();
	test_opcodes();
	test_delay();
	test_new_line();
	test_gates();
}
