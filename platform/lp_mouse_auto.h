// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mouse autopilot, for a capture (platform/lp_mouse_auto.c).

#ifndef __LP_MOUSE_AUTO_H__
#define __LP_MOUSE_AUTO_H__

void LP_MouseAutoTick(void);
unsigned LP_MouseAutoStep(void);
int LP_MouseAutoFailed(void);
int LP_MouseAutoDone(void);
char LP_MouseAutoPhase(void);

#endif
