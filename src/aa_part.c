// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The parts and their endings**: game state 3's sub-state 2, which
// ends a section (game state 10, the save question that follows it, is
// src/aa_save.c), the part's start card and a case's closing card.
// Split from src/aa_state.c (which the tree guard caps at 64 KB) on
// 2026-09-23; the readings are in notes\docs\frame.md.

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_state.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_save.h"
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
// The backup: AaPort_SaveLock takes its lock, AaPort_SaveWriteHeader
// writes the header (and the port's record with it), AaPort_SaveUnlock
// releases (src/aa_state.h).
const uint8_t aa_part_last[4] = { 1, 5, 0x0B, 0x11 };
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

static uint8_t card_panel;              // the card's panel slide has been started (below)

static void EndWord(AaGlobals *g, uint32_t word)
{
	card_panel = 0;
	g->state = (uint8_t) word;
	g->sub_state = (uint8_t) (word >> 8);
	g->state_b2 = (uint8_t) (word >> 16);
	g->state_b3 = (uint8_t) (word >> 24);
}

// sub_02028098: the progress a part reaches, (case << 4) | index -- part
// 0 is (1, 1), 1-4 (2, part), 5-10 (3, part - 4), 0xB-0x10 (4, part -
// 0xA), and the fifth case's by its own list -- and **whether it is new**:
// 0 when the progress byte is already past it, its case nibble above
// the case or its index nibble above the index (0x020281F4-0x02028218,
// the two tested apart, as there), or the part is past the table; else
// the byte is set to it (0x0202821C, the header's +0x34 and +0x6A
// together) and 1. The port had only the case, and wrote nothing: the
// index never moved within a case, so the parts beaten were not marked
// read on a replay (src/aa_state.c), the interludes' tests on bits 1-3
// (src/aa_invest.c) saw none, and a part replayed saved over the
// progress (the routine review, 2026-10-26).
static int PartProgress(AaGlobals *g)
{
	static const uint8_t case5[0x12] = {
		0, 0, 2, 2, 2, 3, 3, 3, 4, 5, 5, 6, 6, 6, 7, 8, 9, 9,
	};                                      // parts 0x11-0x22 (0x02028180-0x020281E4)
	unsigned part = g->section, which, index;

	if (part == 0) {
		which = 1;
		index = 1;
	} else if (part <= 4u) {
		which = 2;
		index = part;
	} else if (part <= 10u) {
		which = 3;
		index = part - 4u;
	} else if (part <= 0x10u) {
		which = 4;
		index = part - 0x0Au;
	} else if (part <= 0x22u) {
		which = 5;
		index = case5[part - 0x11u];
	} else {
		return 0;
	}
	if ((unsigned) (g->progress >> 4) > which)
		return 0;
	if ((unsigned) (g->progress & 0x0Fu) > index)
		return 0;
	g->progress = (uint8_t) (which << 4 | index);
	return 1;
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
		int r = AaPort_SaveWriteHeader(g);

		if (r == 0)
			return;
		AaPort_SaveUnlock();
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
		AaFrame_Fade2Start(g, 2, 4, 1, 0x1F);  /* sub_02017AA8: the second screen's */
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
		if (g->section == aa_part_last[i])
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
		AaPort_SaveLock();
		g->state_b2++;
		g->state_b3 = (uint8_t) (i + 1u);
		return;
	}
	if (!PartProgress(g)) {         /* 0x0202F318: a part already passed */
		EndWord(g, END_STATE_MENU);
		AaSound_MusicStart(g->sound, END_TRACK);
		return;
	}
	AaPort_SaveLock();
	g->state_b2++;
	g->state_b3 = 0xFF;
}

// state_13 (0x02025F30): **the part's start** -- the card that names
// the part ("The First Turnabout / Day 1 - Trial": resident message
// 8 + part, run by the script) and, when the backup holds a suspended
// game of it, the choice between going on from there and starting the
// part over. Sub-states 0-9 through the table at 0x02025F5C, and 0x1E
// off it; the table's 0x1E entry was reached by writing 0x1D and
// stepping. Everything below cites its address.
//
//   0  (0x02026FFC) the script off, the window down; 1.
//   1  (0x02025FB0) once no fade runs: the part read back from the
//      backup's copy of the globals (0x02273600 + 0x69); backdrop
//      picture 0x43 loaded and shown (sub_0201EC30, sub_0201E164);
//      byte37 &= ~3; the OAM shadow hidden; the text tilemap at
//      0x020D5580 cleared; the screen record's slide, kind 5 step 8;
//      effect 0x31; DISPCNT 0x40211C10 and the scene's byte 0 = 0xC;
//      preset 0xD; the option 0; a fade in (kind 1, period 0, step 1,
//      all layers); 2.
//   2  (0x02026094) the screen record stepped until its slide stops;
//      then the script on, the window shown, the message 0xFFFF, and
//      the go-to: resident 7 ("Load failed.") with sub-state 0x1D
//      when the backup did not load (sub_020287E0), else 8 + part.
//      The text at (9, 0x26) (0x34 when not English: globals+4 == 1
//      is English, 0x020260F8; sub_020243F0);
//      the fade fields reused as a blend counter (counter 0, period 1,
//      level 0x10), BLDCNT 0x840, BLDALPHA (16 - level) | level << 8;
//      sub-state + 1: 3, or 0x1E.
//   3  (0x020261E4) once the message has halted (context flag 8): Up
//      or Down with a suspended game (sub_02028798) toggles the option
//      with effect 0x2A; A takes the script off and shows the window,
//      then without a suspended game fades out (kind 2, period 0, step
//      1) to 5, with one resets the counter (period 1, level 0) and b2
//      for 7; B fades out to 6. Still at 3 with the level above 0, the
//      counter runs the level down one a period, BLDALPHA following:
//      the card blends in over 16 frames.
//   4  (0x02026338) the fade done: sub_020426F0(0x02278624) starts the
//      backup's read; 9.
//   9  (0x02026368) sub_02042610() non-zero: 8.
//   8  (0x02026384) **going on from the backup**: the system reset
//      (sub_02018694, sub_02020878, sub_020234E4, sub_020259A0,
//      sub_020251E8), three transfers, the 0x2CC globals, the two
//      contexts and the 0xEAC-byte touch block copied back from
//      0x02273600, 0x022744B4, 0x02276FD4 and 0x02277554, the request
//      cleared and the touch stack popped once, then by game state:
//      4 with the dialogue over the examine screen drops display bits
//      0x200 and 0x800; 5 and 6 load their own pictures; the record's
//      lists (0x0227414C.. -> 0x020CDF88..), the room, the pop-up
//      block, sub_020289D0, the name tag, sub_0202FA74, the scene
//      record from 0x02273974, sub_02027C88 for a room of kind 0x1D or
//      0x1E, the backdrop from 0x022738FC + 0x84, the OAM shadow from
//      0x022747D4, sub_020437CC, sub_020444E0, the pad cleared, the
//      music from +0x32 rising over 0x14, the slide group by +0x240,
//      the banner, the character's palette, sub_02025CE4, a fade in on
//      both screens, the scene's byte 0 |= 4. The port reads its own
//      slot (decision D24 B) and does 8 in AaSave_Resume
//      (src/aa_save.c).
//   5  (0x020269B8) the fade done: parts 0x12 and up (the fifth case,
//      out of scope) map to their first section (0x11; 0x13; 0x16;
//      0x19; 0x1C; 0x1F); then the game state the part table gives
//      (0x020AAAE8) at sub-state 0.
//   6  (0x02026A84) the fade done: game state 1, the title.
//   7  (0x02026AA0) b2 counts 0x30 frames; then 4 for option 0 (go on)
//      or 5, b2 0, the row of plates not chosen hidden, a fade out.
//      Meanwhile the two plates are 2 x 2 OAM entries from 38 (attr0
//      0x4062 + row * 0x20, 0x4462 for the row not chosen; attr1
//      0xC038 + column * 0x40; tile 0x91A0 or 0xA1A0 + column * 0x20 +
//      row * 0x40), and the level runs up to 0x10 as 3 ran it down.
//      Only reached with a suspended game, and the port's Continue
//      offers only the first row (src/aa_title.c): not drawn.
//   0x1E (0x02026184) "Load failed." halted and A: the script off, the
//      window shown, a fade out; 6.
#define CARD_PICTURE        0x43u
#define CARD_SLIDE_KIND     5u
#define CARD_SLIDE_STEP     8
#define CARD_EFFECT_OPEN    0x31u
#define CARD_EFFECT_TOGGLE  0x2Au
#define CARD_DISPLAY_FLAGS  0x40211C10u
#define CARD_SCENE_FLAGS    0x0Cu
#define CARD_PRESET         0x0Du
#define CARD_TEXT_X         9
#define CARD_TEXT_Y         0x26u   /* English (globals+4 == 1); 0x34 otherwise */
// The panel the line is typed on: the reveal's dark red nine-patch
// (0x020A7068 through sub_0201B04C, the "second table" of kind 5),
// sliding in from the right a cell a frame to rest at x 24, and never
// slid out -- it leaves with the fade. State 13 writes no BG2 offset,
// and every way into it has just run sub_02020878 (0x02020910: VOFS 0,
// HOFS 8), so its map rows 2-11 are the screen's y 16..95, 32 above the
// reveal's (which scrolls -32). No DS capture can show it: the DS's own
// play never enters sub-states 1-3 (Continue goes 4 -> 9 -> 8), only the
// port's and the probe's boot do.
#define CARD_PANEL_X        24
#define CARD_PANEL_Y        16
#define CARD_BLEND_CONTROL  0x0840u
#define CARD_BLEND_LEVELS   0x10u
#define CARD_MESSAGE_FAILED 7u
#define CARD_MESSAGE_FIRST  8u
#define CARD_HOLD_FRAMES    0x30
#define CARD_FADE_IN        1u
#define CARD_FADE_OUT       2u
#define CARD_FADE_LAYERS    0x1Fu
#define CARD_SUB_FAILED     0x1Du   /* + 1 = 0x1E */
#define CARD_SUB_LOAD_FAILED 0x1Eu
#define CARD_STATE_TITLE    1u
#define CARD_FIFTH_CASE     0x12u
#define CARD_NO_MESSAGE     0xFFFFu

// sub_02017E54(kind, 0, 1, 0x1F), as game state 12 has it.
static void CardFade(AaGlobals *g, unsigned kind)
{
	g->fade_kind = (uint16_t) kind;
	g->fade_period = 0;
	g->fade_step = 1;
	g->fade_counter = 0;
	g->fade_layers = CARD_FADE_LAYERS;
	AaPort_Fade(kind, CARD_FADE_LAYERS);
}

static void CardBlend(AaGlobals *g)
{
	unsigned level = g->fade_step;

	g->display->blend_alpha = (uint16_t) ((CARD_BLEND_LEVELS - level) | level << 8);
}

// **Where the card's panel is**, for the platform to draw it, as
// AaTitle_Panel gives the reveal's: the slide's ring is the number of
// cells moved, so the panel rests once the ring is at its end. 0 while
// no card is up.
int AaState_CardPanel(const AaGlobals *g, int *x, int *y)
{
	const AaScreen *rec = g->screen;

	if (!card_panel || g->state != 13u || !rec || rec->slide != 1)
		return 0;
	*x = CARD_PANEL_X + 8 * (0x21 - rec->ring);    /* sub_0201B04C's end, 0x21 */
	*y = CARD_PANEL_Y;
	return 1;
}

void AaState_PartStart(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaDisplay *d = g->display;
	unsigned next;

	switch (g->sub_state) {
	case 0:                         /* 0x02026FFC */
		g->script_on = 0;
		ctx->window_shown = 0;
		card_panel = 0;
		g->sub_state++;
		return;
	case 1:                         /* 0x02025FB0 */
		if (g->fade_kind != 0)
			return;
		// [0x02273600 + 0x69], the backup's copy of the part: the
		// port's globals carry it, put there by Continue's slot read.
		AaPort_PictureNow(CARD_PICTURE);
		AaScene_PictureShow(g, CARD_PICTURE);
		g->scene->picture = CARD_PICTURE;
		g->byte37 &= (uint8_t) ~3u;
		AaPort_ClearOam();      /* the 128 entries' attr0 = 0x200 */
		AaPort_TextClear();     /* the 0x400 halfwords at 0x020D5580 */
		AaScreen_SlideStart(g->screen, CARD_SLIDE_KIND, CARD_SLIDE_STEP);
		card_panel = 1;
		AaSound_Effect(CARD_EFFECT_OPEN);
		d->flags = CARD_DISPLAY_FLAGS;
		g->scene->flags = CARD_SCENE_FLAGS;
		AaPort_DisplayPreset(CARD_PRESET);
		g->card_option = 0;
		CardFade(g, CARD_FADE_IN);
		g->sub_state++;
		return;
	case 2:                         /* 0x02026094 */
		AaScreen_Step(g, g->screen);
		if (g->screen->step != 0)
			return;
		g->script_on = 1;
		ctx->window_shown = 1;
		ctx->message = CARD_NO_MESSAGE;
		if (!AaPort_SaveLoaded()) {
			AaVm_GoTo(ctx, g, CARD_MESSAGE_FAILED);
			g->sub_state = CARD_SUB_FAILED;
		} else {
			AaVm_GoTo(ctx, g, CARD_MESSAGE_FIRST + g->section);
		}
		ctx->margin = CARD_TEXT_X;
		ctx->text_y = CARD_TEXT_Y;
		AaPort_TextPlace(CARD_TEXT_X, CARD_TEXT_Y);
		g->fade_counter = 0;
		g->fade_period = 1;
		g->fade_step = CARD_BLEND_LEVELS;
		d->blend_control = CARD_BLEND_CONTROL;
		CardBlend(g);
		g->sub_state++;
		return;
	case CARD_SUB_LOAD_FAILED:      /* 0x02026184 */
		if (!(ctx->flags & AA_CF_HALTED) || !(pad->pressed & AA_KEY_A))
			return;
		g->script_on = 0;
		ctx->window_shown = 1;
		CardFade(g, CARD_FADE_OUT);
		g->sub_state = 6;
		return;
	case 3:                         /* 0x020261E4 */
		if (ctx->flags & AA_CF_HALTED) {
			if (AaPort_SaveSuspended() && (pad->pressed & (AA_KEY_UP | AA_KEY_DOWN))) {
				AaSound_Effect(CARD_EFFECT_TOGGLE);
				g->card_option ^= 1;
			} else if (pad->pressed & AA_KEY_A) {
				g->script_on = 0;
				ctx->window_shown = 1;
				if (!AaPort_SaveSuspended()) {
					CardFade(g, CARD_FADE_OUT);
					g->sub_state = 5;
				} else {
					g->fade_counter = 0;
					g->fade_period = 1;
					g->fade_step = 0;
					g->sub_state = 7;
					g->state_b2 = 0;
				}
			} else if (pad->pressed & AA_KEY_B) {
				CardFade(g, CARD_FADE_OUT);
				g->sub_state = (uint8_t) (g->sub_state + 3);
			}
		}
		if (g->sub_state != 3 || g->fade_step == 0)
			return;
		if (++g->fade_counter >= g->fade_period) {
			g->fade_counter = 0;
			g->fade_step--;
		}
		CardBlend(g);
		return;
	case 4:                         /* 0x02026338: the backup's read */
		card_panel = 0;             /* Continue's way in draws no card */
		g->sub_state = 9;
		return;
	case 9:                         /* 0x02026368: sub_02042610 answers */
		g->sub_state = 8;
		return;
	case 8:                         /* 0x02026384: going on from the backup */
		// The records copied back and re-pointed by the platform
		// (decision D24 B), then the screen rebuilt. The slot's
		// globals carry the game state Start left, so the next frame
		// is that state's. A slot this build cannot read starts the
		// part over instead, as a section-end save does.
		if (!AaPort_SuspendRead(ctx, g)) {
			g->sub_state = 5;
			return;
		}
		AaSave_Resume(ctx, g);
		return;
	case 5:                         /* 0x020269B8 */
		if (g->fade_kind != 0)
			return;
		if (g->section >= CARD_FIFTH_CASE) {
			g->state_trap = 1;      // the fifth case's sections: out of scope
			return;
		}
		next = AaSection_PartState(g->section);
		if (next == 0) {
			g->state_trap = 1;      // past the table: not a part
			return;
		}
		EndWord(g, next);
		return;
	case 6:                         /* 0x02026A84 */
		if (g->fade_kind == 0)
			EndWord(g, CARD_STATE_TITLE);
		return;
	case 7:                         /* 0x02026AA0 */
		if (++g->state_b2 >= CARD_HOLD_FRAMES) {
			g->sub_state = (uint8_t) (g->card_option == 0 ? 4 : 5);
			g->state_b2 = 0;
			/* the row of plates not chosen: entries 38-39 or 40-41 hidden */
			CardFade(g, CARD_FADE_OUT);
			return;
		}
		/* the plates: 2 x 2 OAM entries from 38 (see above), M9 */
		if (g->fade_step >= CARD_BLEND_LEVELS)
			return;
		if (++g->fade_counter >= g->fade_period) {
			g->fade_counter = 0;
			g->fade_step++;
		}
		CardBlend(g);
		return;
	default:
		return;                 // the original returns for anything else
	}
}

// state_11 (0x02026E2C): **a case's closing card.** The section ending
// reaches it with the case in b3 (b3 4 at sub-state 2 straight away)
// after request 0x31 has reset the touch stack to the title's state 01
// at mode 5, phase 2 -- which is what takes the game on from here, and
// is Phase E's. Three sub-states:
//   0  (0x02026FFC) the script off, the window down; 1.
//   1  (0x02026EA0) the card: the picture by language unpacked
//      (sub_020209F8, sub_020076B8), its 256 colours converted to
//      full sepia (sub_0201C288 at level 0x20) and sent to slot 0x1A at 0x6400, the bitmap to
//      slot 0x15, DISPCNT 0x00211910, the scene's byte 0 = 9, the OAM
//      shadow hidden, effect 0x31, a fade in (kind 1, period 0, step 1,
//      all layers); then layer 2 on and the second screen's fade in
//      (sub_02017AA8(1, 0, 1, 0x1F)); 2.
//   2  nothing: the title's touch state ends it.
#define CLOSING_DISPLAY_FLAGS 0x00211910u
#define CLOSING_SCENE_FLAGS   9u
#define CLOSING_EFFECT        0x31u
#define CLOSING_LOGO_LEVEL    0x20u     // sub_0201C288's full sepia: the card is brown

void AaState_CaseClosing(AaCtx *ctx, AaGlobals *g)
{
	switch (g->sub_state) {
	case 0:                         /* 0x02026FFC */
		g->script_on = 0;
		ctx->window_shown = 0;
		g->sub_state++;
		return;
	case 1:                         /* 0x02026EA0 */
		AaPort_ClosingCard();
		AaPort_LogoLevel(CLOSING_LOGO_LEVEL);  /* sub_0201C288, 0x02026F34 */
		g->display->flags = CLOSING_DISPLAY_FLAGS;
		g->scene->flags = CLOSING_SCENE_FLAGS;
		AaPort_ClearOam();
		AaSound_Effect(CLOSING_EFFECT);
		CardFade(g, CARD_FADE_IN);
		g->display->flags |= AA_DF_LAYER_2;
		AaFrame_Fade2Start(g, 1, 0, 1, 0x1F);  /* sub_02017AA8: the second screen's fade */
		g->sub_state++;
		return;
	default:
		return;
	}
}

