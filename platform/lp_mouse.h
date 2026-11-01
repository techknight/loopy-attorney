// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The XN-110 mouse on the Loopy (decision D1): the pointer, its arrow,
// and the targets the drawing code registers for it (src/aa_mouse.h has
// what a click does).

#ifndef __LP_MOUSE_H__
#define __LP_MOUSE_H__

#include <stdint.h>

#include "aa_mouse.h"

void LP_MouseInit(void);
// Whether a mouse is on the port (the pad is inert while one is).
int LP_MouseOn(void);
// Drop a click's choice still under way (the title's reset).
void LP_MouseCancel(void);
// One frame's input: the mouse's motion and buttons as the game's keys.
// 0 (and no keys) when no mouse is present.
int LP_MouseInput(unsigned *held, unsigned *pressed);
// The pointer, on the Loopy's 256 x 224.
int LP_MouseX(void);
int LP_MouseY(void);
// The frame's targets: begun before the drawing, registered by it.
void LP_MouseBegin(void);
unsigned LP_MouseList(AaMouseCurrent current, const void *arg,
                      unsigned prev_key, unsigned next_key, int wraps);
unsigned LP_MouseGrid(AaMouseCurrent current, const void *arg, unsigned cols,
                      unsigned horiz_key, unsigned vert_key);
void LP_MouseTarget(int x, int y, int w, int h, unsigned kind,
                    unsigned list, unsigned index, unsigned key);
// A target by what it does, for the autopilot: the middle of the one
// that presses `key`, or of list item `index` (1 when found).
int LP_MouseFindKey(unsigned key, int *x, int *y);
int LP_MouseFindItem(unsigned index, int *x, int *y);
// The arrow, last, above everything; `hide` while a screen draws its own
// cursor at the pointer (Examine).
void LP_MouseDraw(int hide);
// The item a click tapped (an AA_MT_TAP_OR target's index + 1), or 0;
// cleared by the read.
unsigned LP_MouseTap(void);
// From the clock's interrupt: the arrow, while shown, moved to where the
// pointer has got to, in the lines below the picture.
void LP_MouseTick(void);

#endif
