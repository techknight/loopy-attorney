// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The decoder's other inner-loop variant (src/aa_inflate.c: variant 1, the
// one that is not the default), built under its own name so the harness can
// put it through the same tests. platform/lp_bench_alt.c does the same for
// the timing ROM.
//

#define AA_INFLATE_FN      aa_inflate_alt
#define AA_INFLATE_VARIANT 1
#include "../src/aa_inflate.c"
