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

// The palette banks the characters and objects have. **Three**, since
// decision D11 was signed off (2026-09-21): the background gave back 32 of
// its 224 entries, which pays for the second and third bank, so a
// character can have objects standing beside it. The split is
//
//     0..15    the text, the dialogue box and its name tags
//     16..63   these three banks
//     64..255  the background
//
// and tools/aa_pack_gen.py is the other half of it. Banks are handed out
// **character first** (LP_AnimDraw), so bank 0 is the character's whenever
// there is one -- which is what platform/lp_fade.c dims for
// AA_DIM_CHARACTER.
#define LP_PAL_BANK_FIRST  16u
#define LP_PAL_BANK_SIZE   16u
#define LP_PAL_BANKS       3u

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
// **Objects considered and objects drawn**, this frame. The difference
// is the ones that went without a palette bank. Two numbers rather than
// a lamp, because an object that is missing from the screen either never
// reached the list or reached it and lost the bank, and those want
// different fixes -- the court record's panel is the one that asked.
unsigned LP_AnimListCount(void);
unsigned LP_AnimDrawnCount(void);
// Frames that cost nothing because nothing about the character changed,
// frames whose ground was kept, and frames too big to keep.
unsigned LP_AnimKept(void);
unsigned LP_AnimSaved(void);
unsigned LP_AnimTooBig(void);

// **Keep the last bank back**, for a screen that needs sixteen colours of
// its own over a scene that is still showing. The choice screen is the
// one that does (D13): its answers share one palette, and the scene under
// them is dimmed and paused rather than gone, so the background's range
// is not free the way it is under the court record.
//
// One bank is the right price. While a choice is up the objects on screen
// are the character, held on its idle frame, and the "Select your answer"
// bar -- two -- and an object that gets no bank is already counted rather
// than drawn in somebody else's colours (LP_AnimPaletteClashes).
void LP_AnimReserveBank(int on);
// Where the reserved bank starts, for whoever reserved it.
unsigned LP_AnimReservedBase(void);

// A background has arrived, so nothing kept is what it was.
void LP_AnimBackdropChanged(void);
unsigned LP_AnimPaletteClashes(void);
int LP_AnimLastError(void);

#endif
