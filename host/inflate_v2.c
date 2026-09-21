// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The decoder's second inner-loop variant (src/aa_inflate.c), built under
// its own name so the harness can put it through the same tests as the
// first. platform/lp_bench.c does the same for the timing ROM.
//

#define AA_INFLATE_FN      aa_inflate_v2
#define AA_INFLATE_VARIANT 2
#include "../src/aa_inflate.c"
