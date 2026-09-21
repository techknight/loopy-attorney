// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// BENCH=inflate: the decoder's second inner-loop variant (src/aa_inflate.c)
// under its own name, so the timing ROM can run it beside the first on the
// console. host/inflate_v2.c does the same for the tests.
//

#ifdef LP_BENCH_INFLATE

#define AA_INFLATE_FN      aa_inflate_v2
#define AA_INFLATE_VARIANT 2
#include "../src/aa_inflate.c"

#endif
