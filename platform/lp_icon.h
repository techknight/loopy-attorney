// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The item icon window (platform/lp_icon.c): opcodes 13 and 14's growing
// box on the text layer and the item's icon inside it.

#ifndef __LP_ICON_H__
#define __LP_ICON_H__

// Draw the box and the icon this frame, if either is up. After the
// dialogue box (the same layer, higher up it) and before the palette.
void LP_IconDraw(void);

int LP_IconUp(void);
unsigned LP_IconLoads(void);
int LP_IconLastResult(void);

#endif
