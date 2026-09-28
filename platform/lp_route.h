// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The route player on the Loopy (src/aa_route.c under LP_GAME_ROUTE):
// the walker's decisions replayed on the pad through a whole case, for
// an unattended capture run. platform/lp_route.c.
#ifndef LP_ROUTE_H
#define LP_ROUTE_H

#include "aa_vm.h"

// Which part the case starts in, for the boot (game state 13's card).
unsigned LP_RouteFirstPart(void);
// Start the case's route: after the globals are set up.
void LP_RouteInit(void);
// One frame: the pad filled in from the route, B held where the
// fast-forward is allowed, the new events printed to the serial port.
void LP_RoutePad(AaCtx *ctx, AaGlobals *g, AaPad *pad);
// The strip's readout for this build (17 characters at most).
void LP_RouteReadout(char *db);

#endif
