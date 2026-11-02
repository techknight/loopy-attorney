// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The port's settings (src/aa_settings.h). Skipping is the script's
// (AaVm_SetSkipAll); the box's style is read by the platform's draw.
#include "aa_settings.h"
#include "aa_vm.h"

// AA_BOX_STYLE_DEFAULT: the style a fresh cartridge starts in, for a
// capture or timing build; 0, Solid, otherwise.
#ifndef AA_BOX_STYLE_DEFAULT
#define AA_BOX_STYLE_DEFAULT 0
#endif

static unsigned box_style = AA_BOX_STYLE_DEFAULT % AA_BOX_STYLES;

static const char *const names[AA_SETTINGS] = {
	"Skip unread text",             // B fast-forwards every line, not only those read
	"Text box",                     // the box's body solid or see-through
};
static const char *const skip_values[2] = { "Off", "On" };
static const char *const box_values[AA_BOX_STYLES] = { "Solid", "Checker", "Dense", "Lines" };

static unsigned Count(unsigned i)
{
	return i == AA_SETTING_SKIP ? 2u : i == AA_SETTING_BOX ? AA_BOX_STYLES : 0u;
}

const char *AaSettings_Name(unsigned i)
{
	return i < AA_SETTINGS ? names[i] : "";
}

unsigned AaSettings_Value(unsigned i)
{
	switch (i) {
	case AA_SETTING_SKIP: return AaVm_SkipAll() ? 1u : 0u;
	case AA_SETTING_BOX: return box_style;
	default: return 0;
	}
}

const char *AaSettings_ValueName(unsigned i)
{
	switch (i) {
	case AA_SETTING_SKIP: return skip_values[AaSettings_Value(i)];
	case AA_SETTING_BOX: return box_values[box_style];
	default: return "";
	}
}

void AaSettings_Step(unsigned i, int dir)
{
	unsigned n = Count(i), v;

	if (!n)
		return;
	v = AaSettings_Value(i);
	v = dir > 0 ? (v + 1u) % n : (v + n - 1u) % n;
	switch (i) {
	case AA_SETTING_SKIP: AaVm_SetSkipAll((int) v); break;
	case AA_SETTING_BOX: box_style = v; break;
	default: break;
	}
}

unsigned AaSettings_BoxStyle(void)
{
	return box_style;
}

unsigned AaSettings_Byte(void)
{
	return (AaVm_SkipAll() ? 1u : 0u) | box_style << 1;
}

void AaSettings_FromByte(unsigned b)
{
	AaVm_SetSkipAll((b & 1u) != 0);
	box_style = (b >> 1) & 3u;
}
