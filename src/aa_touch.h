// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The touch screen's state machine**, transcribed (notes\docs\input.md,
// "The machine's frame"). Once a frame, after the game state, the
// original runs
//
//     table_0x020B48E0[kind of the current record](block);   // the state
//     sub_0203C214(block);                                   // the busy echo
//     for (n = 0; n < 0x45; ++n) sub_02038E88(block, n);     // the 69 pieces
//     sub_02038C0C(block);                                   // the button set
//     if (other[0xB8]) sub_0203AD7C(block);
//     block[0xEA7] = 0;
//
// The block is 0x020D36D4: a stack of 0xBC-byte screen records (kind,
// mode, phase, b3, then the screen's own fields), the request byte at
// +0xE30 and the depth at +0xE31 (AaTouch in aa_vm.h), and a set of
// bytes the screens share, named below as they were read.
//
// **What the port keeps and what it hands out.** Every mode, phase,
// counter, key test and go-to is transcribed; what the DS draws through
// its 3D engine and its sprites -- plates flipping in, labels sliding,
// the examine cursor's picture -- is a call into the platform, and the
// frame counts that gate the machine are the original's tables. Where
// a count could only be inferred from the shape of a drawing routine it
// is named a stand-in at its site.
//
// The screens cases 1-4 use: 00 and 1B rest; 02, 03 and 04 are the
// trial's (the choice screen is src/aa_vm.c's AaVm_ChoiceResolve and
// the platform's, and stays so); 05 is the dialogue's panel and the
// investigation's command menu; 06 Examine, 07 Move, 08 Talk, 09
// Present; 0A the dialogue inside the investigation; 0B and 0C the
// court record (game state 7's, src/aa_state.c); 0F, 19 and 1C the
// system menus (M9).

#ifndef __AA_TOUCH_H__
#define __AA_TOUCH_H__

#include <stdint.h>

#include "aa_vm.h"

// The kinds.
#define AA_TS_REST      0x00
#define AA_TS_TITLE     0x01
#define AA_TS_TEXT      0x02
#define AA_TS_CHOICE    0x03
#define AA_TS_TEXT2     0x04
#define AA_TS_PANEL     0x05    // the dialogue's tap panel and the command menu
#define AA_TS_EXAMINE   0x06
#define AA_TS_MOVE      0x07
#define AA_TS_TALK      0x08
#define AA_TS_PRESENT   0x09
#define AA_TS_DIALOGUE  0x0A    // the text inside the investigation
#define AA_TS_RECORD    0x0B
#define AA_TS_DETAIL    0x0C
#define AA_TS_XEXAM     0x0E    // the trial's evidence examine (opcode 3F)
// 0D, above the detail, is the fifth case's model viewer, out of scope;
// an item's own Check is the detail's mode 4 (src/aa_touch_record.c).
#define AA_TS_CHECK     0x0D
#define AA_TS_MENU      0x0F
#define AA_TS_REST2     0x1B
#define AA_TS_ERASE     0x1C

// The four plates of the command menu, in the order the cursor counts
// them and the states they open: cursor + 6 is both the touch state and
// game state 4's sub-state (sub_02059464, mode 5).
#define AA_CMD_EXAMINE 0
#define AA_CMD_MOVE    1
#define AA_CMD_TALK    2
#define AA_CMD_PRESENT 3

// sub_0203C250: one frame of the machine. Call after the game state.
void AaTouch_Frame(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// sub_02037B50(block, layout): the wish list set to layout `layout`
// (the 36 sets walked out of the switch's branch table,
// notes\docs\input.md) and the platform told which it is.
void AaTouch_Layout(AaTouch *t, unsigned layout);
// sub_02037124: the highlight's target (kind 0) or its place (kind 1).
void AaTouch_Highlight(AaTouch *t, int x, int y, int w, int h, unsigned kind);

// The block as the game starts it: cleared, and the one byte a data
// file seeds (+0xE44, A opens the Check) set. Every host calls this on
// its block before the first frame.
void AaTouch_Reset(AaTouch *t);
// Push a screen of `kind` at mode 0, phase 0, b3 0 (what every
// `depth++; record = kind` in the states does), or pop one.
void AaTouch_Push(AaTouch *t, unsigned kind);
void AaTouch_Pop(AaTouch *t);
// The record at the current depth.
AaTouchScreen *AaTouch_Screen(AaTouch *t);
// fill8(record + 0x1C, 0, 0x9C): the record's fields from +0x1C to +0xB7.
void AaTouch_ScreenFill1C(AaTouchScreen *s);

// The states, one routine each (src/aa_touch_inv.c has the investigation's).
void AaTouch_State00(AaGlobals *g);
void AaTouch_State1B(AaGlobals *g);
// The save question (0F) and the erase prompt (1C): src/aa_save.h.
void AaTouch_State05(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
void AaTouch_State06(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
void AaTouch_State07(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
void AaTouch_State08(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
void AaTouch_State09(AaCtx *ctx, AaGlobals *g);
void AaTouch_State0A(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// src/aa_touch_trial.c: the trial's text screen, modes 0-7.
void AaTouch_State02(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// src/aa_touch_xe.c: the cross-examination's screen, modes 0-5.
void AaTouch_State04(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// src/aa_touch_xexam.c: the trial's evidence examine, modes 0-7.
void AaTouch_State0E(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// The court record's two screens (src/aa_touch_record.c).
void AaTouch_State0B(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
void AaTouch_State0C(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// src/aa_touch_choice.c: the choice screen.
void AaTouch_State03(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// 1 while the choice's plates are not at rest: another screen above it,
// or sliding away to the record or back (the platform hides its answers).
int AaChoice_Away(const AaTouch *t);
// The DS's own y for answer n of a choice of `answers` (0x020B4848): what
// the confirm's slide counts its frames from, wherever the port draws it.
int AaChoice_RestY(unsigned answers, unsigned n);
// Plate n's y in the DS's touch-screen rows, for the tests.
int AaChoice_PlateY(unsigned n);
// What the platform asks of them: either screen is the current one; the
// item the cursor is on (AA_RECORD_EMPTY past the list); it has a Check.
int AaRecord_ScreenUp(const AaGlobals *g);
unsigned AaRecord_CursorItem(const AaGlobals *g);
int AaRecord_HasCheck(const AaGlobals *g);
// The Check's picture has the view (the detail's mode 4, phases 2-4),
// and the item's Check has pages to turn.
int AaRecord_CheckUp(const AaGlobals *g);
int AaRecord_CheckPaged(const AaGlobals *g);
// The second screen's level while a Check is on its way up, up or on
// its way down (mode 4, phases 0-6), and 0 otherwise: the view is that
// screen then, so it fades with it.
unsigned AaRecord_CheckLevel(const AaGlobals *g);
// The list's elements touched (the DS's pen; on the Loopy, the mouse's
// click): slot `col` of the page (0x02083950), and the page arrows
// (0x020839DC on, 0x02083A94 back) on their first touch. The list's own
// step reads what they leave (+0xE33) on its next frame.
void AaRecord_TapSlot(AaGlobals *g, unsigned col);
void AaRecord_TapArrow(AaGlobals *g, int on);

// What the machine asks of its host ---------------------------------------

// sub_02037B50(block, layout): one of the 36 piece layouts wanted
// (notes\docs\input.md, "The 36 layouts"). The port's AaPieces carries
// the wish list; this tells the platform which layout it is.
void AaPort_TouchLayout(unsigned layout);
// sub_0203ADD0(mode): the touch screen's VRAM backdrop for `mode`.
void AaPort_TouchVram(unsigned mode);
// sub_020437CC(n): the art set `n` loaded for the screen coming up.
void AaPort_TouchArt(unsigned set);
// The choice record's third byte, the answer count less two, which
// sub_0203A7DC finds in the choice records (0x020B4954) by the section
// (globals + 0x69) and the message (context + 0x4A).
unsigned AaPort_ChoiceShape(const AaCtx *ctx, const AaGlobals *g);
// [block + 0xE32] = n, consumed by sub_02038C0C: the button set `n`
// (Court Record, Back, the pan arrows...) built from the table at
// 0x020B5B14, 0xA6 bytes a set.
void AaPort_TouchButtons(unsigned set);
// sub_02037124(x, y, w, h, kind): the highlight rectangle round the
// chosen plate or label; kind 0 places it, 1 moves it there over frames.
void AaPort_Highlight(int x, int y, int w, int h, unsigned kind);
// Examine: the cursor, and whether something examinable is under it
// (which picks its art). `shown` is the record's +0x21 inverted.
void AaPort_ExamineCursor(int x, int y, int examinable, int shown);
// The command menu: the plates' cursor and how many are offered.
void AaPort_CommandMenu(unsigned cursor, unsigned count, int on);

#endif
