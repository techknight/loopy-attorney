// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Power-on to the first line (src/aa_title.c; notes\docs\title.md).

#ifndef __AA_TITLE_H__
#define __AA_TITLE_H__

#include <stdint.h>

#include "aa_vm.h"
#include "aa_render.h"

#define AA_TITLE_EPISODES   4u          // the fifth case is not in the port
#define AA_TITLE_NO_MESSAGE 0xFFFFu
#define AA_PICTURE_NONE     0xFFFu      // sub_0201E164(scene, 0xFFF): no picture

// state_00 (0x0201A5E4): the boot and the CAPCOM logo.
void AaState_Boot(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// state_01 (0x0201A394): the reset, the backup's header, the logo.
void AaState_Title(AaCtx *ctx, AaGlobals *g);
// Touch state 01 (sub_0204DA1C): New Game / Continue, the episode
// select, Continue, and the end-of-case entry to the select.
void AaTouch_State01(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// sub_02025CCC: how many episodes the select offers (progress >> 4,
// capped at four).
unsigned AaTitle_Episodes(const AaGlobals *g);
// The touch screen's context message the title shows (a resident
// message number), or AA_TITLE_NO_MESSAGE to take it down.
void AaTitle_Message(AaCtx *ctx, AaGlobals *g, unsigned message);
// The case-end reveal's panel: its x, and whether it is up.
int AaTitle_Panel(const AaGlobals *g, int *x);
// The Continue screen's LOAD panel: its x as it slides, and whether it
// is up.
int AaTitle_ContinuePanel(const AaGlobals *g, int *x);
// The episode select's case banner, once an episode is chosen: which
// episode (0-3), the 192 x 64 plate's top left in the view, and whether
// it is shown this frame.
int AaTitle_Banner(const AaGlobals *g, unsigned *episode, int *x, int *y);

// -- the platform's side -------------------------------------------------

// The title's top screen: the Ace Attorney logo (the same picture as the
// closing card), or nothing.
#define AA_TITLE_ART_NONE 0u
#define AA_TITLE_ART_LOGO 1u
void AaPort_TitleArt(unsigned art);
// The title's reset (sub_02018A84), the platform's part: what the DS's
// palette and OAM clears take away that the port keeps on its own side
// -- the dim on the palette, the choice's answer screen.
void AaPort_TitleReset(void);

// What the touch screen's plates offer, for the strip: the menu (New
// Game, Continue when a save exists, and the port's Settings: `cursor`
// is the shared cursor, AA_TITLE_SETTINGS on Settings, `count` 2 with a
// save and 1 without), the episode select (`cursor` of `count`),
// Continue's one plate; BLINK while the chosen one blinks. SETTINGS is
// the port's settings screen (`count` the settings), for the strip's keys.
#define AA_TITLE_MENU_OFF      0u
#define AA_TITLE_MENU_NEW      1u
#define AA_TITLE_MENU_EPISODE  2u
#define AA_TITLE_MENU_CONTINUE 3u
#define AA_TITLE_MENU_QUESTION 4u       // 0F and 1C: count is AA_SAVE_SHOW_* (src/aa_save.h)
#define AA_TITLE_MENU_REVEAL   5u       // the case-end reveal: count 1 once the name is turned
#define AA_TITLE_MENU_SETTINGS 6u
#define AA_TITLE_MENU_BLINK    0x80u
#define AA_TITLE_SETTINGS      2u       // the menu's cursor on Settings

// **The port's settings** (the title's Settings screen): each a switch,
// listed in the view over the dimmed logo. Whether the screen is up and
// which row the cursor is on; each row's name and state.
#define AA_SETTINGS 1u
int AaTitle_SettingsUp(const AaGlobals *g, unsigned *cursor);
const char *AaTitle_SettingName(unsigned i);
int AaTitle_SettingOn(unsigned i);

// The port's switches on the title and the episode select (their
// readings are in src/aa_title.c; DIFFERENCES.md): every case offered
// from the start, every case's art on the select, that art halved to
// the view (the pack's FIT_HALF_PICTURES), or else scrolled by hand.
#ifndef AA_ALL_EPISODES
#define AA_ALL_EPISODES 1
#endif
#ifndef AA_SELECT_ART_ALL
#define AA_SELECT_ART_ALL 1
#endif
#ifndef AA_SELECT_SCROLL_BY_HAND
#define AA_SELECT_SCROLL_BY_HAND 0
#endif
#ifndef AA_SELECT_ART_FIT
#define AA_SELECT_ART_FIT 1
#endif
// The case banner when an episode is chosen (AaTitle_Banner). Off by
// default: its frames cost more than the select's did (about 32 frames of
// its two seconds from under 13 ms to 17-25 ms on LoopyMSE, LOADTRACE
// against perf56), and nothing may make a frame slower now (the user,
// 2026-11-01). 1 draws it (DIFFERENCES.md).
#ifndef AA_CASE_BANNER
#define AA_CASE_BANNER 0
#endif
// Whether a case's art is up on the episode select with the plates at
// rest, so Up and Down scroll it (the strip's hint).
int AaTitle_TopArt(const AaGlobals *g);
void AaPort_TitleMenu(unsigned what, unsigned cursor, unsigned count);

// The backup (docs\save.md). The header: 1 and the progress byte when it
// is valid, 0 or -1 when fresh or bad (sub_02028460). Whether a save
// exists (sub_020287E0). The slot: 1 and the saved part and progress,
// or -1 (sub_02028388). The places block the slot keeps, put back into
// the globals (0x022738AA -> globals + 0x28C and + 0x2AA).
int AaPort_SaveHeader(uint8_t *progress);
int AaPort_SaveExists(void);
int AaPort_SaveRead(unsigned *part, uint8_t *progress);
void AaPort_SavePlaces(AaGlobals *g);
// The port's settings, kept in the save RAM apart from the DS's slot:
// written when the settings screen is left (AaVm_SkipAll's setting).
void AaPort_SettingsSave(void);

#endif
