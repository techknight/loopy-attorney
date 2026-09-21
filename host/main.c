// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Host harness: runs the hardware-free core (src/) natively, under the
// sanitisers, so it can be tested without a Loopy or an emulator.
//
//   aahost selftest    the core's self-checks; exit status 0 when all pass
//
// Commands are added as the core grows (frames, golden, walk).
//

#include <stdio.h>
#include <string.h>

#include "aa_screen.h"

static int failures;

#define CHECK(cond)                                                       \
	do {                                                              \
		if (!(cond)) {                                            \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__,    \
			       #cond);                                    \
			++failures;                                       \
		}                                                         \
	} while (0)

static void test_screen(void)
{
	// The view and the strip tile the screen exactly.
	CHECK(AA_VIEW_W == AA_SCREEN_W && AA_STRIP_W == AA_SCREEN_W);
	CHECK(AA_VIEW_H + AA_STRIP_H == AA_SCREEN_H);
	CHECK(AA_STRIP_Y == AA_VIEW_Y + AA_VIEW_H);

	CHECK(aa_in_view(0, 0, 256, 192));
	CHECK(!aa_in_view(0, 0, 256, 193));
	CHECK(!aa_in_view(-1, 0, 8, 8));
	CHECK(!aa_in_view(0, 0, 0, 8));
	CHECK(aa_in_strip(0, 192, 256, 32));
	CHECK(!aa_in_strip(0, 191, 8, 8));
	CHECK(!aa_in_strip(0, 192, 256, 33));
}

static int selftest(void)
{
	test_screen();
	if (failures) {
		printf("selftest: %d failure(s)\n", failures);
		return 1;
	}
	printf("selftest ok\n");
	return 0;
}

int main(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "selftest") == 0)
		return selftest();
	fprintf(stderr, "usage: aahost selftest\n");
	return 2;
}
