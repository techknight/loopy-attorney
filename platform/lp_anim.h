// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The characters and objects on the Loopy (platform/lp_anim.c): the pair
// cache AaPort_PairAnimations draws on, and the draw the core does not do
// for itself -- the core sets `obj->layout` and the host puts it on the
// screen (src/aa_anim.h, "Drawing a frame's layout is the host's").

#ifndef __LP_ANIM_H__
#define __LP_ANIM_H__

#include <stdint.h>

struct AaGlobals;

// Empty the pair cache. A scene change wants this: the arena is a bump
// allocator, which is honest about what it is and costs nothing to reset.
void LP_AnimReset(void);

// Draw every live, shown object into the framebuffer, back to front, over
// whatever the backdrop put there. Between LP_FbClear() and
// LP_VideoPresent(), like any other writer.
void LP_AnimDraw(struct AaGlobals *g);

// For a bring-up ROM's readout.
unsigned LP_AnimPairsLoaded(void);
unsigned LP_AnimArenaUsed(void);
unsigned LP_AnimArenaSize(void);
unsigned LP_AnimPiecesDrawn(void);
// Pieces skipped because the dialogue box covers them solidly.
unsigned LP_AnimPiecesHidden(void);
// Frames that cost nothing because nothing about the character changed,
// frames whose ground was kept, and frames too big to keep.
unsigned LP_AnimKept(void);
unsigned LP_AnimSaved(void);
unsigned LP_AnimTooBig(void);

// A background has arrived, so nothing kept is what it was.
void LP_AnimBackdropChanged(void);
unsigned LP_AnimPaletteClashes(void);
int LP_AnimLastError(void);

#endif
