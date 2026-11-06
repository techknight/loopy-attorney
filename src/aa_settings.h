// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The port's settings (the title's Settings screen, src/aa_title.c): a short
// list, each setting a name, a few named values and a line of help, kept in
// one byte of the save RAM (AaPort_SettingsSave). The DS has none;
// DIFFERENCES.md, "Settings on the title".
#ifndef AA_SETTINGS_H
#define AA_SETTINGS_H

#define AA_SETTING_FF     0u            // "Fast Forward Text": AA_FF_* (src/aa_vm.h)
#define AA_SETTINGS       1u

const char *AaSettings_Name(unsigned i);
// The setting's current value, and its name ("" past the list).
unsigned AaSettings_Value(unsigned i);
const char *AaSettings_ValueName(unsigned i);
// How many values it has, and the name of each ("" past them): for a
// layout that holds still as the value changes.
unsigned AaSettings_Count(unsigned i);
const char *AaSettings_ValueNameOf(unsigned i, unsigned v);
// A line of help under the setting, or "".
const char *AaSettings_Help(unsigned i);
// The next value (dir > 0) or the one before, round.
void AaSettings_Step(unsigned i, int dir);
// All of them as the save RAM keeps them: bit 0 fast-forwarding every
// message and bit 3 none (bit 0 alone was perf56's and 57's "Skip unread
// text"). Bits 1-2 and 4-5 were perf58's and later test builds' text box
// and are passed over.
unsigned AaSettings_Byte(void);
void AaSettings_FromByte(unsigned b);

#endif
