// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// SCENE=message: the real VM over the cartridge's own script
// (platform/lp_message.c).

#ifndef __LP_MESSAGE_H__
#define __LP_MESSAGE_H__

void LP_MessageInit(void);
// `held` and `pressed` are AA_KEY_* (src/aa_vm.h): the player's pad.
void LP_MessageStep(unsigned held, unsigned pressed);

unsigned LP_MessageFrames(void);
// The opening is being held through (LP_MESSAGE_SKIP), and how many VM
// frames a display frame should carry while it is (LP_MESSAGE_RUSH).
int LP_MessageSkipping(void);
unsigned LP_MessageRush(void);
// What the last VM frame cost, and the worst ordinary one since boot, in
// milliseconds (the clock ticks every 2).
unsigned LP_MessageStepMS(void);
unsigned LP_MessageStepPeak(void);
unsigned LP_MessageMessages(void);
unsigned LP_MessageTrapsStepped(void);
unsigned LP_MessageStatesWanted(void);
unsigned LP_MessageChoices(void);
unsigned LP_MessageSeq(void);           // the sequence knob's step | wait << 8
unsigned LP_MessageWhere(void);
unsigned LP_MessageFlags(void);
unsigned LP_MessageState(void);
unsigned LP_MessageLine(void);
unsigned LP_MessagePen(void);

// What the status strip reads to decide which controls the game
// is offering this frame (platform/lp_strip.c).
struct AaCtx;
struct AaGlobals;
const struct AaCtx *LP_MessageCtx(void);
const struct AaGlobals *LP_MessageGlobals(void);

// 0, or an AA_INFLATE_ERR_* if a section would not open or a chunk of it
// would not unpack.
int LP_MessageUnpackError(void);

#endif
