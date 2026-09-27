// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The choice screen's answers, in the view (decision D13).

#ifndef __LP_CHOICE_H__
#define __LP_CHOICE_H__

#include <stdint.h>

struct AaCtx;
struct AaGlobals;

// A choice is up, or has been asked for and there is one to show. Looks
// the script's section and message up the way sub_0203A7DC does; returns
// 1 when the answers are in hand.
int LP_ChoiceOpen(const struct AaCtx *ctx, const struct AaGlobals *g);

// Let it go, and give the reserved palette bank back.
void LP_ChoiceClose(void);
// The answers' colours laid again (after the court record had the banks).
void LP_ChoiceRepalette(void);

// 1 while the answers are up.
int LP_ChoiceUp(void);

// The player has confirmed: run the original's own leaving sequence --
// the blink, the others hidden, the chosen one sliding off the top.
void LP_ChoiceConfirm(unsigned selection);

// One frame of that sequence. Returns 1 once it is over and the outcome
// should be taken (AaVm_ChoiceResolve); 0 while it is still running.
int LP_ChoiceStep(void);

// Draw the answers, with `selection` the one the cursor is on. After the
// scene and the objects, before the strip.
void LP_ChoiceDraw(unsigned selection);

// For a bring-up ROM's readout.
unsigned LP_ChoiceLoads(void);
int LP_ChoiceLastResult(void);
unsigned LP_ChoiceAnswers(void);

// The answers as the mouse's targets, on list `list`.
void LP_ChoiceTargets(unsigned list);

#endif
