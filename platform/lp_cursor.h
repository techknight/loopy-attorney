// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Examine screen's cursor on the Loopy's own layers
// (platform/lp_cursor.c): the box as a hardware sprite, the vertical
// line as ten more, the horizontal line as a BG0 row scrolled to it.

#ifndef __LP_CURSOR_H__
#define __LP_CURSOR_H__

struct AaGlobals;

// Once, after LP_VideoInit(): the cells into char VRAM.
void LP_CursorInit(void);
// Once a frame, after the touch machine has run: draws the cursor the
// machine asked for this frame (AaPort_ExamineCursor) or takes it down.
void LP_CursorDraw(const struct AaGlobals *g);
// It is on screen.
int LP_CursorUp(void);
// Whether something examinable is under it this frame, for the strip.
int LP_CursorExaminable(void);

// The menus' highlight frame (sub_0203721C's four corners of `sai_1f`),
// as four sprites round the rectangle, in palette bank `bank`; and
// down again. platform/lp_menu.c drives it from AaPort_Highlight.
void LP_FrameShow(int x, int y, int w, int h, unsigned bank);
void LP_FrameHide(void);

#endif
