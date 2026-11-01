// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mouse as keys (decision D1, src/aa_mouse.c). What is worth
// falsifying: that a click lands on what is drawn on top; that a click on
// nothing is A and the right button B (held as held); that a choice
// presses the list's own keys one at a time, **waits for the screen**
// (a press it ignores is repeated, not counted), stops on the item and
// only then presses its key; that "choose or" opens an item already
// chosen and only moves to another; and that a stuck choice gives up.

#include <string.h>

#include "aa_mouse.h"
#include "aa_vm.h"

#include "check.h"

// A pretend screen's list: the cursor, and whether it takes presses.
static struct {
	unsigned cursor, count, deaf;
} fake;

static unsigned FakeCurrent(const void *arg)
{
	(void) arg;
	return fake.cursor;
}

// What the screen does with this frame's keys.
static void FakeScreen(unsigned pressed)
{
	if (fake.deaf && (pressed & (AA_KEY_UP | AA_KEY_DOWN))) {
		fake.deaf--;
		return;
	}
	if ((pressed & AA_KEY_DOWN) && fake.cursor + 1u < fake.count)
		fake.cursor++;
	if ((pressed & AA_KEY_UP) && fake.cursor > 0)
		fake.cursor--;
}

static unsigned Frame(AaMouse *m, unsigned buttons, unsigned *held)
{
	unsigned list, i, pressed;

	AaMouse_Begin(m);
	list = AaMouse_List(m, FakeCurrent, 0, AA_KEY_UP, AA_KEY_DOWN, 0);
	for (i = 0; i < fake.count; ++i)
		AaMouse_Target(m, 0, 40 * (int) i, 100, 30, AA_MT_CHOOSE, list, i, AA_KEY_A);
	AaMouse_Target(m, 200, 200, 40, 16, AA_MT_KEY, 0, 0, AA_KEY_R);
	pressed = AaMouse_Keys(m, buttons, held);
	FakeScreen(pressed);
	return pressed;
}

void test_mouse(void)
{
	AaMouse m;
	unsigned held, pressed, a_at = 0, frames, presses;

	AaMouse_Init(&m);
	memset(&fake, 0, sizeof fake);
	fake.count = 3;

	// The pointer stays on the screen.
	AaMouse_Move(&m, -999, 999);
	CHECK(m.x == 0 && m.y == AA_MOUSE_H - 1);

	// A click on nothing is A; the right button is B, pressed once and
	// then held.
	AaMouse_Move(&m, 150, -100);
	CHECK(Frame(&m, AA_MOUSE_LEFT, &held) == AA_KEY_A);
	CHECK(Frame(&m, AA_MOUSE_LEFT, &held) == 0);        /* held: no new edge */
	CHECK(Frame(&m, 0, &held) == 0);
	pressed = Frame(&m, AA_MOUSE_RIGHT, &held);
	CHECK(pressed == AA_KEY_B && held == AA_KEY_B);
	pressed = Frame(&m, AA_MOUSE_RIGHT, &held);
	CHECK(pressed == 0 && held == AA_KEY_B);
	Frame(&m, 0, &held);
	CHECK(held == 0);

	// Both buttons: B and R held (the erase's chord at power-on).
	Frame(&m, AA_MOUSE_LEFT | AA_MOUSE_RIGHT, &held);
	CHECK(held == (AA_KEY_B | AA_KEY_R));
	Frame(&m, 0, &held);
	CHECK(held == 0);

	// A key target.
	m.x = 210;
	m.y = 205;
	CHECK(Frame(&m, AA_MOUSE_LEFT, &held) == AA_KEY_R);
	Frame(&m, 0, &held);

	// A choice: item 2 from 0, with the screen deaf to the first press.
	m.x = 10;
	m.y = 85;
	fake.cursor = 0;
	fake.deaf = 1;
	presses = 0;
	pressed = Frame(&m, AA_MOUSE_LEFT, &held);
	CHECK(pressed == 0);                /* the click only starts it */
	for (frames = 0; frames < 60 && !a_at; ++frames) {
		pressed = Frame(&m, 0, &held);
		CHECK(!(pressed & AA_KEY_UP));
		if (pressed & AA_KEY_DOWN)
			presses++;
		if (pressed & AA_KEY_A) {
			a_at = frames + 1u;
			CHECK(fake.cursor == 2);    /* A only once it is there */
		}
	}
	CHECK(a_at != 0 && presses == 3);   /* one swallowed, two taken */
	CHECK(!m.go.active);

	// Back up the list: Up, not Down.
	m.y = 5;
	Frame(&m, AA_MOUSE_LEFT, &held);
	for (frames = 0, a_at = 0; frames < 60 && !a_at; ++frames) {
		pressed = Frame(&m, 0, &held);
		CHECK(!(pressed & AA_KEY_DOWN));
		if (pressed & AA_KEY_A)
			a_at = 1;
	}
	CHECK(a_at && fake.cursor == 0);

	// "Choose or": the item already chosen opens; another only moves.
	{
		unsigned list;

		fake.cursor = 1;
		m.y = 45;
		AaMouse_Begin(&m);
		list = AaMouse_List(&m, FakeCurrent, 0, AA_KEY_UP, AA_KEY_DOWN, 0);
		AaMouse_Target(&m, 0, 40, 100, 30, AA_MT_CHOOSE_OR, list, 1, AA_KEY_A);
		AaMouse_Target(&m, 0, 80, 100, 30, AA_MT_CHOOSE_OR, list, 2, AA_KEY_A);
		CHECK(AaMouse_Keys(&m, AA_MOUSE_LEFT, &held) == AA_KEY_A);
		AaMouse_Keys(&m, 0, &held);
		m.y = 85;
		CHECK(AaMouse_Keys(&m, AA_MOUSE_LEFT, &held) == 0);
		pressed = AaMouse_Keys(&m, 0, &held);
		CHECK(pressed == AA_KEY_DOWN);
		fake.cursor = 2;
		pressed = AaMouse_Keys(&m, 0, &held);
		CHECK(pressed == 0 && !m.go.active);     /* there, and no A */
	}

	// A tap: on the item already chosen it is the key; elsewhere no key
	// at all, no walk, and the item's index for the screen, read once.
	{
		unsigned list;

		fake.cursor = 1;
		m.y = 45;
		AaMouse_Begin(&m);
		list = AaMouse_List(&m, FakeCurrent, 0, AA_KEY_LEFT, AA_KEY_RIGHT, 0);
		AaMouse_Target(&m, 0, 40, 100, 30, AA_MT_TAP_OR, list, 1, AA_KEY_A);
		AaMouse_Target(&m, 0, 80, 100, 30, AA_MT_TAP_OR, list, 5, AA_KEY_A);
		CHECK(AaMouse_Keys(&m, AA_MOUSE_LEFT, &held) == AA_KEY_A);
		CHECK(AaMouse_Tap(&m) == 0);
		AaMouse_Keys(&m, 0, &held);
		m.y = 85;
		CHECK(AaMouse_Keys(&m, AA_MOUSE_LEFT, &held) == 0);
		CHECK(!m.go.active);
		CHECK(AaMouse_Tap(&m) == 6);
		CHECK(AaMouse_Tap(&m) == 0);
		CHECK(AaMouse_Keys(&m, 0, &held) == 0);
	}

	// A screen that never moves: the choice gives up.
	fake.cursor = 0;
	fake.deaf = 100000;
	m.y = 85;
	Frame(&m, AA_MOUSE_LEFT, &held);
	for (frames = 0; frames < 1000 && m.go.active; ++frames)
		Frame(&m, 0, &held);
	CHECK(!m.go.active && frames > 500);
	fake.deaf = 0;

	// A grid of toggles, two by two: from 0 to 3 is one column key and
	// one row key, in either order, and nothing else.
	{
		unsigned list, k, cols = 0, rows = 0;

		fake.cursor = 0;
		AaMouse_Begin(&m);
		list = AaMouse_Grid(&m, FakeCurrent, 0, 2, AA_KEY_RIGHT, AA_KEY_DOWN);
		AaMouse_Target(&m, 100, 100, 20, 20, AA_MT_CHOOSE, list, 3, AA_KEY_A);
		m.x = 105;
		m.y = 105;
		AaMouse_Keys(&m, AA_MOUSE_LEFT, &held);
		for (k = 0; k < 40 && m.go.active; ++k) {
			pressed = AaMouse_Keys(&m, 0, &held);
			if (pressed & AA_KEY_RIGHT) {
				cols++;
				fake.cursor ^= 1u;
			}
			if (pressed & AA_KEY_DOWN) {
				rows++;
				fake.cursor = (fake.cursor + 2u) & 3u;
			}
		}
		CHECK(fake.cursor == 3 && cols == 1 && rows == 1 && !m.go.active);
	}

	// What is drawn later is on top.
	AaMouse_Begin(&m);
	AaMouse_Target(&m, 0, 0, 50, 50, AA_MT_KEY, 0, 0, AA_KEY_R);
	AaMouse_Target(&m, 10, 10, 10, 10, AA_MT_KEY, 0, 0, AA_KEY_L);
	m.x = 15;
	m.y = 15;
	CHECK(AaMouse_Hit(&m) == 1);
	m.x = 30;
	CHECK(AaMouse_Hit(&m) == 0);
	m.x = 60;
	CHECK(AaMouse_Hit(&m) == -1);
}
