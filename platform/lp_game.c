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
//   sub_0202FBE4   opcode 7B's six-sprite banner (+0x5C), which only
//                  sections 17 and up use: not here
//   sub_02019490   the shake, then the game state      (AaFrame_Shake,
//                                                       AaState_Run)
//   sub_0203C250   the touch machine's frame           (AaTouch_Frame)
//   sub_02020B1C   the object pass                     (AaAnim_Pass)
//   sub_0201F110   the scene's frame: the pan          (AaFrame_Scroll)
//   sub_02017ADC   the fade                            (AaFrame_Fade)
//   sub_02016F04   the palette effect                  (AaFrame_PaletteFx)
//   sub_02017818   the second screen's fade            (AaFrame_Fade2)
//   sub_02025438   the music's fade and ramp ending    (AaSound_Frame)
//
// The rest of the tail is the touch screen's object pass (sub_02020A64),
// the tilemap uploads (sub_02019E44: the scene's bits 2 and 3, which
// nothing here reads) and the sound driver's upkeep (sub_0205E2C8),
// which the port's own drivers do.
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
#include <stdio.h>
#include <string.h>

#include "aa_anim.h"
#include "aa_render.h"
#include "aa_screen.h"
#include "aa_sound.h"
#include "aa_vm.h"
#include "aa_state.h"
#include "aa_gen/aa_picture_gen.h"
#include "aa_touch.h"
#include "aa_element.h"
#include "aa_move.h"
#include "aa_inflate.h"
#include "aa_script_data.h"
#include "aa_save.h"
#include "lp_save.h"
#include "lp_statecrc.h"
#include "aa_title.h"
#include "aa_gen/aa_script_gen.h"
#include "aa_gen/aa_window_gen.h"
#include "aa_ops_gen.h"

#include "lp_anim.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_platform.h"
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
#include "lp_print.h"
#include "lp_route.h"
#include "lp_video.h"

// The view's y in the scene's picture. **Case 3's opening** (table bit
// 25, pictures 0x4A and 0x4B; decision D31): the scene's +0x1E counts
// frames there and BG3's offset is 8 + count / 40 (src/aa_frame.c),
// so the moon's picture rises a pixel every forty frames.
static int SceneViewY(const AaScene *s)
{
	unsigned pic = s->picture & 0x7FFFu;

	if (pic < AA_PICTURES && (aa_picture_flags[pic] & 0x02000000u))
		return 8 + s->scroll_y / 40;
	return s->scroll_y;
}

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
// The route player (make ROUTE=<case>; platform/lp_route.c): the case
// plays itself from its first card to its closing card.
#ifndef LP_GAME_ROUTE
#define LP_GAME_ROUTE 0
#endif
// For a capture of a case started as a player starts it: the route
// player boots at the title and walks New Game and the episode select
// to its case, rather than going straight to the case's first part.
#ifndef LP_ROUTE_FROM_TITLE
#define LP_ROUTE_FROM_TITLE 0
#endif
#ifndef LP_GAME_AUTO_SKIP
#define LP_GAME_AUTO_SKIP 0
#endif

// For a capture of the save's questions, which a key script cannot time:
// LP_GAME_ERASE holds B and R for the first frames, as a player holding
// them at power-on does (the erase prompt, game state 14); and
// LP_GAME_START_AT presses Start on every frame from that frame on, in
// the talk state, until the question has come up once (game state 10):
// the talk state takes it on the first frame of a wait that A has not
// already ended; at the question it moves the cursor to Yes, so with
// LP_GAME_AUTO the game is suspended, and Continue then resumes it.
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
// For a capture of the episode select's top screen (decision D23): boot
// into the select as a case's end leaves it (touch 01, mode 3, phase 5)
// with this progress byte, and press Left every four seconds, so a timed
// capture sees each episode's picture. 0 (the default) is off.
#ifndef LP_GAME_SELECT
#define LP_GAME_SELECT 0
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
// For a capture of one message the pad cannot reach unattended (a
// close-up after a presentation): once the talk state has run for
// LP_GAME_GOTO_AFTER frames in section LP_GAME_GOTO_SECTION, the script is
// sent to message LP_GAME_GOTO of that section, once, and A is pressed
// every half second after (0xFFFF runs case 1's close-up itself instead,
// 0xFFFE its verdict, 0xFFFD case 2's visitor room with Maya, 0xFFFC the
// penalty bar, 0xFFFB the game over, 0xFFFA case 2's plan examine, 0xFFF9 the guilty verdict,
// 0xFFF8 case 3's visitor room with Maya and Will turning about, from game state 4,
// 0xFFF7 Sahwit's breakdown, the box cleared before the line, 0xFFF6 the
// "Witness Testimony" card, 0xFFF5 the section's end: case 1's closing card,
// 0xFFF4 the gavel, one blow then three).
// LP_XEXAM_HIDE_AUTO: B every two seconds while the evidence examine
// waits for a point, for a capture of its prompt hidden and shown.
// 0, the default, never.
// For a capture of what lies under the dialogue box (a mock-up of the
// DS's blended box): the box and its line are not drawn. 0, the default.
#ifndef LP_WINDOW_HIDE
#define LP_WINDOW_HIDE 0
#endif
#ifndef LP_GAME_GOTO
#define LP_GAME_GOTO 0
#endif
#ifndef LP_GAME_GOTO_SECTION
#define LP_GAME_GOTO_SECTION 0u
#endif
#ifndef LP_GAME_GOTO_AFTER
#define LP_GAME_GOTO_AFTER 120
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

// -- the suspended game (decision D24 B) ---------------------------------
//
// The DS's slot copies its records whole and makes them position-free
// first (sub_02023E34: the script's buffer off +0x0C / +0x10;
// sub_02021D64: what of each object sub_02021DE8 makes it again from).
// The port does the same with its own records, block by block after the
// slot (LP_SAVE_OFF_SUSPEND):
//
//   the head          the build's shape, where the script stood at Start
//   the globals      as Start found them (AaSave_KeptGlobals); their
//                     pointers are the port's wiring, set again on reading
//   the context, the display, the objects    as state 10 put them by
//   the scene, the slide, the sound, the touch machine, the elements,
//   the move list, the record screen         as they are at the write
//   the text          the box's canvas as Start kept it, and where it sat
//
// A build whose records have another shape reads as no suspended game,
// and Continue then starts the part over.
#define SUSPEND_VERSION 3u              // 3: the objects as sub_02021D64 keeps them

typedef struct {
	uint32_t version;
	uint32_t shape;                 // the records' sizes, folded
	uint32_t msg_at;                // the message's section offset
	uint32_t pc_off;                // pc - msg, in halfwords
	uint16_t section[2];            // what the two script windows held
	uint8_t msg_current;            // which window the message was in
	uint8_t pad;
	uint16_t text_x, text_y;        // where the kept text sat
	int16_t text_dy;
	// What only the platform knows, taken at Start: whether the box is
	// up (opcode 1C's own switch, not the context's byte) and the dim
	// under a choice's banner (AaPort_Dim, kept by no record).
	uint8_t window_shown;
	uint8_t dim_level;
	uint16_t dim_what;
} SuspendHead;

#ifdef LP_LOADTRACE
static unsigned resume_marks;   // frames after a resume to report
#endif
static int mark_ok;
static int mark_current;
static uint32_t mark_at, mark_pc_off;
static uint8_t mark_window;
static uint8_t mark_dim_level;
static uint16_t mark_dim_what;
// The sprites' transfers and OAM at Start (the DS saves its OAM shadow
// and replays its transfers): the testimony's marker, opcode 65's groups
// and their palettes come from events no record keeps. 1.6 KB, staged in
// the battery RAM (LP_SAVE_OFF_STAGING) rather than held in work RAM.

static uint32_t Shape(void)
{
	return (uint32_t) (SUSPEND_VERSION * 0x10000u + sizeof(SuspendHead))
	       ^ (uint32_t) sizeof(AaGlobals) << 3 ^ (uint32_t) sizeof(AaCtx) << 5
	       ^ (uint32_t) sizeof(AaDisplay) << 7
	       ^ (uint32_t) (sizeof(AaObjectKept) * AA_KEPT_OBJECTS) << 9
	       ^ (uint32_t) sizeof(AaScene) << 11 ^ (uint32_t) sizeof(AaSlide) << 13
	       ^ (uint32_t) sizeof(AaSound) << 15 ^ (uint32_t) sizeof(AaTouch) << 17
	       ^ (uint32_t) sizeof(AaElements) << 19 ^ (uint32_t) sizeof(AaMove) << 21
	       ^ (uint32_t) sizeof(AaScreen) << 23;
}

// At Start, before the question's messages can move the script's
// windows: where the context's message is, as a section offset.
void LP_GameSuspendMark(void)
{
	mark_ok = ctx.msg && AaScript_Where(ctx.msg, &mark_current, &mark_at);
	mark_pc_off = mark_ok ? (uint32_t) (ctx.pc - ctx.msg) : 0u;
	mark_window = (uint8_t) (LP_WindowShown() != 0);
	mark_dim_level = (uint8_t) LP_FadeDimLevel();
	mark_dim_what = (uint16_t) LP_FadeDimWhat();
	{
		LP_SpriteState s;

		LP_SpriteGet(&s);
		LP_SaveWrite(LP_SAVE_OFF_STAGING, &s, (uint16_t) sizeof s);
	}
#ifdef LP_LOADTRACE
	LP_TraceMark('S', display.flags, (uint32_t) mark_ok);
#endif
}

// **Where the image ends**, LP_GameSuspendWrite's blocks summed, each
// with its header: before the staging block, which must end before the
// settings, which must end inside the save RAM the header declares
// (platform/lp_save.h). A record grown past its room fails the build
// rather than a player's save. (The game's builds alone: the sound test's
// ROM declares 8 KB and never saves.)
#define SAVE_BLOCK(n) (LP_SAVE_BLOCK_HEAD + (n))
#define SUSPEND_END (LP_SAVE_OFF_SUSPEND + SAVE_BLOCK(sizeof(SuspendHead))                  \
	+ SAVE_BLOCK(sizeof(AaGlobals)) + SAVE_BLOCK(sizeof(AaCtx))                         \
	+ SAVE_BLOCK(sizeof(AaDisplay)) + SAVE_BLOCK(sizeof(AaObjectKept) * AA_KEPT_OBJECTS) \
	+ SAVE_BLOCK(sizeof(AaScene)) + SAVE_BLOCK(sizeof(AaSlide))                         \
	+ SAVE_BLOCK(sizeof(AaSound)) + SAVE_BLOCK(sizeof(AaTouch))                         \
	+ SAVE_BLOCK(sizeof(AaElements)) + SAVE_BLOCK(sizeof(AaMove))                       \
	+ SAVE_BLOCK(sizeof(AaScreen)) + SAVE_BLOCK(LP_TEXT_KEPT_BYTES)                     \
	+ SAVE_BLOCK(sizeof(LP_SpriteState)))
#ifdef LP_SCENE_game
_Static_assert(SUSPEND_END <= LP_SAVE_OFF_STAGING,
               "the suspended image runs into the staging block (platform/lp_save.h)");
_Static_assert(LP_SAVE_OFF_STAGING + SAVE_BLOCK(sizeof(LP_SpriteState)) <= LP_SAVE_OFF_SETTINGS,
               "the staging block runs into the settings (platform/lp_save.h)");
_Static_assert(LP_SAVE_OFF_SETTINGS + SAVE_BLOCK(1) <= LP_SRAM_BYTES,
               "the settings run past the save RAM SRAMSIZE declares (Makefile)");
#endif

// The blocks in order, each where the one before ended (LP_SaveWrite's
// own header in front of each).
typedef struct {
	uint32_t at;
	int ok;
} SuspendCursor;

static void Put(SuspendCursor *c, const void *p, unsigned n)
{
	LP_SaveWrite(c->at, p, (uint16_t) n);
	c->at += LP_SAVE_BLOCK_HEAD + n;
}

static void Get(SuspendCursor *c, void *p, unsigned n)
{
	if (c->ok && !LP_SaveRead(c->at, p, (uint16_t) n))
		c->ok = 0;
	c->at += LP_SAVE_BLOCK_HEAD + n;
}

int LP_GameSuspendWrite(void)
{
	SuspendHead h;
	SuspendCursor c = { LP_SAVE_OFF_SUSPEND, 1 };
	AaGlobals gk;
	AaCtx ck = *AaSave_KeptContext();
	unsigned n, tx, ty;
	int tdy;
	uint8_t *text;

	LP_StateCrcDump("susp");

#ifdef LP_LOADTRACE
	LP_TraceMark('W', AaSave_KeptDisplay()->flags, display.flags);
#endif
	if (!mark_ok)
		return 0;               // the script's place is not known
	memset(&h, 0, sizeof h);
	h.version = SUSPEND_VERSION;
	h.shape = Shape();
	h.msg_at = mark_at;
	h.pc_off = mark_pc_off;
	h.msg_current = (uint8_t) mark_current;
	h.section[0] = (uint16_t) AaScript_Section(0);
	h.section[1] = (uint16_t) AaScript_Section(1);
	LP_TextKeptWhere(&tx, &ty, &tdy);
	h.text_x = (uint16_t) tx;
	h.text_y = (uint16_t) ty;
	h.text_dy = (int16_t) tdy;
	h.window_shown = mark_window;
	h.dim_level = mark_dim_level;
	h.dim_what = mark_dim_what;
	AaSave_KeptGlobals(&g, &gk);
	ck.pc = ck.msg = 0;
	text = LP_TextKeptBuffer(&n);

	Put(&c, &h, sizeof h);
	Put(&c, &gk, sizeof gk);
	Put(&c, &ck, sizeof ck);
	Put(&c, AaSave_KeptDisplay(), sizeof(AaDisplay));
	Put(&c, AaSave_KeptObjects(), sizeof(AaObjectKept) * AA_KEPT_OBJECTS);
	// The scene with the script's sprites the question put by, not the
	// freed slots it stands on meanwhile (the DS's slot carries 0x02274734).
	AaSave_SwapKeptSprites(scene.sprite);
	Put(&c, &scene, sizeof scene);
	AaSave_SwapKeptSprites(scene.sprite);
	Put(&c, &slide, sizeof slide);
	Put(&c, &sound, sizeof sound);
	Put(&c, &touch, sizeof touch);
	Put(&c, &elements, sizeof elements);
	Put(&c, &move_list, sizeof move_list);
	Put(&c, &screen, sizeof screen);
	Put(&c, text, n);
	// The sprites as Start staged them, copied across in the save RAM.
	if (!LP_SaveCopy(c.at, LP_SAVE_OFF_STAGING, (uint16_t) sizeof(LP_SpriteState)))
		return 0;
	return 1;
}

int LP_GameSuspendValid(void)
{
	SuspendHead h;

	return LP_SaveRead(LP_SAVE_OFF_SUSPEND, &h, (uint16_t) sizeof h)
	       && h.version == SUSPEND_VERSION && h.shape == Shape();
}

// Every record back, and re-pointed: the globals keep this build's
// wiring, the context finds its message again through the script's
// windows, each object its animation through its pair (loaded again),
// and the text goes where AaPort_RestoreState will put it on screen.
int LP_GameSuspendRead(void)
{
	SuspendHead h;
	SuspendCursor c = { LP_SAVE_OFF_SUSPEND, 1 };
	AaGlobals live = g;
	AaObjectKept kept[AA_KEPT_OBJECTS];
	unsigned i, n;
	uint8_t *text;
	const uint8_t *body;
	uint32_t sprites_at;

	Get(&c, &h, sizeof h);
	if (!c.ok || h.version != SUSPEND_VERSION || h.shape != Shape())
		return 0;
	// Every block there before any record is touched: a torn image
	// leaves the game as it was, and the caller starts the part.
	{
		static const unsigned size[] = {
			sizeof(AaGlobals), sizeof(AaCtx), sizeof(AaDisplay),
			sizeof(AaObjectKept) * AA_KEPT_OBJECTS, sizeof(AaScene), sizeof(AaSlide),
			sizeof(AaSound), sizeof(AaTouch), sizeof(AaElements),
			sizeof(AaMove), sizeof(AaScreen),
		};
		uint32_t at = c.at;

		for (i = 0; i < sizeof size / sizeof size[0]; ++i) {
			if (!LP_SaveHas(at, (uint16_t) size[i]))
				return 0;
			at += LP_SAVE_BLOCK_HEAD + size[i];
		}
		(void) LP_TextKeptBuffer(&n);
		if (!LP_SaveHas(at, (uint16_t) n))
			return 0;
		at += LP_SAVE_BLOCK_HEAD + n;
		if (!LP_SaveHas(at, (uint16_t) sizeof(LP_SpriteState)))
			return 0;
	}
	Get(&c, &g, sizeof g);
	Get(&c, &ctx, sizeof ctx);
	Get(&c, &display, sizeof display);
	Get(&c, kept, sizeof kept);
	Get(&c, &scene, sizeof scene);
	Get(&c, &slide, sizeof slide);
	Get(&c, &sound, sizeof sound);
	Get(&c, &touch, sizeof touch);
	Get(&c, &elements, sizeof elements);
	Get(&c, &move_list, sizeof move_list);
	Get(&c, &screen, sizeof screen);
	text = LP_TextKeptBuffer(&n);
	Get(&c, text, n);
	sprites_at = c.at;
	// The wiring is this build's (lp_game.c's start-up), not the slot's.
	g.touch = live.touch;
	g.sound = live.sound;
	g.record = live.record;
	g.screen = live.screen;
	g.scene = live.scene;
	g.slide = live.slide;
	g.display = live.display;
	g.objects = live.objects;
	g.character = live.character;
	g.elements = live.elements;
	g.move = live.move;
	if (!c.ok)
		return 0;               // a torn image: the caller starts the part
	// The screens that could be up over the title are put away and
	// their palette banks let go: the records say what comes back, and
	// each screen opens again from them on the next frame.
	LP_ChoiceClose();
	LP_MenuClose();
	LP_RecordAway();
	AaPort_IconCorners();
	LP_FrameHide();
	LP_AnimReserveBanks(0);
	AaPort_TitleMenu(AA_TITLE_MENU_OFF, 0, 0);
	// The script: the part's section as its start loads it (the text's
	// inks with it), the resident one as it was, and the context's
	// message found again.
	if (!AaScript_Open(0, h.section[0]))
		return 0;
	AaPort_SceneText(h.section[1]);
	body = AaPort_ScriptBody(h.msg_current, h.msg_at);
	ctx.msg = (const uint16_t *) (const void *) body;
	ctx.pc = ctx.msg + h.pc_off;
	// "Fast Forward Text" as it is now, not as it was at the save: the
	// context's flags came back with it, and the message it stands in
	// would go on letting B take it (the user, perf60: saved under All
	// Text, resumed under Off, and still skipping).
	AaVm_FastForwardApply(&ctx);
	// The characters: the arena emptied and the pool made again from
	// what was put by, every animation from its start (sub_02021DE8,
	// 0x02026400; the set that was resident fits, so nothing is evicted
	// on the way).
	LP_AnimReset();
	AaAnim_Rebuild(&g, kept);
	LP_AnimBackdropChanged();
	// What only the platform kept: the box, the dim, the sprites, the
	// text where AaPort_RestoreState will put it back.
	if (h.window_shown)
		AaPort_WindowShow();
	else
		AaPort_WindowClear();
	AaPort_Dim(h.dim_level, h.dim_what);
	// **The dim over the whole scene.** The rebuilt character asks for
	// its palette fresh, and that upload ends the banner's dim on it, so
	// the judge came back lit under a dark court (the user, perf43: the
	// camera's "press further" in case 4).
	if (h.dim_what & AA_DIM_CHARACTER)
		LP_AnimCharacterPaletteKept(&g);
	{
		LP_SpriteState s;

		if (LP_SaveRead(sprites_at, &s, (uint16_t) sizeof s))
			LP_SpritePut(&s);
	}
	LP_TextKeptPut(h.text_x, h.text_y, h.text_dy);
	LP_FbTouchAll();
#ifdef LP_LOADTRACE
	LP_TraceMark('R', display.flags, (uint32_t) display.text_scroll_y
	             | (uint32_t) h.window_shown << 16 | (uint32_t) ctx.window_shown << 24);
	resume_marks = 8;
#endif
	LP_StateCrcLater("resume");
	return 1;
}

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
	} else if (LP_GAME_SELECT) {
		g.section = 0;
		g.progress = (uint8_t) LP_GAME_SELECT;
		g.state = 1;
	} else if (LP_GAME_ROUTE && !LP_ROUTE_FROM_TITLE) {
		g.section = (uint8_t) LP_RouteFirstPart();
		g.state = 13;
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
	if (LP_GAME_SELECT) {
		g.sub_state = 4;                /* state 1's last: touch 01 drives */
		touch.state[0] = AA_TS_TITLE;
		touch.mode[0] = 3;
		touch.phase[0] = 5;
	}
	if (LP_GAME_ROUTE)
		LP_RouteInit();
	LP_SettingsLoad();              // the title's Settings, as last left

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

// **A loaded picture is shown with its figures, not before them.** The
// load frame runs no object pass (below), so the new character and the
// benches get their first frame from the pass of the frame after. On the
// DS that is one field of the picture alone; here that next frame draws
// the figures whole, several fields on the console, and the picture
// stood empty for them -- the judge's chair before the judge, the
// gallery before its crowd (the user, perf42). So the step whose last
// frame was a load is not presented, once: the old screen stays up and
// the next step shows the picture and its figures together.
static uint8_t load_unshown, load_held;

int LP_GameHoldPresent(void)
{
	if (load_unshown && !load_held) {
		load_held = 1;
		return 1;
	}
	load_held = 0;
	return 0;
}

// One frame of the game's logic, in the loop's own order.
static int peek_held, peek_latch;
// The pad's Down has hidden the box, and is still held (Logic).
static int peek_hold;
// **The evidence examine's prompt, hidden on B** (the user, perf32:
// "Show the judge where the murder took place!" over Studio Two). On the
// DS the prompt is on the top screen and the picture to point at on the
// touch screen; here both share the view. Down moves the cursor there,
// so B -- which the examine does not read -- toggles the box, from the
// moment the examine waits for a point (touch 0E, mode 3) until it
// leaves. DIFFERENCES.md, "The peek".
static int xexam_hide;

static int XexamWaiting(void)
{
	unsigned d = touch.depth;

	return d < AA_TOUCH_DEPTH && touch.state[d] == AA_TS_XEXAM
	       && touch.mode[d] == 3;
}

// **Stickers** (the user's design, perf43; DIFFERENCES.md, "Stickers").
// Start while the box is hidden prints the view's picture; Start on an
// item's detail prints its picture, three times its size. The frame the
// request is made in says "Printing..." on the strip, and is the one
// printed: the print runs once it has been presented (LP_GamePrint, from
// the main loop), from the framebuffer as it was shown, composed into the
// object pairs' arena, which is given back unpacked again. The game waits
// meanwhile -- the BIOS print blocks for its seconds.
#define PRINT_VIEW 1u
#define PRINT_ITEM 2u
#define PRINT_NOTE_FRAMES 150u
#define PRINT_BAND ((LP_PRINT_SHOWN - AA_VIEW_H) / 2)  // 16 lines above and below

static unsigned print_want, print_ready, print_note_frames;
static int print_result;

static void PrintAsk(unsigned *pressed)
{
	int x, y, w, h;

	if (print_want || !(*pressed & AA_KEY_START))
		return;
	if (LP_WindowPeeking())
		print_want = PRINT_VIEW;
	else if (LP_RecordPrintable(&g, &x, &y, &w, &h))
		print_want = PRINT_ITEM;
	else
		return;
	*pressed &= ~(unsigned) AA_KEY_START;
	print_note_frames = 0;
}

int LP_GamePrintDue(void)
{
	return print_ready != 0;
}

const char *LP_GamePrintWord(void)
{
	if (print_want)
		return "Printing...";
	if (!print_note_frames)
		return 0;
	print_note_frames--;
	switch (print_result) {
	case LP_PRINT_NO_SEAL:   return "No sticker cassette";
	case LP_PRINT_CANCELLED: return "Print cancelled";
	case LP_PRINT_JAM:       return "Sticker jam";
	default:                 return "Print failed";
	}
}

void LP_GamePrint(void)
{
	unsigned bytes, row, col;
	uint8_t *buf = LP_AnimArenaLend(&bytes);
	uint16_t *pal = (uint16_t *) (void *) (buf + LP_PRINT_W * LP_PRINT_H);
	const uint8_t *fb = LP_Fb();
	unsigned want = print_want;
	int seal = LP_PrintSealType();
	int x = 0, y = 0, w = 0, h = 0;

	print_ready = 0;
	print_want = 0;
	if (seal == LP_SEAL_NONE || seal == LP_SEAL_VHS) {
		print_result = LP_PRINT_NO_SEAL;
		print_note_frames = PRINT_NOTE_FRAMES;
		return;
	}
	if (bytes < LP_PRINT_W * LP_PRINT_H + 512u)
		return;
	if (want == PRINT_ITEM
	    && (!LP_RecordPrintable(&g, &x, &y, &w, &h) || w <= 0 || h <= 0))
		return;
	// A pixel of 0 shows the backdrop's colour on the screen, and is the
	// bands' colour too.
	memset(buf, 0, LP_PRINT_W * LP_PRINT_H);
	for (row = 0; row < 256u; ++row)
		pal[row] = LP_PalGet(row);
	pal[0] = LP_BackdropGet();
	if (want == PRINT_VIEW) {
		// The picture, centred on the sticker: the strip's lines are not
		// on it.
		for (row = 0; row < AA_VIEW_H; ++row)
			memcpy(buf + (row + PRINT_BAND) * LP_PRINT_W, fb + row * LP_FB_W, AA_VIEW_W);
	} else {
		unsigned s, sw, sh, ox, oy;

		// The largest whole scale that fits the sticker: 64 square is
		// three times over, 192 square.
		s = LP_PRINT_W / (unsigned) w;
		if (LP_PRINT_SHOWN / (unsigned) h < s)
			s = LP_PRINT_SHOWN / (unsigned) h;
		if (s == 0)
			s = 1;
		sw = (unsigned) w * s;
		sh = (unsigned) h * s;
		ox = (LP_PRINT_W - sw) / 2;
		oy = (LP_PRINT_SHOWN - sh) / 2;
		for (row = 0; row < sh; ++row) {
			const uint8_t *src = fb + ((unsigned) y + row / s) * LP_FB_W + (unsigned) x;
			uint8_t *dst = buf + (oy + row) * LP_PRINT_W + ox;

			for (col = 0; col < sw; ++col)
				dst[col] = src[col / s];
		}
	}
	print_result = LP_PrintSticker(buf, pal);
	LP_AnimArenaRefill();
	if (print_result != LP_PRINT_OK)
		print_note_frames = PRINT_NOTE_FRAMES;
}

static void Logic(unsigned held, unsigned pressed)
{
	unsigned others;                // the keys besides Down, before the peek's mask

	LP_VerdictFrame();              // this frame's letters replace the last's
	// The title's New Game, Continue and Settings: the DS stacks its
	// plates and moves on Up or Down; the strip sets the words side by
	// side, so Left and Right move instead, Left to the one before and
	// Right to the next, and Up and Down do nothing (the user, perf58;
	// DIFFERENCES.md, "Settings on the title").
	if (LP_StripTitleWhat() == AA_TITLE_MENU_NEW) {
		unsigned lr = pressed & (AA_KEY_LEFT | AA_KEY_RIGHT);

		pressed &= ~(unsigned) (AA_KEY_UP | AA_KEY_DOWN | AA_KEY_LEFT | AA_KEY_RIGHT);
		if (lr & AA_KEY_LEFT)
			pressed |= AA_KEY_UP;
		else if (lr & AA_KEY_RIGHT)
			pressed |= AA_KEY_DOWN;
	}
	// A sticker asked for (above): Start is the print's, and until it is
	// done no key reaches the game.
#ifdef LP_PRINT_AUTO
	// For a capture: Start, once the frame count passes the switch's
	// value, while the box is hidden (LP_PEEK_AUTO hides it) or an item's
	// page is up.
	{
		static int printed;
		int px, py, pw, ph;

		if (!printed && frames_run >= (unsigned) LP_PRINT_AUTO
		    && (LP_WindowPeeking() || LP_RecordPrintable(&g, &px, &py, &pw, &ph))) {
			pressed |= AA_KEY_START;
			printed = 1;
		}
	}
#endif
#ifdef LP_RECORD_AUTO
	// For a capture: R at the switch's frame and a second later, so
	// LP_GAME_AUTO's A opens the record's first item.
	if (frames_run == (unsigned) LP_RECORD_AUTO || frames_run == (unsigned) LP_RECORD_AUTO + 60u)
		pressed |= AA_KEY_R;
#endif
	PrintAsk(&pressed);
	if (print_want)
		pressed = 0;
	// **Nothing but the print while the box is hidden** (the user, after
	// 1.0: with Down held, A went on advancing a cross-examination unseen,
	// until it would not advance at all). From the frame the pad's Down
	// hides the box until it is let go, and while the mouse's click keeps
	// it hidden, no other key reaches the game, held or pressed: Start
	// has been taken for the print above, and the mouse's next key only
	// shows the box again (below).
	if (!(held & AA_KEY_DOWN))
		peek_hold = 0;
	others = pressed & ~(unsigned) AA_KEY_DOWN;
	if (peek_hold || (peek_latch && LP_WindowPeeking())) {
		held &= AA_KEY_DOWN;
		pressed &= AA_KEY_DOWN;
	}
	// A click's tap on the court record's list, before the list's step
	// reads it (platform/lp_record.c).
	LP_RecordTap(&g, LP_MouseTap());
	g.frames = frames_run;
	pad.held = (uint16_t) held;
	pad.pressed = (uint16_t) pressed;
	// **The peek** (lp_window.c): Down held on the pad; on the mouse,
	// whose clicks press and do not hold, a click on "Down Peek" turns it
	// on and the next key of any kind off. Only the mouse latches: the
	// pad's presses gather between frames and its held is the last
	// sample, so a tap quicker than a frame came as pressed, not held,
	// and would have left the box hidden.
#ifdef LP_XEXAM_HIDE_AUTO
	if (XexamWaiting() && frames_run % 120u == 0u)
		pressed |= AA_KEY_B;
#endif
	if (!XexamWaiting())
		xexam_hide = 0;
	else if (pressed & AA_KEY_B)
		xexam_hide = !xexam_hide;
	peek_held = (held & AA_KEY_DOWN) != 0;
	if ((pressed & AA_KEY_DOWN) && LP_MouseOn())
		peek_latch = !peek_latch;
	else if (others)
		peek_latch = 0;
	// The box stays hidden for the frame that is printed, whether or not
	// Down is still held.
	if (print_want == PRINT_VIEW)
		peek_held = 1;
#ifdef LP_PEEK_AUTO
	// For a capture: the peek held for every other two seconds.
	if ((frames_run / 120u) & 1u)
		peek_held = 1;
#endif
	if (LP_GAME_ERASE && frames_run < 4u)
		pad.held |= AA_KEY_B | AA_KEY_R;
	if (LP_GAME_GOTO) {
		static unsigned talk_frames;

		// 0xFFFF: not a message but case 1's close-up itself, as every
		// use of opcode 46 in cases 1-4 has it (Phoenix's face, overlay
		// 0, the speed lines), held on screen.
		static const uint16_t closeup[] = {
			0x1E, 0x001D, 0x0135, 0x0134, 0x46, 0x0000, 0x1B, 0x0042,
			0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
		// 0xFFFE: case 1's verdict as its last message has it -- the
		// judge at his bench, then opcode 44 with 0, "Not Guilty".
		// 0xFFFD: case 2's visitor room with Maya in it, as section 1
		// shows her (picture 0x1E, the counter in front).
		static const uint16_t visitor[] = {
			0x1E, 0x0004, 0x0018, 0x0018, 0x1B, 0x001E,
			0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
		// 0xFFFC: the judge's bench with the penalty bar up (opcode 43).
		static const uint16_t marks[] = {
			0x1B, 0x0008, 0x1E, 0x0008, 0x0060, 0x0060, 0x43, 0x0001,
			0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
		static const uint16_t verdict[] = {
			0x1B, 0x0008, 0x1E, 0x0008, 0x0060, 0x0060, 0x44, 0x0000,
			0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
		// 0xFFFB: the game over, as a guilty verdict after the last
		// penalty ends (section 4's 0xE8 from its last {1C 0001}):
		// opcode 24 hands over to game state 2, the doors.
		static const uint16_t game_over[] = {
			0x1C, 0x0001, 0x1E, 0x0000, 0x0000, 0x0000, 0x2F, 0x0095,
			0x0001, 0x1B, 0x001B, 0x6B, 0x0000, 0x0000, 0x0000, 0x69,
			0x0062, 0x0111, 0x0C, 0x0028, 0x1C, 0x0001, 0x24, 0x15,
			0x0D
		};

		// 0xFFFA: case 2's "Show the court where Mr. White was
		// standing!" (section 4's 0xA0, its text left out): the plan,
		// opcode 3E's row 0 and 3F -- the evidence examine, waiting.
		// 0xFFF9: the guilty verdict, as the game over's has it (section
		// 0's 0xE6: the judge, then opcode 44 with 1).
		static const uint16_t guilty[] = {
			0x1B, 0x0008, 0x1E, 0x0008, 0x0060, 0x0060, 0x44, 0x0001,
			0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
		static const uint16_t plan[] = {
			0x1E, 0x0000, 0x0000, 0x0000, 0x1B, 0x000F, 0x1C, 0x0000,
			0x3E, 0x0000, 0x0C, 0x003C, 0x3F, 0x0D
		};
		// 0xFFF8: case 3's visitor room, Maya and Will Powers turn
		// about, as section 9's 0x91 (Will in, then Maya, with 4D last)
		// and 0x8E (4D before 0E; Maya back with 4D before 1E) have
		// them, the text left out: the counter in front of Will only.
#define TURN_OUT 0x1C, 0x0001, 0x31, 0x0004, 0x0001, 0x0C, 0x0010, 0x31, 0x0003, 0x0001
		static const uint16_t visitor3[] = {
			0x1E, 0x0004, 0x001E, 0x001E, 0x4D, 0x001E, 0x0000,
			0x1C, 0x0000, 0x0C, 0x003C,
			TURN_OUT, 0x1E, 0x001B, 0x0101, 0x0101, 0x0E, 0x1B00,
			0x4D, 0x001E, 0x0001, 0x0C, 0x0010, 0x1E, 0x001B, 0x0102,
			0x0101, 0x1C, 0x0000, 0x0C, 0x003C,
			TURN_OUT, 0x1E, 0x0004, 0x001E, 0x001E, 0x0E, 0x0400,
			0x4D, 0x001E, 0x0000, 0x0C, 0x0010, 0x1E, 0x0004, 0x001F,
			0x001E, 0x1C, 0x0000, 0x0C, 0x003C,
			TURN_OUT, 0x1E, 0x001B, 0x0105, 0x0105, 0x4D, 0x001E,
			0x0001, 0x0E, 0x1B00, 0x0C, 0x0010, 0x1E, 0x001B, 0x0106,
			0x0105, 0x1C, 0x0000, 0x0C, 0x003C,
			TURN_OUT, 0x4D, 0x001E, 0x0000, 0x1E, 0x0004, 0x0030,
			0x002E, 0x0E, 0x0400, 0x0C, 0x0010, 0x1C, 0x0000,
			0x0C, 0x003C,
			TURN_OUT, 0x1E, 0x001B, 0x0101, 0x0101, 0x0E, 0x1B00,
			0x4D, 0x001E, 0x0001, 0x0C, 0x0010, 0x1C, 0x0000,
			0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
#undef TURN_OUT
		// 0xFFF7: Sahwit's breakdown, section 0's 0xEA from +0x46E to
		// the wait after its {2E}: "Ngh! ...!", then {1C 0001} clears
		// the box and {0C 0064} waits before {2E} clears the canvas. On
		// the DS the line goes with the box (ref-ds-w16-ngh-034..040).
		static const uint16_t breakdown[] = {
			0x001C, 0x0000,         // the box up, as the lines before have it
			0x0022, 0x0000, 0x003C, 0x001E, 0x001A, 0x00E6, 0x00E6, 0x001B,
			0x0005, 0x000E, 0x1A00, 0x0012, 0x0301, 0x0008, 0x001F, 0x0027,
			0x001E, 0x0000, 0x0097, 0x00AA, 0x00AB, 0x00BE, 0x001E, 0x001A,
			0x00E8, 0x00E9, 0x000C, 0x0032, 0x0012, 0x0301, 0x0008, 0x001F,
			0x000B, 0x0005, 0x017F, 0x0161, 0x0027, 0x001E, 0x0000, 0x0161,
			0x0161, 0x00BE, 0x000C, 0x0032, 0x001C, 0x0001, 0x000C, 0x0064,
			0x0012, 0x0301, 0x0008, 0x001F, 0x0027, 0x001E, 0x0000, 0x000C,
			0x0032, 0x000B, 0x00FF, 0x002E, 0x000C, 0x0050,
			0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
		// 0xFFF6: the "Witness Testimony" card ({28 0001}: game state 5).
		static const uint16_t testimony[] = {
			0x28, 0x0001, 0x0C, 0x7FFF, 0x0C, 0x7FFF
		};
		// 0xFFF5: the section over ({16}): in section 0, case 1's end,
		// its save question, the closing card and the reveal.
		static const uint16_t case_end[] = { 0x16, 0x0C, 0x7FFF };
		// 0xFFF4: the gavel as the script brings it (section 8's 0xEF):
		// the hammer (object 0x95) and the glow (picture 0x1B), one blow
		// (sub-command 11), then after a pause the three (13).
		static const uint16_t gavel[] = {
			0x1C, 0x0001, 0x1E, 0x0000, 0x0000, 0x0000, 0x2F, 0x0095,
			0x0001, 0x1B, 0x001B, 0x6B, 0x0000, 0x0000, 0x0000, 0x69,
			0x0062, 0x0111, 0x0C, 0x0078, 0x6B, 0x0000, 0x0000, 0x0000,
			0x69, 0x0062, 0x0113, 0x0C, 0x7FFF, 0x0C, 0x7FFF
		};

		// (An investigation's section opens in game state 4.)
		if ((g.state == 3 || (LP_GAME_GOTO == 0xFFF8 && g.state == 4))
		    && g.section == LP_GAME_GOTO_SECTION
		    && ++talk_frames == (unsigned) LP_GAME_GOTO_AFTER) {
			if (LP_GAME_GOTO == 0xFFFF)
				ctx.pc = closeup;
			else if (LP_GAME_GOTO == 0xFFFE)
				ctx.pc = verdict;
			else if (LP_GAME_GOTO == 0xFFFD)
				ctx.pc = visitor;
			else if (LP_GAME_GOTO == 0xFFFC)
				ctx.pc = marks;
			else if (LP_GAME_GOTO == 0xFFFB)
				ctx.pc = game_over;
			else if (LP_GAME_GOTO == 0xFFFA)
				ctx.pc = plan;
			else if (LP_GAME_GOTO == 0xFFF9)
				ctx.pc = guilty;
			else if (LP_GAME_GOTO == 0xFFF8)
				ctx.pc = visitor3;
			else if (LP_GAME_GOTO == 0xFFF7)
				ctx.pc = breakdown;
			else if (LP_GAME_GOTO == 0xFFF6)
				ctx.pc = testimony;
			else if (LP_GAME_GOTO == 0xFFF5)
				ctx.pc = case_end;
			else if (LP_GAME_GOTO == 0xFFF4)
				ctx.pc = gavel;
			else
				AaVm_GoTo(&ctx, &g, LP_GAME_GOTO);
		}
		// The touch machine is not where the message expects it, so
		// the idle test of LP_GAME_AUTO never passes: A every half
		// second from the jump on.
		if (talk_frames >= (unsigned) LP_GAME_GOTO_AFTER
		    && frames_run % 30u == 0u)
			pad.pressed |= AA_KEY_A;
		// And on the way there: a section's start may ask to save the
		// cleared stage first (sections 2 and 4), which the idle test
		// of LP_GAME_AUTO does not answer.
		if (g.state != 3 && talk_frames == 0u && frames_run % 30u == 15u)
			pad.pressed |= AA_KEY_A;
	}
	if (LP_GAME_START_AT) {
		static int asked;

		if (g.state == 10)
			asked = 1;
		if (!asked && g.state == 3 && frames_run >= (unsigned) LP_GAME_START_AT)
			pad.pressed |= AA_KEY_START;
		// The question's cursor starts on No from Start: Left until it
		// is on Yes, so LP_GAME_AUTO's A saves (a suspended game).
		if (g.state == 10 && g.card_option != 0)
			pad.pressed |= AA_KEY_LEFT;
	}
	if (LP_GAME_CHOICE_AWAY)
		ChoiceAway(&pad);
	if (LP_GAME_SELECT && touch.mode[0] == 3 && touch.phase[0] == 1) {
		unsigned k = frames_run % 240u;

		if (k == 0u)
			pad.pressed |= AA_KEY_LEFT;
		// And the art's scroll (AA_SELECT_SCROLL_BY_HAND): Down held
		// from the second second, Up from the third.
		if (k >= 60u && k < 120u) {
			pad.held |= AA_KEY_DOWN;
			if (k == 60u)
				pad.pressed |= AA_KEY_DOWN;
		} else if (k >= 120u && k < 180u) {
			pad.held |= AA_KEY_UP;
			if (k == 120u)
				pad.pressed |= AA_KEY_UP;
		}
	}
	// With LP_GAME_START_AT, A holds off for four seconds after a
	// resume, so a capture sees the line the game came back to.
	if (LP_GAME_START_AT) {
		static unsigned hold;

		if (g.state == 13 && g.sub_state == 8)
			hold = 240;
		else if (hold)
			hold--;
		if (hold)
			goto no_auto;
	}
	// The route player: the pad from the case's baked decisions, B held
	// where the driver allows the fast-forward (platform/lp_route.c).
	if (LP_GAME_ROUTE)
		LP_RoutePad(&ctx, &g, &pad);
	// With LP_GAME_AUTO_SKIP (frames), LP_GAME_AUTO also holds B, which
	// fast-forwards every message (AA_SKIP_ALL), and each choice is left
	// on the screen that many frames before it is answered: a timed
	// capture then reaches the trial's later choices in minutes and
	// cannot miss one.
	if (LP_GAME_AUTO && LP_GAME_AUTO_SKIP) {
		static unsigned shown;

		if (!LP_ChoiceUp()) {
			shown = 0;
			pad.held |= AA_KEY_B;
		} else if (shown < (unsigned) LP_GAME_AUTO_SKIP) {
			shown++;
			goto no_auto;
		}
	}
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

no_auto:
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

	LP_WHERE(0x10);
	if (scene.picture_changed) {
		// 0x02000EA8-0x02000F0C: the loader's frame. The original's
		// sub_0201EE94 spreads the picture's transfers over several
		// frames with +0x14 counting them; the port's loader takes the
		// whole picture in one, and the frame is as long as it is.
		LP_SceneKeepLayer2(scene.flags15 & 4u);
		AaPort_Background(scene.picture);
		// And the view placed in the same frame: the DS's loop calls
		// sub_0201D3D4 at 0x02000E9C as the loader ends, whose tall and
		// wide branches set the start scroll, so no frame shows a
		// picture at (0, 0). Placed only by the next frame's scroll,
		// the intro's statue showed its top for a frame (the user).
		LP_SceneScroll(scene.scroll_x, SceneViewY(&scene));
		// **The room's story details go on with it**: the DS's loop
		// calls sub_0205D77C(scene picture) at 0x02000E8C, before the
		// benches, as every load the script asks for ends. Left out, a
		// room the script put back (after a Talk, a Present) stood
		// without its pasted detail -- Grossberg's photos, the paper
		// with "Maya" in blood -- until a state reloaded it; the census
		// over the four routes (host/walk.c, WALK_DETAIL) found ten such
		// stretches, up to 2,700 frames, and none with this call.
		AaInvest_RoomDetail(&g, scene.picture & 0x7FFFu);     // 0x02000E8C
		AaAnim_Benches(&ctx, &g, scene.picture);  // sub_0201D3D4 at 0x02000E9C
		// The old picture's figures go before the new one is drawn, as
		// the DS's pass drops them when its load ends (src/aa_anim.c).
		AaAnim_LoadSweep(&g);
		scene.picture_changed = 0;
		load_unshown = 1;
		AaTouch_Frame(&ctx, &g, &pad);          // sub_0203C250, always
	} else {
		LP_WHERE(0x11);
		AaVm_Frame(&ctx, &g, &pad);             // sub_0202513C
		LP_WHERE(0x12);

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
			LP_SceneKeepLayer2(scene.flags15 & 4u);
			AaPort_Background(scene.picture);
			LP_SceneScroll(scene.scroll_x, SceneViewY(&scene));
			AaInvest_RoomDetail(&g, scene.picture & 0x7FFFu);     // 0x02000E8C
			AaAnim_Benches(&ctx, &g, scene.picture);
			AaAnim_LoadSweep(&g);
			scene.picture_changed = 0;
			load_unshown = 1;
			AaTouch_Frame(&ctx, &g, &pad);  // sub_0203C250, always
			AaFrame_Fade2(&g);              // sub_02017818, always
			AaSound_Frame(g.sound);         // sub_02025438, always
			goto loaded;
		}
		LP_WHERE(0x13);
		AaFrame_Window(&ctx, &g);               // sub_0201C5EC
		AaFrame_IconWindow(&ctx, &g);           // sub_02030290
		AaFrame_Shake(&g);                      // sub_02019490's head
		LP_SceneShake(g.shake_dx, g.shake_dy);
		AaState_Run(&ctx, &g, &pad);            // sub_02019490's dispatch
		// **stand-in**: a game state or sub-state this port has no code
		// for is handed straight back in the talk state and counted, as
		// the harness and the walker do. Every game state 0-14 has its
		// code (AaState_Run), so what lands here is a number past a
		// state's own table.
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
		load_unshown = 0;
		AaFrame_Scroll(&g);                     // sub_0201F110's tail
		LP_SceneScroll(g.scene->scroll_x, SceneViewY(g.scene));
	LP_SceneSlideFrame(&ctx, &g);   // sub_0201F110's head: the strip under a slide
		AaFrame_Fade(&g);                       // sub_02017ADC
		AaFrame_PaletteFx(&g);                  // sub_02016F04
		AaFrame_Fade2(&g);                      // sub_02017818 (0x02000F14)
		AaSound_Frame(g.sound);                 // sub_02025438 (0x02000F1C)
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
		if (touch.request == request_last && !AaTouch_RequestKept(&touch)
		    && ++request_age > REQUEST_LIMIT) {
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
	int record_view, scene_hidden;

	if (unpack_error)
		return;
	began = LP_ClockMS();
#ifdef LP_LOADTRACE
	LP_TraceSplit(0);
#endif
	LP_TextStepBegin();
	LP_AnimFrameBegin();
	for (k = 0; k < catch_up && !unpack_error; ++k)
		Logic(held, k ? 0u : pressed);
	catch_up = 1;
#ifdef LP_LOADTRACE
	if (resume_marks) {
		resume_marks--;
		LP_TraceMark('P', display.flags, (uint32_t) display.text_scroll_y
		             | (uint32_t) LP_WindowShown() << 16
		             | (uint32_t) ctx.window_shown << 24);
	}
#endif
	// **The close-ups' speed lines**: picture 0x42 is on BG3 over a map
	// that repeats it, so screen column x shows its column (x + BG3's
	// offset) & 0xFF (0x0201D5A4-0x0201D5FC); AaFrame_Scroll moves the
	// offset 14 a frame while opcode 46's scroll runs, and opcode 1F puts
	// it at 8, where it stays until the next picture. The restore reads
	// the backdrop shifted, the whole view each frame it moves. Only
	// while 0x42 is the backdrop loaded, not only the one asked for: a
	// quit under the lines left the scene's word at 0x42 and scrolled the
	// title's logo instead (the statics audit, 2026-10-26).
	{
		static unsigned lines_x = 0xFFFFu, lines_loads;

		if (LP_SceneLoads() != lines_loads) {
			lines_loads = LP_SceneLoads();  // a load put the view back at 0
			lines_x = 0xFFFFu;
		}
		if (scene.picture == 0x42u && LP_ScenePicture() == 0x42u && !LP_SceneLent()) {
			unsigned ox = display.layer1_x & 0xFFu;

			if (ox != lines_x) {
				LP_FbBackdropScroll(ox, 0);
				lines_x = ox;
			}
		} else {
			lines_x = 0xFFFFu;
		}
	}
	// The backdrop this frame shows is settled before the clear below:
	// the room given back when the record has gone, the record's art
	// composed when it comes (LP_RecordPrepare) -- each lays its own
	// colours, and after the clear they went out over the other one's
	// picture for a frame (the user, perf9: the room in the record's
	// palette before the record opened).
	LP_PopupBanks(&g);              // before the objects are given theirs
	LP_AnimExtraBanks(LP_RecordUp(&g) || LP_PopupUp(&g) ? 0u : 2u);
	record_view = LP_RecordView(&g);
	// **Nothing of the scene over a Check either.** The Check's picture
	// is the DS's touch screen, under the top screen's scene, box and
	// line; on the port it is the view, and the box with the line read
	// over Maya's phone call (the user, perf21). The record has not got
	// the view then (its art is not drawn; the picture is the scene's
	// own load), so this is the record's test widened for the drawing.
	scene_hidden = record_view || AaRecord_CheckUp(&g);
	// And no dim on a Check: its picture is the DS's touch screen, which
	// the banner's dim never reaches, but here it takes the picture's
	// banks, which the dim darkens -- case 3's map and Powers's photo
	// came up dark from Gumshoe's "hear it again?" (the user, perf32).
	LP_FadeDimHold(scene_hidden);
	// The record has gone (and no Check is up): its art was the backdrop,
	// so the room's picture comes back, with its pasted details, placed.
	if (LP_SceneLent() && !record_view && !AaRecord_CheckUp(&g)) {
		LP_SceneGiveBack(g.scene->picture);
		AaInvest_RoomDetail(&g, g.scene->picture & 0x7FFFu);
		LP_SceneScroll(g.scene->scroll_x, SceneViewY(g.scene));
		// The objects' banks were the record's art: what lays its
		// colours once lays them again (the objects do every frame).
		LP_ChoiceRepalette();
		LP_Layer2Repalette();
	}
	// A shout presented from the record starts with the room it is
	// drawn over (platform/lp_sound.c).
	LP_SoundShoutRelease();
	LP_RecordPrepare(&g);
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
	// The investigation's menus follow the machine first: what the
	// sync lays on the palette (a place's colours, the static's greys)
	// must go out with the pixels drawn for the same highlight. Synced
	// after the draw, the frame the highlight moved showed the last
	// place's picture in the new one's colours (route/c2_1212).
	LP_MenuSync(&g);
	// The backdrop is in the framebuffer already (LP_FbClear put it
	// back); the objects go over it, then layer 2 (the gavel's burst,
	// an overlay), the choice's answers, the court record or the
	// pop-up (the whole view, D12), the investigation's menus, the
	// dialogue box, the Examine cursor.
	// Under a question (the save's, the erase's) the top is blank to the
	// box (AaPort_MenuScreen): nothing of the scene is drawn.
	// Nothing of the scene is drawn under the record: it has the whole
	// view, and the objects' banks are its art's while it does.
	// **The peek**, offered while the box is up over the scene and
	// nothing is open over it (lp_window.c; DIFFERENCES.md).
	{
		int offered = !LP_MenuBlank() && !scene_hidden && LP_WindowUp(&display)
		              && !(LP_ChoiceUp() && !AaChoice_Away(&touch))
		              && !LP_MenuUp() && !LP_PopupUp(&g) && !LP_RecordUp(&g)
		              && !LP_CursorUp();

		if (!offered)
			peek_latch = 0;
		if (XexamWaiting() && !scene_hidden && LP_WindowUp(&display))
			LP_WindowPeek(1, xexam_hide);   // B, not Down: the cursor's
		else {
			LP_WindowPeek(offered, peek_held || peek_latch);
			if (LP_WindowPeeking() && peek_held)
				peek_hold = 1;          // the keys held back (Logic)
		}
	}
	if (!LP_MenuBlank() && !scene_hidden) {
#ifdef LP_LOADTRACE
		uint32_t t0 = LP_ClockMS(), t1;
#endif
		LP_WHERE(0x20);
		LP_SpriteUnderCheck(&display);  // before the characters: see lp_sprite.c
		LP_WHERE(0x21);
		LP_WindowPrepare(&display);     // a held tag with no box goes first
		LP_WHERE(0x22);
		// 0x0201D414: picture 0x1E's counter over the visitor, unless
		// opcode 4D turned it off (scene +0x15 bit 0).
		LP_AnimBand(scene.picture == 0x1Eu && !(scene.flags15 & 1u)
		            ? 152 : 0);
		LP_AnimDraw(&g);
#ifdef LP_LOADTRACE
		t1 = LP_ClockMS();
#endif
		LP_SpriteDrawUnder(&display);   // OBJ priority 3: under BG2 and the box
#ifdef LP_LOADTRACE
		// 'O': the objects' draw and the interface sprites' under the
		// box, when either is long -- which of the two a slow scene is
		// -- and in the top half of the second, the character's partial
		// redraws so far (LP_AnimPartial).
		if (LP_ClockMS() - t0 >= 8u)
			LP_TraceMark('O', t1 - t0, (LP_ClockMS() - t1) | LP_AnimPartial() << 16);
#endif
		LP_AnimDrawMid(&g);     // objects at 2: over those, still under the box
		LP_Layer2Draw(&display);
		LP_SpriteDrawMid();     // the script's sprites at 2: under the box too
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
	// While the court record has the view (D12) the box, the icon window
	// and the interface sprites wait under it, as they do on the DS's
	// top screen: nothing hides them there, and the R of a testimony
	// (state6_sub1, 0x0202E4FC) leaves the box and the line alone.
	LP_WHERE(0x23);
	if (!scene_hidden && !LP_WINDOW_HIDE)
		LP_WindowDraw(&display);
	else if (!record_view)
		LP_WindowArrow();       // the Check's page arrow (AaPort_Arrow)
	LP_WHERE(0x24);
	{
		int px, py;

		// The case-end reveal's panel, under its line (src/aa_title.c),
		// the part card's (src/aa_part.c) and the Continue screen's.
		if (AaTitle_Panel(&g, &px))
			LP_WindowPanel(px, AA_PANEL_Y);
		else if (AaState_CardPanel(&g, &px, &py))
			LP_WindowPanel(px, py);
		if (AaTitle_ContinuePanel(&g, &px))
			LP_WindowContinue(px);
		// The port's Settings, over the dimmed logo.
		LP_SettingsDraw(&g);
		// The episode select's case banner, once a case is chosen.
		{
			unsigned ep;
			int bx, by;

			if (AaTitle_Banner(&g, &ep, &bx, &by))
				LP_WindowBanner(ep, bx, by);
		}
		// The save question's and the erase prompt's, their line on it.
		if (AaSave_PanelX(&g, &px))
			LP_WindowSavePanel(px);
		if (AaSave_HintX(&g, &px))
			LP_WindowSaveHint(px);
	}
	// The item icon window, on the same layer -- and not under the save
	// question, whose sub-state 1 (0x02027958) hides every OAM entry and
	// clears the maps the box and the icon are on.
	if (!LP_MenuBlank() && !scene_hidden)
		LP_IconDraw();
#ifdef LP_LOADTRACE
	LP_TraceSplit(3);
#endif
	// The objects at OBJ priority 0-1, over the box: the shouts.
	if (!LP_MenuBlank() && !scene_hidden)
		LP_AnimDrawOver(&g);
	// The interface sprites at OBJ priorities 0-2 and the verdict's
	// letters are above every BG on the DS -- above the box (the
	// caption's bracket sits on it) and below the text, which is OAM
	// 0-23 (platform/lp_text.c blits it after the step). The ones at
	// priority 3 went in above, under the box.
	if (!LP_MenuBlank()) {
		if (!scene_hidden)
			LP_SpriteDraw();
		LP_VerdictDraw();
		LP_CursorDraw(&g);
	}
	LP_RecordSync(&g);
	// The fade the core stepped, on the palette: last, after every other
	// palette writer this frame (the Loopy has no brightness register).
	// A Check fades with the second screen, which is what it is.
	LP_WHERE(0x25);
	LP_FadeApply(&display, AaRecord_CheckLevel(&g));
	LP_WHERE(0x26);
#ifdef LP_LOADTRACE
	LP_TraceSplit(4);
#endif

	LP_TextStepEnd();
	LP_TextMark();
	// The frame asking for a sticker is drawn: it is printed once it has
	// been presented.
	print_ready = print_want;
	step_ms = (unsigned) (LP_ClockMS() - began);
	// A picture's load is one long frame (above); the peak is for what
	// an ordinary frame costs.
	if (step_ms > step_ms_max && step_ms < 100u)
		step_ms_max = step_ms;
#ifdef LP_SANITY
	// **An unattended run's self-check**, on the debug port (prefix "Z"):
	// the box drawn while its colours or the text's inks are not as
	// loaded (case 2's grey box, perf30); a port trap (a request the
	// backend could not honour) as it is counted; a frame whose drawing
	// took 100 ms or more without a picture load; and a heartbeat every
	// thirty seconds with where the script is.
	{
		static unsigned last_mask, trap_seen[LP_PORT_TRAPS], trap_said[LP_PORT_TRAPS];
		static unsigned loads_was, slow_said;
		unsigned k;

		if (!LP_MenuBlank() && !scene_hidden && LP_WindowUp(&display)
		    && !LP_WindowPeeking()) {
			unsigned mask = LP_WindowColoursWrong();

			if (mask && mask != last_mask)
				printf("Z pal m%x s%u g%x st%u f%u\n", mask, (unsigned) g.section,
				       (unsigned) ctx.message, (unsigned) g.state, frames_run);
			last_mask = mask;
		}
		for (k = 0; k < LP_PORT_TRAPS; ++k) {
			unsigned n = LP_PortTrapCount(k);

			if (n != trap_seen[k] && trap_said[k] < 30u) {
				printf("Z trap%u n%u s%u g%x st%u f%u\n", k, n, (unsigned) g.section,
				       (unsigned) ctx.message, (unsigned) g.state, frames_run);
				trap_said[k]++;
			}
			trap_seen[k] = n;
		}
		if (step_ms >= 100u && LP_SceneLoads() == loads_was && slow_said < 50u) {
			printf("Z slow %u s%u g%x st%u f%u\n", step_ms, (unsigned) g.section,
			       (unsigned) ctx.message, (unsigned) g.state, frames_run);
			slow_said++;
		}
		loads_was = LP_SceneLoads();
		if (frames_run % 1800u == 0u)
			printf("Z beat f%u s%u g%x st%u\n", frames_run, (unsigned) g.section,
			       (unsigned) ctx.message, (unsigned) g.state);
	}
#endif
	LP_StateCrcFrame();
#ifdef LP_STATS_SERIAL
	// **A console reading** (LoopyMSE under-reports cost): once a second,
	// one short line on the debug port -- frames drawn, game frames run,
	// and the drawing step's average and worst in ms. Read through the
	// Floopy Drive's serial link at 38400 (LP_SERIAL_BAUD) with a logger
	// on the PC. The line itself costs about 10 ms once a second.
	{
		static uint32_t t0;
		static unsigned draws, sum, worst, logic0;
		uint32_t now = LP_ClockMS();

		draws++;
		sum += step_ms;
		if (step_ms > worst && step_ms < 100u)
			worst = step_ms;
		if (now - t0 >= 1000u) {
			printf("F d%u g%u a%u w%u\n", draws, frames_run - logic0,
			       draws ? sum / draws : 0u, worst);
			t0 = now;
			draws = sum = worst = 0;
			logic0 = frames_run;
		}
	}
#endif
}
