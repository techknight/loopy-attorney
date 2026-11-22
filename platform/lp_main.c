// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Entry point and the platform boundary.
//
// The hardware-free core (src/) will run the game; this file brings the
// backend up and runs the frame loop. For now it is a bring-up ROM: a test
// card that marks out the 256x192 game view and the 32-line status strip
// under it (src/aa_screen.h), a grey ramp and colour bars that prove BM0 and
// the palette path, overscan rulers on all four edges, a row of boxes in the
// strip for the pad's twelve buttons, and Start plays a note through the
// sound driver -- which proves the SCI1 transmitter, the ITU1 tick and the
// vector table in one go.
//

#include <stdio.h>

// platform/lp_game.c's capture switch: no box, so no line either.
#ifndef LP_WINDOW_HIDE
#define LP_WINDOW_HIDE 0
#endif
#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_trace.h"
#include "lp_video.h"
#include "lp_splash.h"

#include "lps.h"

#include "aa_screen.h"
#include "lp_text.h"
#if defined(LP_SCENE_message) || defined(LP_SCENE_game)
// SCENE=game is the game (platform/lp_game.c); SCENE=message the
// bring-up harness that runs one section from one message
// (platform/lp_message.c). Both step the same core and share this
// loop, the pad's mapping and the strip.
#ifdef LP_SCENE_game
#include "lp_game.h"
#define SceneInit       LP_GameInit
#define SceneStep       LP_GameStep
#define SceneCtx        LP_GameCtx
#define SceneGlobals    LP_GameGlobals
#define SceneStepMS     LP_GameStepMS
#define SceneStepPeak   LP_GameStepPeak
#else
#include "lp_message.h"
#define SceneInit       LP_MessageInit
#define SceneStep       LP_MessageStep
#define SceneCtx        LP_MessageCtx
#define SceneGlobals    LP_MessageGlobals
#define SceneStepMS     LP_MessageStepMS
#define SceneStepPeak   LP_MessageStepPeak
#endif
#include "lp_port.h"
#include "lp_anim.h"
#include "lp_fade.h"
#include "lp_layer2.h"
#include "lp_strip.h"
#include "lp_cursor.h"
#include "lp_mouse.h"
#include "lp_mouse_auto.h"
#include "lp_record.h"
#include "lp_scene.h"
#include "lp_sprite.h"
#include "lp_window.h"
#include "lp_route.h"
#include "aa_vm.h"
#endif
#if defined(LP_SCENE_picture) || defined(LP_SCENE_message) || defined(LP_SCENE_game)
#include "aa_pack.h"
#include "aa_render.h"
#include "aa_touch.h"
#include "lp_scene.h"
#endif

void LP_SoundInit(void);
int LP_SoundUp(void);

// **The strip's bring-up instruments** -- lamps, the frame-cost ruler,
// the pair cache, the fade, the trap tally -- in the strip's lower half.
// The harness keeps them; the game's strip is the interface alone (its
// second row is the labels'). LP_INSTRUMENTS=1
// in CFLAGS_EXTRA puts them back on the game for a measuring capture.
#ifndef LP_INSTRUMENTS
#ifdef LP_SCENE_message
#define LP_INSTRUMENTS 1
#else
#define LP_INSTRUMENTS 0
#endif
#endif
#ifdef LP_SCENE_audio
// SCENE=audio: the audition ROM. The tracks and effects the bake carries
// (tools/aa_audio.py), each played through the game's own hooks
// (platform/lp_sound.c), so what is heard is what the game sends.
#include "aa_sound.h"
int LP_SoundHasTrack(unsigned number);
int LP_SoundHasEffect(unsigned number);
// How far the numbers run: 32 tracks and 128 effects in the game's bake,
// 64 and 256 in the sound-test ROM's (AA_AUDIO_AUDITION).
unsigned LP_SoundTrackSlots(void);
unsigned LP_SoundEffectIds(void);
// The sound-test ROM's playlist, question by question (0 items on the
// game's bake: the plain jukebox then).
unsigned LP_SoundPlayCount(void);
const char *LP_SoundPlayItem(unsigned i, unsigned *question, int *effect, unsigned *id);
const char *LP_SoundQuestion(unsigned q);
#endif
#ifdef LP_BENCH_INFLATE
void LP_BenchInflate(void);
#endif
#ifdef LP_BENCH_MEM
void LP_BenchMem(void);
#endif

// Palette: 0 black; 1..15 a grey ramp; 16.. solid colours.
#if defined(LP_SCENE_message) || defined(LP_SCENE_game)
// **Not 16..31 in a scene**: that is the character's palette bank
// (platform/lp_anim.c), and the first character to arrive repaints it --
// which turned the strip and its lamps the judge's colours before this was
// noticed. Nor 1, 2, 4, 5, 13, 14 or 15, which the window and its name
// tags took (tools/aa_window_gen.py), nor 3, 6, 9, 12, the font's ink.
// What is left of the text layer's bank is exactly these four.
// The bring-up readouts draw in the font's inks (red, yellow, white):
// the item icon window's box took the bank's last three entries
// (tools/aa_window_gen.py), and only 11 is still the strip's own.
#define C_DARK   12
#define C_HELD   6
#define C_FRAME  3
#define C_STRIP  11
#define C_GRID   11
#define C_BAR0   24
#else
#define C_DARK   16
#define C_HELD   17
#define C_FRAME  18
#define C_STRIP  19
#define C_GRID   20
#define C_BAR0   24	// eight colour bars, C_BAR0..C_BAR0+7
#endif

#if defined(LP_SCENE_text) || defined(LP_SCENE_message) || defined(LP_SCENE_picture) \
    || defined(LP_SCENE_audio)
// SCENE=text: the game's own font on the Loopy, drawn through the same
// AaPort_Glyph the core calls.
//
// The glyph numbering is the script's, not ASCII (tools/aa_script.py):
// 0..9 are the digits, 0x0A..0x23 'A'..'Z', 0x24..0x3D 'a'..'z', and
// 0xFF is the space. So this maps a C string onto the game's glyphs
// rather than inventing a font of its own.
#define GLYPH_SPACE 0xFF

// Declared with the rest of the port interface in src/aa_vm.h; spelled
// out here so a bring-up ROM does not pull the core's header in.
void AaPort_Glyph(unsigned glyph, unsigned pen_x, unsigned line,
                  unsigned colour, unsigned centre_mode);
void AaPort_TextClear(void);
void AaPort_TextPlace(unsigned margin, unsigned y);

static unsigned GlyphOf(char c)
{
	if (c >= '0' && c <= '9')
		return (unsigned) (c - '0');
	if (c >= 'A' && c <= 'Z')
		return 0x0Au + (unsigned) (c - 'A');
	if (c >= 'a' && c <= 'z')
		return 0x24u + (unsigned) (c - 'a');
	switch (c) {
	case ':': return 0xEDu;
	case ',': return 0xEFu;
	case '-': return 0x100u;
	case '\'': return 0xF3u;
	default:  return GLYPH_SPACE;
	}
}

// Draw a line the way the core's text path does: a glyph at the pen, then
// the pen moved on by the original's own advance.
static void TextLine(const char *s, unsigned line, unsigned colour)
{
	unsigned pen = 0;

	for (; *s; ++s) {
		unsigned g = GlyphOf(*s);

		AaPort_Glyph(g, pen, line, colour, 0);
		pen += LP_TextAdvance(g);
	}
}

// An unsigned decimal, appended into a caller's buffer.
static unsigned Num(char *out, unsigned at, long v)
{
	char tmp[12];
	unsigned n = 0;

	if (v < 0) {
		out[at++] = '-';
		v = -v;
	}
	do {
		tmp[n++] = (char) ('0' + (v % 10));
		v /= 10;
	} while (v && n < sizeof tmp);
	while (n)
		out[at++] = tmp[--n];
	return at;
}

// Two hex digits, as the script and the notes name tracks and effects.
static unsigned Hex2(char *out, unsigned at, unsigned v)
{
	static const char digits[] = "0123456789ABCDEF";

	out[at++] = digits[(v >> 4) & 15u];
	out[at++] = digits[v & 15u];
	return at;
}
#endif

#ifdef LP_SCENE_picture
// SCENE=picture: the game's own backgrounds on the Loopy.
//
// Left and right walk the pictures the pack carries (tools/aa_pack_gen.py);
// the readout is drawn through the text canvas in palette entries 0..15,
// over a picture that uses 32..255. That the two do not interfere is the
// palette split working, not luck -- no 8bpp background in cases 1-4 uses
// an index below 32, and the generator refuses one that would.
static unsigned pic_now;

// The next picture ID the pack carries, wrapping. The numbering is the
// game's own and has holes in it: the wide ones are left out of the pack
// until their scroll is designed (notes\docs\gfx_formats.md).
static unsigned PicStep(unsigned from, int dir)
{
	int n = (int) AaPack_PictureCount();
	int i = (int) from;
	AaPackInfo info;
	int tries;

	for (tries = 0; tries < n; ++tries) {
		i = (i + dir + n) % n;
		if (AaPack_PictureInfo((unsigned) i, &info))
			return (unsigned) i;
	}
	return from;
}
#endif

static void FbBox(int x, int y, int w, int h, uint8_t c)
{
	uint8_t *fb = LP_Fb();
	int r;

	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > LP_FB_W) w = LP_FB_W - x;
	if (y + h > LP_FB_H) h = LP_FB_H - y;
	if (w <= 0 || h <= 0)
		return;
	for (r = 0; r < h; ++r)
		memset(fb + (y + r) * LP_FB_W + x, c, (size_t) w);
	LP_FbTouch(x, y, w, h);
}

#if defined(LP_SCENE_message) || defined(LP_SCENE_game)
// What a frame costs: from the top of the loop to the end of the blit,
// the wait for the field left out. The PROFILE ruler draws it. It drew
// the game's step alone until 2026-09-26, which left out the clear, the
// strip, the text and the blit -- a pan's two 49 KB copies among them --
// and so read under a field on the console while the pan ran at half
// rate. With it, how many of the last 64 frames took more than a field.
static uint32_t frame_top, frame_cost, frame_peak;
static uint8_t frame_over[64];
static unsigned frame_over_at, frames_over;

static void Present(void)
{
	uint32_t cost;

	LP_WHERE(0x04);
	LP_VideoBlit();
	cost = LP_ClockMS() - frame_top;
	frame_cost = cost;
	if (cost > frame_peak && cost < 100u)
		frame_peak = cost;          // a load is not a frame
	frames_over -= frame_over[frame_over_at];
	frame_over[frame_over_at] = cost > 16u;
	frames_over += frame_over[frame_over_at];
	frame_over_at = (frame_over_at + 1u) & 63u;
	LP_WHERE(0x05);
	LP_VideoFlip();
	LP_ClockFrameMark();
	LP_WHERE(0x01);
}
#endif

static void FbFrame(int x, int y, int w, int h, uint8_t c)
{
	FbBox(x, y, w, 1, c);
	FbBox(x, y + h - 1, w, 1, c);
	FbBox(x, y, 1, h, c);
	FbBox(x + w - 1, y, 1, h, c);
}

#ifdef LP_POISON
// CFLAGS_EXTRA=-DLP_POISON: the video memories filled with a pattern
// before anything sets them up. The console powers up with whatever they
// held; LoopyMSE powers up zeroed, so a screen that leans on a zero it
// never wrote looks right only there (the grey box of e5f7ffb). A build
// with this and one without should capture the same.
// LP_POISON is a mask: 1 the bitmap, 2 the tiles, 4 OAM, 8 the palette.
// Use 13 under LoopyMSE: with the whole tile memory filled its screen
// stays black, although LP_VideoInit leaves every tile word 0 (read back)
// and the game runs on -- the fill meets its BIOS's first mode change,
// which on the console comes after the BIOS's own start-up.
static void Poison(void)
{
	uint32_t x = 0x9E3779B9u;
	unsigned i;

	if (LP_POISON & 1)
		for (i = 0; i < sizeof VDP.BITMAP_VRAM / 2; ++i) {
			x = x * 1664525u + 1013904223u;
			VDP.BITMAP_VRAM[i] = (uint16_t) (x >> 16);
		}
	if (LP_POISON & 2)
		for (i = 0; i < sizeof VDP.TILE_VRAM / 2; ++i) {
			x = x * 1664525u + 1013904223u;
			VDP.TILE_VRAM[i] = (uint16_t) (x >> 16);
		}
	if (LP_POISON & 4)
		for (i = 0; i < sizeof VDP.OAM / 4; ++i) {
			x = x * 1664525u + 1013904223u;
			VDP.OAM[i] = x;
		}
	if (LP_POISON & 8)
		for (i = 0; i < sizeof VDP.PALETTE / 2; ++i) {
			x = x * 1664525u + 1013904223u;
			VDP.PALETTE[i] = (uint16_t) (x >> 16);
		}
}
#endif

#ifdef LP_COST_DUMP
#include "serial.h"

// CFLAGS_EXTRA=-DLP_COST_DUMP=<frame>: at the top of that frame of the
// main loop, work RAM and the CPU's on-chip RAM go out over the serial
// port as they are, for tools/lp_cost.py's `frame`, which runs the frame's
// own calls from them in its model of the console. Each block is a line
// "COSTDUMP <address> <bytes>" and then the bytes, and a dump ends
// "COSTEND". -DLP_COST_DUMPS=<n> dumps n frames running from there (the
// game does not move while it sends). Best with LP_SERIAL_BAUD=500000
// (the SCI's fastest at 16 MHz).
#ifndef LP_COST_DUMPS
#define LP_COST_DUMPS 1
#endif
static void CostBlock(const volatile uint8_t *p, unsigned n)
{
	printf("COSTDUMP %lx %u\n", (unsigned long) p, n);
	while (n--)
		serial_write((char) *p++);
}

static void CostDump(void)
{
	CostBlock((const volatile uint8_t *) 0x09000000u, 512u << 10);
	CostBlock((const volatile uint8_t *) 0x0F000000u, 1u << 10);
	printf("COSTEND\n");
}
#endif

int main(void)
{
	static const uint16_t pad_bits[12] = {
		GAMEPAD_BTN_UP, GAMEPAD_BTN_DOWN, GAMEPAD_BTN_LEFT, GAMEPAD_BTN_RIGHT,
		GAMEPAD_BTN_A, GAMEPAD_BTN_B, GAMEPAD_BTN_C, GAMEPAD_BTN_D,
		GAMEPAD_BTN_LTRIG, GAMEPAD_BTN_RTRIG, GAMEPAD_BTN_START,
		GAMEPAD_BTN_DETECT
	};
	// The bars: white, yellow, cyan, green, magenta, red, blue, black.
	static const uint16_t bars[8] = {
		RGB555(31, 31, 31), RGB555(31, 31, 0), RGB555(0, 31, 31),
		RGB555(0, 31, 0), RGB555(31, 0, 31), RGB555(31, 0, 0),
		RGB555(0, 0, 31), RGB555(0, 0, 0)
	};
	unsigned note_left = 0;
	unsigned i;

	LP_TRACE(1);
#ifdef LP_POISON
	Poison();
#endif
	LP_VideoInit();
	LP_TRACE(2);
	LP_InputInit();
	LP_SoundInit();
	LP_ClockInit();
	LP_TRACE(3);
#if defined(LP_SCENE_game)
	// **The input settles before the first frame.** The sampler takes
	// 80 ms to trust a mouse on the port (eight samples of hysteresis,
	// platform/lp_input.c), and the boot reads its erase chord in its
	// first frames (game state 0, sub-state 3): a mouse player holding
	// both buttons would otherwise be read as a pad holding nothing.
	while (LP_ClockMS() < 150u)
		;
	// **The Sticker Shock splash**, before anything of the game's
	// (platform/lp_splash.c). LP_SPLASH=0 leaves it out.
#ifndef LP_SPLASH
#define LP_SPLASH 1
#endif
	if (LP_SPLASH)
		LP_Splash();
#endif

#ifdef LP_BENCH_INFLATE
	LP_BenchInflate();          // does not return
#endif
#ifdef LP_BENCH_MEM
	LP_BenchMem();              // does not return
#endif

	for (i = 1; i < 16; ++i)
		LP_PalSet(i, RGB555(i * 2, i * 2, i * 2));
	LP_PalSet(C_DARK, RGB555(4, 4, 10));
	LP_PalSet(C_HELD, RGB555(4, 28, 8));
	LP_PalSet(C_FRAME, RGB555(31, 31, 31));
	LP_PalSet(C_STRIP, RGB555(2, 6, 14));
	LP_PalSet(C_GRID, RGB555(8, 8, 8));
	for (i = 0; i < 8; ++i)
		LP_PalSet(C_BAR0 + i, bars[i]);

#if defined(LP_SCENE_text) || defined(LP_SCENE_picture) || defined(LP_SCENE_audio)
	// (The game and the harness take the text's real inks from
	// sub_020251E8's palette, platform/lp_window.c.)
	// The font's ink lands on colour number 3 + 3c of the text palette
	// (docs\text.md), so those are the entries a text ROM has to make
	// legible; the grey ramp above leaves 3 nearly black.
	LP_PalSet(3, RGB555(31, 31, 31));
	LP_PalSet(6, RGB555(31, 28, 8));
	LP_PalSet(9, RGB555(12, 31, 12));
	LP_PalSet(12, RGB555(31, 16, 16));
#endif
#if defined(LP_SCENE_message) || defined(LP_SCENE_game)
	// The scene ROM's own four, in the entries the text and the window
	// leave free (above).
	LP_PalSet(C_DARK, RGB555(4, 4, 10));
	LP_PalSet(C_HELD, RGB555(4, 28, 8));
	LP_PalSet(C_FRAME, RGB555(31, 31, 31));
	LP_PalSet(C_STRIP, RGB555(2, 6, 14));
#endif
#if defined(LP_SCENE_message) || defined(LP_SCENE_game)
	// The box's colours over the grey ramp above, before anything can
	// show a box (platform/lp_window.c, LP_WindowColours).
	LP_WindowColours();
	LP_CursorInit();
	LP_MouseInit();
	SceneInit();
#endif
#ifdef LP_SCENE_picture
	// The first picture the pack carries at or after FROM= (make), so a
	// capture can be aimed at one -- a 4bpp picture, say, whose path
	// through lp_scene.c is a different one.
	pic_now = PicStep((unsigned) ((LP_SCENE_FROM + AaPack_PictureCount() - 1)
	                              % AaPack_PictureCount()), 1);
	AaPort_Background(pic_now);
#endif

	if (LP_SoundUp())
		LPS_Program(0, 0);

	for (;;) {
		uint16_t held = LP_PadHeld();
		uint16_t edges = LP_PadEdges();
		int x, y;
#ifdef LP_COST_DUMP
		{
			static unsigned frames;

			++frames;
			if (frames >= (unsigned) (LP_COST_DUMP)
			    && frames < (unsigned) (LP_COST_DUMP) + LP_COST_DUMPS)
				CostDump();
		}
#endif
#ifdef LP_LOADTRACE
		uint32_t trace_t0 = LP_ClockMS(), trace_t1, trace_scene = 0, trace_strip = 0;
#endif
#if defined(LP_SCENE_message) || defined(LP_SCENE_game)
		frame_top = LP_ClockMS();
#endif
#ifdef LP_SCENE_game
		// The fields since the last frame began, rounded (the clock
		// counts in 2 ms): the game's frames this step owes, so its
		// logic keeps the DS's 60 a second when a frame's drawing takes
		// two fields (platform/lp_game.c, LP_GameStep). At most four --
		// a character drawn whole on the console is about four fields,
		// and at three each one cost the game a field (the user, perf9:
		// the trial's characters slow) -- and one after a picture load,
		// as the DS's loader holds the script while it spreads a picture
		// over frames.
		{
			static uint32_t last_top;
			static unsigned last_loads;
			unsigned fields = 1u;

			if (last_top)
				fields = (unsigned) (((frame_top - last_top) * 60u + 500u) / 1000u);
			if (fields < 1u)
				fields = 1u;
			if (fields > 4u)
				fields = 4u;
			if (LP_SceneLoads() != last_loads) {
				last_loads = LP_SceneLoads();
				fields = 1u;
			}
			LP_GameCatchUp(fields);
			last_top = frame_top;
		}
#endif

		LP_FbClear();
#ifdef LP_LOADTRACE
		trace_t1 = LP_ClockMS();
#endif

#if defined(LP_SCENE_message) || defined(LP_SCENE_game)
		// The VM writes into the canvas through AaPort_Glyph; all this
		// has to do is step it and show the result.
		// One VM frame a display frame, which is what the original
		// runs at: the text types at the game's own speed. Stepping
		// eight at a time was a diagnostic and it typed a whole line
		// and cleared it inside one frame, so nothing was ever on
		// screen when a capture landed.
		{
			// The Loopy's pad, in the core's own bits: A advances
			// the text, B is the skip the wait honours while held.
			unsigned aheld = 0, apressed = 0;

			if (held & GAMEPAD_BTN_A) aheld |= AA_KEY_A;
			if (held & GAMEPAD_BTN_B) aheld |= AA_KEY_B;
			if (edges & GAMEPAD_BTN_A) apressed |= AA_KEY_A;
			if (edges & GAMEPAD_BTN_B) apressed |= AA_KEY_B;
			if (edges & GAMEPAD_BTN_START) apressed |= AA_KEY_START;
			// **R was never wired**, which the strip made obvious
			// the moment it started offering it: state3_sub1 sends
			// the player to the court record on AA_KEY_R and
			// nothing was ever setting it. The strip earned its
			// keep before it drew its second frame.
			if (edges & GAMEPAD_BTN_RTRIG) apressed |= AA_KEY_R;
			if (held & GAMEPAD_BTN_RTRIG) aheld |= AA_KEY_R;
			// The DS's X presents from the court record
			// (src/aa_touch_record.c); the Loopy has no X, so C.
			if (edges & GAMEPAD_BTN_C) apressed |= AA_KEY_X;
			if (held & GAMEPAD_BTN_C) aheld |= AA_KEY_X;
			// The investigation's keys: the directions move the
			// command menu's cursor, the Examine cursor (three
			// pixels a frame while held) and the Talk and Move
			// lists; L pans a wide room (game state 4's [1]).
			if (held & GAMEPAD_BTN_UP) aheld |= AA_KEY_UP;
			if (held & GAMEPAD_BTN_DOWN) aheld |= AA_KEY_DOWN;
			if (held & GAMEPAD_BTN_LEFT) aheld |= AA_KEY_LEFT;
			if (held & GAMEPAD_BTN_RIGHT) aheld |= AA_KEY_RIGHT;
			if (held & GAMEPAD_BTN_LTRIG) aheld |= AA_KEY_L;
			if (edges & GAMEPAD_BTN_UP) apressed |= AA_KEY_UP;
			if (edges & GAMEPAD_BTN_DOWN) apressed |= AA_KEY_DOWN;
			if (edges & GAMEPAD_BTN_LEFT) apressed |= AA_KEY_LEFT;
			if (edges & GAMEPAD_BTN_RIGHT) apressed |= AA_KEY_RIGHT;
			if (edges & GAMEPAD_BTN_LTRIG) apressed |= AA_KEY_L;
			// **The XN-110 mouse** (decision D1, platform/lp_mouse.c):
			// with one on the port the pad is inert, and the mouse
			// stands for its keys.
			{
				unsigned mheld, mpressed;

				if (LP_MouseInput(&mheld, &mpressed)) {
					aheld = mheld;
					apressed = mpressed;
				}
#ifdef LP_MOUSE_AUTOPILOT
				// After the read: the pointer it publishes is this
				// frame's. Published a frame stale, the emulator saw no
				// progress, sent the motion again and overshot.
				LP_MouseAutoTick();
#endif
			}
			LP_WHERE(0x02);
#if defined(LP_CRASH_TEST) && LP_CRASH_TEST > 0
			// A misaligned longword read after LP_CRASH_TEST ms: the
			// CPU address error, to prove the exception reporter
			// (boot/vectors.c) speaks.
			{
				static int crashed;

				if (!crashed && LP_ClockMS() > (uint32_t) LP_CRASH_TEST) {
					volatile uint32_t *bad = (volatile uint32_t *) 0x09000001u;

					crashed = 1;
					(void) *bad;
				}
			}
#endif
			SceneStep(aheld, apressed);
			LP_WHERE(0x03);
#ifdef LP_LOADTRACE
			trace_scene = LP_ClockMS();
#endif
#ifdef LP_SCENE_message
			// The held-through opening runs several frames a
			// present (LP_MESSAGE_RUSH): the same frames, fewer
			// waits for the screen.
			{
				unsigned k;

				// Each step draws, so each starts from a clear:
				// without it the steps' drawings piled up in one
				// present -- the judge over an answer plate the
				// step before had drawn.
				for (k = 1; k < LP_MessageRush() && LP_MessageSkipping(); ++k) {
					LP_FbClear();
					LP_MessageStep(aheld, apressed);
				}
			}
#endif
		}
		// The readout fought the VM for the canvas -- it cleared the
		// lines the game was typing into, which is why the first runs
		// looked blank while 7,585 glyphs had in fact been drawn. The
		// counters are still there (LP_Message*, LP_TextGlyphs); a ROM
		// that wants them needs a surface of its own, not this one.
#if defined(LP_MESSAGE_READOUT) && LP_MESSAGE_READOUT == 1
		{
			// A readout on the third line, in the game's own digits,
			// because a blank screen says nothing about *why*: the
			// unpack result, frames, messages finished, opcodes
			// stepped over, and calls this backend could not answer.
			char buf[64];
			unsigned n = 0;

			// Short on purpose: a readout wider than 256 px is
			// dropped by the same rule the game's text obeys, and
			// it was inflating the drop counter it was there to
			// report.
			LP_TextClearLine(2);
			buf[n++] = 'n'; n = Num(buf, n, LP_TextVmCalls());
			buf[n++] = ' ';
			buf[n++] = 'i'; n = Num(buf, n, LP_TextVmInk());
			buf[n++] = ' ';
			buf[n++] = 'q'; n = Num(buf, n, LP_TextVmSeen());
			buf[n] = 0;
			TextLine(buf, 2, 1);
		}
#endif
		// No frame around the view any more: the view is the game's
		// picture now, and a white border over it is test-card
		// furniture.
		FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_STRIP);
		// **The strip itself**, which is the game's interface and not
		// an instrument: the controls the original is offering this
		// frame (platform/lp_strip.c, decision D12). Everything below
		// it on this strip is a bring-up
		// readout and lives in the rows the labels do not use.
		LP_StripDraw(SceneCtx(), SceneGlobals());
		// The mouse's arrow, above everything; hidden while Examine's
		// own cursor sits at the pointer.
		LP_MouseDraw(LP_CursorUp());
#ifdef LP_LOADTRACE
		trace_strip = LP_ClockMS();
#endif
#if defined(LP_MESSAGE_READOUT) && LP_MESSAGE_READOUT == 2
		{
			// state/sub kind mode phase halt message, hex, on the strip.
			static const char hex[] = "0123456789ABCDEF";
			const AaGlobals *dg = SceneGlobals();
			const AaCtx *dc = SceneCtx();
			const AaTouch *dt = dg->touch;
			unsigned dd = dt->depth;
			char db[24];

			// mode phase, the scene's loads, the record's palette state,
			// the fill entry's colour, the fade and dim levels.
			unsigned loads = LP_SceneLoads(), ps = LP_RecordPalState();
			unsigned fill = LP_PalGet(240);

			(void) dc;
			// The touch kind, mode and phase, the scene's loads, the
			// record's palette mode, and the fill entry's top nibble.
			db[0] = hex[dt->state[dd] & 15];
			db[1] = hex[dt->mode[dd] & 15]; db[2] = hex[dt->phase[dd] & 15];
			db[3] = hex[loads & 15];
			db[4] = hex[LP_SpriteDrawn() & 15];   /* the sprites drawn this frame */
			db[5] = hex[LP_SpriteMissing() & 15]; /* and those with no art */
			(void) ps; (void) fill;
			// Then the pending request's two nibbles and the busy
			// word's low one: what AaTouch_Busy is made of.
			db[6] = hex[(dt->request >> 4) & 15];
			db[7] = hex[dt->request & 15];
			db[8] = hex[dt->busy_word & 15];
			// And the game state's first two bytes.
			db[9] = hex[dg->state & 15];
			db[10] = hex[dg->sub_state & 15];
			// And the sequence knob's step and its wait's low nibble.
#ifdef LP_SCENE_message
			db[11] = hex[LP_MessageSeq() & 15];
			db[12] = hex[(LP_MessageSeq() >> 8) & 15];
#else
			// The game: the message's low byte instead.
			db[11] = hex[(dc->message >> 4) & 15];
			db[12] = hex[dc->message & 15];
#endif
			// The fade's kind and the brightness, the script switch,
			// the traps' total (low digit).
			db[13] = hex[dg->fade_kind & 15];
			db[14] = hex[dg->display->brightness & 15];
			db[15] = hex[dg->script_on & 15];
			db[16] = hex[LP_PortTraps() & 15];
			db[17] = 0;
			LP_StripDebug(db);
		}
#elif defined(LP_GAME_ROUTE) && LP_GAME_ROUTE && !defined(LP_ROUTE_FOOTAGE)
		{
			// The route player's step, situation, steps taken and
			// skipped, penalties, and H while a screen is held
			// (platform/lp_route.c), so a screenshot says where it is.
			char db[24];

			LP_RouteReadout(db);
			LP_StripDebug(db);
		}
#endif
#if LP_INSTRUMENTS
		// Four lamps in the **strip**, not in the view: an instrument
		// that shares a surface with what it watches will lie, and this
		// project has the scars to prove it. Left to right: the window
		// is shown; it has been drawn at least once; something was
		// drawn of a character; an object went without a palette bank.
		FbBox(6, AA_STRIP_Y + 21, 8, 8,
		      LP_WindowShown() ? C_HELD : C_DARK);
		FbBox(18, AA_STRIP_Y + 21, 8, 8,
		      LP_WindowDraws() ? C_HELD : C_DARK);
		FbBox(30, AA_STRIP_Y + 21, 8, 8,
		      LP_AnimPiecesDrawn() ? C_HELD : C_DARK);
		FbBox(42, AA_STRIP_Y + 21, 8, 8,
		      LP_AnimPaletteClashes() ? C_FRAME : C_DARK);
		// A fifth: a layer-2 picture -- the gavel's burst or an
		// overlay -- has been loaded at least once, and bright while
		// one is actually on the screen. Without it "the flash did
		// not happen" and "the run never got that far" look the
		// same, which cost a capture to find out.
		FbBox(54, AA_STRIP_Y + 21, 8, 8,
		      LP_Layer2Loaded() ? C_FRAME
		                       : (LP_Layer2Loads() ? C_HELD : C_DARK));
		// **Objects considered, and objects drawn**: six pixels each,
		// the dim bar behind the bright one. A bright bar shorter than
		// the dim one is an object that went without a palette bank.
		//
		// This is here because "the court record's panel is not on
		// screen" has two causes that look identical in a photograph
		// -- it never reached the draw list, or it reached it and lost
		// the bank to the scene's own objects -- and three rounds of
		// changing code and re-capturing could not tell them apart.
		// Two numbers can.
		FbBox(120, AA_STRIP_Y + 21, (int) LP_AnimListCount() * 6, 3,
		      C_DARK);
		FbBox(120, AA_STRIP_Y + 25, (int) LP_AnimDrawnCount() * 6, 3,
		      C_HELD);
		// **The pair cache**, on the row above the lamps: how full the
		// arena is, out of 100 pixels, and a mark at the right when
		// the last load **failed**.
		//
		// This is the candidate the host cannot test. `Load()` asks
		// the pack for the pair and takes the object straight back out
		// again if it does not come -- and on the host the blob is a
		// stand-in that always does, so a test there says the record's
		// panel is drawable whatever the cartridge would have done.
		// The arena is 64 KB and a courtroom's cast is not small.
		FbBox(6, AA_STRIP_Y + 18, 100, 1, C_DARK);
		FbBox(6, AA_STRIP_Y + 18,
		      LP_AnimArenaSize()
		          ? (int) (LP_AnimArenaUsed() * 100u / LP_AnimArenaSize())
		          : 0,
		      1, C_HELD);
		FbBox(112, AA_STRIP_Y + 17, 4, 3,
		      LP_AnimLastError() ? C_FRAME : C_DARK);
		// And a ruler for what a frame costs: a pixel a millisecond
		// from x = 70, with a tick at 16 -- one 60 Hz field -- so a bar
		// reaching past it says the port has missed one. The dim bar
		// behind is the worst ordinary frame since boot.
		// **RIGHT, counted**, on the strip's last rows: a bar of the
		// edges the port has seen since boot, eight pixels each, over
		// a bar of the frames it was held, one pixel each -- because a
		// capture whose arrow keys the game ignored could not say
		// whether the emulator, the sampler or the game dropped them.
		{
			static unsigned right_edges, right_frames;

			if (edges & GAMEPAD_BTN_RIGHT)
				right_edges++;
			if (held & GAMEPAD_BTN_RIGHT)
				right_frames++;
			FbBox(4, AA_STRIP_Y + 29, (int) (right_edges * 8u), 1, C_FRAME);
			FbBox(4, AA_STRIP_Y + 31, (int) right_frames, 1, C_HELD);
		}
		// The whole frame, not the step (Present, above), and under it
		// the frames of the last 64 that took more than a field, one
		// pixel each: a steady 30 Hz fills it, a stutter speckles it.
		FbBox(70, AA_STRIP_Y + 21, (int) frame_peak, 8, C_DARK);
		FbBox(70, AA_STRIP_Y + 23, (int) frame_cost, 4, C_HELD);
		FbBox(70 + 16, AA_STRIP_Y + 21, 1, 8, C_FRAME);
		FbBox(70, AA_STRIP_Y + 30, (int) frames_over, 2, C_FRAME);
		// The fade, told by difference rather than by eye: the level
		// on the palette, the backgrounds loaded, and the resyncs.
		// The short bar on the right is the **banner's dim** (0..0x12),
		// which shares the palette machine with the fade and would
		// otherwise be indistinguishable from it by eye.
		FbBox(96, AA_STRIP_Y + 21, (int) LP_FadeLevel() * 2, 3, C_HELD);
		FbBox(96, AA_STRIP_Y + 25, (int) LP_FadeDimLevel() * 2, 3,
		      C_FRAME);
		FbBox(140, AA_STRIP_Y + 21, (int) LP_SceneLoads() * 4, 3, C_FRAME);
		FbBox(140, AA_STRIP_Y + 25, (int) (LP_FadeResyncs() & 31u), 3,
		      C_DARK);
		// **What the game asked for that this backend could not do**,
		// which is what platform/lp_port.c's counters were built for
		// and what nothing has shown until now: one mark a kind, lit
		// when that kind has been asked for at all, and taller the
		// more often. In LP_PORT_TRAPS order (lp_port.h): music,
		// sound, transfer, pair, background, second screen, object,
		// window, effect, tilemap, icon, control, penalty, save.
		for (i = 0; i < LP_PORT_TRAPS; ++i) {
			unsigned c = LP_PortTrapCount(i);
			int h = c ? 2 + (int) (c > 8) + (int) (c > 64) : 1;

			FbBox((int) (AA_STRIP_W - 4u - LP_PORT_TRAPS * 5u) + (int) i * 5,
			      AA_STRIP_Y + 30 - h, 4, h,
			      c ? C_FRAME : C_DARK);
		}
#endif
#if defined(LP_MESSAGE_READOUT)
		LP_TextBlit();          // the readouts are typed into the canvas
#else
		// **The text is shown only while the context says so**: the
		// DS's text is the 24 sprites sub_02023E58 writes every frame,
		// and with ctx +0x2D (window_shown) clear it ORs 0x200 into all
		// of them, hiding them -- "Hold it!" clears it and the
		// testimony's line goes with the box (state6_sub1,
		// 0x0202E4FC), and so does the box's slide (sub_0201C4B0).
		// Nor while the court record has the view (D12): on the DS the
		// line waits on the top screen, here under the record. Nor under
		// a Check, whose pages are the view as the record's art is: the
		// box goes there (platform/lp_game.c), and the line went on being
		// typed over Maya's phone log (the user, perf24).
		if (SceneCtx()->window_shown && !LP_RecordView(SceneGlobals()) && !LP_WINDOW_HIDE
		    && !AaRecord_CheckUp(SceneGlobals()) && !LP_WindowPeeking())
			LP_TextBlit();
#endif
#ifdef LP_SCENE_game
		// The picture a load just put up waits for its figures
		// (platform/lp_game.c, LP_GameHoldPresent): the old screen stays,
		// and the pages, palette and registers go out with the next step,
		// which sends what both steps drew.
		if (LP_GameHoldPresent()) {
			LP_ClockFrameMark();
			continue;
		}
#endif
#ifdef LP_LOADTRACE
		{
			uint32_t t2 = LP_ClockMS();

			Present();
			LP_TraceFrame(trace_t1 - trace_t0, trace_scene - trace_t1,
			              trace_strip - trace_scene, t2 - trace_strip,
			              LP_ClockMS() - t2);
		}
#else
		Present();
#endif
#ifdef LP_SCENE_game
		// A sticker's frame is on the screen now: the print (seconds).
		if (LP_GamePrintDue()) {
			LP_GamePrint();
			LP_ClockFrameMark();
		}
#endif
		continue;
#endif

#ifdef LP_SCENE_picture
		{
			// The picture is the framebuffer's backdrop, so the clear
			// above has already put it back: all a frame does is the
			// readout over it.
			char buf[48];
			unsigned n = 0;

			if (edges & GAMEPAD_BTN_RIGHT) {
				pic_now = PicStep(pic_now, 1);
				AaPort_Background(pic_now);
			} else if (edges & GAMEPAD_BTN_LEFT) {
				pic_now = PicStep(pic_now, -1);
				AaPort_Background(pic_now);
			}

			AaPort_TextClear();
			AaPort_TextPlace(9, 0x86);
			buf[n++] = 'p';
			n = Num(buf, n, (long) LP_ScenePicture());
			buf[n++] = ' ';
			buf[n++] = 'n';
			n = Num(buf, n, (long) LP_SceneLastResult());
			buf[n++] = ' ';
			buf[n++] = 'm';
			buf[n++] = 's';
			n = Num(buf, n, (long) LP_SceneLastMS());
			buf[n] = 0;
			TextLine(buf, 0, 0);

			FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H,
			      C_STRIP);
			LP_TextBlit();
			LP_VideoPresent();
			continue;
		}
#endif

#ifdef LP_SCENE_audio
		{
			// The audition: Left/Right the next or previous track the
			// bake carries, Up/Down the next or previous effect, each
			// started as it is reached; A plays the track again, B the
			// effect, C stops the music, Start pauses or resumes it.
			static int track = -1, effect = -1, paused;
			char buf[48];
			unsigned n = 0;
			int k;

			// **The sound-test ROM: question by question** (the user:
			// "if I'm doing Q1, then all of the Q1 sound effects need to
			// be next to each other"). Left / Right the question, Up /
			// Down its sounds, each played as it is reached; A or B plays
			// the one on show again, C stops the music, Start pauses it.
#ifdef LP_AUDIO_AUTO
			// A run with no hands through the playlist, for a capture:
			// down its first question, to the next and back, and round
			// from the first to the last.
			if (LP_SoundPlayCount()) {
				static const struct {
					uint16_t at, key;
				} keys[] = {
					{ 60, GAMEPAD_BTN_DOWN }, { 150, GAMEPAD_BTN_DOWN },
					{ 240, GAMEPAD_BTN_DOWN }, { 330, GAMEPAD_BTN_UP },
					{ 420, GAMEPAD_BTN_RIGHT }, { 510, GAMEPAD_BTN_DOWN },
					{ 600, GAMEPAD_BTN_LEFT }, { 690, GAMEPAD_BTN_LEFT },
				};
				static unsigned frame, next;

				if (next < sizeof keys / sizeof keys[0] && frame == keys[next].at)
					edges |= keys[next++].key;
				frame++;
			}
#endif
			if (LP_SoundPlayCount()) {
				static unsigned play;
				unsigned count = LP_SoundPlayCount(), q, q2, id, i, at = 0, of = 0;
				int is_effect, go = 0;
				const char *name;

				LP_SoundPlayItem(play, &q, &is_effect, &id);
				if (edges & (GAMEPAD_BTN_RIGHT | GAMEPAD_BTN_LEFT)) {
					unsigned questions = 0;

					while (LP_SoundQuestion(questions))
						questions++;
					q = (edges & GAMEPAD_BTN_RIGHT) ? (q + 1u) % questions
					                                 : (q + questions - 1u) % questions;
					for (i = 0; i < count; ++i) {
						LP_SoundPlayItem(i, &q2, &is_effect, &id);
						if (q2 == q)
							break;
					}
					play = i < count ? i : 0u;
					go = 1;
				} else if (edges & (GAMEPAD_BTN_UP | GAMEPAD_BTN_DOWN)) {
					int dir = (edges & GAMEPAD_BTN_DOWN) ? 1 : -1;

					// Round within the question's own items.
					for (i = 0; i < count; ++i) {
						play = (play + count + (unsigned) dir) % count;
						LP_SoundPlayItem(play, &q2, &is_effect, &id);
						if (q2 == q)
							break;
					}
					go = 1;
				} else if (edges & (GAMEPAD_BTN_A | GAMEPAD_BTN_B)) {
					go = 1;
				}
				name = LP_SoundPlayItem(play, &q, &is_effect, &id);
				if (go) {
					if (is_effect) {
						AaPort_EffectStart(id);
					} else {
						paused = 0;
						AaPort_MusicStart(id);
					}
				}
				if (edges & GAMEPAD_BTN_C) {
					paused = 0;
					AaPort_MusicStop();
				}
				if ((edges & GAMEPAD_BTN_START) && (LPS_MusicPlaying() || paused)) {
					paused ^= 1;
					AaPort_MusicPause(paused);
				}
				// "2 of 6": where the one on show stands in its question.
				for (i = 0; i < count; ++i) {
					LP_SoundPlayItem(i, &q2, &k, &id);
					if (q2 != q)
						continue;
					of++;
					if (i == play)
						at = of;
				}
				LP_SoundPlayItem(play, &q, &is_effect, &id);
				AaPort_TextClear();
				AaPort_TextPlace(16, 48);
				TextLine(LP_SoundQuestion(q), 0, 0);
				n = Num(buf, 0, (long) at);
				memcpy(buf + n, " of ", 4);
				n = Num(buf, n + 4, (long) of);
				buf[n++] = ':';
				buf[n++] = ' ';
				for (; *name && n < 46u; ++name)
					buf[n++] = *name;
				buf[n] = 0;
				TextLine(buf, 1, 0);
				memcpy(buf, is_effect ? "Effect " : "Track  ", 7);
				n = Hex2(buf, 7, id);
				strcpy(buf + n, paused ? ", music paused" : LPS_MusicPlaying() ? ", music playing"
				                                                   : ", music stopped");
				TextLine(buf, 2, 1);
				FbFrame(AA_VIEW_X, AA_VIEW_Y, AA_VIEW_W, AA_VIEW_H, C_FRAME);
				FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_STRIP);
				LP_TextBlit();
				LP_VideoPresent();
				continue;
			}

			if (edges & (GAMEPAD_BTN_RIGHT | GAMEPAD_BTN_LEFT)) {
				int dir = (edges & GAMEPAD_BTN_RIGHT) ? 1 : -1;
				int slots = (int) LP_SoundTrackSlots();

				for (k = 0; k < slots; ++k) {
					track = (track + dir + slots) % slots;
					if (LP_SoundHasTrack((unsigned) track))
						break;
				}
				paused = 0;
				AaPort_MusicStart((unsigned) track);
			}
			if (edges & (GAMEPAD_BTN_UP | GAMEPAD_BTN_DOWN)) {
				int dir = (edges & GAMEPAD_BTN_UP) ? 1 : -1;
				int ids = (int) LP_SoundEffectIds();

				for (k = 0; k < ids; ++k) {
					effect = (effect + dir + ids) % ids;
					if (LP_SoundHasEffect((unsigned) effect))
						break;
				}
				AaPort_EffectStart((unsigned) effect);
			}
			if ((edges & GAMEPAD_BTN_A) && track >= 0) {
				paused = 0;
				AaPort_MusicStart((unsigned) track);
			}
			if ((edges & GAMEPAD_BTN_B) && effect >= 0)
				AaPort_EffectStart((unsigned) effect);
			if (edges & GAMEPAD_BTN_C) {
				paused = 0;
				AaPort_MusicStop();
			}
			if ((edges & GAMEPAD_BTN_START) && (LPS_MusicPlaying() || paused)) {
				paused ^= 1;
				AaPort_MusicPause(paused);
			}
#ifdef LP_AUDIO_AUTO
			// A run with no hands, for a MIDI log of the big effects
			// (decision D28; LoopyMSE --verbose): a track, a shout with
			// another track started under it, the gavel's three blows,
			// the murmur, then the held ambience in silence until a
			// track ends it. Each step is marked on the serial port.
			{
				static const struct {
					uint16_t at;
					char op;
					uint8_t n;
				} plan[] = {
					{ 30, 'M', 0x01 }, { 240, 'E', 0x51 }, { 250, 'M', 0x02 },
					{ 480, 'E', 0x3A }, { 502, 'E', 0x3A }, { 525, 'E', 0x3A },
					{ 700, 'E', 0x3D }, { 900, 'S', 0 }, { 960, 'E', 0x3F },
					{ 1260, 'M', 0x01 }, { 1500, 'E', 0x2A },
					// The sound-test ROM's own (AA_AUDIO_AUDITION): a
					// bass variant, and two candidates over it.
					{ 1700, 'M', 0x21 }, { 1900, 'E', 0xB3 }, { 2000, 'E', 0xD6 },
					{ 2100, 'E', 0x38 }, { 2300, 'E', 0x41 },
				};
				static unsigned frame, next;

				if (next < sizeof plan / sizeof plan[0] && frame == plan[next].at) {
					char m[24];

					snprintf(m, sizeof m, "@%u %c%02X\n", frame, plan[next].op,
					         (unsigned) plan[next].n);
					LP_DebugPrint(m);
					if (plan[next].op == 'M')
						AaPort_MusicStart((unsigned) (track = plan[next].n));
					else if (plan[next].op == 'E')
						AaPort_EffectStart((unsigned) (effect = plan[next].n));
					else
						AaPort_MusicStop();
					next++;
				}
				frame++;
			}
#endif

			AaPort_TextClear();
			AaPort_TextPlace(16, 48);
			// The music's state goes on the hint's line, the box having
			// three.
			memcpy(buf, "Track ", 6);
			n = 6;
			if (track >= 0)
				n = Hex2(buf, n, (unsigned) track);
			else
				buf[n++] = '-', buf[n++] = '-';
			buf[n] = 0;
			TextLine(buf, 0, 0);
			memcpy(buf, "Effect ", 7);
			n = 7;
			if (effect >= 0)
				n = Hex2(buf, n, (unsigned) effect);
			buf[n] = 0;
			TextLine(buf, 1, 0);
			TextLine(paused ? "paused     LR track UD effect"
			         : LPS_MusicPlaying() ? "playing    LR track UD effect"
			         : "stopped    LR track UD effect", 2, 1);
			FbFrame(AA_VIEW_X, AA_VIEW_Y, AA_VIEW_W, AA_VIEW_H, C_FRAME);
			FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_STRIP);
			LP_TextBlit();
			LP_VideoPresent();
			continue;
		}
#endif

#ifdef LP_SCENE_text
		// The font, at the place and pitch the original uses: the
		// canvas at (9, 134), three lines sixteen pixels apart
		// (docs\text.md). Colour 0 is ink 3; colour 1 is ink 6.
		AaPort_TextClear();
		AaPort_TextPlace(9, 0x86);
		TextLine("Loopy Attorney", 0, 0);
		TextLine("the game font, 1 bit", 1, 0);
		TextLine("0123456789 colour 1", 2, 1);
		FbFrame(AA_VIEW_X, AA_VIEW_Y, AA_VIEW_W, AA_VIEW_H, C_FRAME);
		FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_STRIP);
		LP_TextBlit();
#ifdef LP_LOADTRACE
		{
			uint32_t t2 = LP_ClockMS();

			Present();
			LP_TraceFrame(trace_t1 - trace_t0, trace_scene - trace_t1,
			              trace_strip - trace_scene, t2 - trace_strip,
			              LP_ClockMS() - t2);
		}
#else
		Present();
#endif
		continue;
#endif

		// The view: a 32 px grid, the ramp, the bars, and a frame on
		// its outermost pixels.
		for (x = 32; x < AA_VIEW_W; x += 32)
			FbBox(x, AA_VIEW_Y, 1, AA_VIEW_H, C_GRID);
		for (y = 32; y < AA_VIEW_H; y += 32)
			FbBox(AA_VIEW_X, AA_VIEW_Y + y, AA_VIEW_W, 1, C_GRID);
		for (x = 0; x < 16; ++x)
			FbBox(x * 16, 32, 16, 32, (uint8_t) x);
		for (x = 0; x < 8; ++x)
			FbBox(x * 32, 96, 32, 64, (uint8_t) (C_BAR0 + x));
		FbFrame(AA_VIEW_X, AA_VIEW_Y, AA_VIEW_W, AA_VIEW_H, C_FRAME);

		// The strip: its own colour and frame, and the pad's twelve
		// boxes, lit while held.
		FbBox(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_STRIP);
		FbFrame(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H, C_FRAME);
		for (i = 0; i < 12; ++i)
			FbBox(22 + (int) i * 18, AA_STRIP_Y + 9, 14, 14,
			      (held & pad_bits[i]) ? C_HELD : C_DARK);

		// Overscan rulers, drawn last so nothing covers them: eight ticks
		// from each edge of the screen, 4 px apart (0, 4, ... 28 px in),
		// each longer than the one outside it, so the first one a
		// television shows says how much it hides. Top and bottom ticks
		// start at x = 96; the side ones hang from y = 66, in the clear
		// band between the ramp and the bars.
		for (i = 0; i < 8; ++i) {
			int d = (int) i * 4;

			FbBox(96, d, 8 + (int) i * 8, 1, C_FRAME);
			FbBox(96, LP_FB_H - 1 - d, 8 + (int) i * 8, 1, C_FRAME);
			FbBox(d, 66, 1, 6 + (int) i * 3, C_FRAME);
			FbBox(LP_FB_W - 1 - d, 66, 1, 6 + (int) i * 3, C_FRAME);
		}

		// Start: one note, held ten frames.
		if ((edges & GAMEPAD_BTN_START) && LP_SoundUp()) {
			if (note_left)
				LPS_NoteOff(0, 60);
			LPS_NoteOn(0, 60);
			note_left = 10;
		}
		if (note_left && --note_left == 0)
			LPS_NoteOff(0, 60);

		LP_VideoPresent();
	}
}
