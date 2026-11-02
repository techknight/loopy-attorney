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
// Before the characters draw: a held tag with no box this frame goes.
void LP_WindowPrepare(const struct AaDisplay *d);
// The text's four inks on the palette (sub_020251E8's, the scene's font
// set-up): called from AaPort_SceneText.
void LP_WindowTextPalette(void);
// The box's and the name tags' colours, as opcode 1C's mode 0 loads them:
// at boot as well (the DS keeps them in a palette slot of their own).
void LP_WindowColours(void);
// For LP_SANITY: which of those (and the text's inks) are not as loaded.
unsigned LP_WindowColoursWrong(void);

int LP_WindowShown(void);
// The box up this frame (shown, its layer on, on the screen).
int LP_WindowUp(const struct AaDisplay *d);
// The peek (the port's own): offered while the box is up and nothing
// is open over it; on while the player holds Down (or clicked "Peek").
// While on, the box, its tag, arrow and line are not drawn.
void LP_WindowPeek(int offered, int on);
int LP_WindowPeeking(void);
int LP_WindowPeekOffered(void);
unsigned LP_WindowDraws(void);
// Which name tag is up, or -1. AaPort_NameTag is declared with the rest
// of the port interface in src/aa_vm.h.
int LP_WindowTag(void);

// The rectangle the box covers solidly, so a caller need not draw what is
// behind it (the flat body, inside the corner and edge tiles). 0 when the
// box is down or mid-slide.
// The reveal's and the part card's panel at (x, y) (platform/lp_window.c).
void LP_WindowPanel(int x, int y);
// The title's Continue panel (platform/lp_window.c), with the texture's
// left edge at x as it slides (AaTitle_ContinuePanel).
void LP_WindowContinue(int x);
// The save question's panel, the same box saying SAVE, with the texture's
// left edge at x (AaSave_PanelX).
void LP_WindowSavePanel(int x);
// The save question's hint under it, its plate's left edge at x
// (AaSave_HintX).
void LP_WindowSaveHint(int x);
// The episode select's case banner, the 192 x 64 plate's top left at
// (x, y) (AaTitle_Banner).
void LP_WindowBanner(unsigned episode, int x, int y);
int LP_WindowSolid(const struct AaDisplay *d, int *top, int *bottom,
                   int *left, int *right);

// How many advance arrows have been drawn. AaPort_Arrow is
// declared with the rest of the port interface in src/aa_vm.h.
unsigned LP_WindowArrows(void);

// The advance arrow alone, without the box (the Check's pages).
void LP_WindowArrow(void);

#endif
