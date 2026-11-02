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
#include "aa_anim.h"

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
// port types it in its one box. AA_MENU_SCREEN_BLANK, after sub-state
// 0's fade, blanks everything under the box -- the picture, the
// characters, the overlays -- until a picture is shown again or `on` is
// 0. AA_MENU_SCREEN_KEEP is the end of a dialogue or of a case's reveal
// (g[0xA] 1 or 2), where the DS skips that fade: the picture, or the
// title's logo, stays and only the sprites and objects go.
#define AA_MENU_SCREEN_BLANK 1u
#define AA_MENU_SCREEN_KEEP  2u
void AaPort_MenuScreen(unsigned on);
// State 10's restore after No from Start (sub-state 4): the text the
// question's typing replaced, put back as AaPort_SaveState kept it.
void AaPort_RestoreState(void);

// -- the suspended game (decision D24 B) --------------------------------
//
// The DS's slot is a snapshot of the running game, written by state 10
// (0x02027B30, 0x02027958) and read back by state 13's sub-state 8
// (0x02026384). The port's snapshot is of its own records: the globals,
// the context, the display record and the objects **as they stood when
// Start was pressed** -- state 10 puts them by at its entry, before the
// question changes them -- and the scene, the slide, the sound, the
// touch machine, the elements, the move list and the record screen as
// they are at the write.
//
// What state 10 put by, for the platform to write beside the slot; the
// globals as Start found them (the game state back from return_state,
// the script's switch and the object pass as they were).
const AaCtx *AaSave_KeptContext(void);
const AaDisplay *AaSave_KeptDisplay(void);
const AaObjectKept *AaSave_KeptObjects(void);
void AaSave_KeptGlobals(const AaGlobals *g, AaGlobals *out);
// The script's sprites state 10 put by, exchanged with `sprites` (the
// scene's): the writer swaps them in around its copy of the scene and
// back after, so the image holds them as the DS's slot does.
void AaSave_SwapKeptSprites(AaSprite *sprites);
// The platform's half: sub_02028388's read for a suspended game -- every
// record read back and re-pointed, the text as it was kept. 1 done; 0
// when there is no suspended game this build can read.
int AaPort_SuspendRead(AaCtx *ctx, AaGlobals *g);
// State 13's sub-state 8 after its copies: the screen rebuilt from the
// records, the music back, a fade in, and the game where Start left it.
void AaSave_Resume(AaCtx *ctx, AaGlobals *g);

// The "SAVE" panel of 0F and 1C, the box their lines are typed on: 1 with
// its x (the texture's left, 0 at rest) while it is drawn.
int AaSave_PanelX(const AaGlobals *g, int *x);
// The save question's hint plate below it: 1 with its x (0x20 at rest).
int AaSave_HintX(const AaGlobals *g, int *x);

// What the strip shows of the plates (AaPort_TitleMenu, src/aa_title.h):
// with AA_TITLE_MENU_QUESTION, `count` says which plates are up.
#define AA_SAVE_SHOW_YES    1u
#define AA_SAVE_SHOW_NO     2u
#define AA_SAVE_SHOW_SAVING 4u
#define AA_SAVE_SHOW_B      8u          // B answers No here
// The erase prompt's third plate is 1C's own sai_20 (English 0x0257FD94),
// which reads "Deleting...", not 0F's "Saving...".
#define AA_SAVE_SHOW_DELETING 16u

#endif
