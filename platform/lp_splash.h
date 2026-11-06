// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Sticker Shock splash before the game (platform/lp_splash.c).

#ifndef LP_SPLASH_H
#define LP_SPLASH_H

// Fades the splash in, holds it two seconds and fades it out, then leaves
// the screen blank (every pixel 0, both pages) with the backdrop and the
// entries it used put back as it found them. Returns when done.
void LP_Splash(void);

#endif
