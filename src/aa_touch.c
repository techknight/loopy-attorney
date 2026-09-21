// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The touch screen's state machine, as far as the interpreter deals with it:
// the busy test (sub_0203BE18) and the rules by which a request is accepted
// (sub_0203BE50). Transcribed from the switch's branch table at 0x0203BE6C
// (USA ROM) and the blocks it leads to, not from the decompiler's grouping
// of the cases, which folds several of them wrongly.
//
// What each accepted request then does (sub_0203C250) is not ported yet.

#include "aa_vm.h"

// sub_0203BE18.
int AaTouch_Busy(const AaTouch *t)
{
	return t->busy_word != 0 || t->request != 0 || t->busy_byte != 0;
}

// sub_0203BE50.
int AaTouch_Request(AaTouch *t, unsigned request, int lives)
{
	unsigned state = t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
	int ok;

	switch (request) {
	case 0x01:
		ok = t->depth == 0;
		break;
	case 0x04:
		ok = state == 1;
		break;
	case 0x05: case 0x0D:
		ok = state == 0 || state == 0x1B || state == 0x10;
		break;
	case 0x06:
		ok = state == 2;
		break;
	case 0x07:
		ok = state == 2 || state == 5 || state == 10 || state == 0x10;
		break;
	case 0x08:
		ok = state == 3;
		break;
	case 0x09: case 0x0A:
		ok = state == 2 && lives >= 1;
		break;
	case 0x0B: case 0x0C:
		ok = state == 4;
		break;
	case 0x0F: case 0x10: case 0x11:
		ok = state == 5;
		break;
	case 0x13:
		ok = state == 6;
		break;
	case 0x14:
		ok = state == 7;
		break;
	case 0x16:
		ok = state == 8;
		break;
	case 0x17:
		ok = state == 9;
		break;
	case 0x18:
		ok = state != 0x0B;
		break;
	case 0x19: case 0x1A: case 0x1B:
		ok = state >= 0x0B && state <= 0x0D;
		break;
	case 0x1C:
		ok = state == 0x0D;
		break;
	case 0x1D:
		ok = state == 2 || state == 0x0E;
		break;
	case 0x1F:
		ok = state == 0x0C;
		break;
	case 0x42:                              // stored, but reported as refused
		t->request = (uint8_t) request;
		return 0;
	case 0x00: case 0x0E: case 0x12:
		return 0;
	default:
		// 02 03 15 1E 20, 21-41 and 43-49: always. Anything above 0x49
		// is outside the table.
		ok = request <= 0x49;
		break;
	}
	if (!ok)
		return 0;
	t->request = (uint8_t) request;
	return 1;
}
