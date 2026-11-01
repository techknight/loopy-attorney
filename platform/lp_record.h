// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The court record's screens (platform/lp_record.c). AaPort_ItemArt and
// AaPort_ScreenMark are declared with the rest of the port interface in
// src/aa_vm.h; what is here is the Loopy's own half.

#ifndef __LP_RECORD_H__
#define __LP_RECORD_H__

struct AaGlobals;

// Either record screen is the touch machine's current one.
int LP_RecordUp(const struct AaGlobals *g);
// The panel's buffer, lent out while the record is down (lp_sprite.c).
uint8_t *LP_RecordBorrow(unsigned *size);

// Composite the current record screen -- the list's grid or the item's
// three blocks -- over a fill of the whole view. Between LP_FbClear()
// and LP_VideoPresent(), like any other writer; draws nothing when no
// record screen is up.
void LP_RecordDraw(const struct AaGlobals *g);

// Once a frame after the menus (LP_MenuSync): the cursor frame's
// sprites round the list's slot.
void LP_RecordSync(const struct AaGlobals *g);

// The record has left the view: forget which palettes are laid in.
void LP_RecordAway(void);

// **Game state 8's pop-up** ("added to the Court Record"): the DS's top
// screen, 1:1 -- the item's panel sliding in from the right over the
// scene, at the x the core keeps in the screen record -- while the
// touch screen's forced-show list, which only waits for a key, is not
// drawn (DIFFERENCES.md). Up from the entry's request to the way down.
int LP_PopupUp(const struct AaGlobals *g);
void LP_PopupDraw(const struct AaGlobals *g);
// Before the object pass: while the pop-up is up it holds two of the
// objects' banks (LP_AnimReserveBanks), and lets them go after.
void LP_PopupBanks(const struct AaGlobals *g);

// **The record has the whole view** (D12): the list or the detail is up,
// and neither the pop-up (which keeps its box, saying what was added) nor
// the Check (whose view is its picture, with the box's page arrow). What
// the DS keeps on its top screen meanwhile -- the box, the name tag, the
// text, the icon window, the interface sprites -- is not drawn, and comes
// back as it was.
int LP_RecordView(const struct AaGlobals *g);
// The record's art composed for this frame, before the frame's second
// clear (platform/lp_game.c): the clear then shows it.
void LP_RecordPrepare(const struct AaGlobals *g);

// For a bring-up ROM's readout.
unsigned LP_RecordLoads(void);
unsigned LP_RecordPalState(void);       // pal_mode << 8 | the scene load it was laid after
int LP_RecordLastResult(void);
unsigned LP_RecordItem(void);

// The list's slots and page arrows as the mouse's targets, on list `list`;
// on both screens the plates in the view, and the detail's arrows.
void LP_RecordTargets(const struct AaGlobals *g, unsigned list);
// A click's tap on the list (LP_MouseTap: the slot's index + 1, or an
// arrow's), handed to the list's element handlers while it is at rest.
#define LP_RECORD_TAP_BACK 0xF0u
#define LP_RECORD_TAP_ON   0xF1u
void LP_RecordTap(struct AaGlobals *g, unsigned tap);

// **The detail at rest, for a sticker** (platform/lp_game.c): 1 with the
// item's picture's place in the view, 0 when no detail is at rest.
int LP_RecordPrintable(const struct AaGlobals *g, int *x, int *y, int *w, int *h);

#endif
