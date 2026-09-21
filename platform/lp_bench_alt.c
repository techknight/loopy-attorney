// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// BENCH=inflate: the decoder's other inner-loop variant (src/aa_inflate.c:
// variant 1, the one that is not the default) under its own name, so the
// timing ROM can run it beside the default on the console.
// host/inflate_alt.c does the same for the tests.
//

#ifdef LP_BENCH_INFLATE

#define AA_INFLATE_FN      aa_inflate_alt
#define AA_INFLATE_VARIANT 1
#include "../src/aa_inflate.c"

#endif
