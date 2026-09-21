// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// aahost walk: see walk.c.

#ifndef __HOST_WALK_H__
#define __HOST_WALK_H__

// Run `section_path` (with `resident_path` as section 0) from message
// `first_message`; both are dumps written by tools/aa_mes.py --dump.
// Returns 0 when the walk ran, whatever it found.
int Walk(const char *resident_path, const char *section_path, unsigned first_message);

#endif
