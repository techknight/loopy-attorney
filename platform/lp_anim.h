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
//     16..79   these four banks
//     80..255  the background
//
// and tools/aa_pack_gen.py is the other half of it. Banks are handed out
// **character first** (LP_AnimDraw), so bank 0 is the character's whenever
// there is one and no overlay has the bottom bank. What platform/lp_fade.c
// dims for AA_DIM_CHARACTER is LP_AnimCharacterBanks: every bank the
// character's palettes landed in.
//
// **Four, not D11's three** (decision D15, 2026-09-22): a choice wants the
// character, the answers' plain palette, the answers' gold one -- the
// original marks the chosen answer by a palette swap -- and the "Select
// your answer" bar, whose art resolves to eleven colours of its own. That
// is four, and with three the bar was counted as a clash and not drawn.
// The background pays for it, 192 colours to 176.
#define LP_PAL_BANK_FIRST  16u
#define LP_PAL_BANK_SIZE   16u
#define LP_PAL_BANKS       4u

// Empty the pair cache. A scene change wants this: the arena is a bump
// allocator, which is honest about what it is and costs nothing to reset.
void LP_AnimReset(void);

// The pairs' arena lent as scratch to a sticker print, and given back:
// every cached pair unpacked again where it was (0 if one failed, which
// traps).
uint8_t *LP_AnimArenaLend(unsigned *bytes);
int LP_AnimArenaRefill(void);
// A game step begins: the objects are not drawn yet this frame.
void LP_AnimFrameBegin(void);

// Draw every live, shown object into the framebuffer, back to front, over
// whatever the backdrop put there. Between LP_FbClear() and
// LP_VideoPresent(), like any other writer.
void LP_AnimDraw(struct AaGlobals *g);
void LP_AnimDrawMid(struct AaGlobals *g);   // OBJ priority 2: after LP_SpriteDrawUnder
void LP_AnimDrawOver(struct AaGlobals *g);  // OBJ priority 0-1: over the box, after it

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
// frames whose ground was kept, frames too big to keep, and frames put
// back only where a few pieces changed.
unsigned LP_AnimKept(void);
unsigned LP_AnimSaved(void);
unsigned LP_AnimTooBig(void);
unsigned LP_AnimPartial(void);
// Picture 0x1E's front band: the characters' back pass stops at line y
// (LP_FB_H, or 0, for none). platform/lp_anim.c says why.
void LP_AnimBand(int y);
// Times the arena was compacted to the live objects' pairs.
unsigned LP_AnimEvictions(void);

// **Keep the last banks back**, for a screen that needs sixteen colours
// of its own over a scene that is still showing. The choice screen is the
// one that does (D13): the scene under the answers is dimmed and paused
// rather than gone, so the background's range is not free the way it is
// under the court record.
//
// **Two is the price, not one** (D15). The answers' blocks all share one
// palette, but the original marks the chosen answer by swapping it for a
// second, gold one -- both are on screen at once, so both want a bank.
// The other two go to the character, held on its idle frame by opcode 65,
// and the "Select your answer" bar. Four things, which is why D11's three
// banks became four.
//
// An object that gets no bank is counted rather than drawn in somebody
// else's colours (LP_AnimPaletteClashes).
void LP_AnimReserveBanks(unsigned banks);
// Up to this many more banks from the entries above the picture, each
// frame before LP_AnimDraw: 0 while a screen lays its palettes there (the
// court record, the pop-up), 2 otherwise (D25).
void LP_AnimExtraBanks(unsigned banks);
// Where the **first** reserved bank starts, for whoever reserved them.
// They are the top of the pool, so a caller that reserved two has this
// and this + LP_PAL_BANK_SIZE.
unsigned LP_AnimReservedBase(void);
// The layer-2 picture (the gavel's burst, opcode 46's overlays) takes the
// bottom bank while it is loaded; its base.
void LP_AnimLayer2Bank(int on);
unsigned LP_AnimLayer2Base(void);

// **The character's banks**, as the last draw gave them out: bit k for
// palette entries 16k to 16k + 15, for its palettes 0 to 2 -- the three
// sub_0201BCD0 dims (0x60 bytes of the art's palette). The first bank of
// the pool when no character was drawn.
unsigned LP_AnimCharacterBanks(void);

// The character's palette taken as uploaded already: the next draw does
// not end the banner's dim on it (LP_FadeDimDropCharacter). For a resume,
// whose rebuilt character asks for a fresh upload (0x02021F54) under the
// dim the suspend kept.
void LP_AnimCharacterPaletteKept(struct AaGlobals *g);

// A background has arrived, so nothing kept is what it was.
void LP_AnimBackdropChanged(void);
unsigned LP_AnimPaletteClashes(void);
uint32_t LP_AnimUnbanked(void);         // id | pair << 8, or 0xFFFFFFFF
int LP_AnimLastError(void);

#endif
