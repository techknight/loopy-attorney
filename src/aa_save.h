// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The save question and the erase prompt (src/aa_save.c): game state
// 10 and touch state 0F, game state 14 and touch state 1C.

#ifndef __AA_SAVE_H__
#define __AA_SAVE_H__

#include <stdint.h>

#include "aa_vm.h"

// state_10 (0x02027C58): the save question's game state, from Start or
// from a section's end.
void AaState_Menu(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// state_14 (0x02027E6C): the erase, from B and R held at power-on.
void AaState_Erase(AaCtx *ctx, AaGlobals *g);
// Touch state 0F (0x02047EFC): the question's Yes and No.
void AaTouch_State0F(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// Touch state 1C (0x02045BAC): the erase prompt's Yes and No.
void AaTouch_State1C(AaCtx *ctx, AaGlobals *g, const AaPad *pad);

// -- the platform's side -------------------------------------------------

// The backup's writes, each polled as the DS polls it: 0 while busy, 1
// done, -1 failed. The slot (sub_0202859C, with "a save exists" set,
// sub_020287FC(1)); `suspended` is sub_020287B4's argument, 1 from
// Start. The erase's two (sub_02028748: the header zeroed;
// sub_020286EC(n): slot n zeroed, n 0 and 1).
int AaPort_SaveWriteSlot(const AaGlobals *g, unsigned suspended);
int AaPort_SaveEraseHeader(void);
int AaPort_SaveEraseSlot(unsigned n);

// The top screen while a question is up: state 10's sub-state 1 puts
// the display to its defaults and hides every object (sub_020186B4 and
// the OAM), and the question is typed on the touch screen's context. The
// port types it in its one box, so `on` blanks everything under the
// box -- the picture, the characters, the overlays -- until a picture
// is shown again or `on` is 0.
void AaPort_MenuScreen(unsigned on);
// State 10's restore after No from Start (sub-state 4): the text the
// question's typing replaced, put back as AaPort_SaveState kept it.
void AaPort_RestoreState(void);

// What the strip shows of the plates (AaPort_TitleMenu, src/aa_title.h):
// with AA_TITLE_MENU_QUESTION, `count` says which plates are up.
#define AA_SAVE_SHOW_YES    1u
#define AA_SAVE_SHOW_NO     2u
#define AA_SAVE_SHOW_SAVING 4u
#define AA_SAVE_SHOW_B      8u          // B answers No here

#endif
