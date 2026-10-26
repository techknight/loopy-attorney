// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Selftest of the sprite animation (src/aa_anim.c). The animations are made
// up; they are laid into a blob at the offsets the game's slot table gives
// the slots used (src/aa_gen/aa_anim_gen.h), so nothing of the ROM's is
// written into this file.

#include <string.h>

#include "aa_anim.h"
#include "aa_anim_gen.h"

#include "check.h"
#include "port.h"

#define BLOB_BYTES 0x20000u
#define ROOM       0x80u                // bytes each test animation may take

static uint16_t blob[BLOB_BYTES / 2];
static AaScene scene;
static AaDisplay display;

// Two slots whose animations do not overlap in the blob.
static unsigned slot_a, slot_b;

static int PickSlots(void)
{
	unsigned a, b;

	for (a = 0; a < AA_ANIM_SLOTS; ++a) {
		if (aa_anim_slot[a][1] + ROOM > BLOB_BYTES || (aa_anim_slot[a][1] & 1))
			continue;
		for (b = a + 1; b < AA_ANIM_SLOTS; ++b) {
			unsigned oa = aa_anim_slot[a][1], ob = aa_anim_slot[b][1];

			if (ob + ROOM > BLOB_BYTES || (ob & 1))
				continue;
			if (ob >= oa + ROOM || oa >= ob + ROOM) {
				slot_a = a;
				slot_b = b;
				return 1;
			}
		}
	}
	return 0;
}

// Lay an animation down at a slot's offset: records of (layout, duration,
// flags, effect, cue), the last one a terminator.
static void Lay(unsigned slot, const uint16_t rec[][5], unsigned count)
{
	uint8_t *p = (uint8_t *) blob + aa_anim_slot[slot][1];
	unsigned i;

	memset(p, 0, ROOM);
	for (i = 0; i < count; ++i) {
		AaFrameRecord r;

		r.layout = rec[i][0];
		r.duration = (uint8_t) rec[i][1];
		r.flags = (uint8_t) rec[i][2];
		r.effect = rec[i][3];
		r.cue = rec[i][4];
		memcpy(p + 8 + 8 * i, &r, sizeof r);
	}
}

static void Fresh(AaGlobals *g, AaObject *obj)
{
	memset(g, 0, sizeof *g);
	memset(obj, 0, sizeof *obj);
	memset(&scene, 0, sizeof scene);
	memset(&display, 0, sizeof display);
	g->scene = &scene;
	g->display = &display;
	port_pair_animations = (const unsigned char *) blob;
	Port_Reset();
}

static const uint8_t *At(unsigned slot, unsigned layout)
{
	return (const uint8_t *) blob + aa_anim_slot[slot][1] + layout;
}

static void test_step(void)
{
	// 3 frames, 2 frames with an effect, then loop.
	static const uint16_t loop[][5] = {
		{ 0x40, 3, 0, 0, 0 }, { 0x50, 2, AA_FRAME_EFFECT, 0x36, 0 }, { 0, AA_FRAME_LOOP, 0, 0, 0 },
	};
	// 1 frame, then stop on it; and 1 frame, then remove.
	static const uint16_t stop[][5] = { { 0x40, 1, 0, 0, 0 }, { 0, AA_FRAME_STOP, 0, 0, 0 } };
	static const uint16_t gone[][5] = { { 0x40, 1, 0, 0, 0 }, { 0, AA_FRAME_REMOVE, 0, 0, 0 } };
	AaGlobals g;
	AaObject obj;

	Fresh(&g, &obj);
	Lay(slot_a, loop, 3);
	AaAnim_Character(&obj, &g, 0x0002, slot_a);
	CHECK((obj.flags & AA_OF_LIVE) && (obj.flags & AA_OF_PLAYING) && obj.layout == At(slot_a, 0x40));
	// The timer at 0xFFFF, as sub_0202315C leaves every object it makes
	// (0x020231A8; the character is found there by its id 0xFF): the
	// first frame holds one step longer than its 3, the step moves on
	// at the fourth.
	CHECK(obj.x == 0x80 && obj.y == 0x60 && obj.id == 0xFF && obj.timer == -1);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	obj.flags &= ~AA_OF_NEW_FRAME;
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_NEXT);
	CHECK(obj.layout == At(slot_a, 0x50) && (obj.flags & AA_OF_NEW_FRAME));
	CHECK(port_trace.effects == 1 && port_trace.effect[0] == 0x36);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_LOOPED);
	CHECK(obj.layout == At(slot_a, 0x40));
	// Round again: the effect fires each time its frame comes up.
	AaAnim_Step(&obj, &g);
	AaAnim_Step(&obj, &g);
	AaAnim_Step(&obj, &g);
	CHECK(port_trace.effects == 2);

	// Paused: nothing moves.
	obj.flags |= AA_OF_PAUSED;
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD && obj.timer == 0);

	// Stop: the last frame stays up, no longer playing.
	Fresh(&g, &obj);
	Lay(slot_a, stop, 2);
	AaAnim_Character(&obj, &g, 0x0002, slot_a);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_GONE);
	CHECK((obj.flags & AA_OF_LIVE) && !(obj.flags & AA_OF_PLAYING));
	CHECK(obj.layout == At(slot_a, 0x40));

	// Remove.
	Fresh(&g, &obj);
	Lay(slot_a, gone, 2);
	AaAnim_Character(&obj, &g, 0x0002, slot_a);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_GONE && !(obj.flags & AA_OF_LIVE));
}

static void test_set(void)
{
	static const uint16_t a[][5] = { { 0x40, 5, 0, 0, 0 }, { 0, AA_FRAME_LOOP, 0, 0, 0 } };
	static const uint16_t b[][5] = { { 0x60, 2, AA_FRAME_EFFECT, 0x11, 0 }, { 0x70, 2, 0, 0, 0 },
	                                 { 0, AA_FRAME_LOOP, 0, 0, 0 } };
	AaGlobals g;
	AaObject obj;

	Fresh(&g, &obj);
	Lay(slot_a, a, 2);
	Lay(slot_b, b, 3);
	AaAnim_Character(&obj, &g, 0x0002, slot_a);
	AaAnim_Step(&obj, &g);
	AaAnim_Set(&obj, slot_a, 0);            // the same slot: nothing
	CHECK(obj.timer == 0);                  // 0xFFFF, stepped once
	AaAnim_Set(&obj, slot_b, 0);
	CHECK(obj.slot == slot_b && obj.layout == At(slot_b, 0x60) && obj.timer == -1);
	CHECK(port_trace.effects == 0);         // a set-animation does not fire the first frame's cue
	// From -1 the first frame lasts one step longer than its duration.
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_HOLD);
	CHECK(AaAnim_Step(&obj, &g) == AA_STEP_NEXT && obj.layout == At(slot_b, 0x70));
	AaAnim_Set(&obj, slot_b, 1);            // forced: from the top again
	CHECK(obj.layout == At(slot_b, 0x60) && obj.timer == -1);

	// Making the character does fire its first frame's cue.
	Fresh(&g, &obj);
	AaAnim_Character(&obj, &g, 0x0002, slot_b);
	CHECK(port_trace.effects == 1 && port_trace.effect[0] == 0x11);
}

static void test_character(void)
{
	static const uint16_t a[][5] = { { 0x40, 5, 0, 0, 0 }, { 0, AA_FRAME_LOOP, 0, 0, 0 } };
	AaGlobals g;
	AaObject obj;

	Fresh(&g, &obj);
	Lay(slot_a, a, 2);

	// To one side or the other only when the picture is wide that way.
	AaAnim_Character(&obj, &g, 0x8002, slot_a);
	CHECK(obj.x == 0x80);
	scene.flags22 = 0x10;
	AaAnim_Character(&obj, &g, 0x8002, slot_a);
	CHECK(obj.x == -0x80);
	scene.flags22 = 0x20;
	AaAnim_Character(&obj, &g, 0x4002, slot_a);
	CHECK(obj.x == 0x180);
	AaAnim_Character(&obj, &g, 0x2002, slot_a);
	CHECK(obj.x == 0x80 && (obj.flags & AA_OF_MIRRORED));
	AaAnim_Character(&obj, &g, 0x0002, slot_a);
	CHECK(!(obj.flags & AA_OF_MIRRORED));

	// Character 0 removes it.
	AaAnim_Character(&obj, &g, 0, 0);
	CHECK(!(obj.flags & AA_OF_LIVE));

	// An animation that cannot be had leaves no half-made object behind.
	port_pair_animations = 0;
	AaAnim_Character(&obj, &g, 0x0002, slot_a);
	CHECK(!(obj.flags & AA_OF_LIVE));
}

static void test_cues(void)
{
	static const uint16_t a[][5] = { { 0x40, 1, 0, 0, 0 }, { 0x48, 1, AA_FRAME_CUE, 0, 1 },
	                                 { 0x50, 1, AA_FRAME_CUE, 0, 2 }, { 0, AA_FRAME_LOOP, 0, 0, 0 } };
	AaGlobals g;
	AaObject obj;

	Fresh(&g, &obj);
	Lay(slot_a, a, 4);
	AaAnim_Character(&obj, &g, 0x0002, slot_a);
	AaAnim_Step(&obj, &g);                  // the first frame's one extra step
	CHECK(!(g.flags1 & AA_GF1_SHAKING));
	AaAnim_Step(&obj, &g);
	// Cue 1: a 30-frame shake of size 1.
	CHECK((g.flags1 & AA_GF1_SHAKING) && g.shake_frames == 30 && g.shake_size == 1);
	CHECK(port_trace.shake_begins == 1);
	AaAnim_Step(&obj, &g);
	// Cue 2: the white flash.
	CHECK(g.fade_kind == 3 && g.fade_period == 1 && g.fade_step == 8 && g.fade_layers == 0x1F);

	// Neither interrupts one already running.
	g.shake_frames = 7;
	AaAnim_Cue(&g, 1);
	CHECK(g.shake_frames == 7 && port_trace.shake_begins == 1);
	g.fade_kind = 2;
	AaAnim_Cue(&g, 2);
	CHECK(g.fade_kind == 2);
}

// sub_02021D64 / sub_02021DE8: after No (and a resume) every object is made
// again from what was put by, its animation from the first frame.
static void test_rebuild(void)
{
	static const uint16_t a[][5] = { { 0x40, 1, 0, 0, 0 }, { 0x48, 1, 0, 0, 0 },
	                                 { 0, AA_FRAME_LOOP, 0, 0, 0 } };
	static AaObject pool[AA_OBJECTS];
	static AaObjectKept kept[AA_KEPT_OBJECTS];
	AaGlobals g;
	AaObject *c = &pool[AA_OBJECT_CHARACTER], *o;
	unsigned id, sa = aa_anim_slot[slot_a][1];

	// An object whose animation lies clear of slot_a's.
	for (id = 0; id < AA_ANIM_RECORDS; ++id) {
		unsigned off = aa_anim_slot[aa_anim_record[id].slot][1];

		if (off + ROOM <= BLOB_BYTES && !(off & 1) && (off >= sa + ROOM || sa >= off + ROOM))
			break;
	}
	if (id == AA_ANIM_RECORDS) {
		CHECK(!"an object animation clear of the test's");
		return;
	}
	Fresh(&g, c);
	memset(pool, 0, sizeof pool);
	g.objects = pool;
	g.character = c;
	Lay(slot_a, a, 3);
	AaAnim_ClearPool(&g);
	scene.picture = 0x21;
	g.room_index = 4;
	AaAnim_Character(c, &g, 0x2102, slot_a);
	o = AaAnim_Object(&g, id, 0);
	CHECK(o == &pool[AA_OBJECTS - 1]);
	// Both moved on a frame, placed, and the scene changed under them.
	AaAnim_Step(c, &g);
	AaAnim_Step(c, &g);
	CHECK(c->layout == At(slot_a, 0x48));
	c->x = 0x30;
	o->x = 0x11;
	o->y = 0x22;
	o->record = (const AaFrameRecord *) (const void *) (o->anim + 16);
	scene.picture = 0x55;
	g.room_index = 9;
	AaAnim_Keep(&g, kept);
	memset(pool, 0x5A, sizeof pool);

	AaAnim_Rebuild(&g, kept);
	CHECK((c->flags & AA_OF_LIVE) && (c->flags & AA_OF_NEW_FRAME) && (g.byte37 & 3) == 3);
	CHECK(c->id == 0xFF && c->slot == slot_a && c->character == 0x02);
	CHECK(c->x == 0x30 && c->y == 0x60 && c->picture == 0x21 && c->room == 0);
	CHECK(c->layout == At(slot_a, 0x40) && c->timer == 0 && c->prio == 1 && c->hw == 3);
	o = AaAnim_Find(&g, id);
	CHECK(o == &pool[AA_OBJECTS - 1]);
	CHECK(o && o->x == 0x11 && o->y == 0x22 && o->picture == 0x21 && o->room == 4);
	CHECK(o && o->record == (const AaFrameRecord *) (const void *) (o->anim + 8));
	CHECK(o && o->order > c->order);
	// Nothing else came back.
	for (id = 0; id < AA_OBJECTS; ++id)
		if (&pool[id] != c && &pool[id] != o)
			CHECK(pool[id].flags == 0);
}

void test_anim(void)
{
	if (!PickSlots()) {
		CHECK(!"two slots with room for a test animation");
		return;
	}
	test_step();
	test_set();
	test_character();
	test_cues();
	test_rebuild();
}
