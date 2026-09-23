// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The parts and their endings**: game state 3's sub-state 2, which
// ends a section, and game state 10's way from it to the next part.
// Split from src/aa_state.c (which the tree guard caps at 64 KB) on
// 2026-09-23; the readings are in notes\docs\frame.md.

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_state.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_sound.h"
#include "aa_section.h"
#include "aa_touch.h"

// state3_sub2 (0x0202F128): **the section's ending.** On its first
// frame the flag group 2 and the read marks are cleared (sub_020236F4),
// the places seen are shifted up into the last part's half of the list
// (sub_02007580, 0x1E bytes), the save prompt's byte is zeroed and the
// 0x2CC globals are put by at 0x02273600. Then by b2:
//
//   0  for the part after a case's last (1, 5, 0xB, 0x11) with the
//      progress nibble at that case, the progress byte goes up a case
//      (0x20, 0x30, 0x40, 0x50), the backup is written and b3 says which
//      case; part 0x11 fades the music first (0xFA frames; or 0x14 and
//      the write when the nibble already says 4). Any other part: the
//      part table (sub_02028098) says whether a case owns it; if not the
//      word 0x0101000A (game state 10) with track 0x10, else the backup
//      and b3 0xFF;
//   1  the save prompt (sub_02028634) until it answers; then request
//      0x31 and game state 11 with the case in b3 (b3 4: sub-state 2
//      straight away), or 0x0101000A and track 0x10 for b3 0xFF;
//   2  0x96 frames, then 0x96 more for step 3;
//   3  both screens fade out over period 4, two black palettes go to
//      slots 0x1A and 0x11, and 0x1E frames;
//   4  the fade done and the frames counted: 0x0101000A, track 0x10.
//
// The port has no backup yet (M9): AaPort_SaveProgress counts the write
// and AaPort_SavePrompt answers at once, which is the prompt declined.
static const uint8_t end_last_part[4] = { 1, 5, 0x0B, 0x11 };
#define END_STATE_MENU   0x0101000Au    /* game state 10, b2 1, b3 1 */
#define END_STATE_CARD   0x0000020Bu    /* game state 11 at sub-state 2 */
#define END_STATE_CLOSE  0x0Bu          /* game state 11, the case in b3 */
#define END_TRACK        0x10u
#define END_REQUEST      0x31u
#define END_COUNT        0x96
#define END_HOLD         0x1E
#define END_FADE_PERIOD  4
#define END_MUSIC_LONG   0xFAu
#define END_MUSIC_SHORT  0x14u
#define END_PLACE_HALF   0x1E
#define END_PAL_SLOT_A   0x1A
#define END_PAL_SLOT_B   0x11

static void EndWord(AaGlobals *g, uint32_t word)
{
	g->state = (uint8_t) word;
	g->sub_state = (uint8_t) (word >> 8);
	g->state_b2 = (uint8_t) (word >> 16);
	g->state_b3 = (uint8_t) (word >> 24);
}

// sub_02028098: the case a part belongs to -- 1 for part 0, 2 for 1-4,
// 3 for 5-10, 4 for 0xB-0x10, 5 for 0x11-0x22 -- and 0 past the table.
static unsigned PartCase(unsigned part)
{
	if (part == 0)
		return 1;
	if (part <= 4u)
		return 2;
	if (part <= 10u)
		return 3;
	if (part <= 0x10u)
		return 4;
	if (part <= 0x22u)
		return 5;
	return 0;
}

void AaState_SceneEnd(AaCtx *ctx, AaGlobals *g)
{
	static const uint8_t black[0x200];
	unsigned i;

	(void) ctx;
	if (g->state_b2 == 0) {
		for (i = 0; i < 12u; ++i) {
			g->flags2[i] = 0;
			g->read_msgs[i] = 0;
		}
		memmove(&g->place[END_PLACE_HALF], &g->place[0], END_PLACE_HALF);
		g->byte241 = 0;
		AaPort_SaveGlobals();
	}
	switch (g->state_b2) {
	case 0:
		break;
	case 1: {
		int r = AaPort_SavePrompt();

		if (r == 0)
			return;
		AaPort_SaveDone();
		switch (g->state_b3) {
		case 0:
			return;
		case 1: case 2: case 3:
			AaTouch_Request(g->touch, END_REQUEST, g->lives);
			EndWord(g, (uint32_t) g->state_b3 << 24 | END_STATE_CLOSE);
			AaSound_MusicStart(g->sound, END_TRACK);
			return;
		case 4:
			AaTouch_Request(g->touch, END_REQUEST, g->lives);
			EndWord(g, END_STATE_CARD);
			return;
		default:                /* 0xFF: no case ended */
			EndWord(g, END_STATE_MENU);
			AaSound_MusicStart(g->sound, END_TRACK);
			return;
		}
	}
	case 2:
		if (g->state_b3 == 0) {
			g->state_b3 = END_COUNT;
			g->state_b2++;
		} else {
			g->state_b3--;
		}
		return;
	case 3:
		if (g->state_b3 != 0) {
			g->state_b3--;
			return;
		}
		g->fade_kind = 2;
		g->fade_period = END_FADE_PERIOD;
		g->fade_step = 1;
		g->fade_counter = 0;
		g->fade_layers = 0x1F;
		AaPort_Fade(2, 0x1F);
		/* sub_02017AA8(2, 4, 1, 0x1F): the second screen's */
		AaPort_TransferRam(black, 0x6400, 0x200, END_PAL_SLOT_A);
		AaPort_TransferRam(black, 0x40, 0x20, END_PAL_SLOT_B);
		g->state_b3 = END_HOLD;
		g->state_b2++;
		return;
	case 4:
		if (g->fade_kind != 0)
			return;
		if (g->state_b3 != 0) {
			g->state_b3--;
			return;
		}
		EndWord(g, END_STATE_MENU);
		AaSound_MusicStart(g->sound, END_TRACK);
		return;
	default:
		return;
	}
	// Step 0. The part is the one after the section that ended
	// (opcode 16 counts it up first), so 1 is case 1 just done.
	for (i = 0; i < 4u; ++i)
		if (g->section == end_last_part[i])
			break;
	if (i == 3u) {
		if ((g->progress >> 4) != 4u) {
			AaSound_MusicFadeOut(g->sound, END_MUSIC_LONG);
			g->state_b2 += 2;
			g->state_b3 = END_COUNT;
			return;
		}
		AaSound_MusicFadeOut(g->sound, END_MUSIC_SHORT);
	}
	if (i < 4u && (g->progress >> 4) == i + 1u) {
		g->progress = (uint8_t) ((i + 2u) << 4);  /* [0x022735C0 + 0x34], and back */
		AaPort_SaveProgress();
		g->state_b2++;
		g->state_b3 = (uint8_t) (i + 1u);
		return;
	}
	if (PartCase(g->section) == 0) {
		EndWord(g, END_STATE_MENU);
		AaSound_MusicStart(g->sound, END_TRACK);
		return;
	}
	AaPort_SaveProgress();
	g->state_b2++;
	g->state_b3 = 0xFF;
}

// state_10 (0x02027C58): the menu, through the nine-entry table at
// 0x020B41FC. Two things enter it: the Start button (AaState_Suspend,
// the pause menu with save and options: M9) and a section's ending,
// with the word 0x0101000A. **Only the second is here.** On the DS that
// path runs the menu's own sub-states 0-3 (the set-up without the
// fade, request 0x22, the prompt's second half) and 7 (0x3C frames),
// then 5 (0x02027198): after the fade, for the part after a case's last
// the word `case << 24 | 0x0C` (game state 12) with the script off; for
// any other, the script's context reset (sub_020250F0(0): the second
// context cleared and the 0x18 objects' sprites hidden), the message
// set to 0x80, **the game state the part table gives** (3 or 4, at
// sub-state 0: the next section's own entry) and request 0x24. The
// port holds the 0x3C frames and does 5. Anything else traps until M9.
#define MENU_HOLD_FRAMES 0x3C
#define MENU_NEXT_MESSAGE 0x80u
#define MENU_REQUEST_NEXT 0x24u
#define MENU_STATE_CASE_END 0x0Cu

void AaState_Menu(AaCtx *ctx, AaGlobals *g)
{
	unsigned i, next;

	switch (g->sub_state) {
	case 0:
		if (g->state_b2 != 1 || g->state_b3 != 1) {
			g->state_trap = 1;      // the Start menu: M9
			return;
		}
		g->sub_state = 7;
		g->state_b2 = 0;
		return;
	case 7:                         /* 0x02027020 */
		if (++g->state_b2 > MENU_HOLD_FRAMES - 1u) {
			g->sub_state = (uint8_t) (g->state_b3 == 0 ? 4 : 5);
			g->state_b2 = 0;
		}
		return;
	case 5:                         /* 0x02027198 */
		if (g->fade_kind != 0)
			return;
		for (i = 0; i < 4u; ++i)
			if (g->section == end_last_part[i])
				break;
		g->second_ctx = 0;              /* sub_020250F0(0): [ctx + 0x25] */
		AaAnim_HideSprites(g);
		if (i < 4u) {
			g->script_on = 0;
			/* [ctx + 0x2D] = 0: the second context's; the port has none */
			EndWord(g, (uint32_t) (i + 1u) << 24 | MENU_STATE_CASE_END);
			return;
		}
		ctx->message = MENU_NEXT_MESSAGE;
		next = AaSection_PartState(g->section);
		if (next == 0) {
			g->state_trap = 1;      // past the table: not a part
			return;
		}
		EndWord(g, next);
		AaTouch_Request(g->touch, MENU_REQUEST_NEXT, g->lives);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}
