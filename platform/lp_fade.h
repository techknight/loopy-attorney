// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The screen fade (platform/lp_fade.c). AaPort_Fade is declared with the
// rest of the render interface in src/aa_render.h; what is here is the
// Loopy's own half -- the part that puts the fade on the screen, once a
// frame, because the Loopy has no brightness register to do it.

#ifndef __LP_FADE_H__
#define __LP_FADE_H__

struct AaDisplay;

// Put this frame's fade on the palette. After every other writer, before
// LP_VideoPresent().
void LP_FadeApply(const struct AaDisplay *d);

// The palette as its writers left it is the truth again: a background
// load, a fade starting. Free when no fade is running.
void LP_FadeResync(void);

unsigned LP_FadeResyncs(void);
unsigned LP_FadeCount(void);
unsigned LP_FadeLevel(void);

#endif
