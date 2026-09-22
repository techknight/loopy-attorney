// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The court record's two lists: evidence and profiles. Transcribed from
// sub_02030730, sub_020306F4 and sub_0203060C (USA ROM).

#include "aa_vm.h"
#include "aa_gen/aa_record_gen.h"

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

// sub_02031AE8(globals, the record), which state3_sub0 calls at a scene's
// start. It does not only clear: it **seeds** the record from a list of
// the part's own, reached through the per-part pointer table
// (tools/aa_record_gen.py, which has the reading). Profiles first,
// terminated by 0xFE; then evidence, terminated by 0xFF.
//
// It is what makes the court record right the moment a scene opens, and
// it is also the answer to what the second of the three per-section data
// pointers is for.
int AaRecord_Start(AaRecord *r, unsigned part)
{
	const AaRecordStart *s;
	unsigned i;

	AaRecord_Clear(r);
	if (part >= AA_RECORD_PARTS)
		return 0;               // past cases 1-4: an empty record
	s = &aa_record_start[part];
	for (i = 0; i < s->profiles && i < AA_RECORD_SLOTS; ++i)
		r->profile[i] = s->profile[i];
	r->profile_count = (uint8_t) i;
	for (i = 0; i < s->evidence && i < AA_RECORD_SLOTS; ++i)
		r->evidence[i] = s->item[i];
	r->evidence_count = (uint8_t) i;
	return 1;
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
