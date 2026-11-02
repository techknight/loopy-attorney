// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **Power-on to the first line**: game state 0 (the boot and the CAPCOM
// logo), game state 1 (the title) and touch state 01 (New Game /
// Continue and the episode select). Read from the ARM9 in
// notes\docs\title.md; every routine cited below is there with its
// literals.
//
// What the port keeps and what it does not:
//
//   * the order, the keys, the effects and the timing are the DS's. The
//     plates' motion is not drawn -- the DS's touch screen is the status
//     strip (D12, D18) and the plates are its words -- but where a plate's
//     motion decides *when* something happens, its frames are counted
//     here from the routine's own numbers, and each count says how;
//   * the console check, the backup lock and the header read are the
//     platform's (AaPort_Save*); the GBA cartridge offer (state 0's
//     sub-states 6-8) is unreachable in the reading and not here;
//   * the episode select's top screen (0x0204ABF0, TitleTop below)
//     shows the case art at sixteen colours (decision D23; DIFFERENCES).

#include <string.h>

#include "aa_title.h"
#include "aa_anim.h"
#include "aa_element.h"
#include "aa_render.h"
#include "aa_section.h"
#include "aa_sound.h"
#include "aa_state.h"
#include "aa_touch.h"

// -- game state 0, state_00 (0x0201A5E4) ------------------------------------

#define BOOT_LOGO          0x2Fu        // CAPCOM / Licensed by Nintendo
#define BOOT_HOLD          0x78u        // 120 frames, sub-state 4's b2
#define BOOT_CHORD         (AA_KEY_B | AA_KEY_R)
#define BOOT_ERASE_REQUEST 0x43u
#define BOOT_ERASE_STATE   0x0Eu        // game state 14: the erase prompt
#define BOOT_FADE_LAYERS   0x1Fu

// sub_02017E54(kind, 1, 1, 0x1F): the fade every boot and title step uses.
// sub_02017E54(kind, period, step, layers).
static void FadeP(AaGlobals *g, unsigned kind, unsigned period, unsigned step, unsigned layers)
{
	g->fade_kind = (uint16_t) kind;
	g->fade_period = (uint8_t) period;
	g->fade_step = (uint8_t) step;
	g->fade_counter = 0;
	g->fade_layers = (uint16_t) layers;
	AaPort_Fade(kind, layers);
}

static void Fade(AaGlobals *g, unsigned kind, unsigned step, unsigned layers)
{
	FadeP(g, kind, 1, step, layers);
}

void AaState_Boot(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) ctx;
	switch (g->sub_state) {
	case 0:         /* 0x0201A62C: the console type; a DS takes the backup */
	case 1:         /* 0x0201A6BC: one byte read, the backup released */
		// The port's backup is the cartridge's SRAM, always there: the
		// read that would hang on "Failed to read data" (sub_02025AB0)
		// cannot fail, so both steps pass at once to sub-state 3.
		g->sub_state = 3;
		return;
	case 3:         /* 0x0201A738: the erase chord */
		if ((pad->held & BOOT_CHORD) == BOOT_CHORD) {
			AaTouch_Request(g->touch, BOOT_ERASE_REQUEST, g->lives);
			g->state = BOOT_ERASE_STATE;
			g->sub_state = 0;
			g->state_b2 = 0;
			g->state_b3 = 0;
			return;
		}
		g->sub_state = 4;
		return;
	case 4:         /* 0x0201A784: the logo, faded in from black */
		AaPort_PictureNow(BOOT_LOGO);
		AaScene_PictureShow(g, BOOT_LOGO);
		g->scene->picture = BOOT_LOGO;
		Fade(g, 1, 1, BOOT_FADE_LAYERS);
		g->state_b2 = BOOT_HOLD;
		g->sub_state = 5;
		return;
	case 5:         /* 0x0201A7F0: held 120 frames, both screens out */
		if (g->fade_kind != 0)
			return;
		if (g->state_b2 != 0) {
			g->state_b2--;
			return;
		}
		Fade(g, 2, 1, BOOT_FADE_LAYERS);
		AaFrame_Fade2Start(g, 2, 1, 1, 0x1F);   /* 0x0201A844 */
		g->sub_state = 9;
		return;
	case 9:         /* 0x0201A930: faded out, the title */
		if (g->fade_kind != 0)
			return;
		AaScene_PictureShow(g, AA_PICTURE_NONE);    /* [0x020CE060] = 0 */
		g->scene->picture = AA_PICTURE_NONE;
		g->state = 1;
		g->sub_state = 0;
		g->state_b2 = 0;
		g->state_b3 = 0;
		return;
	default:
		g->state_trap = 1;      /* 2, 6-8: unreachable as read */
		return;
	}
}

// -- game state 1, state_01 (0x0201A394) ------------------------------------

#define TITLE_PROGRESS_FRESH 0x10u      // case 1, one episode (sub_02018A84)
#define TITLE_REQUEST        0x02u      // touch 00 -> 01
// 0x0201A508-0x0201A510: the display's DISPCNT shadow ([0x020CE23C +
// 0x50]) for the title -- the text layer (0x200) off among the rest.
#define TITLE_DISPLAY_FLAGS  0x00211910u

// sub_02018A84's clears that are globals here: the 0x2CC bytes at
// 0x020CEB08 (0x02018B08; the language byte +4 kept, English always
// here), the cross-examination's 8 at 0x020CDEC4 (0x02018BB0) and the
// investigation's 0x18 at 0x020CDF24 (0x02018BC8) -- then +0x3C, the
// generator, seeded 0x0D37 (0x02018C9C). Every flag group goes with
// them, and the read-message bits: a case quit to the title and the
// next one started carried case 3's flags into case 4, and the command
// menu's row with them (the user, perf34). A Continue that restarts its
// part takes the places back on top (sub_02049DEC, AaPort_SavePlaces);
// "the rest of the globals are the reset's" (notes\docs\save.md).
//
// The port's wiring (the pointers below) is not the DS's globals and
// is kept, and so is +0 of the pop-up's block at 0x020CDF10, which the
// reset's 0x14 bytes at 0x020CDEFC stop short of.
static void GlobalsReset(AaGlobals *g)
{
	struct AaTouch *touch = g->touch;
	struct AaSound *sound = g->sound;
	AaRecord *record = g->record;
	AaScreen *screen = g->screen;
	AaScene *scene = g->scene;
	AaSlide *slide = g->slide;
	AaDisplay *display = g->display;
	struct AaObject *objects = g->objects;
	struct AaObject *character = g->character;
	struct AaElements *elements = g->elements;
	struct AaMove *move = g->move;
	uint8_t byte_df10 = g->byte_df10;
	uint8_t state = g->state, sub_state = g->sub_state;

	memset(g, 0, sizeof *g);
	g->touch = touch;
	g->sound = sound;
	g->record = record;
	g->screen = screen;
	g->scene = scene;
	g->slide = slide;
	g->display = display;
	g->objects = objects;
	g->character = character;
	g->elements = elements;
	g->move = move;
	g->byte_df10 = byte_df10;
	g->state = state;
	g->sub_state = sub_state;
	g->rng = AA_RNG_SEED;
}

void AaState_Title(AaCtx *ctx, AaGlobals *g)
{
	switch (g->sub_state) {
	case 0:         /* 0x0201A3C8: sub_02018A84, the whole reset */
		GlobalsReset(g);
		// 0x02018B38: the context, 0x3A0 bytes, as the power-on leaves
		// it (lp_game.c: zeroed, no message). Without it the title's
		// first go-to marked the quit case's last message read in the
		// globals just cleared, and opcode 42's blips-off outlived it.
		memset(ctx, 0, sizeof *ctx);
		ctx->message = AA_TITLE_NO_MESSAGE;
		// 0x02018D3C-0x02018D54: the music stopped, every effect with
		// it (a held ambience played on over the title), and the sound
		// block back to "nothing playing"; sub_02036974 frees all 32
		// interface elements, whose lists went with the touch block.
		AaSound_MusicStop(g->sound);
		AaSound_EffectsStop();
		AaSound_Reset(g->sound);
		if (g->elements) {
			unsigned n;

			for (n = 0; n < AA_ELEMENTS; ++n)
				AaElement_Free(g->elements, n);
		}
		// What the reset clears that is the platform's: the palettes
		// (the banner's dim) and the screens drawn over the game -- the
		// choice's answers, the command menu's row.
		AaPort_CommandMenu(0, 0, 0);
		AaPort_TitleReset();
		// The part and the progress a fresh cartridge starts with. The
		// language byte the DS's reset keeps is English here, always.
		// After a save from Start the
		// game comes back here with a part behind it: the reset's
		// touch machine (depth 0, state 00), its contexts (the box
		// down) and its OAM (the objects hidden) are done here.
		AaTouch_Reset(g->touch);
		AaTitle_Message(ctx, g, AA_TITLE_NO_MESSAGE);
		// The context's clear took the item icon window's machine with
		// it (+0x395, +0x399..+0x39B): an icon up at a Start save came
		// back over the title and stayed after Continue without it. Its
		// corners are the platform's.
		AaPort_IconCorners();
		AaAnim_ClearPool(g);            /* sub_020234E4, 0x02018D28 */
		// The rest of sub_02018A84's table that is the game's (found by
		// the state fingerprints of 2026-10-26: after a quit these still
		// held the quit case's): the scene record's 0x98 bytes
		// (0x02018B20) -- its talk table further on is not in them --
		// and its eight script sprites (0x020CE0F8, 0x02018C48; free is
		// the port's word for the DS's zeroed slot); the slide block
		// (0x020CDECC, 0x02018B68); the record's block with its lists
		// (0x020CDF88, 0x02018BE0; empty, as the power-on leaves it); and
		// the display's eight presets (sub_020186B4, 0x02018CB8).
		if (g->scene) {
			AaScene *s = g->scene;

			s->flags = 0;
			s->picture = s->picture_before = 0;
			s->picture_changed = 0;
			s->flags15 = 0;
			s->scrolling = 0;
			s->scroll_x = s->scroll_y = 0;
			s->scroll_dx = s->scroll_dy = 0;
			s->flags22 = 0;
			AaScene_Clear(s);
		}
		if (g->slide)
			memset(g->slide, 0, sizeof *g->slide);
		if (g->screen) {
			memset(g->screen, 0, sizeof *g->screen);
			AaRecord_Clear(g->screen);
		}
		AaPort_DisplayPreset(1);
		AaPort_DisplayPreset(2);
		AaPort_DisplayPreset(3);
		AaPort_DisplayPreset(4);
		AaPort_DisplayPreset(0x12);
		AaPort_DisplayPreset(0x13);
		AaPort_DisplayPreset(0x14);
		AaPort_DisplayPreset(0x15);
		if (g->display)
			g->display->brightness2 = 0;    /* 0x02018CE4 */
		// sub_02018A84 clears all 128 OAM entries, not the objects'
		// alone: the benches and the witness stand (AaPort_Control's
		// entries, OAM 30-33) stood on the title after a suspend from a
		// trial's choice (the user, perf20, 2026-10-04).
		AaPort_ClearOam();
		g->progress = TITLE_PROGRESS_FRESH;     /* part +0x69 is 0 from the clear */
		g->sub_state = 1;
		return;
	case 1:         /* 0x0201A3E0: the backup taken */
		g->sub_state = 2;
		return;
	case 2:         /* 0x0201A3FC: the header read and checked */
		// sub_02028460: a valid header puts its progress at +0x6A; a
		// fresh or bad one is accepted, zeroed (docs\save.md).
		if (AaPort_SaveHeader(&g->progress) <= 0)
			g->progress = TITLE_PROGRESS_FRESH;
		AaTouch_Request(g->touch, TITLE_REQUEST, g->lives);
		g->sub_state = 3;
		return;
	case 3:         /* 0x0201A434: the logo, both screens in */
		// The title's own display word, the text layer off: a suspend
		// from Start came back here with the question's box still up
		// over the logo, empty (the user, perf9).
		g->display->flags = TITLE_DISPLAY_FLAGS;
		AaPort_TitleArt(AA_TITLE_ART_LOGO);
		g->card_option = 0;
		Fade(g, 1, 1, BOOT_FADE_LAYERS);
		AaFrame_Fade2Start(g, 1, 1, 1, 0x1F);   /* 0x0201A558 */
		g->sub_state = 4;
		return;
	case 4:         /* nothing: touch state 01 drives from here */
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

// -- touch state 01, sub_0204DA1C ---------------------------------------------
//
// Modes through 0x020BBC54: 0 load the plates, 1 New Game / Continue,
// 3 the episode select, 4 Continue, 5 the end-of-case reveal.

#define T_MODE_LOAD     0u
#define T_MODE_MENU     1u
#define T_MODE_SELECT   3u
#define T_MODE_CONTINUE 4u
#define T_MODE_REVEAL   5u

#define EFFECT_MOVE     0x2Au           // a cursor moved
#define EFFECT_TITLE_A  0x3Au           // New Game / Continue taken
#define EFFECT_SLIDE    0x36u           // the select's plates slide
#define EFFECT_OK       0x2Bu
#define EFFECT_BACK     0x2Cu
#define EFFECT_ARRIVE   0x31u           // the select's plates arrive

// Mode 1's plates: three, their delays 5, 10, 15, each turning 24
// degrees a frame from 90 to square -- four frames (90, 66, 42, 18, 0).
// Phase 1 ends when the third is square: 15 + 4 frames. Phase 4: the
// chosen plate blinks 20 frames, then the three turn away with delays
// 10, 20, 30, four frames each: the last is gone at 34.
#define MENU_TURN_IN    (15u + 4u)
#define MENU_BLINK      20u
#define MENU_TURN_AWAY  (30u + 4u)

// Mode 3's phase 0: the plates slide left 8 a frame from "now" at x 0x128
// until x < 0x29, from the first frame of b3 1 -- 32 frames -- and the
// hold (the top block's +2 = 4, post-decremented) lets go with the
// effect on the 5th (0x0204C2F0-0x0204C330). Phase 2: a frame, one
// plate's spacing (0xF9 - 0x28) at 8 a frame, 27, and a frame: 29
// (0x0204BB08-0x0204BE60). Phase 3: "now" rises 8 a frame from y 0x38
// until the banner below it (y + 0xC0) is above 0x41 -- y < -0x7F, 23
// frames -- then 21, 61 of the banner's blink, 21, and the fade: the
// counters are set to 0x14, 0x3C and 0x14 and post-decremented, so each
// holds one frame more than its number (0x0204B7FC/0x0204B81C,
// 0x0204B868/0x0204B888, 0x0204B914/0x0204B974). Phase 4
// (back): a frame, four turns of 0x18, and 0x14 post-decremented: 26
// (0x0204B448-0x0204B5C8). The port had 4 + 32, 27 and 20 until
// 2026-10-26, against DIFFERENCES' "the same timings".
#define SELECT_DELAY    5u
#define SELECT_SLIDE_IN 32u
#define SELECT_STEP     29u
#define SELECT_RISE     23u
#define SELECT_WAIT     21u
#define SELECT_BLINK    61u
#define SELECT_BACK     26u
#define SELECT_FADE_LAYERS 0x08u        // sub_02017E54(2, 1, 2, 8): BG3 alone

// The episodes and the parts they start (0x0204BA44), and the game state
// each part begins in (0x020AAAE8: 3 for part 0, 4 for the others).
static const uint8_t episode_part[AA_TITLE_EPISODES] = { 0x00, 0x01, 0x05, 0x0B };

// The machine's own counters, one screen's worth: a frame count and the
// select's slide direction. The DS keeps them in the plates' records.
static struct {
	unsigned count;
	int panel_x;                    // the LOAD panel's (plate 2's +0x3C)
	int loaded;                     // the slot read gave a save
	unsigned setting;               // the settings screen's cursor
} tm;

// **The port's settings** (mode 1 phase 5; DIFFERENCES.md, "Settings on
// the title"): a list of switches over the logo, dimmed by the banner's
// dim at this level (sub_0201C088 kind 3 keeps (31 - level) / 32 of each
// channel). Each is a name, its state and its flip.
#define SETTINGS_DIM 0x18u

static const char *const setting_name[AA_SETTINGS] = {
	"Skip unread text",             // B fast-forwards every line, not only those read
};

int AaTitle_SettingOn(unsigned i)
{
	switch (i) {
	case 0: return AaVm_SkipAll();
	default: return 0;
	}
}

static void SettingFlip(unsigned i)
{
	switch (i) {
	case 0: AaVm_SetSkipAll(!AaVm_SkipAll()); break;
	default: break;
	}
}

const char *AaTitle_SettingName(unsigned i)
{
	return i < AA_SETTINGS ? setting_name[i] : "";
}

// sub_02025CCC: how many episodes the select offers, the progress byte's
// case half -- capped at four, since the fifth case is not in the port.
//
// **AA_ALL_EPISODES** (the port's; the user, 2026-10-11): all four
// cases are offered from a fresh cartridge, and a case's end goes
// to the select without the reveal's walk and "A brand new Episode
// has been added." (there is nothing new to add), its cursor on the
// case after the one finished. The progress byte is kept as the DS
// keeps it, so replaying an earlier case still marks its text read.
// 0 gives the DS's unlocking. DIFFERENCES.md, "All four cases".

unsigned AaTitle_Episodes(const AaGlobals *g)
{
	unsigned n = (unsigned) g->progress >> 4;

	if (AA_ALL_EPISODES)
		return AA_TITLE_EPISODES;

	if (n < 1u)
		n = 1u;
	if (n > AA_TITLE_EPISODES)
		n = AA_TITLE_EPISODES;
	return n;
}

static void Goto(AaTouch *t, unsigned mode, unsigned phase)
{
	unsigned d = t->depth;

	t->mode[d] = (uint8_t) mode;
	t->phase[d] = (uint8_t) phase;
	t->state_b3[d] = 0;
	tm.count = 0;
}

static void MenuMode(AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	int save = AaPort_SaveExists();

	switch (t->phase[d]) {
	case 0:         /* 0x0204D478: the plates zeroed, hidden */
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		t->phase[d] = 1;
		tm.count = 0;
		return;
	case 1:         /* 0x0204D318: they turn in */
		if (g->fade2_kind != 0)         /* 0x0204D338: the second screen's fade first */
			return;
		if (++tm.count < MENU_TURN_IN)
			return;
		g->card_option = (uint8_t) (save ? 1 : 0);
		t->byte_e2a = 1;
		t->phase[d] = 2;
		AaPort_TitleMenu(AA_TITLE_MENU_NEW, g->card_option, save ? 2u : 1u);
		return;
	case 2:         /* 0x0204D16C: the input; B does nothing */
		// The DS toggles its two plates; the port's Settings is a third
		// (where the DS's language plate was, phase 3), so Down goes
		// round New Game, Continue (with a save) and Settings, and Up
		// back (DIFFERENCES.md, "Settings on the title").
		if (pad->pressed & (AA_KEY_UP | AA_KEY_DOWN)) {
			unsigned n = g->card_option;

			do
				n = (pad->pressed & AA_KEY_DOWN) ? (n + 1u) % 3u : (n + 2u) % 3u;
			while (n == 1u && !save);
			AaSound_Effect(EFFECT_MOVE);
			g->card_option = (uint8_t) n;
			AaPort_TitleMenu(AA_TITLE_MENU_NEW, g->card_option, save ? 2u : 1u);
		} else if ((pad->pressed & AA_KEY_A) && g->card_option == AA_TITLE_SETTINGS) {
			AaSound_Effect(EFFECT_OK);
			t->phase[d] = 5;
			tm.setting = 0;
			AaPort_Dim(SETTINGS_DIM, AA_DIM_PICTURE);
			AaPort_TitleMenu(AA_TITLE_MENU_SETTINGS, 0, AA_SETTINGS);
		} else if (pad->pressed & AA_KEY_A) {
			AaSound_Effect(EFFECT_TITLE_A);
			t->phase[d] = 4;
			tm.count = 0;
		}
		return;
	case 5:         /* the port's settings: Up and Down a row, A, Left or Right flips, B back */
		if ((pad->pressed & (AA_KEY_UP | AA_KEY_DOWN)) && AA_SETTINGS > 1u) {
			AaSound_Effect(EFFECT_MOVE);
			tm.setting = (pad->pressed & AA_KEY_DOWN) ? (tm.setting + 1u) % AA_SETTINGS
			                                          : (tm.setting + AA_SETTINGS - 1u) % AA_SETTINGS;
			AaPort_TitleMenu(AA_TITLE_MENU_SETTINGS, tm.setting, AA_SETTINGS);
		} else if (pad->pressed & (AA_KEY_A | AA_KEY_LEFT | AA_KEY_RIGHT)) {
			AaSound_Effect(EFFECT_MOVE);
			SettingFlip(tm.setting);
		} else if (pad->pressed & AA_KEY_B) {
			AaSound_Effect(EFFECT_BACK);
			AaPort_SettingsSave();
			AaPort_Dim(0, 0);
			t->phase[d] = 2;
			AaPort_TitleMenu(AA_TITLE_MENU_NEW, g->card_option, save ? 2u : 1u);
		}
		return;
	case 4:         /* 0x0204CAD0: the choice blinks, the plates leave */
		/* sub_02025180(): resident section 36 (mes_all.bin) to
		   0x020DAD80, which the port keeps loaded throughout */
		tm.count++;
		if (tm.count <= MENU_BLINK) {
			AaPort_TitleMenu(AA_TITLE_MENU_NEW | ((tm.count - 1u) % 10u < 6u
			                 ? AA_TITLE_MENU_BLINK : 0u),
			                 g->card_option, save ? 2u : 1u);
			return;
		}
		if (tm.count == MENU_BLINK + 1u) {
			t->leaving = 1;
			AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		}
		if (tm.count < MENU_BLINK + MENU_TURN_AWAY)
			return;
		t->leaving = 0;
		Goto(t, g->card_option ? T_MODE_CONTINUE : T_MODE_SELECT, 0);
		return;
	default:        /* 3: the language switch, dead in this ROM */
		g->state_trap = 1;
		return;
	}
}

static void SelectShow(const AaGlobals *g, unsigned flags)
{
	AaPort_TitleMenu(AA_TITLE_MENU_EPISODE | flags, g->card_option, AaTitle_Episodes(g));
}

// Start the part `part` the way the episode select and Continue do: the
// part at +0x69, the game word the part table names (0x020AAAE8: state 3
// sub-state 0 for a trial, state 4 for an investigation), and the touch
// record 0x1B (state 1B at mode 0), which takes the scene's own request
// from there. The table, not "part 0 or not": a save made at an
// investigation's end names the trial after it, and Continue ran that
// trial as an investigation until 2026-10-26.
static void StartPart(AaGlobals *g, unsigned part)
{
	AaTouch *t = g->touch;

	g->section = (uint8_t) part;
	g->state = (uint8_t) AaSection_PartState(part);
	g->sub_state = 0;
	g->state_b2 = 0;
	g->state_b3 = 0;
	t->depth = 0;
	t->state[0] = AA_TS_REST2;
	t->mode[0] = 0;
	t->phase[0] = 0;
	t->state_b3[0] = 0;
}

// Phase 3, 0x0204B60C: an episode chosen. b3 0 fades the top screen's
// picture out (BG3 alone) and sends the banner up; 1 the plate rises;
// 2 waits; 3 blinks the banner for 60 frames; 4 waits; 5, the fade
// done, starts the part.
//
// **The banner** (sub_0204AA94: the case's name on a plate, three 64 x 64
// sprites at (x, y)) follows the "now" plate up the top screen 0xC0 below
// it and 8 to its left: "now" rests at (0x28, 0x38) and rises 8 a frame,
// the banner shown once "now"'s y is 0 or less and at rest when its own y
// would pass 0x41 -- y 0x40, the 23rd frame (SELECT_RISE). The DS's plates
// leave the touch screen meanwhile, so the strip's words go off.
#ifndef AA_CASE_BANNER
#define AA_CASE_BANNER  1               // 0 leaves the banner out (DIFFERENCES.md)
#endif
#define BANNER_X        (0x28 - 8)
#define BANNER_FROM     (0x38 + 0xC0)
#define BANNER_STEP     8
#define BANNER_SHOWN    0xC0            // "now"'s y 0: the banner first shown
#define BANNER_REST     0x40

int AaTitle_Banner(const AaGlobals *g, unsigned *episode, int *x, int *y)
{
	const AaTouch *t = g->touch;
	unsigned d;
	int by;

	if (!t || !AA_CASE_BANNER)
		return 0;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (t->state[d] != AA_TS_TITLE || t->mode[d] != T_MODE_SELECT || t->phase[d] != 3u)
		return 0;
	switch (t->state_b3[d]) {
	case 1:
		by = BANNER_FROM - BANNER_STEP * (int) tm.count;
		if (by > BANNER_SHOWN)
			return 0;
		break;
	case 2:
		by = BANNER_REST;
		break;
	case 3:                                 /* shown and hidden every 4 frames */
		if ((tm.count / 4u) & 1u)
			return 0;
		by = BANNER_REST;
		break;
	default:                                /* 4: left hidden by the blink's end; 5 hidden */
		return 0;
	}
	*episode = g->card_option;
	*x = BANNER_X;
	*y = by;
	return 1;
}

static void ChooseStep(AaCtx *ctx, AaGlobals *g, AaTouch *t)
{
	unsigned d = t->depth;

	(void) ctx;
	switch (t->state_b3[d]) {
	case 0:
		Fade(g, 2, 2, SELECT_FADE_LAYERS);
		AaFrame_Fade2Start(g, 2, 1, 2, 8);      /* 0x0204B708 */
		if (AA_CASE_BANNER)
			AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		else
			SelectShow(g, 0);
		t->state_b3[d] = 1;
		tm.count = 0;
		return;
	case 1:
		if (++tm.count < SELECT_RISE)
			return;
		t->state_b3[d] = 2;
		tm.count = 0;
		return;
	case 2:
	case 4:
		if (++tm.count < SELECT_WAIT)
			return;
		t->state_b3[d]++;
		tm.count = 0;
		return;
	case 3:         /* the banner shown and hidden every 4 frames (AaTitle_Banner);
			   without it, the strip's plate blinks in its place */
		tm.count++;
		if (!AA_CASE_BANNER)
			SelectShow(g, (tm.count / 4u) & 1u ? AA_TITLE_MENU_BLINK : 0u);
		if (tm.count < SELECT_BLINK)
			return;
		t->state_b3[d] = 4;
		tm.count = 0;
		return;
	case 5:
		if (g->fade_kind != 0)
			return;
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		AaPort_TitleArt(AA_TITLE_ART_NONE);             /* sub_0201E164(.., 0xFFF) */
		Fade(g, 1, 1, BOOT_FADE_LAYERS);
		AaFrame_Fade2Start(g, 1, 1, 1, 0x1F);   /* 0x0204BA1C */
		StartPart(g, episode_part[g->card_option < AA_TITLE_EPISODES
		                          ? g->card_option : 0u]);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

// Mode 4, Continue (0x0204A86C; phases 0x020BBBC4). The backup's slot
// read (sub_02028388) gives the saved part; the touch screen's context
// shows its title (resident message 8 + part) or, with no save,
// message 7, "Load failed.", which any key takes back to the title.
// A section-end save restarts its part (sub_02049DEC, "not suspended");
// a suspended one (decision D24 B) goes on from the line: the cursor
// starts at 0 (row 0, "resume") and the choice jumps to state 13's
// sub-state 4 (g[8] = 0x0000040D), whose sub-state 8 reads the slot back.
// With a suspended game Up and Down choose between the DS's two rows,
// "From save point." (0) and "From chapter start." (1, the part from its
// start, sub_02049DEC's "suspended, row 1"); the strip shows their words.
#define CONTINUE_TITLE      8u          // resident message 8 + part
#define CONTINUE_FAILED     7u          // "Load failed."
#define CONTINUE_BLINK      20u
// b3 3, the plates turning in: delays 10 and 0x14, then four turns of
// 0x18 -- 24 frames before the input (0x0204A690-0x0204A768). And mode
// 4's way back (0x02049CA8-0x02049CDC): plate 0 edge-on and the panel
// back at 0x100, 32 frames of 8, after the first: 33.
#define CONTINUE_TURN_IN    24u
#define CONTINUE_BACK       33u
// The LOAD panel: in from 0x100, 12 a frame, until it would reach 0
// (0x0204A5BC); back out 8 a frame to 0x100 (0x02049CA8).
#define CONTINUE_PANEL_FROM 0x100
#define CONTINUE_PANEL_IN   12
#define CONTINUE_PANEL_OUT  8
// The slot read done (0x0204A55C, and 0x0204A5A4 after b3 10's rewrite).
#define CONTINUE_READ_EFFECT 0x31u

#define CONTINUE_TEXT_X 9
#define CONTINUE_TEXT_Y 0x36

// **Whether the LOAD panel is up, and where** (mode 4's frame routine
// draws conti2, 0x0204A86C), for the platform to draw it: from mode 4's
// first frame, off the screen at 0x100, sliding in, until the choice has
// blinked and the screen faded, or until mode 4's way back has slid it
// out again.
int AaTitle_ContinuePanel(const AaGlobals *g, int *x)
{
	const AaTouch *t = g->touch;
	unsigned d;

	if (!t)
		return 0;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (t->state[d] != AA_TS_TITLE || t->mode[d] != T_MODE_CONTINUE
	    || (t->phase[d] == 0 && t->state_b3[d] == 0) || t->phase[d] > 3u
	    || tm.panel_x >= CONTINUE_PANEL_FROM)
		return 0;
	*x = tm.panel_x;
	return 1;
}

// The settings screen is mode 1's phase 5.
int AaTitle_SettingsUp(const AaGlobals *g, unsigned *cursor)
{
	const AaTouch *t = g->touch;
	unsigned d;

	if (!t)
		return 0;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (t->state[d] != AA_TS_TITLE || t->mode[d] != T_MODE_MENU || t->phase[d] != 5u)
		return 0;
	*cursor = tm.setting;
	return 1;
}

static void ContinueMode(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	unsigned part = 0;

	switch (t->phase[d]) {
	case 0:         /* 0x0204A2EC: the slot read, the panel in */
		if (t->state_b3[d] == 0) {
			/* g[0x23] = 1 unless suspended (sub_0204A2EC [0]) */
			g->card_option = AaPort_SaveSuspended() ? 0u : 1u;
			tm.panel_x = CONTINUE_PANEL_FROM;       /* plate 2 at x 0x100 */
			t->state_b3[d] = 1;
			return;
		}
		if (t->state_b3[d] == 1) {
			// 0x0204A500: sub_02028388's read. A save gives its part; none
			// goes by b3 10, which rewrites the header (sub_02028634, not
			// ported: the port's slot is read, never repaired, here) and
			// then goes on as a read would, a frame later.
			tm.loaded = AaPort_SaveRead(&part, &g->progress) > 0;
			if (!tm.loaded) {
				t->state_b3[d] = 10;
				return;
			}
			g->section = (uint8_t) part;
		}
		if (t->state_b3[d] == 1 || t->state_b3[d] == 10) {
			AaSound_Effect(CONTINUE_READ_EFFECT);
			t->state_b3[d] = 2;
			return;
		}
		if (t->state_b3[d] == 2) {
			// 0x0204A5BC: the panel slides in; the frame it would reach
			// 0 it is put at 0 and the details start on it.
			tm.panel_x -= CONTINUE_PANEL_IN;
			if (tm.panel_x > 0)
				return;
			tm.panel_x = 0;
			if (tm.loaded) {                    /* sub_020287E0 */
				AaTitle_Message(ctx, g, CONTINUE_TITLE + g->section);
				t->state_b3[d] = 3;
				tm.count = 0;
			} else {
				AaTitle_Message(ctx, g, CONTINUE_FAILED);
				t->state_b3[d] = 4;
			}
			// 0x0204A638-0x0204A664: the details' origin on the LOAD
			// panel, (9, 0x36) in English, placed by sub_020243F0.
			ctx->margin = CONTINUE_TEXT_X;
			ctx->text_y = CONTINUE_TEXT_Y;
			AaPort_TextPlace(CONTINUE_TEXT_X, CONTINUE_TEXT_Y);
			return;
		}
		if (t->state_b3[d] == 3) {                  /* the plates turn in */
			// Up at once on the strip; the input waits for them
			// (CONTINUE_TURN_IN) -- taken at once until 2026-10-26.
			AaPort_TitleMenu(AA_TITLE_MENU_CONTINUE, g->card_option,
			                 AaPort_SaveSuspended() ? 2u : 1u);
			if (++tm.count < CONTINUE_TURN_IN)
				return;
			t->phase[d] = 1;
			return;
		}
		if (t->state_b3[d] == 5) {
			// "Load failed." answered (0x0204A770-0x0204A800): once the
			// fade out is done, game word 1 -- the title from its reset
			// -- and the touch record 01 at mode 0.
			if (g->fade_kind != 0)
				return;
			g->state = 1;
			g->sub_state = 0;
			g->state_b2 = g->state_b3 = 0;
			t->depth = 0;
			t->state[0] = AA_TS_TITLE;
			t->mode[0] = t->phase[0] = t->state_b3[0] = 0;
			return;
		}
		/* b3 4: "Load failed." halted, A or B: the effect, the script off,
		   both screens faded out (sub_02017E54(2, 0, 1, 0x1F)), b3 5 --
		   not back to the menu at once, as this was until 2026-10-26 */
		if ((ctx->flags & AA_CF_HALTED) && (pad->pressed & (AA_KEY_A | AA_KEY_B))) {
			AaSound_Effect(EFFECT_OK);
			g->script_on = 0;
			ctx->window_shown = 1;
			FadeP(g, 2, 0, 1, BOOT_FADE_LAYERS);
			AaFrame_Fade2Start(g, 2, 0, 1, 0x1F);   /* 0x0204A7D4 */
			t->state_b3[d] = 5;
		}
		return;
	case 1:         /* 0x0204A118: the input */
		// Up or Down chooses between the two rows -- "From save point."
		// and "From chapter start." -- only when the game is suspended
		// and the save exists (sub_02028798, sub_020287E0), and goes on
		// to A's test in the same frame.
		if ((pad->pressed & (AA_KEY_UP | AA_KEY_DOWN)) && AaPort_SaveSuspended() && tm.loaded) {
			AaSound_Effect(EFFECT_MOVE);
			g->card_option = (uint8_t) (1u - g->card_option);
			AaPort_TitleMenu(AA_TITLE_MENU_CONTINUE, g->card_option, 2u);
		}
		if (pad->pressed & AA_KEY_A) {
			AaSound_Effect(EFFECT_OK);
			t->phase[d] = 2;
			tm.count = 0;
		} else if (pad->pressed & AA_KEY_B) {
			AaSound_Effect(EFFECT_BACK);
			t->leaving = 1;
			t->phase[d] = 3;
			tm.count = 0;
		}
		return;
	case 2:         /* 0x02049DEC: the choice blinks, both fade out */
		tm.count++;
		if (tm.count <= CONTINUE_BLINK) {
			AaPort_TitleMenu(AA_TITLE_MENU_CONTINUE | ((tm.count - 1u) % 10u < 6u
			                 ? AA_TITLE_MENU_BLINK : 0u), g->card_option,
			                 AaPort_SaveSuspended() ? 2u : 1u);
			if (tm.count == CONTINUE_BLINK) {
				Fade(g, 2, 1, BOOT_FADE_LAYERS);
				AaFrame_Fade2Start(g, 2, 1, 1, 0x1F);   /* 0x02049F34 */
			}
			return;
		}
		if (g->fade_kind != 0)
			return;
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		AaTitle_Message(ctx, g, AA_TITLE_NO_MESSAGE);
		AaPort_TitleArt(AA_TITLE_ART_NONE);
		if (g->card_option == 0 && AaPort_SaveSuspended()) {
			/* suspended, row 0: g[8] = 0x0000040D, state 13 at
			   sub-state 4 -- the slot's globals replace these there */
			g->state = 13;
			g->sub_state = 4;
			g->state_b2 = 0;
			g->state_b3 = 0;
			t->state[0] = AA_TS_REST;
			return;
		}
		AaPort_SavePlaces(g);                       /* 0x022738AA -> +0x28C, +0x2AA */
		// The DS starts the second screen's fade alone here
		// (0x02049F98); the port's top screen is the one the part
		// shows, so it fades that in too.
		Fade(g, 1, 1, BOOT_FADE_LAYERS);
		AaFrame_Fade2Start(g, 1, 1, 1, 0x1F);
		StartPart(g, g->section);
		t->state[0] = AA_TS_REST;                   /* touch record 0 */
		return;
	case 3:         /* 0x02049BD0: back, cursor 1, mode 1 */
		// b3 0 takes the save's details down at once (0x02049C14), with
		// the panel; the port kept them up, panel-less, to the end.
		if (tm.count == 0)
			AaTitle_Message(ctx, g, AA_TITLE_NO_MESSAGE);
		// b3 1 moves the panel out from its second frame (0x02049CA8).
		tm.panel_x = (int) tm.count * CONTINUE_PANEL_OUT;
		if (tm.panel_x > CONTINUE_PANEL_FROM)
			tm.panel_x = CONTINUE_PANEL_FROM;
		if (++tm.count < CONTINUE_BACK)
			return;
		t->leaving = 0;
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		Goto(t, T_MODE_MENU, 0);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

// The touch screen's context, which the DS types the title's messages
// into: the port has one context and one box, and the title has no
// other use for them.
void AaTitle_Message(AaCtx *ctx, AaGlobals *g, unsigned message)
{
	if (message == AA_TITLE_NO_MESSAGE) {
		g->script_on = 0;
		ctx->window_shown = 0;
		AaPort_TextClear();
		// And the box its message put up: the DS's is the touch
		// screen's and goes with its context; the port's is the top
		// screen's, and stayed over the title after case 4's last
		// save question (the route's rc1\c4_4193).
		AaPort_WindowClear();
		return;
	}
	g->script_on = 1;
	ctx->window_shown = 1;
	AaVm_GoTo(ctx, g, message);
}

// -- the episode select's top screen, 0x0204ABF0 (decision D23, E) -------
//
// The block at globals + 0x24C: +1 the step, +4 the picture on show, +6 a
// hold. Phases 0 and 5 zero it (0 = the title's logo); phase 0 holds it
// for its first four frames.
#define TOP_SLIDE       (-0x18)         // scene +0x25: the art slides in
#define TOP_COURTHOUSE  0xE3u           // picture 6, the case in play
#define TOP_ART_BASE    0xCDu           // pictures 1-5 are 0xCD + n
#define TOP_FADE_LAYERS 0x08u           // sub_02017E54(k, 1, 2, 8): BG3 alone

// **The port's two switches on the top screen** (the user, perf20,
// 2026-10-04; DIFFERENCES.md, "The episode select"). AA_SELECT_ART_ALL:
// every case shows its own art, finished or not -- the courthouse the
// DS keeps for the case in play hides a reward from a player who, on
// this console, has met the game before. AA_SELECT_SCROLL_BY_HAND: the
// art comes up at rest instead of sliding down (24 lines a frame, a
// whole-view redraw each, which the console showed as a few coarse
// steps), and Up and Down scroll the tall picture while the plates
// stand, so its lower half, which the DS shows only as it slides by,
// can be looked at.
// AA_SELECT_ART_FIT (the user, 2026-10-12, in place of the scroll):
// the art is baked halved to the view's height, 128 x 192 between
// black bands at 176 colours (tools/aa_pack_util.py,
// FIT_HALF_PICTURES), so it stands at rest and does not slide or
// scroll. It and the pack go together.
#define TOP_ART_LAST    5u              // pictures 1-5 are the cases' art
#define TOP_SCROLL_STEP 4               // lines a frame while Up or Down is held
#define TOP_SCROLL_JUMP 48              // and on the press itself (a mouse click)

static struct {
	uint8_t step;                   // +1
	int16_t shown;                  // +4
	int16_t hold;                   // +6
} top;

static void TopReset(int hold)
{
	top.step = 0;
	top.shown = 0;
	top.hold = (int16_t) hold;
}

// sub_0204AF88: the picture the select wants on top. 0 (the logo) while
// it is going back to the menu; with every case done, the cursor's own
// art; otherwise the cursor's art if that case is finished, and the
// courthouse (6) for the one in play.
static unsigned TopWanted(const AaGlobals *g)
{
	const AaTouch *t = g->touch;

	if (t->phase[t->depth] == 4)
		return 0;
	if (AA_SELECT_ART_ALL || g->progress == 0x5F)
		return g->card_option + 1u;
	return AaTitle_Episodes(g) >= g->card_option + 2u ? g->card_option + 1u : 6u;
}

// Whether a case's art stands on the top screen with the plates at
// rest, for the strip's Up / Down hint and the scroll below.
int AaTitle_TopArt(const AaGlobals *g)
{
	const AaTouch *t = g->touch;

	return AA_SELECT_SCROLL_BY_HAND && t->state[t->depth] == AA_TS_TITLE
	       && t->mode[t->depth] == T_MODE_SELECT && t->phase[t->depth] == 1
	       && top.step == 0 && top.shown >= 1 && top.shown <= (int) TOP_ART_LAST;
}

static unsigned TopPicture(unsigned n)
{
	return n == 6u ? TOP_COURTHOUSE : TOP_ART_BASE + n;
}

// 0x0204ABF0, every frame of mode 3 after the phase: a change of picture
// fades the top out, loads the new one and shows it sliding in; back to 0
// puts the logo up again. The second screen's half of each fade
// (sub_02017AA8) and the display's +0xA4 bits are the touch screen's.
static void TitleTop(AaGlobals *g)
{
	AaTouch *t = g->touch;
	unsigned want;

	if (top.hold != 0)
		return;
	switch (top.step) {
	case 0:
		want = TopWanted(g);
		if ((unsigned) top.shown == want)
			return;
		top.shown = (int16_t) want;
		Fade(g, 2, 2, TOP_FADE_LAYERS);
		AaFrame_Fade2Start(g, 2, 1, 2, 8);      /* 0x0204AC94 */
		// 0 unpacks the logo (the port's is the closing card, already
		// in the pack); 1-6 load their picture, which the old one fades
		// out over: loaded onto the screen, the new art came up, went
		// out and came in again (the user, perf42).
		if (want != 0)
			AaPort_PictureLater(TopPicture(want));  /* sub_0201EC30 */
		top.step++;
		return;
	case 1:
		if (g->fade_kind != 0)
			return;
		want = TopWanted(g);
		if ((unsigned) top.shown != want)
			top.shown = (int16_t) want;
		if (top.shown == 0) {
			g->display->layer1_y = 8;       /* display +0x16 */
			g->scene->scroll_y = 0;         /* scene +0x1E */
			g->scene->scrolling = 0;        /* scene +0x16 */
			t->byte_698 = 0;
			top.step += 2;
			return;
		}
		g->display->flags |= AA_DF_LAYER_1;     /* +0x50 |= 0x800 */
		AaScene_PictureShow(g, TopPicture((unsigned) top.shown));   /* sub_0201E164 */
		AaScene_SetPicture(g->scene, TopPicture((unsigned) top.shown));
		t->byte_698 = 0;
		top.step++;
		return;
	case 2:
		if (AA_SELECT_SCROLL_BY_HAND || AA_SELECT_ART_FIT) {
			// At rest from the first frame: where the slide would end
			// (AaFrame_Scroll's top, scroll_y 0).
			g->scene->scrolling = 0;
			g->scene->scroll_y = 0;
		} else {
			g->scene->scrolling = 1;
			g->scene->scroll_dy = (int8_t) TOP_SLIDE;
		}
		Fade(g, 1, 2, TOP_FADE_LAYERS);
		AaFrame_Fade2Start(g, 1, 1, 2, 8);      /* 0x0204AE90 */
		top.step = 0;
		return;
	case 3:         /* the logo back (sub_020207D0, its two transfers) */
		g->scene->flags |= 8u;          /* scene +0x00 |= 8 */
		AaPort_TitleArt(AA_TITLE_ART_LOGO);
		t->byte_698 = 1;
		AaPort_TouchVram(0);
		AaPort_TouchVram(0xD);
		Fade(g, 1, 2, TOP_FADE_LAYERS);
		AaFrame_Fade2Start(g, 1, 1, 2, 8);      /* 0x0204AF30 */
		top.step = t->phase[t->depth] == 4 ? 4 : 0;
		return;
	default:        /* 4: stays */
		return;
	}
}

static void SelectPhase(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
static unsigned RevealTarget(unsigned part);

// Mode 3's frame (0x0204C440): the phase, then the top screen's picture.
static void SelectMode(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	SelectPhase(ctx, g, pad);
	if (g->touch->mode[g->touch->depth] == T_MODE_SELECT)
		TitleTop(g);
}

static void SelectPhase(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;
	unsigned count = AaTitle_Episodes(g);

	switch (t->phase[d]) {
	case 0:         /* 0x0204C0B8: the plates placed, then in */
		if (t->state_b3[d] == 0) {
			g->card_option = 0;
			TopReset(1);            /* the block zeroed, +6 = 1 */
			t->state_b3[d] = 1;
			tm.count = 0;
			return;
		}
		tm.count++;
		if (tm.count == SELECT_DELAY) {
			top.hold = 0;           /* after 4 frames, +6 = 0 */
			AaSound_Effect(EFFECT_ARRIVE);
		}
		if (tm.count < SELECT_SLIDE_IN)         /* the slide from b3 1's first frame */
			return;
		t->phase[d] = 1;
		SelectShow(g, 0);
		return;
	case 1:         /* 0x0204BEB8: the input */
		if (g->fade2_kind != 0)         /* 0x0204BED8 */
			return;
		// The port's scroll of the art (AA_SELECT_SCROLL_BY_HAND): a
		// jump on the press, then lines while held, between the
		// picture's top (0) and its bottom (AA_SCROLL_REST_Y).
		if (AaTitle_TopArt(g)
		    && ((pad->held | pad->pressed) & (AA_KEY_UP | AA_KEY_DOWN))) {
			unsigned keys = pad->held | pad->pressed;  // a click is a press alone
			int y = g->scene->scroll_y;
			int step = (pad->pressed & (AA_KEY_UP | AA_KEY_DOWN))
			           ? TOP_SCROLL_JUMP : TOP_SCROLL_STEP;

			y += (keys & AA_KEY_DOWN) ? step : -step;
			if (y < 0)
				y = 0;
			if (y > AA_SCROLL_REST_Y)
				y = AA_SCROLL_REST_Y;
			g->scene->scroll_y = (int16_t) y;
		}
		if (pad->pressed & AA_KEY_LEFT) {
			if (g->card_option != 0) {
				AaSound_Effect(EFFECT_SLIDE);
				g->card_option--;
				t->phase[d] = 2;
				tm.count = 0;
			}
		} else if (pad->pressed & AA_KEY_RIGHT) {
			if (g->card_option + 1u < count) {
				AaSound_Effect(EFFECT_SLIDE);
				g->card_option++;
				t->phase[d] = 2;
				tm.count = 0;
			}
		} else if (pad->pressed & AA_KEY_A) {
			AaSound_Effect(EFFECT_OK);
			t->phase[d] = 3;
			t->state_b3[d] = 0;
			tm.count = 0;
		} else if (pad->pressed & AA_KEY_B) {
			AaSound_Effect(EFFECT_BACK);
			t->phase[d] = 4;
			tm.count = 0;
			AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		}
		return;
	case 2:         /* 0x0204BACC: the slide to the next plate */
		if (++tm.count < SELECT_STEP)
			return;
		t->phase[d] = 1;
		SelectShow(g, 0);
		return;
	case 3:         /* 0x0204B60C: chosen */
		ChooseStep(ctx, g, t);
		return;
	case 4:         /* 0x0204B400: back to the title's menu */
		if (++tm.count < SELECT_BACK)
			return;
		g->card_option = 0;
		Goto(t, T_MODE_MENU, 0);
		return;
	case 5:         /* 0x0204AFEC: from the end of a case, at rest */
		if (t->state_b3[d] == 0) {
			g->card_option = (uint8_t) (count - 1u);
			// With every case offered the last plate is not the new
			// case: the one after the case just finished is.
			if (AA_ALL_EPISODES && RevealTarget(g->section) != 0u
			    && RevealTarget(g->section) < count)
				g->card_option = (uint8_t) RevealTarget(g->section);
			TopReset(0);                    /* the block zeroed, no hold */
			// The top black until the case's art comes (0x0204B254-
			// 0x0204B2CC), and the fade in quick: sub_02017E54(1, 0,
			// 4, 0x1F) (0x0204B2E8). The port put the logo up and faded
			// a step a frame until 2026-10-26.
			AaPort_TitleArt(AA_TITLE_ART_NONE);
			g->display->brightness2 = 0x10;         /* 0x0204B31C */
			FadeP(g, 1, 0, 4, BOOT_FADE_LAYERS);
			AaFrame_Fade2Start(g, 1, 0, 4, 0x1F);   /* 0x0204B334 */
			t->state_b3[d] = 1;
			return;
		}
		// b3 2 waits for the fade before the input (0x0204B350), then
		// the object pass on and the display's blend and brightness.
		if (g->fade_kind != 0)
			return;
		g->fade_kind = 0;                       /* 0x0204B37C: both screens' kinds 0 */
		g->fade2_kind = 0;
		g->byte37 |= 3;
		g->display->blend_control = 0xC8;
		g->display->brightness = 0x10;
		g->display->brightness2 = 0x10;         /* 0x0204B394 */
		// g[0x34] back to 0 (0x0204B3A4): the reveal is over. Kept, the
		// next case's every answer to the save question stopped the
		// music (src/aa_save.c, sub_02025788) until the power went off.
		g->reveal = 0;
		t->state_b3[d] = 0;
		t->phase[d] = 1;
		SelectShow(g, 0);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}

// -- mode 5, the case-end reveal (0x020497E4; phases 0x020BBB74) --------
//
// Request 0x31 at a case's end puts touch 01 here, at phase 0 after
// cases 1-3 and at phase 2 after case 4 (src/aa_touch_trial.c), while
// game state 11 shows the closing card. The carousel of episode plates
// walks from the first case to the new one, whose plate turns from
// "? ? ?" to its name; "A brand new Episode has been added." is typed
// once the window's slide stops; A, B, Select or Start takes the game to
// the save question (game state 10, 0x0102000A) and, after it, the
// episode select. notes\docs\menu.md reads every step; the plates'
// spacing and positions below are its numbers, stepped as the DS steps
// them so the walk takes the DS's frames. **Phase 2, the fifth case's
// announcement, is transcribed (RevealLast) but not run**: the port
// has no fifth case (RevealSkip, DIFFERENCES.md).
#define REVEAL_MESSAGE    5u            // resident 36: "A brand new Episode has been added."
#define REVEAL_NOW_X      0x128         // "now" at b3 1
#define REVEAL_ARRIVED_X  0x29          // a plate is centred once x < 0x29
#define REVEAL_SNAP_NOW   0x28
#define REVEAL_SNAP_NEXT  0xF9
#define REVEAL_SPACING    (REVEAL_SNAP_NEXT - REVEAL_SNAP_NOW)
#define REVEAL_FAST       6             // while the cursor is short of the target
#define REVEAL_FAST_LAST  12            // phase 2's
#define REVEAL_SLOW       3
#define REVEAL_TURN       3             // degrees a frame
#define REVEAL_WINDOW_IN  5u            // sub_0201B378(5, 8)
#define REVEAL_WINDOW_OUT 7u            // sub_0201B378(7, 8)
#define REVEAL_WINDOW_STEP 8
#define REVEAL_LOGO_FADE  0x20u         // +0xB9: 32 steps of the logo's palette
#define REVEAL_HOLD       0x3Cu         // phase 2's two waits
#define REVEAL_KEYS       (AA_KEY_A | AA_KEY_B | 0x0004u | AA_KEY_START)   /* & 0xF */
#define REVEAL_WORD       0x0102000Au   // game state 10, b2 2, b3 1
#define REVEAL_EFFECT_LAST  0x47u
#define REVEAL_EFFECT_TURNED 0x0Eu
#define REVEAL_TRACK_LAST 0x0Cu         // sub_020254E4(0, 0xC)
#define REVEAL_FADE_LAYERS 0x08u        // BG3, the logo's layer
#define REVEAL_TEXT_X     9             // 0x02049698: English's origin
#define REVEAL_TEXT_Y     0x3A
#define REVEAL_PANEL_X    24            // the panel's x at rest

static struct {
	int16_t now_x, next_x, angle;
	uint8_t target, named, fade, said;
	unsigned count;
} rv;

// b3 0's target by the part just reached: 1 -> 1, 5 -> 2, 0xB -> 3,
// 0x11 -> 4 (the new case's index), else 0.
static unsigned RevealTarget(unsigned part)
{
	switch (part) {
	case 0x01: return 1;
	case 0x05: return 2;
	case 0x0B: return 3;
	case 0x11: return 4;
	default:   return 0;
	}
}

static void RevealShow(const AaGlobals *g)
{
	AaPort_TitleMenu(AA_TITLE_MENU_REVEAL, g->card_option,
	                 g->card_option < rv.target || rv.named ? 1u : 0u);
}

// The walk (b3 2-4 of phase 0): all the plates slide left, `fast` a frame
// while the cursor is short of the target and 3 once it is on it; the
// first leg ends when "now" is centred (snapped to 0x28, "next" to
// 0xF9), each later one when "next" is (the plates rotate). 1 once the
// cursor's plate is centred on the target.
static int RevealWalk(AaGlobals *g, AaTouch *t, unsigned fast)
{
	unsigned d = t->depth;
	int speed = g->card_option < rv.target ? (int) fast : REVEAL_SLOW;

	switch (t->state_b3[d]) {
	case 2:
		rv.now_x = (int16_t) (rv.now_x - speed);
		if (rv.now_x < REVEAL_ARRIVED_X) {
			rv.now_x = REVEAL_SNAP_NOW;
			rv.next_x = REVEAL_SNAP_NEXT;
			t->state_b3[d] = 3;
		}
		return 0;
	case 3:
		if (g->card_option >= rv.target)
			return 1;
		g->card_option++;
		t->state_b3[d] = 4;
		return 0;
	case 4:
		rv.now_x = (int16_t) (rv.now_x - speed);
		rv.next_x = (int16_t) (rv.next_x - speed);
		if (rv.next_x < REVEAL_ARRIVED_X) {
			rv.now_x = rv.next_x;
			rv.next_x = (int16_t) (rv.now_x + REVEAL_SPACING);
			t->state_b3[d] = 3;
		}
		return 0;
	default:
		return 0;
	}
}

// The turn (b3 6-7): 3 degrees a frame; past 90 the name is loaded and
// the angle goes on from the far side (+ 180) to 360. 1 when square.
static int RevealTurn(void)
{
	rv.angle = (int16_t) (rv.angle + REVEAL_TURN);
	if (!rv.named && rv.angle > 90) {
		rv.named = 1;
		rv.angle = (int16_t) (rv.angle + 180);
	}
	if (rv.named && rv.angle >= 360) {
		rv.angle = 0;
		return 1;
	}
	return 0;
}

// The routine's tail, every frame of phases 0 and 2: the window's slide
// stepped (sub_0201AD88) and, on the frame it stops, message 5.
static void RevealTail(AaCtx *ctx, AaGlobals *g)
{
	AaScreen *rec = g->screen;

	if (rec->step == 0)
		return;
	AaScreen_Step(g, rec);
	if (rec->step != 0 || rv.said)
		return;
	rv.said = 1;
	ctx->message = (uint16_t) AA_TITLE_NO_MESSAGE;  /* +0x4A = 0xFFFF */
	AaTitle_Message(ctx, g, REVEAL_MESSAGE);
	// 0x02049698-0x02049718: the line's origin on the panel, (9, 0x3A)
	// in English, placed by sub_020243F0. At the default (9, 0x86) it
	// sat below the panel.
	ctx->margin = REVEAL_TEXT_X;
	ctx->text_y = REVEAL_TEXT_Y;
	AaPort_TextPlace(REVEAL_TEXT_X, REVEAL_TEXT_Y);
}

// **Where the panel is**, for the platform to draw it: the window of
// sub_0201B378(5, 8) sliding in from the right a cell a frame until it
// rests at x 24, and (7, 8) taking it out to the left the same way
// (0x0201B04C, 0x0201AE50) -- the ring index the slide steps is the
// number of cells moved. 0 while it is not up.
int AaTitle_Panel(const AaGlobals *g, int *x)
{
	const AaTouch *t = g->touch;
	const AaScreen *rec = g->screen;
	unsigned d;

	if (!t || !rec || !g->reveal)
		return 0;
	d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;
	if (t->state[d] != AA_TS_TITLE || t->mode[d] != T_MODE_REVEAL || !rec->twin)
		return 0;
	if (rec->slide == 1) {                  /* in: rests at the ring's end, 0x21 */
		*x = REVEAL_PANEL_X + 8 * (0x21 - rec->ring);
		return 1;
	}
	// Out: from the in's 0x21 the first step wraps the ring to 0.
	if (rec->slide == 3 && rec->step != 0) {
		*x = REVEAL_PANEL_X - 8 * (rec->ring >= 0x20 ? 0 : rec->ring + 1);
		return 1;
	}
	return 0;
}

static void RevealStart(AaGlobals *g)
{
	g->card_option = 0;
	rv.target = (uint8_t) RevealTarget(g->section);
	rv.now_x = REVEAL_NOW_X;
	rv.next_x = REVEAL_NOW_X + REVEAL_SPACING;
	rv.angle = 0;
	rv.named = 0;
	rv.said = 0;
	rv.count = 0;
}

// Phase 0 (0x02048ED8): cases 1-3.
static void RevealCase(AaCtx *ctx, AaGlobals *g, AaTouch *t)
{
	unsigned d = t->depth;

	switch (t->state_b3[d]) {
	case 0:         /* g[0x34] = 1; the title's top block; the window */
		g->reveal = 1;
		RevealStart(g);
		/* /data.bin 0x01A807D4 and 0x01A807B4, the title's top screen:
		   the port's closing card is that logo already */
		AaPort_TextClear();                     /* 0x020D5580 cleared */
		AaScreen_SlideStart(g->screen, REVEAL_WINDOW_IN, REVEAL_WINDOW_STEP);
		t->state_b3[d] = 1;
		break;
	case 1:         /* the plates placed, the six epi_* loaded */
		t->state_b3[d] = 2;
		break;
	case 2: case 3: case 4:
		if (RevealWalk(g, t, REVEAL_FAST))
			t->state_b3[d] = 5;
		break;
	case 5:         /* the window's slide stopped: the turn */
		if (g->screen->step == 0) {
			rv.angle = 0;
			t->state_b3[d] = 6;
		}
		break;
	case 6: case 7:
		if (RevealTurn())
			t->state_b3[d] = 8;
		break;
	default:        /* 8 */
		t->phase[d] = 1;
		t->state_b3[d] = 0;
		break;
	}
	RevealTail(ctx, g);
}

// Phase 2 (0x02048198): case 4's end. The same carousel, walked at 12,
// with the music and the fades read there; b3 is the port's count of
// the steps in the order docs\menu.md gives them. sub_02022328(0xC),
// sub_0202327C(0xC) and sub_02021440 (by their arguments the fifth
// case's fanfare) are unread and not called.
static void FadeTop(AaGlobals *g, unsigned kind, unsigned period)
{
	g->fade_kind = (uint16_t) kind;
	g->fade_period = (uint8_t) period;
	g->fade_step = 1;
	g->fade_counter = 0;
	g->fade_layers = REVEAL_FADE_LAYERS;
	AaPort_Fade(kind, REVEAL_FADE_LAYERS);
}

static void RevealLast(AaCtx *ctx, AaGlobals *g, AaTouch *t)
{
	unsigned d = t->depth;

	switch (t->state_b3[d]) {
	case 0:
		g->reveal = 2;
		RevealStart(g);
		AaSound_Effect(REVEAL_EFFECT_LAST);
		AaSound_MusicStop(g->sound);            /* sub_02025788 */
		FadeTop(g, 2, 2);                       /* sub_02017E54(2, 2, 1, 8) */
		t->state_b3[d] = 2;
		break;
	case 2: case 3: case 4:
		if (RevealWalk(g, t, REVEAL_FAST_LAST)) {
			rv.count = REVEAL_HOLD;
			t->state_b3[d] = 5;
		}
		break;
	case 5:         /* 60 frames at the target */
		if (rv.count && --rv.count)
			break;
		t->state_b3[d] = 6;
		break;
	case 6:
		if (!RevealTurn())
			break;
		AaFrame_Fade2Start(g, 3, 1, 8, 0x1F);   /* 0x02048944 */
		AaSound_Effect(REVEAL_EFFECT_TURNED);
		AaSound_Music(g->sound, 0, REVEAL_TRACK_LAST);  /* sub_020254E4(0, 0xC) */
		rv.count = REVEAL_HOLD;
		t->state_b3[d] = 7;
		break;
	case 7:         /* 60 frames; the logo in; the window */
		if (rv.count && --rv.count)
			break;
		AaPort_TitleArt(AA_TITLE_ART_LOGO);
		FadeTop(g, 1, 2);                       /* sub_02017E54(1, 2, 1, 8) */
		AaScreen_SlideStart(g->screen, REVEAL_WINDOW_IN, REVEAL_WINDOW_STEP);
		t->state_b3[d] = 8;
		break;
	default:        /* 8: once the message is up, phase 3 */
		if (rv.said) {
			t->phase[d] = 3;
			t->state_b3[d] = 0;
		}
		break;
	}
	RevealTail(ctx, g);
}

// Phases 1 and 3 (0x02048C70, 0x02047F30; the same 576 bytes).
static void RevealLeave(AaCtx *ctx, AaGlobals *g, const AaPad *pad, AaTouch *t)
{
	unsigned d = t->depth;

	switch (t->state_b3[d]) {
	case 0:         /* once typed: A, B, Select or Start */
		if (!(ctx->flags & AA_CF_HALTED) || !(pad->pressed & REVEAL_KEYS))
			return;
		AaSound_Effect(EFFECT_OK);
		/* the slot RAM's part (+0x6D) = g[0x69]: the port's slot is
		   written from g->section itself (src/aa_save.c) */
		g->script_on = 0;
		ctx->window_shown = 0;
		AaScreen_SlideStart(g->screen, REVEAL_WINDOW_OUT, REVEAL_WINDOW_STEP);
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		rv.fade = REVEAL_LOGO_FADE;
		t->state_b3[d] = 1;
		return;
	case 1:         /* the logo's palette, 32 steps; the window away */
		// 0x02048D98: the window slides while it is up, and with it
		// gone and +0xB9 at 0 the phase moves on; either way the logo
		// takes +0xB9's level and +0xB9 then steps down -- sepia to
		// colour in 33 frames, the last at level 0.
		if (g->screen->step != 0)
			AaScreen_Step(g, g->screen);
		else if (rv.fade == 0)
			t->state_b3[d] = 2;
		AaPort_LogoLevel(rv.fade);              /* sub_0201C288, 0x02048DF4 */
		if (rv.fade)
			rv.fade--;
		return;
	case 2:
		t->state_b3[d] = 3;
		return;
	case 3:
		g->state = (uint8_t) REVEAL_WORD;
		g->sub_state = (uint8_t) (REVEAL_WORD >> 8);
		g->state_b2 = (uint8_t) (REVEAL_WORD >> 16);
		g->state_b3 = (uint8_t) (REVEAL_WORD >> 24);
		t->state_b3[d] = 4;
		return;
	default:        /* 4: state 10's request 0x22 -- 0F in this record */
		if (t->request != 0x22u)
			return;
		t->state[d] = AA_TS_MENU;
		t->mode[d] = 0;
		t->phase[d] = 0;
		t->state_b3[d] = 0;
		return;
	}
}

// **Phase 2 is not run** (DIFFERENCES.md, "After case 4, no
// announcement"): the DS's last reveal walks to the fifth case's plate
// and announces it, and the port has no fifth case to offer.
// AA_REVEAL_LAST 1 runs the transcription instead, for a comparison
// against the DS; it is not a player's switch. The port's phase 2 does
// what phase 2's start does (the music stopped, g[0x34] = 2 for the
// save question's own stop), holds the closing card's logo three
// seconds, and then leaves the way a key press leaves phase 3 -- with
// no window to take out and no message said. With AA_ALL_EPISODES the
// same hold stands in for phase 0 after cases 1-3 (`last` 0), and does
// what phase 0's start does: g[0x34] = 1, the music left playing
// (0x020497E4's phase 0 stops nothing).
#ifndef AA_REVEAL_LAST
#define AA_REVEAL_LAST 0
#endif

static void RevealSkip(AaCtx *ctx, AaGlobals *g, AaTouch *t, int last)
{
	unsigned d = t->depth;

	switch (t->state_b3[d]) {
	case 0:
		g->reveal = last ? 2 : 1;
		RevealStart(g);
		if (last)
			AaSound_MusicStop(g->sound);    /* sub_02025788 */
		// No window slides in, so none is up: the record's slide left
		// by the part card's panel would have AaTitle_Panel draw it,
		// empty, over the fading logo (screenshots\route\c4p16b_1292).
		g->screen->slide = 0;
		g->screen->step = 0;
		rv.count = REVEAL_HOLD * 3u;            /* the logo alone, three seconds */
		t->state_b3[d] = 1;
		break;
	case 1:
		if (rv.count && --rv.count)
			break;
		g->script_on = 0;
		ctx->window_shown = 0;
		AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
		rv.fade = REVEAL_LOGO_FADE;
		t->phase[d] = 3;
		t->state_b3[d] = 1;             /* RevealLeave: the logo's fade, then the question */
		break;
	default:
		break;
	}
}

static void RevealMode(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:
		if (AA_ALL_EPISODES) {
			RevealSkip(ctx, g, t, 0);    /* nothing new to announce */
			return;
		}
		RevealCase(ctx, g, t);
		break;
	case 2:
		if (AA_REVEAL_LAST) {
			RevealLast(ctx, g, t);
			break;
		}
		RevealSkip(ctx, g, t, 1);
		return;
	case 1:
	case 3:
		RevealLeave(ctx, g, pad, t);
		return;
	default:
		g->state_trap = 1;
		return;
	}
	RevealShow(g);
}

void AaTouch_State01(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (t->mode[d]) {
	case T_MODE_LOAD:       /* 0x0204D960 */
		if (t->phase[d] == 0) {
			t->request = 0;
			t->busy_word = 0;
			g->card_option = (uint8_t) (AaPort_SaveExists() ? 1 : 0);
			t->phase[d] = 1;
		} else {
			Goto(t, T_MODE_MENU, 0);
		}
		return;
	case T_MODE_MENU:
		MenuMode(g, pad);
		return;
	case T_MODE_SELECT:
		SelectMode(ctx, g, pad);
		return;
	case T_MODE_CONTINUE:
		ContinueMode(ctx, g, pad);
		return;
	case T_MODE_REVEAL:
		RevealMode(ctx, g, pad);
		return;
	default:
		g->state_trap = 1;
		return;
	}
}
