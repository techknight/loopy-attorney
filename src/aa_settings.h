// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The port's settings (the title's Settings screen, src/aa_title.c): a short
// list, each setting a name and a few named values, kept in one byte of the
// save RAM (AaPort_SettingsSave). The DS has none; DIFFERENCES.md, "Settings
// on the title".
#ifndef AA_SETTINGS_H
#define AA_SETTINGS_H

#define AA_SETTING_SKIP   0u            // "Skip unread text": Off, On
#define AA_SETTING_BOX    1u            // "Text box": Black, Checker, Dense, Lines
#define AA_SETTINGS       2u

// The text box's body (platform/lp_window.c): the DS's is see-through,
// seven sixteenths of the scene added to it (sub_02016F04's blend); the
// port's is solid unless one of these patterns of the box's colour over
// the scene is chosen.
#define AA_BOX_BLACK      0u            // solid, as the port has always drawn it
#define AA_BOX_CHECKER    1u            // every other pixel, the phase flipped each row
#define AA_BOX_DENSE      2u            // three of each 2 x 2, the scene at the fourth
#define AA_BOX_LINES      3u            // every other row
#define AA_BOX_STYLES     4u

const char *AaSettings_Name(unsigned i);
// The setting's current value, and its name ("" past the list).
unsigned AaSettings_Value(unsigned i);
const char *AaSettings_ValueName(unsigned i);
// The next value (dir > 0) or the one before, round.
void AaSettings_Step(unsigned i, int dir);
// The text box's style, for the platform's draw.
unsigned AaSettings_BoxStyle(void);
// All of them as the save RAM keeps them: bit 0 the skip, bits 1-2 the
// box. A byte from before the box setting (bits 1-2 clear) reads as Black.
unsigned AaSettings_Byte(void);
void AaSettings_FromByte(unsigned b);

#endif
