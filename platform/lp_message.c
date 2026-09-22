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
// Two sections are unpacked: **0, the resident one**, and one other, the
// part being played. Those are the two the VM wants (`aahost walk
// RESIDENT SECTION`), and the cartridge carries all seventeen packed at
// 23.7% (tools/aa_script_gen.py).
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
#include "aa_sound.h"
#include "aa_vm.h"
#include "aa_state.h"
#include "aa_script_data.h"
#include "aa_gen/aa_script_gen.h"
#include "aa_ops_gen.h"

#include "lp_anim.h"
#include "lp_clock.h"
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

// The VM's world. Static because the Loopy has no heap worth the name and
// these are large; the sizes come from the generator so the buffers are
// exactly what the script needs.
static uint8_t resident_bytes[AA_SCRIPT_RESIDENT_RAW];
static uint8_t current_bytes[AA_SCRIPT_MAX_RAW];

static AaCtx ctx;
static AaGlobals g;
static AaPad pad;
static AaTouch touch;
static AaSound sound;
static AaRecord record;
static AaScene scene;
static AaSlide slide;
static AaDisplay display;
static AaObject objects[AA_OBJECTS];

// How far it got, for the report, and what a frame costs. The cost is
// worth having on screen: the port redraws every live object every frame
// -- LP_FbClear() puts the backdrop back under them -- and
// notes\docs\render.md says plainly that this will not stay affordable.
static unsigned step_ms, step_ms_max;
static unsigned frames_run, messages_seen, traps_stepped;
static unsigned states_wanted, choices_taken;
static int unpack_error;

unsigned LP_MessageStepMS(void) { return step_ms; }
unsigned LP_MessageStepPeak(void) { return step_ms_max; }
unsigned LP_MessageFrames(void) { return frames_run; }
unsigned LP_MessageMessages(void) { return messages_seen; }
unsigned LP_MessageTrapsStepped(void) { return traps_stepped; }
unsigned LP_MessageStatesWanted(void) { return states_wanted; }
unsigned LP_MessageChoices(void) { return choices_taken; }
int LP_MessageUnpackError(void) { return unpack_error; }
unsigned LP_MessageWhere(void) { return ctx.message; }
unsigned LP_MessageFlags(void) { return ctx.flags; }
unsigned LP_MessageState(void) { return (unsigned) g.state * 16u + g.sub_state; }
unsigned LP_MessageLine(void) { return ctx.line; }
unsigned LP_MessagePen(void) { return ctx.pen_x; }

void LP_MessageInit(void)
{
	unsigned i;
	int n;

	unpack_error = 0;
	n = AaScript_Unpack(AA_SCRIPT_RESIDENT, resident_bytes,
	                    sizeof resident_bytes);
	if (n < 0) {
		unpack_error = n;
		return;
	}
	n = AaScript_Unpack(LP_MESSAGE_SECTION, current_bytes,
	                    sizeof current_bytes);
	if (n < 0) {
		unpack_error = n;
		return;
	}

	// The pairs come out of the cartridge now (platform/lp_anim.c); the
	// stand-in blob that stood here -- one looping frame with no pieces
	// -- is gone with the trap it existed for.
	LP_AnimReset();

	memset(&ctx, 0, sizeof ctx);
	memset(&g, 0, sizeof g);
	AaRecord_Clear(&record);
	sound.state = AA_MUS_STOP_PENDING;
	sound.track = AA_NO_TRACK;
	g.touch = &touch;
	g.sound = &sound;
	g.record = &record;
	AaScene_Clear(&scene);
	g.scene = &scene;
	g.slide = &slide;
	g.display = &display;
	g.objects = objects;
	g.character = &objects[AA_OBJECT_CHARACTER];
	g.resident = resident_bytes;
	g.current = current_bytes;
	g.rng = AA_RNG_SEED;
	g.lives = 5;
	g.section = LP_MESSAGE_SECTION;
	// The same three stand-ins host/walk.c uses, and for the same
	// reasons: state 3 is the talk state, where a wait takes input;
	// byte37 switches the object pass on; touch state 3 is what makes a
	// choice's request acceptable.
	g.state = 3;
	g.byte37 = 1;
	g.script_on = 1;
	touch.state[0] = 3;

	ctx.message = 0xFFFF;
	AaVm_GoTo(&ctx, &g, LP_MESSAGE_FIRST);
	// **A typing speed, because zero is not one.** The delay a glyph
	// waits is aa_text_speed[ctx.speed] (src/aa_text.c), and entry 0 of
	// that table is 0 -- so a zeroed context types the whole message in a
	// handful of frames and the canvas looks empty whenever a capture
	// lands. The original takes this from the player's text-speed
	// setting; the port has no options screen yet (M9), so this is a
	// **stand-in**, not a traced value: index 5 is three frames a glyph.
	ctx.speed = 5;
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
	ctx.window_shown = 1;
	AaPort_WindowShow();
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

	if (g.script_on)
		AaVm_Run(&ctx, &g, &pad);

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
	AaAnim_Pass(&g, scene.picture);
	// The core has moved every object on; drawing them is the host's
	// (src/aa_anim.h). Into the framebuffer, over the backdrop the clear
	// has just put back -- then the dialogue box over them, which is the
	// order the DS's layers have it in.
	LP_AnimDraw(&g);
	LP_WindowDraw(&display);

	// A halt whose next token is the unreachable 0x0D terminator ends a
	// message; the scene code would turn the script back on and go to the
	// next one, so this does (docs\script_vm.md).
	if ((ctx.flags & AA_CF_HALTED) && ctx.pc[1] == 0x0D) {
		g.script_on = 1;
		ctx.window_shown = 1;
		ctx.halt = 0;
		messages_seen++;
		AaVm_GoTo(&ctx, &g, ctx.next_message);
	}

	AaState_Run(&ctx, &g, &pad);

	// Stand-ins for the states and screens the port has none of yet --
	// the same ones host/walk.c uses. Whatever the script hands the
	// screen over to is handed straight back, in the talk state.
	if (g.state_trap) {
		g.state_trap = 0;
		states_wanted++;
		g.state = 3;
		g.sub_state = 1;
		g.state_b2 = 0;
		g.state_b3 = 0;
		g.script_on = 1;
	}
	if (touch.request == 0x15) {            // the court record, going away
		touch.request = 0;
		AaVm_GoTo(&ctx, &g, ctx.next_message);
	} else if (touch.request == 8) {        // a choice, taking the first answer
		touch.request = 0;
		touch.depth = 1;
		AaVm_ChoiceResolve(&ctx, &g);
		touch.depth = 0;
		choices_taken++;
	} else {
		touch.request = 0;
	}
	AaFrame_Fade(&g);

	LP_TextStepEnd();
	LP_TextMark();
	frames_run++;
	// A background load happens inside a step and costs 156 ms; it would
	// swamp a peak that is meant to say what an ordinary frame costs.
	step_ms = (unsigned) (LP_ClockMS() - began);
	if (step_ms > step_ms_max && step_ms < 100u)
		step_ms_max = step_ms;
}
