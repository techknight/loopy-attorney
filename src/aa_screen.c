// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Screen geometry (aa_screen.h).
//

#include "aa_screen.h"

static int inside(int x, int y, int w, int h, int rx, int ry, int rw, int rh)
{
	if (w <= 0 || h <= 0)
		return 0;
	return x >= rx && y >= ry && x + w <= rx + rw && y + h <= ry + rh;
}

int aa_in_view(int x, int y, int w, int h)
{
	return inside(x, y, w, h, AA_VIEW_X, AA_VIEW_Y, AA_VIEW_W, AA_VIEW_H);
}

int aa_in_strip(int x, int y, int w, int h)
{
	return inside(x, y, w, h, AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H);
}
