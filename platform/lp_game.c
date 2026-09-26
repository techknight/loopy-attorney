// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game loop on the Loopy: boot as the DS does (game state 0, the
// CAPCOM logo, the title, the episode select; src/aa_title.c) and run the
// original's frame from there, with the game's own states, screens and
// script.
//
// The frame is the ARM9 main loop's tail (0x02000E40-0x02000F20,
// notes\docs\frame.md "The order of a frame"), in its order:
//
//   sub_0202513C   the script, then its sprites        (AaVm_Frame)
//   sub_0201C5EC   the window's slide                  (AaFrame_Window)
//   sub_02030290   the item icon window                (AaFrame_IconWindow)
//   sub_0202FBE4   (untraced, counted nowhere: it moves nothing the port
//                  models)
//   sub_02019490   the shake, then the game state      (AaFrame_Shake,
//                                                       AaState_Run)
//   sub_0203C250   the touch machine's frame           (AaTouch_Frame)
//   sub_02020B1C   the object pass                     (AaAnim_Pass)
//   sub_0201F110   the scene's frame: the pan          (AaFrame_Scroll)
//   sub_02017ADC   the fade                            (AaFrame_Fade)
//   sub_02016F04   the palette effect                  (AaFrame_PaletteFx)
//
// and one branch: **when the script has asked for a picture** (the scene's
// +0x14, `scene->picture_changed`, set by opcodes 1B and 4D) the loop runs
// none of the script, the game state, the objects or the fades that frame
// and calls the picture loader instead (sub_0201EE94 at 0x02000ED8, over
// as many frames as its transfers take); only the touch machine runs.
// The port's loader is AaPort_Background, which unpacks the whole picture
// in one call, so the pause is one long frame where the DS had several
// short ones (DIFFERENCES.md, "Loading pauses").
//
// What is still a stand-in is marked **stand-in** below, with the reason;
// each goes when what it stands for is ported. The trap tally on the
// status strip (platform/lp_port.c) counts everything the game asked for
// that this backend does not do yet, and the strip reads zero for a path
// that is whole.
//

#include <stdint.h>
#include <string.h>

#include "aa_anim.h"
#include "aa_render.h"
#include "aa_screen.h"
#include "aa_sound.h"
#include "aa_vm.h"
#include "aa_state.h"
#include "aa_touch.h"
#include "aa_element.h"
#include "aa_move.h"
#include "aa_inflate.h"
#include "aa_script_data.h"
#include "aa_title.h"
#include "aa_gen/aa_script_gen.h"
#include "aa_ops_gen.h"

#include "lp_anim.h"
#include "lp_clock.h"
#include "lp_trace.h"
#include "lp_fade.h"
#include "lp_icon.h"
#include "lp_layer2.h"
#include "lp_choice.h"
#include "lp_cursor.h"
#include "lp_game.h"
#include "lp_menu.h"
#include "lp_mouse.h"
#include "lp_record.h"
#include "lp_scene.h"
#include "lp_sprite.h"
#include "lp_strip.h"
#include "lp_text.h"
#include "lp_window.h"
#include "lp_port.h"
#include "lp_video.h"

// For a capture: a part to boot straight into, past the title -- game
// state 13 with the part in the globals, as the probe's start_game.lua
// does. -1, the default, boots the title.
#ifndef LP_GAME_PART
#define LP_GAME_PART (-1)
#endif


// For an unattended capture: every this many frames, A is pressed for the
// player whenever the touch machine is idle (0 is off, the default, and
// the pad is the player's). It reaches the trial's later screens without
// a key script; a cross-examination loops under it, which is where a
// capture of one wants to land anyway.
#ifndef LP_GAME_AUTO
#define LP_GAME_AUTO 0
#endif

// For a capture of the save's questions, which a key script cannot time:
// LP_GAME_ERASE holds B and R for the first frames, as a player holding
// them at power-on does (the erase prompt, game state 14); and
// LP_GAME_START_AT presses Start on every frame from that frame on, in
// the talk state, until the question has come up once (game state 10):
// the talk state takes it on the first frame of a wait that A has not
// already ended.
// Both 0, the default, leave the pad to the player.
#ifndef LP_GAME_ERASE
#define LP_GAME_ERASE 0
#endif
#ifndef LP_GAME_START_AT
#define LP_GAME_START_AT 0
#endif
// For a capture of the case-end reveal: boot where request 0x31 leaves
// the game after the case whose next part this is (1, 5, 0xB; 0 is off)
// -- game state 11, the closing card, with touch state 01 at mode 5,
// phase 0 -- as if that case had just been won.
#ifndef LP_GAME_REVEAL
#define LP_GAME_REVEAL 0
#endif
// For a capture of leaving a choice (src/aa_touch_choice.c): at the first
// choice at rest, Start, then B at the question, then R, then B at the
// record, each screen held a few seconds so a timed capture sees it; then
// LP_GAME_AUTO goes on. A key the game refuses (the talk state takes
// them only in a wait) is given up after CHOICE_AWAY_TRIES frames.
// 0, the default, leaves the pad to the player.
#ifndef LP_GAME_CHOICE_AWAY
#define LP_GAME_CHOICE_AWAY 0
#endif
#define CHOICE_AWAY_TRIES 240u
#define CHOICE_AWAY_HOLD  300u
#define CHOICE_AWAY_DONE  7u

// A request no screen answers is dropped after this many frames unchanged
// and counted, rather than holding AaTouch_Busy() for ever (host/walk.c
// does the same).
#define REQUEST_LIMIT 240u

static AaCtx ctx;
static AaGlobals g;
static AaPad pad;
static AaTouch touch;
static AaElements elements;
static AaMove move_list;
static AaSound sound;
static AaScene scene;
static AaSlide slide;
static AaDisplay display;
static AaObject objects[AA_OBJECTS];
// The court record's block: the lists and the screen are one object
// (sub_02031AE8 seeds rec + 0x18 and rec + 0x38, state7_sub6 reads them
// back; notes\docs\frame.md).
static AaScreen screen;

static unsigned step_ms, step_ms_max;
static unsigned frames_run, traps_stepped, states_wanted, choices_taken;
static unsigned request_age, request_last, requests_dropped;
static int unpack_error;

unsigned LP_GameFrames(void) { return frames_run; }
unsigned LP_GameStepMS(void) { return step_ms; }
unsigned LP_GameStepPeak(void) { return step_ms_max; }
unsigned LP_GameTrapsStepped(void) { return traps_stepped; }
unsigned LP_GameStatesWanted(void) { return states_wanted; }
unsigned LP_GameRequestsDropped(void) { return requests_dropped; }
unsigned LP_GameChoices(void) { return choices_taken; }
const AaCtx *LP_GameCtx(void) { return &ctx; }
const AaGlobals *LP_GameGlobals(void) { return &g; }
int LP_GameUnpackError(void) { return unpack_error; }

// LP_GAME_CHOICE_AWAY's steps: 0, 3 and 6 wait for the choice at rest (3
// and 6 hold it there); 1 and 4 press Start or R until the game state
// changes; 2 and 5 hold the question or the record, then press B until it
// has gone. 7 is done.
static unsigned choice_away, choice_away_frames;
static int choice_away_seen;

static int ChoiceAtRest(void)
{
	unsigned d = touch.depth;

	return touch.state[d] == AA_TS_CHOICE && touch.mode[d] == 2 && !AaTouch_Busy(&touch)
	       && LP_ChoiceUp();
}

static void ChoiceAway(AaPad *p)
{
	unsigned top = touch.state[touch.depth];
	unsigned want;

	choice_away_frames++;
	switch (choice_away) {
	case 0:
	case 3:
	case 6:
		if (!ChoiceAtRest()) {
			choice_away_frames = 0;
			return;
		}
		if (choice_away != 0 && choice_away_frames < CHOICE_AWAY_HOLD)
			return;
		choice_away = choice_away == 6 ? CHOICE_AWAY_DONE : choice_away + 1;
		choice_away_frames = 0;
		return;
	case 1:
	case 4:
		want = choice_away == 1 ? 10u : 7u;
		if (g.state == want || choice_away_frames > CHOICE_AWAY_TRIES) {
			choice_away = g.state == want ? choice_away + 1 : choice_away + 2;
			choice_away_frames = 0;
			choice_away_seen = 0;
			return;
		}
		p->pressed |= choice_away == 1 ? AA_KEY_START : AA_KEY_R;
		return;
	case 2:
	case 5:
		want = choice_away == 2 ? AA_TS_MENU : AA_TS_RECORD;
		if (top != want) {
			if (choice_away_seen) {
				choice_away++;
				choice_away_frames = 0;
			}
			return;
		}
		if (!choice_away_seen) {
			choice_away_seen = 1;
			choice_away_frames = 0;
		}
		if (choice_away_frames >= CHOICE_AWAY_HOLD && choice_away_frames % 60u == 0u)
			p->pressed |= AA_KEY_B;
		return;
	default:
		return;
	}
}

void LP_GameInit(void)
{
	unpack_error = 0;
	// The resident section (the parts' cards, the save prompt, "Load
	// failed."; tools/aa_script_gen.py) is open from the start; the
	// part's own section is opened by AaPort_SceneText when the part's
	// set-up asks for it (sub_020251E8; platform/lp_port.c).
	if (!AaScript_Open(0, AA_SCRIPT_RESIDENT)) {
		unpack_error = AA_INFLATE_ERR_DATA;
		return;
	}
	LP_AnimReset();

	memset(&ctx, 0, sizeof ctx);
	memset(&g, 0, sizeof g);
	AaRecord_Clear(&screen);
	sound.state = AA_MUS_STOP_PENDING;
	sound.track = AA_NO_TRACK;
	AaTouch_Reset(&touch);
	g.touch = &touch;
	g.elements = &elements;
	g.move = &move_list;
	g.sound = &sound;
	g.record = &screen;
	g.screen = &screen;
	AaScene_Clear(&scene);
	g.scene = &scene;
	g.slide = &slide;
	g.display = &display;
	g.objects = objects;
	g.character = &objects[AA_OBJECT_CHARACTER];
	g.rng = AA_RNG_SEED;
	g.lives = 5;

	// **The boot: game state 0** (src/aa_title.c; notes\docs\title.md):
	// the CAPCOM logo, the title, New Game or Continue, the episode
	// select, and the part the player chose. LP_GAME_PART names a part to
	// go straight to instead, for a capture: game state 13, sub-state 0,
	// the part in the globals -- its card comes up and A takes the part
	// table's state (the resume path, notes\docs\frame.md).
	if (LP_GAME_REVEAL) {
		g.section = (uint8_t) LP_GAME_REVEAL;
		g.progress = (uint8_t) ((LP_GAME_REVEAL == 1 ? 2u : LP_GAME_REVEAL == 5 ? 3u : 4u) << 4);
		g.state = 11;
		g.state_b3 = (uint8_t) (LP_GAME_REVEAL == 1 ? 1u : LP_GAME_REVEAL == 5 ? 2u : 3u);
	} else if (LP_GAME_PART >= 0) {
		g.section = (uint8_t) LP_GAME_PART;
		g.state = 13;
	} else {
		g.section = 0;
		g.state = 0;
	}
	g.sub_state = 0;
	g.script_on = 0;
	touch.state[0] = 0;
	if (LP_GAME_REVEAL) {
		touch.state[0] = AA_TS_TITLE;
		touch.mode[0] = 5;
		touch.busy_byte = 2;
	}

	ctx.message = 0xFFFF;
	// The typing speed is the script's own: every message starts at 3
	// (MessageStart, src/aa_vm.c) and opcode 0B moves it. There is no
	// player setting on the DS to stand in for.
	AaPort_TextClear();
	AaPort_TextPlace(9, 0x86);

	// The screen starts black: 13's [1] fades the card in from it, and
	// the scene set-ups end by writing the same brightness = 0x10
	// (platform/lp_fade.c takes it from here). **The palette in hand is
	// the one to fade towards**: the fade composes from its snapshot,
	// and the first frame applies brightness 0x10 before any fade call
	// has taken one -- so the boot's colours went black for good on
	// 2026-09-24 (the strip, the dialogue, every picture). The harness
	// never met this because its init starts a fade itself.
	display.brightness = 0x10;
	display.blend_control = 0x1F | 0xC0;
	LP_FadeResync();
}

// The lists the mouse moves through (decision D1): where each one's
// cursor is, read live from the game.
static unsigned ChoiceCurrent(const void *arg)
{
	return ((const AaCtx *) arg)->selection;
}

static unsigned MenuCurrent(const void *arg)
{
	const AaGlobals *gg = (const AaGlobals *) arg;
	const AaTouch *t = gg->touch;
	unsigned top = t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0u];

	return top == AA_TS_TALK ? gg->menu_cursor : (gg->move ? gg->move->cursor : 0u);
}

static unsigned RecordCurrent(const void *arg)
{
	const AaListCursor *c = &((const AaTouch *) arg)->cursor;

	return c->profiles ? c->profile_col : c->col;
}

// How many of the game's frames the next step runs before it draws
// (LP_GameCatchUp).
static unsigned catch_up = 1;

void LP_GameCatchUp(unsigned frames)
{
	catch_up = frames ? frames : 1u;
}

// One frame of the game's logic, in the loop's own order.
static void Logic(unsigned held, unsigned pressed)
{
	// The title's New Game and Continue: the DS stacks them and toggles
	// on Up or Down; the strip sets them side by side, so Left and
	// Right toggle too (DIFFERENCES.md, the title).
	if (LP_StripTitleWhat() == AA_TITLE_MENU_NEW
	    && (pressed & (AA_KEY_LEFT | AA_KEY_RIGHT)))
		pressed |= AA_KEY_DOWN;
	g.frames = frames_run;
	pad.held = (uint16_t) held;
	pad.pressed = (uint16_t) pressed;
	if (LP_GAME_ERASE && frames_run < 4u)
		pad.held |= AA_KEY_B | AA_KEY_R;
	if (LP_GAME_START_AT) {
		static int asked;

		if (g.state == 10)
			asked = 1;
		if (!asked && g.state == 3 && frames_run >= (unsigned) LP_GAME_START_AT)
			pad.pressed |= AA_KEY_START;
	}
	if (LP_GAME_CHOICE_AWAY)
		ChoiceAway(&pad);
	if (LP_GAME_AUTO && (frames_run % (unsigned) (LP_GAME_AUTO + 0)) == 0u
	    && !AaTouch_Busy(&touch)
	    && !(LP_GAME_CHOICE_AWAY && choice_away != 0u && choice_away < CHOICE_AWAY_DONE)) {
		// A choice goes round its answers, one more each time one is
		// confirmed, so an unattended run gets past a question whose
		// first answer is wrong (the judge's, in case 1) instead of
		// looping on it. Down moves the choice's cursor (opcodes 08/09).
		static unsigned auto_choices;

		if (LP_ChoiceUp()) {
			unsigned options = ctx.token == 0x08u ? 2u : 3u;

			if (ctx.selection != auto_choices % options) {
				pad.pressed |= AA_KEY_DOWN;
			} else {
				pad.pressed |= AA_KEY_A;
				auto_choices++;
			}
		} else {
			pad.pressed |= AA_KEY_A;
		}
	}

	// **The mouse as the stylus's cursor** (decision D1): on the two
	// screens whose cursor the DS puts under the pen -- Examine and the
	// trial's evidence examine -- the cursor goes where the pointer is
	// while it is over the view; the screens' own clamps and easing
	// follow as for the pad.
	if (LP_MouseOn() && LP_MouseY() < AA_VIEW_H) {
		unsigned d = touch.depth < AA_TOUCH_DEPTH ? touch.depth : 0u;
		unsigned top = touch.state[d];

		if ((top == AA_TS_EXAMINE && touch.mode[d] == 2)
		    || (top == AA_TS_XEXAM && touch.mode[d] == 3)) {
			touch.scr[d].cursor_x = (int16_t) LP_MouseX();
			touch.scr[d].cursor_y = (int16_t) LP_MouseY();
		}
	}

	if (scene.picture_changed) {
		// 0x02000EA8-0x02000F0C: the loader's frame. The original's
		// sub_0201EE94 spreads the picture's transfers over several
		// frames with +0x14 counting them; the port's loader takes the
		// whole picture in one, and the frame is as long as it is.
		AaPort_Background(scene.picture);
		// And the view placed in the same frame: the DS's loop calls
		// sub_0201D3D4 at 0x02000E9C as the loader ends, whose tall and
		// wide branches set the start scroll, so no frame shows a
		// picture at (0, 0). Placed only by the next frame's scroll,
		// the intro's statue showed its top for a frame (the user).
		LP_SceneScroll(scene.scroll_x, scene.scroll_y);
		scene.picture_changed = 0;
		AaTouch_Frame(&ctx, &g, &pad);          // sub_0203C250, always
	} else {
		AaVm_Frame(&ctx, &g, &pad);             // sub_0202513C

		// **stand-in**: an opcode, or a sub-command of mode 0x62,
		// this port has no handler for is stepped over and counted,
		// as host/walk.c steps it; the tally on the strip shows it.
		if (ctx.trap_op == AA_TRAP_MODE && ctx.mode == 0x62) {
			if ((ctx.mode_hi & 0x0F) == 1)
				ctx.pc += 3;
			ctx.mode_hi = (uint8_t) (ctx.mode_hi & 0xF0);
			ctx.mode = 0x63;
			ctx.trap_op = 0;
			traps_stepped++;
			LP_PortTrap(LP_TRAP_OPCODE);
		} else if (ctx.trap_op == AA_TRAP_MODE) {
			// A state function the VM hands over to and the port has
			// not got: nothing steps it. It shows on the strip, and
			// the script stays where it is.
			ctx.trap_op = 0;
			LP_PortTrap(LP_TRAP_OPCODE);
		} else if (ctx.trap_op) {
			unsigned op = ctx.trap_op - 1u;

			ctx.pc += aa_op_words[op & 0x7Fu];
			ctx.trap_op = 0;
			traps_stepped++;
			LP_PortTrap(LP_TRAP_OPCODE);
		}

		// **A picture the script has just asked for loads in this same
		// frame**, in place of the window, the state, the pass and the
		// scene's frame: the DS's loop starts sub_0201EE94 at 0x02000EB8
		// in the frame opcode 1B ran and skips the rest (0x02000EE8).
		// A frame later, as the port had it, the new character stood
		// on the old picture for a frame at every cut (the user).
		if (scene.picture_changed) {
			AaPort_Background(scene.picture);
			LP_SceneScroll(scene.scroll_x, scene.scroll_y);
			scene.picture_changed = 0;
			AaTouch_Frame(&ctx, &g, &pad);  // sub_0203C250, always
			goto loaded;
		}
		AaFrame_Window(&ctx, &g);               // sub_0201C5EC
		AaFrame_IconWindow(&ctx, &g);           // sub_02030290
		AaFrame_Shake(&g);                      // sub_02019490's head
		LP_SceneShake(g.shake_dx, g.shake_dy);
		AaState_Run(&ctx, &g, &pad);            // sub_02019490's dispatch
		// **stand-in**: a game state this port has no code for is
		// handed straight back in the talk state and counted, as the
		// harness and the walker do (game states 0, 1, 2, 10's menu
		// and 14 are Phase E's; 12 the title's).
		if (g.state_trap) {
			g.state_trap = 0;
			states_wanted++;
			LP_PortTrap(LP_TRAP_STATE);
			g.state = 3;
			g.sub_state = 1;
			g.state_b2 = 0;
			g.state_b3 = 0;
			g.script_on = 1;
		}
		AaFrame_SlideStep(&ctx, &g);            // sub_02017E88, sub_02019490's tail
		AaTouch_Frame(&ctx, &g, &pad);          // sub_0203C250
		AaAnim_Frame(&g);                       // sub_02020B1C
		AaFrame_Scroll(&g);                     // sub_0201F110's tail
		LP_SceneScroll(g.scene->scroll_x, g.scene->scroll_y);
	LP_SceneSlideFrame(&ctx, &g);   // sub_0201F110's head: the strip under a slide
		AaFrame_Fade(&g);                       // sub_02017ADC
		AaFrame_PaletteFx(&g);                  // sub_02016F04
	}
loaded:

	// The choice's confirm: opcode 08/09 raises request 8 on the
	// player's A, the platform's answer screen plays its confirm and
	// then the resolve pops the choice screen, as sub_0203A070's steps
	// do (platform/lp_choice.c, D13).
	if (touch.request == 8) {
		LP_ChoiceConfirm(ctx.selection);
		if (LP_ChoiceStep()) {
			touch.request = 0;
			LP_ChoiceClose();
			AaVm_ChoiceResolve(&ctx, &g);
			choices_taken++;
		}
	} else if (touch.request != 0) {
		if (touch.request == request_last && ++request_age > REQUEST_LIMIT) {
			requests_dropped++;
			LP_PortTrap(LP_TRAP_REQUEST);
			touch.request = 0;
			request_age = 0;
		}
	}
	if (touch.request != request_last)
		request_age = 0;
	request_last = touch.request;
	frames_run++;
}

// The game's frames due, then the port's drawing, in the DS's layer
// order, and the palette last.
//
// **The game runs at the DS's rate even when the drawing cannot.** A
// frame that took two fields to draw is followed by two frames of logic,
// the pad's presses in the first: the text types, the characters move
// and the gavel falls on the DS's clock, and only the pictures come
// less often. Drawn a frame a step, everything ran at half speed on the
// console whenever a frame missed a field (the user, 2026-09-26).
void LP_GameStep(unsigned held, unsigned pressed)
{
	uint32_t began;
	unsigned k;

	if (unpack_error)
		return;
	began = LP_ClockMS();
#ifdef LP_LOADTRACE
	LP_TraceSplit(0);
#endif
	LP_TextStepBegin();
	for (k = 0; k < catch_up && !unpack_error; ++k)
		Logic(held, k ? 0u : pressed);
	catch_up = 1;
	// The frame's clear came before the logic. If the logic changed the
	// backdrop -- a picture loaded, the slide strip moved, the view
	// scrolled -- the surface still holds the old one, now read through
	// the new picture's palette: clear again, or that frame goes out
	// (the "weird" background at every cut, the user).
	if (LP_FbOwesAll())
		LP_FbClear();
#ifdef LP_LOADTRACE
	LP_TraceSplit(1);
#endif

	// -- the port's drawing, in the DS's layer order -------------------
	// The mouse's targets are the ones drawn from here (the strip's
	// follow, platform/lp_main.c).
	LP_MouseBegin();
	// The backdrop is in the framebuffer already (LP_FbClear put it
	// back); the objects go over it, then layer 2 (the gavel's burst,
	// an overlay), the choice's answers, the court record or the
	// pop-up (the whole view, D12), the investigation's menus, the
	// dialogue box, the Examine cursor.
	// Under a question (the save's, the erase's) the top is blank to the
	// box (AaPort_MenuScreen): nothing of the scene is drawn.
	if (!LP_MenuBlank()) {
		LP_AnimDraw(&g);
		LP_SpriteDrawUnder();   // OBJ priority 3: under BG2 and the box
		LP_Layer2Draw(&display);
	}
#ifdef LP_LOADTRACE
	LP_TraceSplit(2);
#endif
	if (ctx.token == 0x08u || ctx.token == 0x09u)
		LP_ChoiceOpen(&ctx, &g);
	// The answers are shown while the choice screen's plates are at
	// rest: not under the save question, nor while they slide away to
	// the court record and back (src/aa_touch_choice.c).
	if (LP_ChoiceUp() && !LP_MenuBlank() && !AaChoice_Away(&touch))
		LP_ChoiceDraw(ctx.selection);
	if (LP_PopupUp(&g))
		LP_PopupDraw(&g);
	else if (LP_RecordUp(&g))
		LP_RecordDraw(&g);
	else
		LP_RecordAway();
	if (LP_MenuUp())
		LP_MenuDraw(LP_MenuSelected());
	// The mouse's targets on what was just drawn.
	if (LP_ChoiceUp() && !AaChoice_Away(&touch))
		LP_ChoiceTargets(LP_MouseList(ChoiceCurrent, &ctx, AA_KEY_UP, AA_KEY_DOWN, 0));
	if (LP_MenuUp())
		LP_MenuTargets(LP_MouseList(MenuCurrent, &g, AA_KEY_UP, AA_KEY_DOWN, 0));
	if (LP_RecordUp(&g))
		LP_RecordTargets(&g, LP_MouseList(RecordCurrent, &touch, AA_KEY_LEFT,
		                                  AA_KEY_RIGHT, 0));
	LP_WindowDraw(&display);
	// The item icon window, on the same layer -- and not under the save
	// question, whose sub-state 1 (0x02027958) hides every OAM entry and
	// clears the maps the box and the icon are on.
	if (!LP_MenuBlank())
		LP_IconDraw();
#ifdef LP_LOADTRACE
	LP_TraceSplit(3);
#endif
	// The interface sprites at OBJ priorities 0-2 and the verdict's
	// letters are above every BG on the DS -- above the box (the
	// caption's bracket sits on it) and below the text, which is OAM
	// 0-23 (platform/lp_text.c blits it after the step). The ones at
	// priority 3 went in above, under the box.
	if (!LP_MenuBlank()) {
		LP_SpriteDraw();
		LP_VerdictDraw();
		LP_CursorDraw(&g);
	}
	LP_MenuSync(&g);
	LP_RecordSync(&g);
	// The fade the core stepped, on the palette: last, after every other
	// palette writer this frame (the Loopy has no brightness register).
	LP_FadeApply(&display);
#ifdef LP_LOADTRACE
	LP_TraceSplit(4);
#endif

	LP_TextStepEnd();
	LP_TextMark();
	step_ms = (unsigned) (LP_ClockMS() - began);
	// A picture's load is one long frame (above); the peak is for what
	// an ordinary frame costs.
	if (step_ms > step_ms_max && step_ms < 100u)
		step_ms_max = step_ms;
}
