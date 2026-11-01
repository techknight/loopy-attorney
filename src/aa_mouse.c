// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The XN-110 mouse as keys (src/aa_mouse.h; notes\docs\mouse.md). The
// port's own: nothing here is transcribed, and nothing here decides what
// the game does -- only which of its keys a click stands for.

#include <string.h>

#include "aa_mouse.h"
#include "aa_vm.h"

// A choice moves the list one press at a time and gives the screen this
// many frames between presses to take each one (a sliding plate takes
// longer: the press is simply repeated once it lands), and gives up
// after this many frames all told.
#define GO_GAP    4u
#define GO_LIMIT  600u

void AaMouse_Init(AaMouse *m)
{
	memset(m, 0, sizeof *m);
	m->x = AA_MOUSE_W / 2;
	m->y = AA_MOUSE_H / 2;
}

void AaMouse_Move(AaMouse *m, int dx, int dy)
{
	m->x += dx;
	m->y += dy;
	if (m->x < 0)
		m->x = 0;
	if (m->x > AA_MOUSE_W - 1)
		m->x = AA_MOUSE_W - 1;
	if (m->y < 0)
		m->y = 0;
	if (m->y > AA_MOUSE_H - 1)
		m->y = AA_MOUSE_H - 1;
}

void AaMouse_Begin(AaMouse *m)
{
	m->targets = 0;
	m->lists = 0;
}

unsigned AaMouse_List(AaMouse *m, AaMouseCurrent current, const void *arg,
                      unsigned prev_key, unsigned next_key, int wraps)
{
	AaMouseList *l;

	if (m->lists >= AA_MOUSE_LISTS || !current)
		return AA_MOUSE_NO_LIST;
	l = &m->list[m->lists];
	l->current = current;
	l->arg = arg;
	l->prev_key = (uint16_t) prev_key;
	l->next_key = (uint16_t) next_key;
	l->wraps = (uint8_t) (wraps != 0);
	l->cols = 0;
	l->vert_key = 0;
	return m->lists++;
}

unsigned AaMouse_Grid(AaMouse *m, AaMouseCurrent current, const void *arg,
                      unsigned cols, unsigned horiz_key, unsigned vert_key)
{
	unsigned n = AaMouse_List(m, current, arg, horiz_key, horiz_key, 1);

	if (n != AA_MOUSE_NO_LIST && cols > 1u) {
		m->list[n].cols = (uint8_t) cols;
		m->list[n].vert_key = (uint16_t) vert_key;
	}
	return n;
}

void AaMouse_Target(AaMouse *m, int x, int y, int w, int h, unsigned kind,
                    unsigned list, unsigned index, unsigned key)
{
	AaMouseTarget *t;

	if (m->targets >= AA_MOUSE_TARGETS || w <= 0 || h <= 0)
		return;
	if (kind != AA_MT_KEY && list >= m->lists)
		return;
	t = &m->target[m->targets++];
	t->x = (int16_t) x;
	t->y = (int16_t) y;
	t->w = (int16_t) w;
	t->h = (int16_t) h;
	t->kind = (uint8_t) kind;
	t->list = (uint8_t) list;
	t->index = (uint8_t) index;
	t->key = (uint16_t) key;
}

// The last registered wins: what is drawn later lies on top.
int AaMouse_Hit(const AaMouse *m)
{
	int i;

	for (i = (int) m->targets - 1; i >= 0; --i) {
		const AaMouseTarget *t = &m->target[i];

		if (m->x >= t->x && m->x < t->x + t->w && m->y >= t->y && m->y < t->y + t->h)
			return i;
	}
	return -1;
}

static void Go(AaMouse *m, const AaMouseTarget *t, unsigned key)
{
	m->go.active = 1;
	m->go.index = t->index;
	m->go.key = (uint16_t) key;
	m->go.list = m->list[t->list];
	m->go.wait = 0;
	m->go.age = 0;
}

// A click, -> the key it presses now (a choice may press its keys over
// the frames that follow).
static unsigned Click(AaMouse *m)
{
	int hit = AaMouse_Hit(m);
	const AaMouseTarget *t;

	m->go.active = 0;
	if (hit < 0)
		return AA_KEY_A;
	t = &m->target[hit];
	switch (t->kind) {
	case AA_MT_KEY:
		return t->key;
	case AA_MT_CHOOSE:
		Go(m, t, t->key);
		return 0;
	case AA_MT_CHOOSE_OR:
		if (m->list[t->list].current(m->list[t->list].arg) == t->index)
			return t->key;
		Go(m, t, 0);
		return 0;
	case AA_MT_TAP_OR:
		// Straight to the item, as the DS's pen goes, where walking
		// there by keys would take another path: the court record's
		// Right off a page's top row turns the page (the user, perf44).
		if (m->list[t->list].current(m->list[t->list].arg) == t->index)
			return t->key;
		m->tapped = (uint8_t) (t->index + 1u);
		return 0;
	default:
		return 0;
	}
}

// A choice in progress, one frame of it.
static unsigned Step(AaMouse *m)
{
	unsigned cur;

	if (!m->go.active)
		return 0;
	if (++m->go.age > GO_LIMIT) {
		m->go.active = 0;
		return 0;
	}
	cur = m->go.list.current(m->go.list.arg);
	if (cur == m->go.index) {
		m->go.active = 0;
		return m->go.key;
	}
	if (m->go.wait) {
		m->go.wait--;
		return 0;
	}
	m->go.wait = GO_GAP;
	if (m->go.list.cols > 1u)
		return (cur % m->go.list.cols != m->go.index % m->go.list.cols)
		       ? m->go.list.next_key : m->go.list.vert_key;
	return (m->go.list.wraps || m->go.index > cur) ? m->go.list.next_key
	                                                : m->go.list.prev_key;
}

unsigned AaMouse_Tap(AaMouse *m)
{
	unsigned n = m->tapped;

	m->tapped = 0;
	return n;
}

unsigned AaMouse_Keys(AaMouse *m, unsigned buttons, unsigned *held)
{
	unsigned edges = buttons & ~(unsigned) m->held;
	unsigned pressed = 0;

	m->held = (uint8_t) buttons;
	*held = (buttons & AA_MOUSE_RIGHT) ? AA_KEY_B : 0;
	// Both buttons held are B and R held: the pad's chord for the erase
	// prompt at power-on (game state 0's sub-state 3), which a mouse
	// player has no other way to make.
	if ((buttons & (AA_MOUSE_LEFT | AA_MOUSE_RIGHT)) == (AA_MOUSE_LEFT | AA_MOUSE_RIGHT))
		*held |= AA_KEY_B | AA_KEY_R;
	if (edges & AA_MOUSE_RIGHT) {
		m->go.active = 0;
		pressed |= AA_KEY_B;
	}
	if (edges & AA_MOUSE_LEFT)
		pressed |= Click(m);
	else
		pressed |= Step(m);
	return pressed;
}
