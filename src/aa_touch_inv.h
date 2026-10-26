// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the investigation's touch screens share (src/aa_touch_inv.c has
// the panel, Present, Examine and the dialogue; src/aa_touch_menu.c the
// Talk and Move screens): the requests, effects and words they all use,
// and the helpers every state calls. Internal to the machine.

#ifndef __AA_TOUCH_INV_H__
#define __AA_TOUCH_INV_H__

#include <stdint.h>

#include "aa_vm.h"
#include "aa_touch.h"

#define PIC_BARRED     0x73     /* the one room that does not pan for one section */
#define SECTION_BARRED 0x12
#define FLAG_BARRED    0x45u
#define REST_FAR       0x100
#define REQ_ADVANCE    0x07
#define REQ_RECORD     0x18     /* "open the record" from R, wherever */
#define REQ_ROOM       0x15     /* opcode 34: a scripted move to a room */
#define REQ_BACK       0x14     /* Move: back */
#define REQ_TALK_BACK  0x16
#define REQ_PRESENT_END 0x17
#define REQ_MENU       0x42
#define REQ_AWAY       0x22     /* every screen's "go away" */
#define REQ_FADE2      0x20
#define STATE_MENU     10       /* game state 10: the Start menu */
#define STATE_RECORD   7
#define EFFECT_CHOOSE  0x2Bu
#define EFFECT_MOVE    0x2Au
#define EFFECT_BACK    0x2Cu
#define EFFECT_KEY     0x31u
#define IDLE_WORD      0x104u   /* game state 4, sub-state 1 */
#define ENTER_ROOM_WORD 0x504u
#define MENU_HOLD      10       /* [+0xE2C]: frames before the plates flip */
#define SLIDE_FRAMES   9
#define WORD_ANGLE_UP  0x8000u
#define WORD_ANGLE_HALF 0x4000u
#define WORD_ANGLE_LOW 0xC000u
#define PANEL_STEP     0x800u
#define PANEL_IN_FROM  0xC000u
#define PANEL_IN_END   0x10000u
#define PANEL_OUT_END  0x4000u

AaTouchScreen *AaInv_Scr(AaTouch *t);
void AaInv_FreeElements(AaGlobals *g, AaTouchScreen *s);
void AaInv_Busy3(AaTouch *t);
int AaInv_RoomPans(const AaGlobals *g);
void AaInv_PanArrows(AaGlobals *g);
// After AaTouch_Layout of 5, 6, 0x0E, 0x10 or 0x1C: the one pan arrow the
// room wants (sub_02037B50 asks the scene; the port's table cannot).
void AaInv_LayoutPans(AaGlobals *g, unsigned layout);
void AaInv_StartPan(AaGlobals *g);
void AaInv_SetGameWord(AaGlobals *g, uint32_t word);
int AaInv_SlideIn(AaTouchSlot *s);
void AaInv_KeyMenu(AaCtx *ctx, AaGlobals *g);
void AaInv_PanelStep(AaTouchScreen *s);

#endif
