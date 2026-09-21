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
void AaPort_SaveState(void);
// One frame of the penalty mark being taken away: 0x80 bytes from /data.bin
// 0x01A8D174 + frame * 0x80 to sprite VRAM 0xE380.
void AaPort_PenaltyFrame(unsigned frame);
// The mark turns as it goes: the four affine words of OAM entries 0 to 3
// from a sine of 0x200 (sub_0201A28C, sub_0201A2B4).
void AaPort_PenaltySpin(void);

#endif
