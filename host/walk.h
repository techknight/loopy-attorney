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

// host/walk_route.c: WALK_ROUTE=<file>, the walker's decisions logged
// for tools/aa_route_gen.py. Line answers nothing when no file is open.
void WalkRoute_Open(const char *path);
void WalkRoute_Close(void);
int WalkRoute_On(void);
void WalkRoute_Line(const struct AaGlobals *g, char kind, unsigned room, unsigned a,
                    unsigned key, unsigned b, int x, int y);

// host/route.c: `aahost route`. Walk() plays this baked route (src/aa_route.h)
// instead of the walker's own decisions when one has been set.
struct AaRouteStep;
void Walk_UseRoute(const struct AaRouteStep *steps, unsigned count, unsigned case_index);

// host/route.c: `aahost route RESIDENT SECTION CASE [FILE]`.
int Route(const char *resident_path, const char *section_path, unsigned case_number,
          const char *route_path);

// A choice met with a branch not yet taken (the stops wait for it).
int WalkInvest_OpenChoice(void);
void WalkXe_Begin(void);
void WalkXe_NewSection(void);
int WalkXe_Wants(const struct AaGlobals *g);
unsigned WalkXe_Pad(struct AaCtx *ctx, struct AaGlobals *g);
unsigned WalkXe_Actions(void);
void WalkXe_Report(void);

#endif
