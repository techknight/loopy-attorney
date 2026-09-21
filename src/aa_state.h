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
// One frame of the penalty mark being taken away: 0x80 bytes from /data.bin
// 0x01A8D174 + frame * 0x80 to sprite VRAM 0xE380.
void AaPort_PenaltyFrame(unsigned frame);
// The mark turns as it goes: the four affine words of OAM entries 0 to 3
// from a sine of 0x200 (sub_0201A28C, sub_0201A2B4).
void AaPort_PenaltySpin(void);

#endif
