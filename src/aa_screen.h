// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Screen geometry shared by the core, the host harness and the Loopy backend.
//
// The game view is the DS top screen, pixel for pixel, at the top of the
// Loopy's 256x224 display. The 32 lines under it are the status strip, which
// stands in for the DS bottom screen's functions (DIFFERENCES.md, "Screen").
//

#ifndef __AA_SCREEN_H__
#define __AA_SCREEN_H__

#define AA_SCREEN_W 256
#define AA_SCREEN_H 224

#define AA_VIEW_X 0
#define AA_VIEW_Y 0
#define AA_VIEW_W 256
#define AA_VIEW_H 192

#define AA_STRIP_X 0
#define AA_STRIP_Y 192
#define AA_STRIP_W 256
#define AA_STRIP_H 32

// Nonzero when the rectangle lies wholly inside the view / the strip.
int aa_in_view(int x, int y, int w, int h);
int aa_in_strip(int x, int y, int w, int h);

#endif
