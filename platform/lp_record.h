// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The court record's screen (platform/lp_record.c). AaPort_ItemArt is
// declared with the rest of the port interface in src/aa_vm.h; what is
// here is the Loopy's own half.

#ifndef __LP_RECORD_H__
#define __LP_RECORD_H__

struct AaScreen;

// Composite the loaded item's three blocks at the original's own
// positions, ridden in on `rec->x`. Between LP_FbClear() and
// LP_VideoPresent(), like any other writer.
void LP_RecordDraw(const struct AaScreen *rec);

// For a bring-up ROM's readout.
unsigned LP_RecordLoads(void);
int LP_RecordLastResult(void);
unsigned LP_RecordItem(void);

#endif
