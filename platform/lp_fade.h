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
// LP_VideoPresent(). `touch` is the second screen's level where the view
// is that screen (a Check, AaRecord_CheckLevel): a fade to black that
// stands in for the top screen's while it is not 0.
void LP_FadeApply(const struct AaDisplay *d, unsigned touch);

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
// The colour an entry has as its writers left it (the snapshot while a
// fade or a dim is applied), and how many LP_PalSetFaded calls there
// have been: platform/lp_sprite.c maps its palettes against the one and
// remakes them on the other.
uint16_t LP_FadeBase(unsigned idx);
unsigned LP_FadeWrites(void);
// Moves only when an entry's colour actually changes (a write of a new
// colour, or a resync that finds one): what colour maps are keyed on.
unsigned LP_FadeChanges(void);

unsigned LP_FadeResyncs(void);
unsigned LP_FadeCount(void);
unsigned LP_FadeLevel(void);
// The dim's level, 0 when none is running (AaPort_Dim).
unsigned LP_FadeDimLevel(void);
// What the dim is over (AaPort_Dim's `what`), for a suspended game.
unsigned LP_FadeDimWhat(void);
// Hold the banner's dim off while the court record has the view (its
// banks are the dimmed ranges'); nonzero holds, 0 lets it back.
void LP_FadeDimHold(int held);
// The character's palette uploaded fresh: its part of the dim goes.
void LP_FadeDimDropCharacter(void);

#endif
