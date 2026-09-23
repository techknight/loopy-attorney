// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// aahost walk: see walk.c.

#ifndef __HOST_WALK_H__
#define __HOST_WALK_H__

// Run `section_path` (with `resident_path` as section 0) from message
// `first_message`; both are dumps written by tools/aa_mes.py --dump.
// Returns 0 when the walk ran, whatever it found.
// `invest` 0 walks the script from `first_message` with the game state
// stood in for; a section number instead plays that section's
// investigation (game state 4 for real, host/walk_inv.c on the pad).
int Walk(const char *resident_path, const char *section_path, unsigned first_message,
         unsigned invest);

// host/walk_inv.c: the investigation mode's pad.
struct AaCtx;
struct AaGlobals;
void WalkInvest_Begin(unsigned section);
unsigned WalkInvest_Pad(struct AaCtx *ctx, struct AaGlobals *g, unsigned frame);
unsigned WalkInvest_Choose(const struct AaCtx *ctx, const struct AaGlobals *g);
int WalkInvest_Done(void);
unsigned WalkInvest_Actions(void);
const char *WalkInvest_Why(void);
void WalkInvest_Report(void);

// host/walk_inv.c too: the cross-examination in script mode. Every
// statement pressed once, every (statement, item) pair the trial table
// names presented once through the record, A otherwise.
// host/walk.c: how many distinct messages the walk has entered.
unsigned Walk_MessagesSeen(void);

// A choice met with a branch not yet taken (the stops wait for it).
int WalkInvest_OpenChoice(void);
void WalkXe_Begin(void);
void WalkXe_NewSection(void);
int WalkXe_Wants(const struct AaGlobals *g);
unsigned WalkXe_Pad(struct AaCtx *ctx, struct AaGlobals *g);
unsigned WalkXe_Actions(void);
void WalkXe_Report(void);

#endif
