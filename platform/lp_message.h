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
unsigned LP_MessageMessages(void);
unsigned LP_MessageTrapsStepped(void);
unsigned LP_MessageStatesWanted(void);
unsigned LP_MessageChoices(void);
unsigned LP_MessageWhere(void);
unsigned LP_MessageFlags(void);
unsigned LP_MessageState(void);
unsigned LP_MessageLine(void);
unsigned LP_MessagePen(void);

// 0, or an AA_INFLATE_ERR_* if a section would not unpack.
int LP_MessageUnpackError(void);

#endif
