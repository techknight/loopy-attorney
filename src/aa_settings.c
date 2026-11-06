// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The port's settings (src/aa_settings.h). Fast-forwarding is the
// script's (AaVm_SetFastForward).
#include "aa_settings.h"
#include "aa_vm.h"

static const char *const names[AA_SETTINGS] = {
	"Fast Forward Text",            // what B fast-forwards
};
static const char *const helps[AA_SETTINGS] = {
	"If enabled, use B to quickly skip through text sequences",
};
// In AA_FF_* order (src/aa_vm.h).
static const char *const ff_values[AA_FF_MODES] = { "Previously Read Only", "All Text", "Off" };

#define BYTE_FF_ALL   0x01u
#define BYTE_FF_OFF   0x08u

unsigned AaSettings_Count(unsigned i)
{
	return i == AA_SETTING_FF ? AA_FF_MODES : 0u;
}

const char *AaSettings_ValueNameOf(unsigned i, unsigned v)
{
	if (v >= AaSettings_Count(i))
		return "";
	return ff_values[v];
}

const char *AaSettings_Name(unsigned i)
{
	return i < AA_SETTINGS ? names[i] : "";
}

const char *AaSettings_Help(unsigned i)
{
	return i < AA_SETTINGS ? helps[i] : "";
}

unsigned AaSettings_Value(unsigned i)
{
	return i == AA_SETTING_FF ? AaVm_FastForward() : 0u;
}

const char *AaSettings_ValueName(unsigned i)
{
	return AaSettings_ValueNameOf(i, AaSettings_Value(i));
}

void AaSettings_Step(unsigned i, int dir)
{
	unsigned n = AaSettings_Count(i), v;

	if (!n)
		return;
	v = AaSettings_Value(i);
	v = dir > 0 ? (v + 1u) % n : (v + n - 1u) % n;
	if (i == AA_SETTING_FF)
		AaVm_SetFastForward(v);
}

unsigned AaSettings_Byte(void)
{
	unsigned ff = AaVm_FastForward();

	return ff == AA_FF_ALL ? BYTE_FF_ALL : ff == AA_FF_OFF ? BYTE_FF_OFF : 0u;
}

void AaSettings_FromByte(unsigned b)
{
	AaVm_SetFastForward((b & BYTE_FF_OFF) ? AA_FF_OFF : (b & BYTE_FF_ALL) ? AA_FF_ALL : AA_FF_READ);
}
