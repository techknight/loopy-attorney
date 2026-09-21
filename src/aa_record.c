// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The court record's two lists: evidence and profiles. Transcribed from
// sub_02030730, sub_020306F4 and sub_0203060C (USA ROM).

#include "aa_vm.h"

void AaRecord_Clear(AaRecord *r)
{
	unsigned i;

	r->evidence_count = 0;
	r->profile_count = 0;
	for (i = 0; i < AA_RECORD_SLOTS; ++i) {
		r->evidence[i] = AA_RECORD_EMPTY;
		r->profile[i] = AA_RECORD_EMPTY;
	}
}

// sub_02030730: only the counted entries are looked at.
int AaRecord_Find(const AaRecord *r, int profiles, unsigned item)
{
	const uint8_t *list = profiles ? r->profile : r->evidence;
	unsigned count = profiles ? r->profile_count : r->evidence_count;
	unsigned i;

	for (i = 0; i < count; ++i)
		if (list[i] == item)
			return (int) i;
	return -1;
}

// sub_020306F4.
int AaRecord_FreeSlot(const AaRecord *r, int profiles)
{
	const uint8_t *list = profiles ? r->profile : r->evidence;
	unsigned i;

	for (i = 0; i < AA_RECORD_SLOTS; ++i)
		if (list[i] == AA_RECORD_EMPTY)
			return (int) i;
	return -1;
}

static uint8_t CompactList(uint8_t *list)
{
	uint8_t old[AA_RECORD_SLOTS];
	uint8_t count = 0;
	unsigned i;

	for (i = 0; i < AA_RECORD_SLOTS; ++i) {
		old[i] = list[i];
		list[i] = AA_RECORD_EMPTY;
	}
	for (i = 0; i < AA_RECORD_SLOTS; ++i)
		if (old[i] != AA_RECORD_EMPTY)
			list[count++] = old[i];
	return count;
}

// sub_0203060C: profiles first, then evidence, as the original.
void AaRecord_Compact(AaRecord *r)
{
	r->profile_count = CompactList(r->profile);
	r->evidence_count = CompactList(r->evidence);
}
