// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sprite animation: an object plays an animation *slot*, a list of frame
// records each holding a frame for a number of frames and perhaps firing a
// cue. Transcribed from the USA ROM's ARM9 (sub_02021A4C, sub_02022AD0,
// sub_02021BA8, sub_02022338, sub_0202252C, sub_02022590). Drawing a frame's
// layout is the host's; the object says which layout is current.

#ifndef __AA_ANIM_H__
#define __AA_ANIM_H__

#include <stdint.h>

#include "aa_vm.h"

// Object flags (the word at +0x00).
#define AA_OF_MIRRORED   0x00000001u
#define AA_OF_SECOND     0x00008000u    // the touch screen's; the pass leaves it alone
#define AA_OF_FADE_OUT   0x00000004u    // the fade (AA_OF_FADING) runs outward
#define AA_OF_FIXED      0x00000008u    // the pan leaves it in place (sub_02021968)
#define AA_OF_HELD       0x00000010u    // made not playing (sub_02021BA8)
#define AA_OF_PAUSED     0x00000100u    // the step does nothing
#define AA_OF_FADING     0x02000000u    // blended in or out, a level a period (sub_020215E8)
#define AA_OF_FADE_HIDE  0x04000000u    // faded out, it is hidden, not removed
#define AA_OF_KEPT       0x08000000u    // hidden, but its graphics are still loaded
#define AA_OF_LIVE       0x10000000u
#define AA_OF_DRAWN      0x20000000u    // on screen: what a host draws
#define AA_OF_NEW_FRAME  0x40000000u    // the layout changed: redraw
#define AA_OF_PLAYING    0x80000000u

// A frame record, as it lies in a pair's animation blob (machine byte order).
typedef struct AaFrameRecord {
	uint16_t layout;                // from the animation's start
	uint8_t duration;               // or AA_FRAME_LOOP / _STOP / _REMOVE
	uint8_t flags;
	uint16_t effect;
	uint16_t cue;
} AaFrameRecord;

#define AA_FRAME_LOOP    0xFFu
#define AA_FRAME_STOP    0xFEu
#define AA_FRAME_REMOVE  0xFDu
#define AA_FRAME_EFFECT  0x02u          // flags: play `effect`
#define AA_FRAME_CUE     0x04u          // flags: sub_02022590(`cue`)

typedef struct AaObject {
	uint32_t flags;                 // +0x00
	uint16_t id;                    // +0x0C  0xFF for the character
	uint16_t slot;                  // +0x10
	uint16_t character;             // +0x12  the script's character word
	int16_t x, y;                   // +0x14, +0x16
	uint16_t pair;                  // +0x24
	const uint8_t *anim;            // +0x1C + +0x20: the animation in the pair's blob
	int16_t timer;                  // +0x38
	const AaFrameRecord *record;    // +0x48
	const uint8_t *layout;          // +0x44
	uint16_t picture;               // +0x3C  the background it was made over
	uint16_t room;                  // +0x3E  and the room (globals + 0x68)
	uint8_t prio;                   // +0x36  the draw list's key, highest first
	uint8_t hw;                     // +0x53  the OBJ priority: 0-1 over the box, 2-3 under
	uint32_t order;                 // the port's: where it sits among equal keys (32 bits: never wraps)
	uint8_t jitter;                 // +0x3B  the per-ID routine of IDs 1-4, 0xA-0xC
	int16_t aux;                    // +0x42  that routine's saved x; the drift's phase
	// The port's: the pass has been over it once. On the DS an object's
	// sprites are written by the pass (0x020211B4 on), so one made while
	// the pass is not running -- a picture asked for, or byte 37 clear --
	// is not on the screen until it runs: the gavel's block, made before
	// its glow is asked for, does not show over the courtroom.
	uint8_t passed;
} AaObject;

// The step's return values, the original's.
#define AA_STEP_GONE     0              // removed, or stopped on its last frame
#define AA_STEP_HOLD     4
#define AA_STEP_NEXT     5
#define AA_STEP_LOOPED   7

// sub_02021A4C: one frame of an object's animation.
int AaAnim_Step(AaObject *obj, AaGlobals *g);
// sub_02022AD0 (sub_02022CB8 with force 0): play another slot.
void AaAnim_Set(AaObject *obj, unsigned slot, int force);
// sub_02021440: remove. Nothing happens to no object, or to one not live.
void AaAnim_Remove(AaObject *obj);
// The benches as a picture has loaded (sub_0201D3D4's call of
// sub_0201E790, the main loop at 0x02000E9C).
void AaAnim_Benches(AaCtx *ctx, AaGlobals *g, unsigned picture);
// sub_020232C0(n): every live object's OAM entries disabled (their first
// word set to 0x200) until the next object pass draws them again; `n`
// picks the main screen (0), the touch screen (1) or both (anything
// else, which is what game state 4's [5] passes). The object pass
// rewrites those entries later in the same frame, so nothing is ever
// seen of it, and the port's does nothing (aa_anim.c).
void AaAnim_HideSprites(AaGlobals *g);
// sub_020234E4's head: every object gone, the character's ID 0xFF. The
// title's reset and both part starts call it, so no object of the case
// or part before outlives the start.
void AaAnim_ClearPool(AaGlobals *g);
// sub_02021968(dx, dy) and sub_020235C4(dx, dy): every live object not
// flagged fixed (bit 3) moves by (dx, dy), and so does every script
// sprite -- the pan carries the room's furniture with the picture.
void AaAnim_Shift(AaGlobals *g, int dx, int dy);

// The pool (0x020D2C54): 32 objects, the second of them the character's.
#define AA_OBJECTS          32
#define AA_OBJECT_CHARACTER 1

// What sub_02021D64 puts by of objects 1-31 (0x2C bytes each on the DS),
// as far as sub_02021DE8 reads it back: no frame, no timer, no slot change
// -- the animations start again.
#define AA_KEPT_OBJECTS     (AA_OBJECTS - AA_OBJECT_CHARACTER)
typedef struct AaObjectKept {
	uint32_t flags;                 // +0x24 (the object's +0x00)
	uint16_t id;                    // +0x00 (+0x0C)
	uint16_t slot;                  // +0x04 (+0x10)
	int16_t x, y;                   // +0x08, +0x0A (+0x14, +0x16)
	uint16_t picture, room;         // +0x1C (+0x3C, +0x3E)
	uint8_t character;              // +0x06 (+0x12's low byte)
} AaObjectKept;

// sub_02021D64: put objects 1-31 by.
void AaAnim_Keep(const AaGlobals *g, AaObjectKept kept[AA_KEPT_OBJECTS]);
// sub_02021DE8: the pool cleared and made again from what was put by.
void AaAnim_Rebuild(AaGlobals *g, const AaObjectKept kept[AA_KEPT_OBJECTS]);

// sub_0202327C: the live object with this ID, or 0.
AaObject *AaAnim_Find(AaGlobals *g, unsigned id);
// sub_020221AC: make the object animation ID names, from its record: slot,
// position, flags (`flags` OR-ed in). One of the same ID is replaced. 0 when
// the pool is full.
AaObject *AaAnim_Object(AaGlobals *g, unsigned id, uint32_t flags);
// sub_0202252C: the script's character (opcode 1E). Word 0 removes it.
void AaAnim_Character(AaObject *obj, AaGlobals *g, unsigned character, unsigned slot);
// sub_02022338: the same, at an x and y of the caller's (the slide's).
void AaAnim_CharacterAt(AaObject *obj, AaGlobals *g, unsigned character, unsigned slot,
                        int x, int y);
// sub_0202C180, from the frame's object pass while a slide runs: move the
// character this frame. Six ways, by the slide's `kind`.
void AaAnim_Slide(AaObject *obj, AaGlobals *g);
// sub_0202178C (opcode 31): start blending an object in (`how` bit 0) or out
// (bit 2) over 16 levels, one every `period` frames. `how`'s high byte names
// an object by ID; zero is the character. Out always ends hidden, not
// removed: the test for that is bits 2-3, and bit 2 is how one gets there.
// The stepping (sub_020215E8) belongs to the frame's object pass.
void AaAnim_Fade(AaGlobals *g, unsigned how, unsigned period);
// sub_02022CF4: show or hide a live object without removing it. Hidden, it
// keeps its graphics (the flag that says so) and its sprites are disabled.
void AaAnim_Show(AaObject *obj, int shown);
// sub_020215E8: a frame of an object's blend, the one opcode 31 starts.
void AaAnim_FadeStep(AaObject *obj, AaGlobals *g);
// sub_02020B1C: everything the frame does to the objects, in the original's
// order. `picture` is what the objects 0x90-0xB7 are kept for.
void AaAnim_Pass(AaGlobals *g, unsigned picture);
// The frame's call of it: not while a picture is asked for, and with the
// one before it (see aa_anim.c).
void AaAnim_Frame(AaGlobals *g);
// The pass's removals alone, on the port's load frame: the figures the
// DS's pass drops as a load ends, dropped before the new picture is
// drawn (see aa_anim.c).
void AaAnim_LoadSweep(AaGlobals *g);
// sub_02022590: a frame's second cue. 1: a 30-frame shake; 2: the white flash.
void AaAnim_Cue(AaGlobals *g, unsigned cue);

// The host's ---------------------------------------------------------------

// The animation blob of a pair (entry 2 * pair + 1 of the pair archive), in
// the machine's byte order; 0 if it cannot be had.
const uint8_t *AaPort_PairAnimations(unsigned pair);

#endif
