// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game state (aa_state.c): sub_02019490's dispatch on globals + 8, and
// the states themselves. The frame runs the script first, then this, then
// the fade (notes: frame.md).

#ifndef __AA_STATE_H__
#define __AA_STATE_H__

#include "aa_vm.h"

// sub_02019490: the state this frame, by globals + 8 and + 9. A state the
// port has not got sets g->state_trap rather than doing nothing quietly.
void AaState_Run(AaCtx *ctx, AaGlobals *g, const AaPad *pad);

// sub_02025C24: put the game by and hand over to game state 10, as the menu
// key does from the talk state.
void AaState_Suspend(AaCtx *ctx, AaGlobals *g);
// src/aa_part.c: state3_sub2, the section's ending. Game state 10,
// the save question after it, is src/aa_save.c.
void AaState_SceneEnd(AaCtx *ctx, AaGlobals *g);
// The parts that follow a case's last (1, 5, 0xB, 0x11): state3_sub2's
// list, which state 10's sub-state 5 tests again.
extern const uint8_t aa_part_last[4];
// src/aa_trial.c: state_05, the testimony's banner and its marker, and
// state_06, the cross-examination.
void AaState_Testimony(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
void AaState_CrossExamination(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// sub_02031514: the record's X in a trial (b3 1: present against the
// statement; b3 2: back to the investigation). Called by the record's
// screens (src/aa_touch_record.c) while they wait.
void AaState_TrialPresent(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// state7_sub7 (0x020311C0): the record presenting the item itself --
// "Take That!", two flashes, the message the pair earns, and the state
// the record interrupted put back.
void AaState_RecordPresent(AaCtx *ctx, AaGlobals *g);
// sub_0202CF70: the penalty bar's five marks drawn at `bar_x`, and
// sub_0202D16C(globals, ui2, force): the bar's slide and draw, which
// the talk state and the cross-examination share (src/aa_state.c).
void AaState_PenaltyBar(AaGlobals *g, unsigned bar_x);
void AaState_PenaltyPanel(AaCtx *ctx, AaGlobals *g, int force);
// src/aa_part.c: state_13, the part's start card, and state_11, a case's
// closing card.
void AaState_PartStart(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// The part card's panel at (x, y) while one is up (src/aa_part.c).
int AaState_CardPanel(const AaGlobals *g, int *x, int *y);
void AaState_CaseClosing(AaCtx *ctx, AaGlobals *g);
// sub_02026EA0's picture: the closing card, a full-screen 8-bit picture
// (/data.bin 0x01A7C1CC, 0x3DE7 bytes packed, English; 0x01A77D1C
// otherwise) unpacked to 0xC200 bytes -- a palette of 256 and 256 x
// 192 -- and put up whole. Not in the asset pack yet (Phase B.3).
void AaPort_ClosingCard(void);
// The logo's 256 colours through sub_0201C288 at `level` (AaFrame_Sepia),
// from the colours it was loaded with: the closing card at 0x20, the
// reveal's fade from 0x20 down to 0 (0x02026F34, 0x02048DF4).
void AaPort_LogoLevel(unsigned level);
// The backup's two per-language bytes the part's start reads
// (sub_020287E0: 0x022735F8[lang], sub_02028798: 0x022735FA[lang]):
// whether the backup loaded, and whether a suspended game is in it. The
// port has no backup yet (M9): the host answers 1 and 0.
int AaPort_SaveLoaded(void);
int AaPort_SaveSuspended(void);
// sub_02025CE4: the part just started recorded as how far the player has
// got (`progress`, `place`), which the episode select and the Move screen
// read.
// Called by the scene's set-up; exposed so a test can reach it.
void AaState_PartReached(AaCtx *ctx, AaGlobals *g);

// The investigation (src/aa_invest.c): state_04, in a file of its own.
void AaState_Investigation(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// sub_0205D77C(scene, 0): the room's story detail pasted (aa_invest.c);
// Examine's entry calls it too (src/aa_touch_inv.c).
void AaInvest_RoomDetail(AaGlobals *g, unsigned scene);
// How many details the scene would have pasted now, pasting nothing.
unsigned AaInvest_RoomDetailWanted(const AaGlobals *g, unsigned scene);

// The scene's set-up constants, which state3_sub0 (aa_state.c) and the
// investigation's [0] (aa_invest.c) share: the same clears, presets and
// transfers in the same order.
#define SCENE_REQUEST   0x42            // the request a scene opens with
#define SCENE_START_MSG 0x80            // every scene begins with this go-to
#define SCENE_ART_1     0x01A7FFB4u
#define SCENE_ART_2     0x01A807D4u
#define SCENE_ART_3     0x01A8D174u     /* the penalty mark's frames */
#define SCENE_ART_4     0x01AB0BB4u     /* and its palette */
#define SCENE_FLAGS_0F  0x0Fu
#define SCENE_LIVES     5
/* [0x020CE23C + 0x50] = the display's DISPCNT shadow (notes\docs\render.md). */
#define SCENE_DISPLAY_FLAGS 0x40211F10u
/* sub_0201EC30(scene, 1) and its two sub_0201E164 calls. */
#define SCENE_FIRST_PICTURE 1u
#define SCENE_NO_PICTURE    0xFFFu
/* sub_0201A170(0, 0x41, 1), which every part above 1 asks for. */
// Flag 0x41 of group 0: set by both scene entries for every part above
// 1, tested by the examine hit test (sub_020353D8) in parts below 0x11.
#define EXAMINE_FLAG 0x41u
#define SCENE_FADE_LAYERS   0x1Fu

#define PART_CASE5_FIRST 0x11u
#define PROGRESS_CASE(p) ((unsigned) (p) >> 4)
#define PROGRESS_INDEX(p) ((unsigned) (p) & 0x0Fu)

#define PLACE_CASE2_DAY2 2      /* +0x28E: any part above 2 */
#define PLACE_CASE4      3      /* +0x28F: the fourth case's parts */
#define PROGRESS_CASE5_LOW  0x50u
#define PROGRESS_CASE5_DONE 0x5Fu
#define PLACES_CASE5        0x15u

// The block at 0x020CDF88, which game states 7 and 8 share: the court
// record's screen and the "added to the court record" pop-up are one
// mechanism, not two that resemble each other (notes/docs/frame.md).
// It is declared with the lists it shows, as `AaScreen` in aa_vm.h,
// because in the original they are one structure.

// sub_0201AE50 / sub_0201B04C, through the table at 0x020B3B8C: one frame
// of the court record's and the pop-up's slide. It is **not** a sprite
// move -- the sprites ride along on the x offset -- it is a tilemap
// scrolled a row at a time (notes/docs/frame.md, game state 8).
void AaScreen_Slide(AaScreen *rec);
// sub_0201B378(kind, step): start one. Kinds 1 and 2 enter from either
// end of the ring at 0x110; 3 and 4 carry on from where the last stopped;
// 5 to 8 are the same four for the larger twin (+0x0A), which the port
// does not run.
void AaScreen_SlideStart(AaScreen *rec, unsigned kind, int step);

// sub_0203093C: lay the screen's seven sprites out, every frame, each
// carried sideways by rec->x. sub_0203090C hides them again.
void AaScreen_Sprites(const AaScreen *rec);
// sub_0201AD88: one frame of the screen, gated on the fade.
void AaScreen_Step(AaGlobals *g, AaScreen *rec);
// sub_02030C68: the record's two marks, drawn while flags0c bit 2 is set
// and the record holds more than one item.
void AaScreen_Marks(AaGlobals *g, const AaScreen *rec);
void AaScreen_Hide(void);

// sub_02030A3C: put an item's art up -- its icon, and its larger picture,
// which is compressed. Both come from aa_gen/aa_item_gen.h.
void AaScreen_ItemArt(unsigned item);

// What the state asks of its host ------------------------------------------

// sub_02025C24's four copies: 0x400, 0x2CC, 0x4C and 0x4C bytes of the
// game's state put by, so that the menu can come back to it.
//
// **This is only the first of two.** Game state 10's own entry
// (0x02027B30, read 2026-09-21; notes frame.md) makes a second set once
// the state is running, of different blocks and sizes:
//
//   0x020CF4B4 -> 0x02273A0C, 0x3A0   the script context
//   0x020CF114 -> 0x02273DAC, 0x3A0   the second one
//   0x020CE23C -> 0x022738CC, 0xA8    the display record
//   0x020CE0F8 -> 0x02274734, 0xA0
//
// with sub_02023E34 called on both contexts before and sub_02023E10
// after. Whatever this port does for the menu has to do both, in that
// order; AaState_Suspend calling this alone is half of it. (A third
// put-by, 0x2CC of the globals to 0x02273600, happens at a section's end
// in state3_sub2 -- every destination is in the 0x0227xxxx region, where
// a suspended session lives.)
void AaPort_SaveState(void);
// sub_02007580(globals, 0x02273600, 0x2CC): the 716 bytes of the globals
// the game itself carries, put by at the investigation's end (game state
// 4's [2]) before the menu or the interlude. The other end of the save
// (M9); the platform counts it until then.
void AaPort_SaveGlobals(void);
// One frame of the penalty mark being taken away: 0x80 bytes from /data.bin
// 0x01A8D174 + frame * 0x80 to sprite VRAM 0xE380.
void AaPort_PenaltyFrame(unsigned frame);

// **The save's other three calls**, at a section's end (state3_sub2),
// named as notes\docs\save.md reads them (an earlier reading had the
// first as the write and the third as a prompt):
//
//   sub_020688AC: the backup's lock taken;
//   sub_02028634: the header built (signature, the progress byte,
//                 checksum) and written, polled through sub_020686C0:
//                 0 while busy, 1 when done;
//   sub_02068850: the lock released.
//
// The slot itself is written from game state 10 after "Yes" to "Save
// cleared stage data up to this point?"; the port writes its one record
// at the header's write instead (decision D24, DIFFERENCES.md).
void AaPort_SaveLock(void);
void AaPort_SaveUnlock(void);
int AaPort_SaveWriteHeader(const AaGlobals *g);
// The mark turns as it goes: the four affine words of OAM entries 0 to 3
// from a sine of 0x200 (sub_0201A28C, sub_0201A2B4).
void AaPort_PenaltySpin(void);

// **The verdict's word** (game state 9). Called once a frame for every
// letter that has started, with its piece, where it sits and the scale
// it is at in 8.8 -- 0x200 is double size and 0x100 its own.
//
// The original puts the word up through an **affine slot**; the Loopy
// has no affine sprite unit and this port composites, so the backend
// scales into BM0 itself. That is the faithful reading of what the DS
// does, not a deviation: the same letters at the same sizes on the same
// frames.
void AaPort_VerdictLetter(unsigned piece, int x, int y, unsigned scale);
// The word is going away: nothing of it is drawn until the next load.
void AaPort_VerdictClear(void);

#endif
