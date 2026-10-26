// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sprite animation; see aa_anim.h. The slot table comes from the user's ROM
// (tools/aa_anim_gen.py).
//
// Not ported: the second objects two characters carry (0x2E and 0x32:
// sub_02022F18, sub_02022EC8, sub_02023044). Neither character appears in
// cases 1-4.

#include <string.h>

#include "aa_anim.h"
#include "aa_sound.h"
#include "aa_anim_gen.h"
#include "aa_slide_gen.h"

#define OF_PALETTE      0x01000000u     // palette to upload
#define OF_BLENDED      AA_OF_FADING
#define OF_KEPT_8       AA_OF_KEPT
#define OF_DRAWN        AA_OF_DRAWN
// What sub_020215E8 puts back in the blend registers when a blend ends.
#define BLEND_IDLE_CONTROL 0x3942u
#define BLEND_IDLE_ALPHA   0x071Fu
// The scene's "no background" (opcode 4D and the drift both test it).
#define AA_NO_PICTURE      0x0FFFu
// What sub_0202315C gives a found or fresh object.
#define OF_FRESH        (AA_OF_PLAYING | AA_OF_NEW_FRAME | OF_DRAWN | AA_OF_LIVE | OF_PALETTE)

static const AaFrameRecord *FirstRecord(const AaObject *obj)
{
	return (const AaFrameRecord *) (const void *) (obj->anim + 8);
}

static void Show(AaObject *obj)
{
	obj->layout = obj->anim + obj->record->layout;
}

// The pointers sub_02021BA8 and sub_02022AD0 both set once the pair is in.
static int Load(AaObject *obj)
{
	const uint8_t *blob;

	if (obj->slot >= AA_ANIM_SLOTS)
		return 0;
	obj->pair = aa_anim_slot[obj->slot][0];
	blob = AaPort_PairAnimations(obj->pair);
	if (!blob)
		return 0;
	obj->anim = blob + aa_anim_slot[obj->slot][1];
	obj->record = FirstRecord(obj);
	Show(obj);
	return 1;
}

// sub_02021440, as far as the object itself goes.
void AaAnim_Remove(AaObject *obj)
{
	if (!obj || !(obj->flags & AA_OF_LIVE))
		return;
	obj->flags = 0;
	obj->anim = 0;
	obj->record = 0;
	obj->layout = 0;
}

// sub_020234E4's head (0x020234F4-0x02023530): the pool zeroed, 0xA80
// bytes at 0x020D2C54 (32 objects of 0x54), then the character's +0xC =
// 0xFF and +0x12 = 0. The rest of the routine is the sound bank's
// (src/aa_state.c) and the object pass switched on, the caller's.
void AaAnim_ClearPool(AaGlobals *g)
{
	unsigned i;

	for (i = 0; i < AA_OBJECTS; ++i)
		memset(&g->objects[i], 0, sizeof g->objects[i]);
	g->character->id = 0xFF;
	g->character->character = 0;
}

void AaAnim_Keep(const AaGlobals *g, AaObjectKept kept[AA_KEPT_OBJECTS])
{
	unsigned i;

	for (i = 0; i < AA_KEPT_OBJECTS; ++i) {
		const AaObject *obj = &g->objects[AA_OBJECT_CHARACTER + i];
		AaObjectKept *k = &kept[i];

		k->flags = obj->flags;
		k->id = obj->id;
		k->slot = obj->slot;
		k->character = (uint8_t) obj->character;
		k->x = obj->x;
		k->y = obj->y;
		k->picture = obj->picture;
		k->room = obj->room;
	}
}

// After No on the save question (0x0202740C) and on a resume (0x02026400).
// Every animation starts again from its first frame: the character's from
// its slot, the others' from their records', as when they were made.
void AaAnim_Rebuild(AaGlobals *g, const AaObjectKept kept[AA_KEPT_OBJECTS])
{
	AaObject *c = g->character;
	unsigned i;

	AaAnim_ClearPool(g);                    /* sub_020234E4, 0x02021DF8 */
	g->byte37 |= 3;                         /* 0x02023518: the pass on */
	// The character from a descriptor (0x02021E08-0x02021E84): its slot,
	// its word's low byte, where it stood, and the key byte 0x31 every
	// character gets. The timer is not in it: the cleared pool's 0, not
	// the -1 of a character the script makes. Nor the room (+0x3E: 0).
	if (kept[0].flags & AA_OF_LIVE) {
		c->slot = kept[0].slot;
		c->character = kept[0].character;
		c->x = kept[0].x;
		c->y = kept[0].y;
		if (Load(c)) {
			c->flags = kept[0].flags | AA_OF_NEW_FRAME | OF_PALETTE;     /* 0x02021F54 */
			c->prio = 1;                    /* 0x02021FB0 */
			c->hw = 3;                      /* sub_02022CC8, 0x02021FA0 */
			c->picture = kept[0].picture;   /* 0x02021FB8 */
			c->order = g->obj_order++;      /* sub_020226C8, 0x02021FBC */
		}
	}
	// The others by ID at their places (sub_0202219C, 0x02021FE0): each the
	// newest free object from the top, its flags and its picture and room
	// put back (0x02021FEC, 0x02021FF4).
	for (i = 1; i < AA_KEPT_OBJECTS; ++i) {
		const AaObjectKept *k = &kept[i];
		AaObject *obj;

		if (!(k->flags & AA_OF_LIVE))
			continue;
		obj = AaAnim_Object(g, k->id, 0);
		if (!obj)
			continue;
		obj->x = k->x;
		obj->y = k->y;
		obj->flags = k->flags | AA_OF_NEW_FRAME | OF_PALETTE;
		obj->picture = k->picture;
		obj->room = k->room;
	}
}

// sub_020232C0: see aa_anim.h. The original walks objects 1 to 31 and,
// for each with flag 0x10000000, writes 0x200 into the first word of
// each of its OAM entries -- it leaves the objects' flags alone. Its two
// callers are game-state code (aa_invest.c, aa_save.c), and the object
// pass runs after the game state in the same frame (notes: frame.md,
// the main loop), its sub_02020D24 writing every 0x20000000 object's
// OAM afresh: the blank is never shown. So the port does nothing. Until
// 2026-10-26 it cleared AA_OF_DRAWN, object 0 included, which hid a
// surviving object for good.
void AaAnim_HideSprites(AaGlobals *g)
{
	(void) g;
}

// sub_0202178C. The blend uses the screen fade's period, counter and step
// bytes, the step holding the level. (The two characters with companion
// objects get the same flags on those; neither is in cases 1-4.)
void AaAnim_Fade(AaGlobals *g, unsigned how, unsigned period)
{
	AaDisplay *d = g->display;
	AaObject *obj = g->character;

	if (how & 0xFF00) {
		obj = AaAnim_Find(g, how >> 8);
		how &= 0xFF;
		if (!obj)                       // the port's guard: the original reads address 0
			return;
	}
	if (d->brightness == 0x10)              // the screen is black
		return;
	if (!(obj->flags & AA_OF_LIVE) && !(how & 2))
		return;
	if (how & 1) {
		if ((obj->flags & AA_OF_FADING) && !(obj->flags & AA_OF_FADE_OUT))
			return;
		obj->flags &= 0xF3FFFFFBu;
		g->fade_step = 0x10;
	} else if (how & 4) {
		if ((obj->flags & AA_OF_FADING) && (obj->flags & AA_OF_FADE_OUT))
			return;
		obj->flags |= AA_OF_FADE_OUT;
		g->fade_step = 0;
		if (how & 0x0C)
			obj->flags |= AA_OF_FADE_HIDE;
	} else {
		return;
	}
	obj->flags |= AA_OF_FADING | OF_DRAWN;
	g->fade_period = (uint8_t) period;
	g->fade_counter = 0;
	d->blend_control = 0x0940;
	d->blend_alpha = (uint16_t) ((0x10 - g->fade_step) | g->fade_step << 8);
}

// sub_02022CF4, as far as the object itself goes. (Its two companions, which
// only two characters outside cases 1-4 have, get the same treatment.)
void AaAnim_Show(AaObject *obj, int shown)
{
	if (!obj || !(obj->flags & AA_OF_LIVE))
		return;
	if (shown) {
		obj->flags &= ~AA_OF_KEPT;
		obj->flags |= OF_DRAWN;
	} else {
		obj->flags &= ~OF_DRAWN;
		obj->flags |= AA_OF_KEPT;
		AaPort_ObjectShown(obj, 0);     // its sprites disabled
	}
}

// sub_020215E8: a frame of the blend opcode 31 started. It shares the screen
// fade's counter, period and level bytes, and a screen fade running abandons
// it where it stands.
void AaAnim_FadeStep(AaObject *obj, AaGlobals *g)
{
	AaDisplay *d = g->display;

	if (g->fade_kind != 0) {
		obj->flags &= ~AA_OF_FADING;
		return;
	}
	g->fade_counter++;
	if (g->fade_counter >= g->fade_period) {
		g->fade_counter = 0;
		if (!(obj->flags & AA_OF_FADE_OUT)) {
			g->fade_step--;
			if (g->fade_step == 0) {
				d->blend_control = BLEND_IDLE_CONTROL;
				d->blend_alpha = BLEND_IDLE_ALPHA;
				obj->flags &= ~AA_OF_FADING;
				return;
			}
		} else {
			g->fade_step++;
			if (g->fade_step == 0x10) {
				d->blend_control = BLEND_IDLE_CONTROL;
				d->blend_alpha = BLEND_IDLE_ALPHA;
				obj->flags &= ~AA_OF_FADING;
				if (obj->flags & AA_OF_FADE_HIDE)
					AaAnim_Show(obj, 0);
				else
					AaAnim_Remove(obj);
				return;
			}
		}
	}
	d->blend_alpha = (uint16_t) ((0x10 - g->fade_step) | g->fade_step << 8);
}

// The per-ID routine of IDs 1-4 and 0xA-0xC (sub_0202C098): a jitter of a
// pixel or two either side of where the object started, and a wander of up to
// three lines, for 0x1E frames. **Two draws of the game's random number
// generator every frame**, which is why the pass keeps the original's order.
static void Jitter(AaObject *obj, AaGlobals *g)
{
	int swing = (int) (AaFrame_Random(g) & 3u) + 1;
	unsigned wander = AaFrame_Random(g) & 7u;

	if (obj->jitter == 0)
		obj->aux = obj->x;
	obj->jitter++;
	if (obj->jitter > 0x1E) {
		obj->jitter = 0x28;             // parked: it never moves again
		return;
	}
	obj->x = (int16_t) ((obj->jitter & 1) ? obj->aux + swing : obj->aux - swing);
	obj->y = (int16_t) (obj->y + (int) wander - 3);
	if (obj->y >= 0x67)
		obj->y = 0x66;
	else if (obj->y < 0x52)
		obj->y = 0x52;
}

// The per-ID routine of IDs 5-9 (sub_0202BF7C): a slow drift, one pixel every
// twenty phase units, the phase going up or down by the ID and the picture.
static void Drift(AaObject *obj, AaGlobals *g)
{
	int step;

	if (g->scene->picture == AA_NO_PICTURE) {
		AaAnim_Show(obj, 0);
		return;
	}
	AaAnim_Show(obj, 1);
	step = (obj->id == 5) ? 3 : (obj->id == 6) ? -5 : 1;
	if (g->scene->picture != 0x4A)
		step = -step;
	obj->aux = (int16_t) (obj->aux + step);
	obj->x = (int16_t) (obj->x + obj->aux / 20);
	if (obj->aux > 0x14)
		obj->aux = (int16_t) (obj->aux - 0x14);
	else if (obj->aux < -0x14)
		obj->aux = (int16_t) (obj->aux + 0x14);
}

// sub_02020B1C. The original walks a list kept in order of the objects' `prio`,
// highest first and oldest first among equals (sub_020226C8 inserts that way);
// the port keeps the pool as an array and sorts the live ones the same way, so
// that the random numbers the jitter draws come out in the original's order.
void AaAnim_Pass(AaGlobals *g, unsigned picture)
{
	AaObject *list[AA_OBJECTS];
	unsigned n = 0, i, j;

	if (!(g->byte37 & 1))
		return;
	for (i = 0; i < AA_OBJECTS; ++i)
		if (g->objects[i].flags & AA_OF_LIVE)
			list[n++] = &g->objects[i];
	for (i = 1; i < n; ++i) {               // by prio down, then by age up
		AaObject *hold = list[i];

		for (j = i; j > 0 && (list[j - 1]->prio < hold->prio ||
		                      (list[j - 1]->prio == hold->prio &&
		                       list[j - 1]->order > hold->order)); --j)
			list[j] = list[j - 1];
		list[j] = hold;
	}
	for (i = 0; i < n; ++i) {
		AaObject *obj = list[i];
		unsigned id = obj->id;

		if (obj->flags & AA_OF_SECOND)
			continue;
		if (id >= 0x0D && id <= 0x13) {
			// A room's object. No animation record of cases 1-4 has an
			// ID in this range, and the branch makes an object through a
			// call whose arguments the decompiler lost, so it traps.
			g->pass_trap = 1;
			continue;
		}
		if (id >= 0x90 && id <= 0xB7) {
			// Judged against the caller's picture (0x02020BF0): gone
			// if it differs, and otherwise on to the fade and the step
			// like any other object (0x02020C30) -- the gavel's hammer
			// and block (0x95, 0x96) animate.
			if (picture != obj->picture) {
				AaAnim_Remove(obj);
				continue;
			}
		} else if (id >= 0x3C && id < 0xB8 && g->scene->picture != obj->picture) {
			// 0x3C to 0x8F against the scene's own picture; the
			// character, 0xFF, is never removed here.
			AaAnim_Remove(obj);
		}
		if (obj->flags & AA_OF_LIVE)
			obj->passed = 1;
		if ((obj->flags & AA_OF_FADING) && (id < 0x14 || id > 0x3B))
			AaAnim_FadeStep(obj, g);
		if (g->slide->running != 0 && id == 0xFF)
			AaAnim_Slide(obj, g);
		if (((obj->flags & AA_OF_PLAYING) == 0 || AaAnim_Step(obj, g) != 0) &&
		    id >= 1 && id <= 0x0C) {
			if (id <= 4 || id >= 0x0A)
				Jitter(obj, g);
			else
				Drift(obj, g);
		}
	}
	if (g->slide->running != 0 && !(g->character->flags & AA_OF_LIVE))
		AaAnim_Slide(g->character, g);
	g->byte37 &= (uint8_t) ~4u;
}

// The frame's call (0x02000EE8): only while no picture is asked for, and
// with the picture before the last one asked for (the scene's +0x10, read
// signed). Objects are made before the picture they go with is asked for
// -- `{2F 0095 0001}{1B 001B}` puts up the gavel's hammer and then its
// glow -- so they carry the picture that was up when they were made, and
// that is the one the pass keeps them for.
void AaAnim_Frame(AaGlobals *g)
{
	if (g->scene->picture_changed)
		return;
	AaAnim_Pass(g, (unsigned) (int) (int16_t) g->scene->picture_before);
}

// The pass's removals alone, for the port's load frame. The DS unpacks a
// picture one archive entry a frame (sub_0201EE94, +0x14 counting 1 to
// 7) and skips the pass while it does (0x02000EE8); the pass that runs
// as the count ends is the one that removes the old picture's figures
// (0x90-0xB7 against the picture before, 0x3C-0x8F against the new one),
// so the new picture is never seen with them. The port takes the whole
// picture in one frame and drew that frame with the last frame's
// objects: the courtroom overview's cast stood on the judge's bench for
// a frame at every cut from the wide shot (route rc1\c3_2030; the user,
// perf20, after Sahwit's collapse). Nothing else of the pass runs here:
// no step, no fade, no slide, as on the DS's load frames.
void AaAnim_LoadSweep(AaGlobals *g)
{
	unsigned before = (unsigned) (int) (int16_t) g->scene->picture_before;
	unsigned i;

	if (!(g->byte37 & 1))
		return;
	for (i = 0; i < AA_OBJECTS; ++i) {
		AaObject *obj = &g->objects[i];
		unsigned id = obj->id;

		if (!(obj->flags & AA_OF_LIVE) || (obj->flags & AA_OF_SECOND))
			continue;
		if (id >= 0x90 && id <= 0xB7) {
			if (before != obj->picture)
				AaAnim_Remove(obj);
		} else if (id >= 0x3C && id < 0xB8 && g->scene->picture != obj->picture) {
			AaAnim_Remove(obj);
		}
	}
}

// sub_02022590.
void AaAnim_Cue(AaGlobals *g, unsigned cue)
{
	if (cue == 1) {
		if (g->flags1 & AA_GF1_SHAKING)
			return;
		AaFrame_ShakeBegin(g);          /* 0x020225E4: the offsets kept */
		g->shake_frames = 0x1E;
		g->flags1 |= AA_GF1_SHAKING;
		g->shake_size = 1;
	} else if (cue == 2) {
		if (g->fade_kind != 0)
			return;
		g->fade_layers = 0x1F;          // sub_02017E54(3, 1, 8, 0x1F): the white flash
		g->fade_kind = 3;
		g->fade_period = 1;
		g->fade_step = 8;
		g->fade_counter = 0;
	}
}

static void Cues(const AaObject *obj, AaGlobals *g)
{
	if (obj->record->flags & AA_FRAME_EFFECT)
		AaSound_Effect(obj->record->effect);
	if (obj->record->flags & AA_FRAME_CUE)
		AaAnim_Cue(g, obj->record->cue);
}

// sub_02021A4C.
int AaAnim_Step(AaObject *obj, AaGlobals *g)
{
	if (obj->flags & AA_OF_PAUSED)
		return AA_STEP_HOLD;
	obj->timer++;
	if (obj->timer < (int16_t) obj->record->duration)
		return AA_STEP_HOLD;
	obj->timer = 0;
	obj->record++;
	Cues(obj, g);                           // fired before the record is looked at
	switch (obj->record->duration) {
	case AA_FRAME_REMOVE:
		AaAnim_Remove(obj);
		return AA_STEP_GONE;
	case AA_FRAME_STOP:
		obj->flags &= ~AA_OF_PLAYING;
		obj->record--;
		return AA_STEP_GONE;
	case AA_FRAME_LOOP:
		obj->record = FirstRecord(obj);
		Show(obj);
		obj->flags |= AA_OF_NEW_FRAME;
		return AA_STEP_LOOPED;
	default:
		Show(obj);
		obj->flags |= AA_OF_NEW_FRAME;
		return AA_STEP_NEXT;
	}
}

// sub_02022AD0.
void AaAnim_Set(AaObject *obj, unsigned slot, int force)
{
	if (!obj)
		return;
	if (obj->slot == slot && !force)
		return;
	obj->slot = (uint16_t) slot;
	if (!Load(obj)) {
		AaAnim_Remove(obj);             // the port's guard: no such animation
		return;
	}
	obj->flags |= AA_OF_PLAYING | AA_OF_NEW_FRAME;
	obj->timer = -1;
}

// sub_0202327C: from the pool's last object down.
AaObject *AaAnim_Find(AaGlobals *g, unsigned id)
{
	int i;

	for (i = AA_OBJECTS - 1; i >= 0; --i) {
		AaObject *obj = &g->objects[i];

		if (obj->id == id && (obj->flags & AA_OF_LIVE))
			return obj;
	}
	return 0;
}

// sub_0202315C: the object of this ID made afresh, or the last free one
// that is not the character's.
static AaObject *Allocate(AaGlobals *g, unsigned id)
{
	static const AaObject blank;
	AaObject *obj = AaAnim_Find(g, id);
	int i;

	if (obj) {
		uint32_t kept = (obj->flags & OF_KEPT_8) ? OF_KEPT_8 : (obj->flags & OF_BLENDED);

		AaAnim_Remove(obj);
		*obj = blank;
		obj->flags = kept | OF_FRESH;
		obj->timer = -1;
		if (kept & OF_KEPT_8)
			obj->flags &= ~OF_DRAWN;
		obj->id = (uint16_t) id;
		return obj;
	}
	for (i = AA_OBJECTS - 1; i >= 0; --i) {
		obj = &g->objects[i];
		if (!(obj->flags & AA_OF_LIVE) && i != AA_OBJECT_CHARACTER) {
			*obj = blank;
			obj->flags = OF_FRESH;
			obj->id = (uint16_t) id;
			return obj;
		}
	}
	return 0;
}

// sub_020221AC, sub_02022038 and sub_02021BA8's part, as for the character.
// While the picture is scrolled to its far side (scene flag 0x10) an object
// is placed a screen to the left, unless its ID is below 0x0D or among
// 0x1C-0x26 and 0x44-0x50 (the ARM9's compare tree at 0x020221FC).
AaObject *AaAnim_Object(AaGlobals *g, unsigned id, uint32_t flags)
{
	const AaAnimRecord *rec;
	AaObject *obj;
	int x;

	if (id >= AA_ANIM_RECORDS)             // the port's guard
		return 0;
	rec = &aa_anim_record[id];
	x = rec->x;
	if ((g->scene->flags22 & 0x10) && id >= 0x0D &&
	    !(id >= 0x1C && id <= 0x26) && !(id >= 0x44 && id <= 0x50))
		x -= 0x100;
	obj = Allocate(g, id);
	if (!obj)
		return 0;
	flags |= rec->flags;
	obj->flags |= flags;
	if (flags & AA_OF_HELD)
		obj->flags &= ~AA_OF_PLAYING;
	obj->slot = rec->slot;
	obj->x = (int16_t) x;
	obj->y = rec->y;
	obj->prio = rec->prio;
	obj->hw = rec->hw;                      // sub_02021BA8 -> sub_02022CC8
	obj->picture = g->scene->picture;
	obj->room = g->room_index;
	obj->order = g->obj_order++;
	if (!Load(obj)) {
		AaAnim_Remove(obj);
		return 0;
	}
	Cues(obj, g);                           // the first frame's
	return obj;
}

void AaAnim_Character(AaObject *obj, AaGlobals *g, unsigned character, unsigned slot)
{
	int x = 0x80;

	if ((character & 0x8000) && (g->scene->flags22 & 0x10))
		x = -0x80;
	if ((character & 0x4000) && (g->scene->flags22 & 0x20))
		x += 0x100;
	AaAnim_CharacterAt(obj, g, character, slot, x, 0x60);
}

// sub_02022338 and the part of sub_02021BA8 that is not the host's.
void AaAnim_CharacterAt(AaObject *obj, AaGlobals *g, unsigned character, unsigned slot,
                        int x, int y)
{
	unsigned who = character & 0xFF;
	uint32_t kept;

	if (who == 0) {
		if (obj->flags & AA_OF_LIVE)
			AaAnim_Remove(obj);
		return;
	}
	// One character stands 24 lines higher for most of its slots, outside
	// game state 4 or when the byte at globals + 0x23A is 1 (and not 2).
	if (!((((who != 0x1C) || g->state == 4) && g->byte23a != 1) || g->byte23a == 2)) {
		unsigned k = slot - 0x129u;

		if (!(k <= 3 || (k >= 8 && k <= 10)))
			y -= 0x18;
	}
	kept = (obj->flags & OF_KEPT_8) ? OF_KEPT_8 : (obj->flags & OF_BLENDED);
	obj->flags = kept | OF_FRESH;
	if (kept & OF_KEPT_8)
		obj->flags &= ~OF_DRAWN;
	if (character & 0x2000)
		obj->flags |= AA_OF_MIRRORED;
	// sub_0202315C's zeroing of the 0x54 bytes (0x0202319C): what the
	// fields below do not set goes too -- kept, a character set while
	// the pass is not running was drawn at once on the old one's word.
	obj->jitter = 0;
	obj->aux = 0;
	obj->passed = 0;
	obj->id = 0xFF;
	obj->prio = 1;                          // the character's descriptor byte, 0x31:
	obj->hw = 3;                            // the key 1, under the box
	obj->picture = g->scene->picture;
	obj->room = g->room_index;
	// The newest among its key every time: sub_0202315C unlinks the live
	// character (sub_02021440) and sub_02021BA8 inserts it again, so a
	// banner made before it is behind it and one made after is in front.
	obj->order = g->obj_order++;
	obj->slot = (uint16_t) slot;
	obj->character = (uint16_t) character;
	obj->x = (int16_t) x;
	obj->y = (int16_t) y;
	if (!Load(obj)) {
		AaAnim_Remove(obj);
		return;
	}
	// 0xFFFF, as every object made afresh: sub_02021BA8 finds the
	// character this routine has just made live (id 0xFF), and
	// sub_0202315C's found path writes +0x38 = 0xFFFF (0x020231A8);
	// nothing after writes it. The port set 0, so every character's
	// first frame was a frame short and each cue after it a frame early
	// (the routine review, 2026-10-26).
	obj->timer = -1;
	Cues(obj, g);                           // the first frame's
}

// -- the benches ----------------------------------------------------------
//
// **The desks are sprites**, not the pictures': the witness stand (group
// 0, sub_0202CD98, art sub_0202CEE4), the defence bench (group 1,
// sub_0202CBDC) and the prosecution's (group 2, sub_0202CAA4, group 1
// mirrored; art sub_0202CD08 for both), OAM entries 30-33 at y 0x90 in
// front of the character (AaPort_Control, platform/lp_port.c). Opcode 65
// shows them at Sahwit's breakdown; they are put up as a courtroom
// picture goes up (sub_0201E790, below) and ride each slide (the six
// kinds' tails, AaAnim_Slide). Without them the benches were missing
// from every court pan (the user, on the console, 2026-09-26).

static void Bench(unsigned group, int x)
{
	AaPort_Control(group, x, 0x90, 1);
}

static void BenchesOff(void)
{
	AaPort_Control(0, 0, 0, 0);     // sub_0202CD98(0, 0, 0)
	AaPort_Control(1, 0, 0, 0);     // sub_0202CBDC(0, 0, 0): the same entries
}

// The four entries' attr0 OBJ mode set to semi-transparent (0x020D0144,
// `& 0xF3FF | 0x400`), under +0x80's bit 15: **not ported** -- the
// port's sprites have no blending; the benches stay opaque.
static void BenchesBlended(void)
{
}

// sub_0201D3D4's benches, as the main loop calls it when a picture has
// loaded (0x02000E9C, mode 1 -- r6 is 1 there -- and the only other
// caller's likewise, so sub_0201E554's mode-0 path is not reached):
// pictures 0x4A and 0x4B take the eased drift instead (sub_0201E360, not
// ported) and leave the benches; otherwise, when the context's +0x82 is
// 0xFFFF or the game is not in the investigation (state 4),
// sub_0201E790. Not here: 0x1E's second layer (sub_0201EAEC), and the
// palette effect set to 0xFFFD when the context waits (g + 0x54).
//
// sub_0201E790(picture): 3, 4 and 5 are the benches' own pictures (the
// defence's, the prosecution's, the witness's; +0x80 and +0x82 zeroed);
// 0xFFF (no picture: the character stands on its own background) looks
// at the character (0x020D2CA8's flags and character word) and the
// context's +0x80 / +0x82 (mode words 6 and 7), and the section for
// character 9; anything else takes them down.
void AaAnim_Benches(AaCtx *ctx, AaGlobals *g, unsigned picture)
{
	const AaObject *who = g->character;
	uint16_t *w80 = &ctx->mode_words[6], *w82 = &ctx->mode_words[7];

	if (picture - 0x4Au < 2u) {
		// sub_0201E360, the two drifting layers (case 3's opening):
		// BG2 on (0x0201E450, DISPCNT |= 0x400) with its own grass,
		// the scene's byte 0 |= 0xC and +0x16 = 1 (0x0201E51C), so
		// the frame's scroll drifts them (src/aa_frame.c). The
		// tiles and maps are the platform's (AaPort_DriftLayer).
		g->display->flags |= AA_DF_LAYER_2;
		g->scene->flags |= 0x0Cu;
		g->scene->scrolling = 1;
		AaPort_DriftLayer();
		return;
	}
	if (!(*w82 == 0xFFFFu || g->state != 4))
		return;
	if (picture == 3u) {
		AaPort_ControlArt(1);
		Bench(1, 0);
		*w80 = 0;
		*w82 = 0;
		return;
	}
	if (picture == 4u) {
		AaPort_ControlArt(1);
		Bench(2, 0x30);
		*w80 = 0;
		*w82 = 0;
		return;
	}
	if (picture == 5u) {
		AaPort_ControlArt(0);
		Bench(0, 0x20);
		*w80 = 0;
		*w82 = 0;
		return;
	}
	if (picture != AA_NO_PICTURE || !who
	    || (who->flags & (AA_OF_LIVE | AA_OF_DRAWN)) != (AA_OF_LIVE | AA_OF_DRAWN)) {
		BenchesOff();
		return;
	}
	// The character's byte (0x0201E848: `ldrb` of the object's +0x12),
	// not the word with its flag bits -- 0x2009 in section 16 compared
	// as itself until 2026-10-26.
	if ((who->character & 0xFFu) == 2u) {
		AaPort_ControlArt(1);
		Bench(1, 0);
		if (*w82 == 0xFFFFu && (*w80 & 0x8000u))
			BenchesBlended();
		return;
	}
	if ((who->character & 0xFFu) != 9u) {
		if (*w82 == 0xFFFFu) {
			switch (*w80 & 0xFu) {
			case 0: AaPort_ControlArt(0); Bench(0, 0x20); break;
			case 1: AaPort_ControlArt(1); Bench(1, 0); break;
			case 2: AaPort_ControlArt(1); Bench(2, 0x30); break;
			default: break;
			}
			if (*w80 & 0x8000u)
				BenchesBlended();
			*w80 = 0;
			*w82 = 0;
			return;
		}
		BenchesOff();
		return;
	}
	if (g->section == 0x10u && ctx->message == 0xF6u) {
		BenchesOff();
		return;
	}
	if (g->section == 0x10u && ctx->message == 0xF0u) {
		AaPort_ControlArt(0);
		Bench(0, 0x20);
		return;
	}
	AaPort_ControlArt(1);
	Bench(2, 0x30);
	if (*w82 == 0xFFFFu && (*w80 & 0x8000u))
		BenchesBlended();
}

// A profile's bytes summed from index `from` to `to`, both inclusive (0
// when `to` is below `from`): the benches' positions during a slide.
static int StepSum(unsigned profile, int from, int to)
{
	int i, sum = 0;

	for (i = from; i <= to && i < AA_SLIDE_STEPS; ++i)
		if (i >= 0)
			sum += aa_slide_step[profile][i];
	return sum;
}

// The six kinds' tails (after the character's move): which bench, where,
// and when the other's art comes in. Profile 0 is 0x020AAFD8, 1
// 0x020AAFF8, 2 0x020AB018; the sums the routines run over 0x020AAFE7
// are profile 0 from index 15. Transcribed loop by loop, since the
// routines do not agree on where a sum starts.
static void SlideBenches(unsigned kind, int c, int x)
{
	switch (kind) {
	case 0:                                 /* sub_0202C318 */
		if (c == 0x10)
			AaPort_ControlArt(0);
		if (c > 0xF)
			Bench(0, 0xEC - StepSum(0, 16, c));
		else
			Bench(1, -StepSum(0, 1, c));
		return;
	case 1:                                 /* sub_0202C1B8 */
		if (c == 0xE)
			AaPort_ControlArt(1);
		if (c > 0xE)
			Bench(0, 0xEC - StepSum(0, 15, c - 1));
		else
			Bench(1, x - 0x80);
		return;
	case 2: {                               /* sub_0202C910 */
		int sum = StepSum(1, 1, c);

		if (c == 0xF)
			AaPort_ControlArt(1);
		if (c > 0x13)
			Bench(1, sum - 0x1E7);
		else if (c <= 10)
			Bench(2, sum + 0x30);
		return;
	}
	case 3:                                 /* sub_0202C780 */
		if (c == 0x12)
			AaPort_ControlArt(1);
		if (c > 0x11)
			Bench(1, -StepSum(1, 0, 0x1E - c));
		else
			Bench(2, StepSum(1, 0x1E - c + 1, 0x1E) + 0x30);
		return;
	case 4:                                 /* sub_0202C5FC */
		if (c == 0x10)
			AaPort_ControlArt(0);
		if (c > 0xF)
			Bench(0, StepSum(0, 16, c) - 0xAC);
		else
			Bench(2, StepSum(0, 1, c) + 0x30);
		return;
	case 5:                                 /* sub_0202C49C */
		if (c == 0xC)
			AaPort_ControlArt(1);
		if (c > 0xC)
			Bench(0, StepSum(0, 15, c - 1) - 0xAC);
		else
			Bench(2, x - 0x50);
		return;
	default:
		return;
	}
}

// sub_0202C180 and the six routines of table 0x020B4564. Each moves the
// character (and, in the original, its two companion objects: neither of the
// two characters that have them is in cases 1-4) by a byte of one of three
// speed profiles, and drops it at a fixed x part way through, so that it
// comes in from off screen. The touch screen's own controls slide with it in
// the original; on one screen that is the status strip's business (M5).
void AaAnim_Slide(AaObject *obj, AaGlobals *g)
{
	// By kind: the profile, whether x goes up, the counter the character is
	// placed on, and the x it is placed at.
	static const struct {
		uint8_t profile, forward, at;
		int16_t x;
	} way[6] = {
		{ 0, 0, 0x0E,  0x14C }, { 2, 1, 0x0E,   0x1C },
		{ 1, 1, 0x0F,  -0x66 }, { 1, 0, 0x0F,  0x166 },
		{ 0, 1, 0x0E,  -0x4C }, { 2, 0, 0x0E,   0xE4 },
	};
	AaSlide *slide = g->slide;
	unsigned kind = slide->kind;
	int step;

	if (kind >= 6 || slide->counter < 0 || slide->counter >= AA_SLIDE_STEPS)
		return;
	// Kind 3 reads its profile backwards; the rest read it as it lies.
	step = aa_slide_step[way[kind].profile]
	                    [kind == 3 ? 0x1E - slide->counter : slide->counter];
	obj->x = (int16_t) (way[kind].forward ? obj->x + step : obj->x - step);
	if (slide->counter == way[kind].at) {
		AaAnim_CharacterAt(obj, g, slide->character, slide->slot, way[kind].x, 0x60);
		g->anim_idle = slide->slot;     // sub_02022510
		g->anim_talk = slide->slot;
	}
	SlideBenches(kind, slide->counter, obj->x);
}

void AaAnim_Shift(AaGlobals *g, int dx, int dy)
{
	unsigned i;

	for (i = 0; i < AA_OBJECTS; ++i) {
		AaObject *obj = &g->objects[i];

		if (!(obj->flags & AA_OF_LIVE) || (obj->flags & AA_OF_FIXED))
			continue;
		obj->x = (int16_t) (obj->x + dx);
		obj->y = (int16_t) (obj->y + dy);
	}
	// sub_020235C4: the script's sprites, whose OAM words hold their
	// place -- attr0's low byte the y, attr1's low nine bits the x.
	for (i = 0; i < AA_SCRIPT_SPRITES; ++i) {
		AaSprite *sp = &g->scene->sprite[i];

		if (sp->id == AA_SPRITE_FREE)
			continue;
		sp->attr0 = (uint16_t) ((sp->attr0 & 0xFF00u)
		                        | ((sp->attr0 + (unsigned) dy) & 0xFFu));
		sp->attr1 = (uint16_t) ((sp->attr1 & 0xFE00u)
		                        | ((sp->attr1 + (unsigned) dx) & 0x1FFu));
	}
}
