// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// SCENE=message: the game's real script, run by the game's real VM, on
// the Loopy.
//
// Everything before this drew a string the bring-up ROM chose. This runs
// **src/aa_vm.c over the cartridge's own script bytes**, and whatever
// reaches the screen arrives through AaPort_Glyph because the VM put it
// there. The set-up mirrors host/walk.c, which is the arrangement the
// walker has been exercising all along -- the same stand-ins, for the
// same reasons, each marked below.
//
// Two sections are **opened**: 0, the resident one, and the part being
// played. Those are the two the VM wants (`aahost walk RESIDENT
// SECTION`). Nothing is unpacked here: src/aa_script_data.c keeps each
// section's table in ROM and two 32 KB chunks of its body in a window,
// and a chunk arrives when a message in it is first asked for.
//
// **Most of what the VM asks for is not answered yet.** platform/lp_port.c
// counts every unanswered call rather than failing, so this runs to its
// frame limit and the trap tally says what a scene would still need. The
// text path is the part that is real.
//

#include <stdint.h>
#include <string.h>

#include "aa_anim.h"
#include "aa_render.h"
#include "aa_screen.h"                  // AA_VIEW_H, for the record's clear
#include "aa_sound.h"
#include "aa_vm.h"
#include "aa_state.h"
#include "aa_touch.h"
#include "aa_element.h"
#include "aa_move.h"
#include "aa_inflate.h"
#include "aa_script_data.h"
#include "aa_gen/aa_script_gen.h"
#include "aa_ops_gen.h"
#include "aa_pack.h"

#include "lp_anim.h"
#include "lp_clock.h"
#include "lp_fade.h"
#include "lp_input.h"
#include "lp_icon.h"
#include "lp_layer2.h"
#include "lp_choice.h"
#include "lp_cursor.h"
#include "lp_menu.h"
#include "lp_record.h"
#include "lp_scene.h"
#include "lp_sprite.h"
#include "lp_text.h"
#include "lp_window.h"
#include "lp_port.h"
#include "lp_video.h"

#ifndef LP_MESSAGE_SECTION
#define LP_MESSAGE_SECTION 1
#endif
#ifndef LP_MESSAGE_FIRST
#define LP_MESSAGE_FIRST 0x80
#endif
#ifndef LP_MESSAGE_FADE_PERIOD
#define LP_MESSAGE_FADE_PERIOD 1
#endif
// Open the court record as soon as the scene is up, for a capture.
//
// The record is offered only when the game offers it -- `AA_GF1_BIT4` is
// set right through the opening of case 1, and even in the trial the
// window is the handful of frames a message waits in -- so photographing
// it by playing to a moment that offers it costs a run per attempt and
// usually misses. This is the same kind of switch as LP_MESSAGE_AUTO: it
// does not change what the record *does*, only when it is entered, and
// the state it enters is the one `state3_sub1`'s key would have set.
#ifndef LP_MESSAGE_RECORD
#define LP_MESSAGE_RECORD 0
#endif
// The level the scene fades in from: 0x10 is black, which is what
// state3_sub0 does. A photograph of a fade wants it part way.
#ifndef LP_MESSAGE_FADE_FROM
#define LP_MESSAGE_FADE_FROM 0x10
#endif
// The background this ROM stands the scene on. Starting in the middle of a
// section means the opcode that asked for the picture has already gone by,
// so without this the scene is black -- and an effect that works *on* the
// picture (the answer banner's dim) cannot be seen at all. 0xFFF is the
// game's own "no picture", which is what the opening of case 1 really is.
#ifndef LP_MESSAGE_PICTURE
#define LP_MESSAGE_PICTURE 0xFFF
#endif
// The typing speed of the first message, an index into aa_text_speed
// (src/aa_text.c). 3 is the game's own (MessageStart sets it for every
// message; opcode 0B moves it); 1 is quick, for a capture that has to
// get to a later moment.
#ifndef LP_MESSAGE_SPEED
#define LP_MESSAGE_SPEED 3
#endif
// Frames to leave a choice standing before this ROM takes the first
// answer. On the original the player decides, and the answer banner --
// with the scene dimmed behind it -- stays up until they do; taking the
// answer in the frame it is offered means the whole effect is over in
// twenty-five frames and no capture can land in it. Same purpose as
// LP_MESSAGE_FADE_PERIOD, and it changes nothing else: 0 is the walker's
// behaviour, which is what an unattended run wants.
#ifndef LP_MESSAGE_CHOICE_HOLD
#define LP_MESSAGE_CHOICE_HOLD 0
#endif
// Whether to let **the scene's own set-up** run (game state 3 sub-state 0,
// src/aa_state.c) instead of this file's stand-ins. It goes to message
// 0x80, which is where every scene begins, so it is right whenever this
// ROM is starting a scene and wrong whenever it has been pointed at a
// later message for a capture. Hence: on unless LP_MESSAGE_FIRST has been
// moved.
#ifndef LP_MESSAGE_SCENE_START
#define LP_MESSAGE_SCENE_START (LP_MESSAGE_FIRST == 0x80)
#endif
// Frames to wait, **while the script is waiting for the player**, before
// this ROM presses A itself. 0 is off, which is the default: the pad is
// the player's.
//
// It exists because scripts\capture.ps1 runs its keys to completion
// before it takes a shot, so an unattended capture cannot reach anything
// more than a few messages in -- the gavel's first blow is most of a
// title card away.
//
// **It is not host/walk.c's mash, and the difference matters.** The
// walker presses A every other frame regardless, which clears the canvas
// the frame after the text reaches it and makes the screen look dead; it
// would also answer a cross-examination's press before the statement it
// was meant to press on. This waits for AA_CF_IN_WAIT -- the flag the
// wait-for-the-player opcode itself sets -- so it presses exactly where a
// player would be asked to, and only then.
#ifndef LP_MESSAGE_AUTO
#define LP_MESSAGE_AUTO 0
#endif
// A every this many idle frames, for an unattended capture through a
// stretch of dialogue (the game ROM has the same as LP_GAME_AUTO).
#ifndef LP_MESSAGE_AUTOA
#define LP_MESSAGE_AUTOA 0
#endif
// **Put one of the investigation's menus on screen**, for a capture: 1
// the Talk screen's topics, 2 the Move screen's places, 0 off. The
// labels are the pack's own first few, taken by number, because this
// ROM has no investigation to get a real list from -- the point is the
// art, the layout and the selected one's palette, all of which are the
// original's whether the list is or not.
//
// The same kind of switch as LP_MESSAGE_RECORD: it changes when a
// screen is entered and nothing about what it does.
#ifndef LP_MESSAGE_MENU
#define LP_MESSAGE_MENU 0
#endif
#ifndef LP_MESSAGE_MENU_COUNT
#define LP_MESSAGE_MENU_COUNT 4
#endif
#ifndef LP_MESSAGE_MENU_PICK
#define LP_MESSAGE_MENU_PICK 1
#endif
// **Start in the investigation** instead of the trial: game state 4
// from its sub-state 0 (src/aa_invest.c), which is the section's own
// entry -- the rooms, the first room's tree, message 0x80, the fade --
// so every stand-in below that the scene's set-up makes unnecessary
// is skipped the same way LP_MESSAGE_SCENE_START skips it. The touch
// machine starts at rest (state 00), which is what turns the state's
// request into the command menu. LP_MESSAGE_SECTION picks the part:
// 1 is case 2's first investigation.
#ifndef LP_MESSAGE_INVEST
#define LP_MESSAGE_INVEST 0
#endif
#define SCENE_SETUP (LP_MESSAGE_SCENE_START || LP_MESSAGE_INVEST)
// **Hold B for the first N frames, as a player who has read it all**,
// for a capture that has to get past a long conversation. B is the
// game's own fast-forward, which the wait opcode honours while it is
// held -- but only through a message the player has read before
// (AA_CF_SKIP_OK, set at every go-to from the read marks, src/aa_vm.c).
// So this holds B and keeps that flag up for the first N frames: every
// opcode still runs and nothing is stepped over, the way a second
// playthrough skips its opening. 0 is off.
#ifndef LP_MESSAGE_SKIP
#define LP_MESSAGE_SKIP 0
#endif
// **And run that stretch faster than the screen**: while the skip is
// on, platform/lp_main.c steps this many VM frames per display frame,
// so a two-minute opening is reached in a few seconds of emulator
// time. The game sees the same frames in the same order; only the
// presents between them are skipped. 1 is real time.
#ifndef LP_MESSAGE_RUSH
#define LP_MESSAGE_RUSH 8
#endif
// **Drive the investigation's screens from inside the ROM**, for a
// capture: a hex constant read a nibble at a time from the low end,
// each nibble one step --
//
//     1  Examine     4  Present     at the command menu: the cursor put
//     2  Move        5  L           on the plate and A the next frame
//     3  Talk                       (5 is the pan's key)
//     6  A on the Move or Talk list once it is idle: the first entry
//     7  R at the menu: the court record
//     8  A   9  Right   A  B   B  R   C  X   on an idle record screen
//     D  Examine's cursor put at LP_MESSAGE_CURSOR and A
//     E  Down on the Move or Talk list once it is idle
//     0  the end
//
// So 0x562 is "open Move, take the place, then pan". Every press is the
// one the player would make, made by the ROM, because arrow keys sent
// by scripts/capture.ps1 reach the emulator only while held for
// seconds. A step at the menu waits for the menu to be
// idle, and thirty frames pass between steps so one menu is not asked
// twice.
// **An item added to the court record** once the scene has seeded it,
// for a capture of a screen only that item reaches (the Check's pages
// are item 26's, which case 2's first day never holds). 0 off. The
// same kind of switch as the others: where the record is entered and
// what it does are untouched.
#ifndef LP_MESSAGE_ITEM
#define LP_MESSAGE_ITEM 0
#endif
#ifndef LP_MESSAGE_SEQ
#define LP_MESSAGE_SEQ 0
#endif
// Step D's cursor: x << 8 | y in screen coordinates, put into Examine's
// cursor the way the pen would, then A. 0 is the screen's centre.
#ifndef LP_MESSAGE_CURSOR
#define LP_MESSAGE_CURSOR 0x8060
#endif

// **The two whole-section buffers are gone.** They were 177,328 and
// 95,134 -- 272,462 bytes, 56% of this ROM's RAM -- and the VM never
// wanted more than one message at a time out of them. src/aa_script_data.c
// keeps each section's table in ROM and two chunks of its body in a
// window, which is 131,072 for both sections and frees 141,390.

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
// The block game states 7 and 8 share -- the court record's screen and
// the "added to the court record" pop-up are one mechanism
// (notes\docs\frame.md), so one record serves both. **And the lists live
// in it too**: sub_02031AE8 seeds rec + 0x18 and rec + 0x38 in the same
// block state7_sub6 reads them back out of, so `record` and `screen`
// name the one object.
static AaScreen screen;

// How far it got, for the report, and what a frame costs. The cost is
// worth having on screen: the port redraws every live object every frame
// -- LP_FbClear() puts the backdrop back under them -- and
// notes\docs\render.md says plainly that this will not stay affordable.
static unsigned step_ms, step_ms_max;
static unsigned frames_run, messages_seen, traps_stepped;
static unsigned seq_pos, seq_wait;
static unsigned states_wanted, choices_taken, choice_held;
static unsigned request_age, request_last, requests_dropped;
static unsigned auto_held;
static int unpack_error;

unsigned LP_MessageStepMS(void) { return step_ms; }
unsigned LP_MessageStepPeak(void) { return step_ms_max; }
unsigned LP_MessageFrames(void) { return frames_run; }
int LP_MessageSkipping(void) { return LP_MESSAGE_SKIP && frames_run < LP_MESSAGE_SKIP; }
// Several VM frames a present is only honest while nothing on the
// view moves a frame at a time: the pop-up's panel does, and eight
// composes of it between two clears left its edges behind
// (m6-popup-sheet.png, 2026-09-23), so the rush stands down while it
// is up.
unsigned LP_MessageRush(void) { return LP_PopupUp(&g) ? 1u : LP_MESSAGE_RUSH; }
unsigned LP_MessageMessages(void) { return messages_seen; }
unsigned LP_MessageTrapsStepped(void) { return traps_stepped; }
unsigned LP_MessageStatesWanted(void) { return states_wanted; }
unsigned LP_MessageChoices(void) { return choices_taken; }
unsigned LP_MessageSeq(void) { return seq_pos | seq_wait << 8; }
int LP_MessageUnpackError(void) { return unpack_error; }
unsigned LP_MessageWhere(void) { return ctx.message; }
unsigned LP_MessageFlags(void) { return ctx.flags; }
unsigned LP_MessageState(void) { return (unsigned) g.state * 16u + g.sub_state; }
unsigned LP_MessageLine(void) { return ctx.line; }
unsigned LP_MessagePen(void) { return ctx.pen_x; }
// The strip reads the game's own state to decide what it offers
// (platform/lp_strip.c), so it needs these two -- const, because
// an instrument that could write them would stop being one.
const AaCtx *LP_MessageCtx(void) { return &ctx; }
const AaGlobals *LP_MessageGlobals(void) { return &g; }

void LP_MessageInit(void)
{
	unsigned i;

	unpack_error = 0;
	// Nothing is unpacked here any more: opening a section points its
	// slot at the table in ROM, and a chunk of the body arrives when a
	// message in it is first asked for.
	if (!AaScript_Open(0, AA_SCRIPT_RESIDENT) ||
	    !AaScript_Open(1, LP_MESSAGE_SECTION)) {
		unpack_error = AA_INFLATE_ERR_DATA;
		return;
	}

	// The part's text is in hand, which is half of what a scene's set-up
	// asks for (AaPort_SceneText, platform/lp_port.c).
	LP_PortSectionLoaded(LP_MESSAGE_SECTION);

	// The pairs come out of the cartridge now (platform/lp_anim.c); the
	// stand-in blob that stood here -- one looping frame with no pieces
	// -- is gone with the trap it existed for.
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
	scene.picture = LP_MESSAGE_PICTURE;
	// Loaded in the first step, at the point in the frame the scene code
	// would have done it (below), not here.
	scene.picture_changed = (LP_MESSAGE_PICTURE != 0xFFF);
	g.scene = &scene;
	g.slide = &slide;
	g.display = &display;
	g.objects = objects;
	g.character = &objects[AA_OBJECT_CHARACTER];
	g.rng = AA_RNG_SEED;
	g.lives = 5;
	g.section = LP_MESSAGE_SECTION;
	// One stand-in host/walk.c uses too: byte37 switches the object
	// pass on. The touch machine starts at rest; the scene's set-up
	// makes the request that brings its screens up, and a ROM pointed
	// at a later message makes it here in the set-up's place.
	g.byte37 = 1;
	touch.state[0] = 0;
	if (!SCENE_SETUP) {
		// Pointed at a later message, the ROM has skipped opcode 74's
		// request 05 in message 0x81, which is what brings the text
		// screen (02) up through state 1B; without it the wait opcode
		// took no A at all (2026-09-24). So the machine starts as 1B
		// at mode 1 with that request in hand, which is where the
		// scene's own 0x42 would have left it a frame later.
		touch.state[0] = AA_TS_REST2;
		touch.mode[0] = 1;
		AaTouch_Request(&touch, 0x05, g.lives);
		// And the text's inks, which the scene's font set-up would
		// have put on the palette (sub_020251E8; lp_window.c).
		LP_WindowTextPalette();
	}

	// **State 3, and which sub-state.** Sub-state 0 is the scene's own
	// set-up (src/aa_state.c), which is real now: it clears the OAM,
	// builds the text layer, seeds the court record from the part's own
	// list, goes to message 0x80 and fades in -- so when this ROM starts
	// where a scene starts, every stand-in below is the original's own
	// work instead and is skipped.
	//
	// Starting anywhere else is for a capture that has to reach a later
	// moment, and there the set-up cannot run: it would go to 0x80 and
	// undo the point of asking.
	g.state = LP_MESSAGE_INVEST ? 4 : 3;
	g.sub_state = SCENE_SETUP ? 0 : 1;

	ctx.message = 0xFFFF;
	if (!SCENE_SETUP) {
		g.script_on = 1;
		AaVm_GoTo(&ctx, &g, LP_MESSAGE_FIRST);
	}
	// **The first message's typing speed.** The delay a glyph waits is
	// aa_text_speed[ctx.speed] (src/aa_text.c). The game's is 3, set
	// by every message's start and moved by opcode 0B; this ROM starts
	// mid-section, so LP_MESSAGE_SPEED lets a capture hurry the first
	// message along. (It was 5 and called the player's setting once;
	// the DS has no such setting.)
	ctx.speed = LP_MESSAGE_SPEED;
	ctx.speed_saved = ctx.speed;
	AaPort_TextClear();
	AaPort_TextPlace(9, 0x86);
	// The window is up, because this ROM starts in the middle of a scene:
	// on the original the script's own opcode 1C mode 0 puts it there, and
	// jumping straight to a message skips it. The same kind of stand-in as
	// the game state above, and it goes when state 3 sub-state 0 runs.
	//
	// `window_shown` goes with it, and not only for tidiness: **opcode 0E
	// only asks for a name tag when the window is shown** (src/aa_vm.c),
	// so a zeroed context means the speaker's tag never appears -- which
	// is exactly how it looked before this line.
	//
	// **And it stands in for all of opcode 1C mode 0, not three fifths of
	// it** (src/aa_vm.c, Op1C). That opcode sets `window_shown`, places
	// the name tag, sets `AA_DF_TEXT_LAYER`, zeroes `text_scroll_y` and
	// shows the window; this had the first and the last. The missing flag
	// is the one platform/lp_window.c gates the box on, so every ROM
	// pointed at a later message ran with **no dialogue box at all** --
	// which is how D13 came to be built and photographed against a layout
	// that had no box in it, and how the collision D14 fixes went unseen
	// (DIFFERENCES.md, "The dialogue box rises with the question").
	if (!SCENE_SETUP) {
		ctx.window_shown = 1;
		display.flags |= AA_DF_TEXT_LAYER;
		display.text_scroll_y = 0;
		AaPort_WindowShow();
	}

	// And the scene fades in, which is how `state3_sub0` ends:
	// `sub_02017E54(1, 1, 1, 0x1F)` -- kind 1, a step of one every frame,
	// over all the layers -- with the screen starting black. The core
	// steps it (AaFrame_Fade) and platform/lp_fade.c puts it on the
	// palette, so this exercises the whole path from the first frame.
	//
	// The **screen starting black** is set either way, because the set-up
	// ends by writing the same `brightness = 0x10` and the palette would
	// otherwise be whatever the boot left. What only the stand-in does is
	// *start* the fade -- and with it LP_MESSAGE_FADE_PERIOD, which slows
	// it for a photograph. The set-up's own fade runs at the original's
	// one step a frame, which is right: a build that wants a slow fade is
	// a build pointed at a later message, and that is the same build
	// LP_MESSAGE_SCENE_START is off in.
	display.brightness = LP_MESSAGE_FADE_FROM;
	display.blend_control = 0x1F | 0xC0;
	if (!SCENE_SETUP) {
		g.fade_kind = 1;
		g.fade_period = LP_MESSAGE_FADE_PERIOD;
		g.fade_step = 1;
		g.fade_counter = 0;
		g.fade_layers = 0x1F;
		AaPort_Fade(1, 0x1F);
	}
}

// One frame of the VM. Traps are stepped over exactly as the walker steps
// them, so an opcode this backend cannot answer costs a word count rather
// than the run.
void LP_MessageStep(unsigned held, unsigned pressed)
{
	uint32_t began;

	if (unpack_error)
		return;
	began = LP_ClockMS();

	// **The pad is the player's, not a mash.** host/walk.c presses A
	// every other frame because it is a coverage walk and wants to blow
	// through everything; copying that here meant the wait opcode cleared
	// the canvas the frame after the text reached it (src/aa_vm.c: the
	// wait clears column, pen and line and calls AaPort_TextClear the
	// moment `pad->pressed & AA_KEY_A`). So the text typed and vanished,
	// thousands of glyphs at a time, and the screen looked dead.
	LP_TextStepBegin();
	g.frames = frames_run;
	pad.held = held;
	pad.pressed = pressed;
	// (Not on a Move or Talk list, so a capture can look at one.)
	if (LP_MESSAGE_AUTOA && (frames_run % (unsigned) (LP_MESSAGE_AUTOA + 0)) == 0u
	    && !AaTouch_Busy(&touch) && touch.state[touch.depth] != AA_TS_MOVE
	    && touch.state[touch.depth] != AA_TS_TALK)
		pad.pressed |= AA_KEY_A;
	if (LP_MESSAGE_SKIP && frames_run < LP_MESSAGE_SKIP) {
		pad.held |= AA_KEY_B;
		ctx.flags |= AA_CF_SKIP_OK;
	}
	if (LP_MESSAGE_ITEM && (screen.evidence_count != 0 || !SCENE_SETUP)
	    && screen.evidence_count < AA_RECORD_SLOTS
	    && AaRecord_Find(&screen, 0, LP_MESSAGE_ITEM) < 0)
		screen.evidence[screen.evidence_count++] = (uint8_t) LP_MESSAGE_ITEM;
	if (LP_MESSAGE_SEQ) {
		unsigned step = (unsigned) (((unsigned long long) LP_MESSAGE_SEQ >> (4u * seq_pos)) & 15u);
		unsigned kind = touch.state[touch.depth], mode = touch.mode[touch.depth];
		int menu_idle = kind == AA_TS_PANEL && mode == 4 && !AaTouch_Busy(&touch)
		                && g.state == 4 && g.sub_state == 1;
		int list_idle = (kind == AA_TS_MOVE || kind == AA_TS_TALK) && mode == 2
		                && !AaTouch_Busy(&touch);
		int examine_idle = kind == AA_TS_EXAMINE && mode == 2 && !AaTouch_Busy(&touch);
		int record_idle = (((kind == AA_TS_RECORD && mode == 2)
		                    || (kind == AA_TS_DETAIL && mode == 1))
		                   && touch.phase[touch.depth] == 0
		                   && !AaTouch_Busy(&touch))
		                  || (kind == AA_TS_DETAIL && mode == 4
		                      && touch.phase[touch.depth] == 3);

		if (seq_wait)
			seq_wait--;
		else if (step >= 1u && step <= 4u && menu_idle) {
			if (g.ui_bytea != step - 1u) {
				g.ui_bytea = (uint8_t) (step - 1u);
			} else {
				pad.pressed |= AA_KEY_A;
				seq_pos++;
				seq_wait = 30;
			}
		} else if (step == 5u && menu_idle) {
			pad.pressed |= AA_KEY_L;
			seq_pos++;
			seq_wait = 30;
		} else if (step == 6u && list_idle) {
			pad.pressed |= AA_KEY_A;
			seq_pos++;
			seq_wait = 30;
		} else if (step == 14u && list_idle) {
			pad.pressed |= AA_KEY_DOWN;
			seq_pos++;
			seq_wait = 30;
		} else if (step == 7u && menu_idle) {
			pad.pressed |= AA_KEY_R;        /* the court record */
			seq_pos++;
			seq_wait = 30;
		} else if (step == 13u && examine_idle) {
			// D: the cursor put where LP_MESSAGE_CURSOR says, as the
			// pen would put it, and A: an examine at that spot.
			touch.scr[touch.depth].cursor_x = (int16_t) (LP_MESSAGE_CURSOR >> 8);
			touch.scr[touch.depth].cursor_y = (int16_t) (LP_MESSAGE_CURSOR & 0xFFu);
			pad.pressed |= AA_KEY_A;
			seq_pos++;
			seq_wait = 30;
		} else if (step >= 8u && step <= 12u && record_idle) {
			// 8 A (open the item), 9 Right, 0xA B, 0xB R (the tab),
			// 0xC X (present), on whichever record screen is idle.
			static const uint16_t keys[5] = {
				AA_KEY_A, AA_KEY_RIGHT, AA_KEY_B, AA_KEY_R, AA_KEY_X
			};

			pad.pressed |= keys[step - 8u];
			seq_pos++;
			seq_wait = 40;
		}
	}
	// The pop-up's forced show ends on a *press* of A or B (the list's
	// mode 6, phase 3), which a held B (LP_MESSAGE_SKIP) never is: an
	// unattended capture presses it here, once the phase is reached.
	if (LP_MESSAGE_AUTO && touch.state[touch.depth] == AA_TS_RECORD
	    && touch.mode[touch.depth] == 6 && touch.phase[touch.depth] == 3
	    && (frames_run % 16u) == 0)
		pad.pressed |= AA_KEY_A;
	AaVm_Frame(&ctx, &g, &pad);     /* sub_0202513C: the script, then its sprites */

	if (ctx.trap_op) {
		unsigned op = ctx.trap_op - 1u;

		ctx.pc += aa_op_words[op & 0x7Fu];
		ctx.trap_op = 0;
		traps_stepped++;
	}

	// **The rest of the frame, in the loop's own order** (docs\frame.md).
	// Leaving these out was why a first attempt ran 182 frames and typed
	// nothing: the script had halted on a wait, and it is the window and
	// the game state that move a wait on -- AaVm_Run alone only gets as
	// far as the first one.
	AaFrame_Window(&ctx, &g);
	AaFrame_IconWindow(&ctx, &g);
	AaFrame_Shake(&g);
	LP_SceneShake(g.shake_dx, g.shake_dy);
	AaFrame_SlideStep(&ctx, &g);
	// The script asks for a background with opcode 1B or 4D and the
	// scene's set-up is what loads it (docs\frame.md, state 3 sub-state
	// 0); this ROM does not run that state, so the load happens here, at
	// the point in the frame the original would have done it -- before
	// the object pass, which draws over it.
	if (scene.picture_changed) {
		AaPort_Background(scene.picture);
		scene.picture_changed = 0;
	}
	AaAnim_Frame(&g);
	// The core has moved every object on; drawing them is the host's
	// (src/aa_anim.h). Into the framebuffer, over the backdrop the clear
	// has just put back -- then the dialogue box over them, which is the
	// order the DS's layers have it in.
	LP_PopupBanks(&g);              // before the objects are given theirs
	LP_AnimExtraBanks(LP_RecordUp(&g) || LP_PopupUp(&g) ? 0u : 2u);
	// The record's art was the backdrop: the room back once it has gone
	// (platform/lp_game.c), and nothing of the scene drawn under it.
	LP_FadeDimHold(LP_RecordView(&g) || AaRecord_CheckUp(&g));
	if (LP_SceneLent() && !LP_RecordView(&g) && !AaRecord_CheckUp(&g)) {
		LP_SceneGiveBack(g.scene->picture);
		AaInvest_RoomDetail(&g, g.scene->picture & 0x7FFFu);
		LP_SceneScroll(g.scene->scroll_x, g.scene->scroll_y);
		LP_ChoiceRepalette();
		LP_Layer2Repalette();
	}
	LP_SoundShoutRelease();                 // a held shout, with the room (lp_sound.c)
	if (!LP_RecordView(&g)) {
		LP_SpriteUnderCheck(&display);  // before the characters: see lp_sprite.c
		LP_AnimDraw(&g);
		LP_SpriteDrawUnder(&display);   // OBJ priority 3: under BG2 and the box
		LP_AnimDrawMid(&g);     // objects at 2: over those, still under the box
	}
	// The layer-2 picture -- the gavel's burst or an overlay -- goes
	// over the scene and **under** the window, which is where the DS's
	// layer 2 sits. It draws nothing unless the core has
	// AA_DF_LAYER_2 on (platform/lp_layer2.c).
	if (!LP_RecordView(&g))
		LP_Layer2Draw(&display);
	// **The answers come up while the choice opcode waits** (D13). The
	// VM parks on 08 or 09 -- the handler returns blocked without moving
	// the pointer, so ctx.token stays that opcode -- and that is the
	// window in which the DS has its choice state up. Looking the
	// (section, message) pair up the moment the script *enters* the
	// message would be wrong: the question's own text runs first.
	if (ctx.token == 0x08u || ctx.token == 0x09u)
		LP_ChoiceOpen(&ctx, &g);
	// Over the scene and the objects and **under** the box, which **does**
	// coexist with them (D14): opcode 65 clears display flag 0x2000, and
	// that is the DS's window *registers*, not the dialogue box --
	// ref-ds-touch-03.png has the box up through the whole choice. The box
	// rises to 8..71 and the answers start at 72, so under is the right
	// order and nothing overlaps.
	if (LP_ChoiceUp())
		LP_ChoiceDraw(ctx.selection);
	// The court record has the **whole** view when it is up (D12), so it
	// goes over everything the scene drew and under nothing. Which
	// screen -- the list or the detail -- is the touch machine's to say.
	// The pop-up (game state 8) has the list on the touch stack for
	// its forced show, so it is asked first: its panel goes over the
	// scene, and the list is not drawn.
	if (LP_PopupUp(&g))
		LP_PopupDraw(&g);
	else if (LP_RecordUp(&g))
		LP_RecordDraw(&g);
	else
		LP_RecordAway();
	// The investigation's menus, over the scene and under the box, where
	// the DS puts its own touch screen's: the Talk and Move rows the
	// machine asked for (LP_MenuSync, first, so the palette it lays
	// goes out with this draw), or the LP_MESSAGE_MENU stand-in for a
	// capture with no investigation behind it.
	LP_MenuSync(&g);
	if (!LP_MESSAGE_MENU) {
		if (LP_MenuUp())
			LP_MenuDraw(LP_MenuSelected());
	} else {
		if (!LP_MenuUp()) {
			uint8_t numbers[LP_MESSAGE_MENU_COUNT];
			unsigned i, n = 0;

			for (i = 0; i < LP_MESSAGE_MENU_COUNT; ++i) {
				int v = LP_MESSAGE_MENU == 1
				        ? AaPack_TalkLabelNumber(i)
				        : AaPack_MoveLabelNumber(i);

				if (v < 0)
					break;
				numbers[n++] = (uint8_t) v;
			}
			if (LP_MenuOpen(LP_MESSAGE_MENU == 1, numbers, n)
			    && LP_MESSAGE_MENU == 2 && n)
				LP_MenuThumb(numbers[LP_MESSAGE_MENU_PICK < n
				                     ? LP_MESSAGE_MENU_PICK
				                     : 0]);
		}
		LP_MenuDraw(LP_MESSAGE_MENU_PICK);
	}
	// While the court record has the view the box, the icon window and
	// the interface sprites wait under it (platform/lp_game.c).
	if (!LP_RecordView(&g)) {
		LP_WindowDraw(&display);
		LP_IconDraw();          // the item icon window, on the same layer
		LP_AnimDrawOver(&g);    // the objects at OBJ priority 0-1: the shouts
		// The interface sprites at OBJ priorities 0-2 and the
		// verdict's letters are above every BG on the DS -- above the
		// box (the caption's bracket sits on it) and below the text,
		// which is OAM 0-23 (platform/lp_text.c blits it after the
		// step). The ones at priority 3 went in above, under the box.
		LP_SpriteDraw();
	}
	LP_VerdictDraw();

	// A halt whose next token is the unreachable 0x0D terminator ends a
	// message; the scene code would turn the script back on and go to the
	// next one, so this does (docs\script_vm.md).
	// **Not in the investigation**: there the end of a message is game
	// state 4's own idle ([1] waits for the halt, the script off and
	// the box away, and puts the command menu up). **Nor under the
	// court record** (state 7): the record comes back after a present's
	// answer with the script halted and waits for the player, and the
	// stand-in was running the scene on underneath it
	// (`m6-present-sheet.png`, the box over the badge).
	if ((ctx.flags & AA_CF_HALTED) && ctx.pc[1] == 0x0D && g.state != 4 && g.state != 7) {
		g.script_on = 1;
		ctx.window_shown = 1;
		ctx.halt = 0;
		messages_seen++;
		AaVm_GoTo(&ctx, &g, ctx.next_message);
	}

	// The capture switch above: once the scene has had time to come up,
	// go where state3_sub1's court-record key goes -- game state 7 from
	// sub-state 0, with the state to come back to kept the way that key
	// keeps it. Nothing else is short-circuited: the record then runs
	// its own entry, load and draw.
	// At the first frame from that one on that is in the talk state: a
	// single frame missed it whenever the scene was between messages.
	static int record_opened;

	if (LP_MESSAGE_RECORD && !record_opened
	    && frames_run >= (unsigned) LP_MESSAGE_RECORD && g.state == 3) {
		record_opened = 1;
		g.return_state = (uint32_t) (g.state | (g.sub_state << 8));
		g.state = 7;
		g.sub_state = 0;
	}

	AaState_Run(&ctx, &g, &pad);
	AaTouch_Frame(&ctx, &g, &pad);            // sub_0203C250, after the game state
	AaFrame_Scroll(&g);                       // sub_0201F110's tail: the pan
	LP_SceneScroll(g.scene->scroll_x, g.scene->scroll_y);
	LP_SceneSlideFrame(&ctx, &g);   // sub_0201F110's head: the strip under a slide
	// What the machine asked its host to draw this frame: the Examine
	// cursor on the sprite and BG layers, the Talk and Move rows from
	// the game's own lists (drawn with the scene, above).
	LP_CursorDraw(&g);
	LP_RecordSync(&g);

	// Stand-ins for the states and screens the port has none of yet --
	// the same ones host/walk.c uses. Whatever the script hands the
	// screen over to is handed straight back, in the talk state.
	if (g.state_trap) {
		g.state_trap = 0;
		states_wanted++;
		// The court record's screens are the machine's now
		// (src/aa_touch_record.c); what traps here is a state the
		// port has not got, handed straight back in the talk state.
		{
			g.state = 3;
			g.sub_state = 1;
			g.state_b2 = 0;
			g.state_b3 = 0;
			g.script_on = 1;
		}
	}
	if (touch.request == 0x15) {            // the court record, going away
		touch.request = 0;
		AaVm_GoTo(&ctx, &g, ctx.next_message);
	} else if (touch.request == 8) {        // a choice: the player has answered
		// **The request is left standing** until the screen is done
		// with it, not cleared the frame it arrives: opcode 08 raises
		// it once, on the player's A, and clearing it early would
		// lose the choice for ever. A pending request is what
		// AaTouch_Busy() means, and the choice opcode waits on
		// exactly that -- so the screen taking its time here is what
		// the original also does, in sub_0203A070's four steps.
		// LP_MESSAGE_CHOICE_HOLD leaves the answers standing for a
		// while before the confirm is taken, so a capture can land
		// in them: on the original the player decides, and the bar
		// and the dimmed scene wait as long as they take. It changes
		// nothing else, and 0 -- the walker's behaviour -- takes the
		// answer in the frame it is given.
		if (choice_held < LP_MESSAGE_CHOICE_HOLD) {
			choice_held++;
		} else {
			LP_ChoiceConfirm(ctx.selection);
			if (LP_ChoiceStep()) {
				touch.request = 0;
				choice_held = 0;
				LP_ChoiceClose();
				AaVm_ChoiceResolve(&ctx, &g);   /* pops the choice screen */
				choices_taken++;
			}
		}
	} else if (touch.request != 0) {
		// A request no screen answers would hold AaTouch_Busy() for
		// ever: after 240 frames unchanged it is dropped and counted
		// (host/walk.c does the same). It is no longer wiped the frame
		// it arrives: the screens are the machine's now and raise
		// their requests from inside the touch frame -- the record's X
		// (request 0x1B) was once wiped here before it was answered.
		if (touch.request == request_last && ++request_age > 240u) {
			requests_dropped++;
			touch.request = 0;
			request_age = 0;
		}
	}
	if (touch.request != request_last)
		request_age = 0;
	request_last = touch.request;
	AaFrame_Fade(&g);
	// The palette effect machine, immediately after the fade because that
	// is where the original's loop has it (`sub_02017ADC` at 0x02000F04,
	// `sub_02016F04` at 0x02000F08). It is what puts the scene back after
	// the answer banner has darkened it.
	AaFrame_PaletteFx(&g);
	AaFrame_Fade2(&g);              // 0x02000F14, the second screen's
	AaSound_Frame(g.sound);         // 0x02000F1C, the music's count
	// ...and the fade the core has just stepped, put on the palette: the
	// Loopy has no brightness register (platform/lp_fade.c). Last, after
	// every other palette writer this frame.
	LP_FadeApply(&display, AaRecord_CheckLevel(&g));

	LP_TextStepEnd();
	LP_TextMark();
	frames_run++;
	// A background load happens inside a step and costs 156 ms; it would
	// swamp a peak that is meant to say what an ordinary frame costs.
	step_ms = (unsigned) (LP_ClockMS() - began);
	if (step_ms > step_ms_max && step_ms < 100u)
		step_ms_max = step_ms;
}
