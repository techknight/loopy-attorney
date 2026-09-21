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

#include "aa_anim.h"
#include "aa_sound.h"
#include "aa_anim_gen.h"
#include "aa_slide_gen.h"

#define OF_PALETTE      0x01000000u     // palette to upload
#define OF_BLENDED      AA_OF_FADING
#define OF_KEPT_8       AA_OF_KEPT
#define OF_DRAWN        0x20000000u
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

// sub_02022590.
void AaAnim_Cue(AaGlobals *g, unsigned cue)
{
	if (cue == 1) {
		if (g->flags1 & AA_GF1_SHAKING)
			return;
		AaPort_ShakeBegin();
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
	obj->id = 0xFF;
	obj->slot = (uint16_t) slot;
	obj->character = (uint16_t) character;
	obj->x = (int16_t) x;
	obj->y = (int16_t) y;
	if (!Load(obj)) {
		AaAnim_Remove(obj);
		return;
	}
	obj->timer = 0;
	Cues(obj, g);                           // the first frame's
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
}
