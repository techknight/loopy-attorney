// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The dialogue box (platform/lp_window.c). AaPort_WindowShow,
// AaPort_WindowClear and AaPort_BoxClear are declared with the rest of the
// port interface in src/aa_vm.h; what is here is the Loopy's own half.

#ifndef __LP_WINDOW_H__
#define __LP_WINDOW_H__

struct AaDisplay;

// Lay the box down, at the display record's text scroll. Between
// LP_FbClear() and the text, like any other writer.
void LP_WindowDraw(const struct AaDisplay *d);

int LP_WindowShown(void);
unsigned LP_WindowDraws(void);

#endif
