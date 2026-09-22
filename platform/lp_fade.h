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

// **One palette entry, from one of the game's own writers.** It goes into
// the snapshot *and* reaches the screen with whatever fade or dim is
// running already on it, so art whose palette arrives mid-effect looks
// like the art beside it instead of standing at full brightness. Every
// writer of the game's colours goes through this; LP_PalSet is for the
// bring-up ROM's own instruments, which must not fade with the scene.
void LP_PalSetFaded(unsigned idx, uint16_t rgb);

unsigned LP_FadeResyncs(void);
unsigned LP_FadeCount(void);
unsigned LP_FadeLevel(void);
// The dim's level, 0 when none is running (AaPort_Dim).
unsigned LP_FadeDimLevel(void);

#endif
