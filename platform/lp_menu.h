// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The investigation's two menus, drawn (platform/lp_menu.c). One screen
// twice: the Talk screen's topics and the Move screen's places differ by
// their x and by nothing else.

#ifndef __LP_MENU_H__
#define __LP_MENU_H__

#include <stdint.h>

// Load a menu's labels and keep back the two palette banks it needs.
// `numbers` is one topic or place number per entry, in the order the
// list shows them -- which is what src\aa_move.c's targets and
// src\aa_talk.c's record already give. 0 when a number is not one the
// pack carries, which is an error rather than a blank (src\aa_pack.h).
int LP_MenuOpen(int talk, const uint8_t *numbers, unsigned count);
void LP_MenuClose(void);

// **The Move screen's thumbnail for one place**, which takes a third
// reserved bank because its sixteen colours are its own (each was
// quantised on its own pixels -- decision D10). Talk has none, and this
// answers 0 there. 0 too when the pack does not carry that place.
//
// Where it is drawn is the original's too: the touch machine's own x and
// y for it (+0x8C and +0x8E of its record), which LP_MenuSync takes each
// frame.
int LP_MenuThumb(unsigned place);

// Draw them, with `selected` in the menu's **gold** palette. The
// positions are the original's own, from src\aa_slots.h, chosen by how
// many entries there are.
void LP_MenuDraw(unsigned selected);

int LP_MenuUp(void);
// For a bring-up ROM's readout.
unsigned LP_MenuLoaded(void);
int LP_MenuLastResult(void);

// **Driven by the touch machine.** AaPort_TouchLayout (src/aa_touch.h)
// says which piece layout the machine wants; 8 is the Talk screen's
// and 7 the Move screen's (sub_02037B50's table, notes\docs\input.md).
// Once a frame after the machine has run, LP_MenuSync opens the menu
// the layout asks for from the game's own lists -- the Talk record's
// live topics (src\aa_talk.h), the Move list's places (src\aa_move.h)
// -- keeps the Move thumbnail on the highlighted place, and closes the
// menu when the layout is neither. LP_MenuSelected is the row the
// machine's cursor is on, for LP_MenuDraw.
struct AaGlobals;
void LP_MenuLayout(unsigned layout);
void LP_MenuSync(const struct AaGlobals *g);
unsigned LP_MenuSelected(void);

// The rows as the mouse's targets, on list `list`.
void LP_MenuTargets(unsigned list);

#endif
