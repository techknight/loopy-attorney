// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The selftests' one assertion, shared by the harness's test files.

#ifndef __HOST_CHECK_H__
#define __HOST_CHECK_H__

#include <stdio.h>

extern int failures;

#define CHECK(cond)                                                       \
	do {                                                              \
		if (!(cond)) {                                            \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__,    \
			       #cond);                                    \
			++failures;                                       \
		}                                                         \
	} while (0)

// host/text_test.c
void test_text(void);
// host/vm_test.c
void test_vm(void);
// host/sound_test.c
void test_sound(void);
// host/frame_test.c
void test_frame(void);
// host/anim_test.c
void test_anim(void);
// host/pointer_test.c
void test_pointer(void);
// host/mouse_test.c
void test_mouse(void);
// host/slots_test.c
void test_slots(void);
// host/spot_test.c
void test_spot(void);

#endif
