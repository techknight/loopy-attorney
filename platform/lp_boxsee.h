// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The see-through dialogue box (LP_BOX_SEE): see platform/lp_boxsee.c.

#ifndef LP_BOXSEE_H
#define LP_BOXSEE_H

// Each frame, before it is drawn: the box drawn at all, see-through
// allowed, and the palette entry of its body colour.
void LP_BoxSeeFrame(int box_drawn, int may, unsigned body_index);
// The blend is on for the page that goes up next: draw the box see-through.
int LP_BoxSeeOn(void);
// A screen rectangle whose see-through cells want remaking (text, arrow).
void LP_BoxSeeDirty(int x, int y, int w, int h);
void LP_BoxSeeDirtyAll(void);

#endif
