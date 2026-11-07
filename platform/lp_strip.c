// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The status strip**: lines 192-223, which the DS does not have and the
// Loopy's 256x224 display does (src/aa_screen.h).
//
// The rule it is built to is narrow: it
// shows **only what the DS touch screen's functions expose in the current
// mode**, and each element cites the routine that decides it. It is not a
// place to put whatever seems useful -- if the original would not offer a
// control here, neither does this.
//
// Decision D12 (DIFFERENCES.md, "The status strip"): **labelled pad
// buttons.** The game teaches its controls through the touch screen, and
// a port with no touch screen has to teach them somehow.
//
// ## What decides each label
//
// Every one is the original's own test, transcribed, not a guess about
// when a button "should" work:
//
//   A       the script is waiting for the player: AA_CF_IN_WAIT, which
//           the wait opcode sets (src/aa_vm.c, Op02).
//   R       the court record. state3_sub1's test exactly: not busy, in a
//           wait, AA_GF1_BIT4 clear, and the background not scrolling
//           unless the scene says otherwise (sub_0202F9BC).
//   START   the menu, on the same shape of test with AA_GF1_BIT11
//           (sub_0202FA04).
//
// Under a testimony's halted statement (state6_sub1) the row is that
// routine's: A Next, B Back (not from the first statement), L Press
// (when the statement has one), R Present, S Menu.
//
// A control the game is not offering **is not drawn at all**, rather than
// drawn greyed: the strip is meant to answer "what can I do now", and a
// row of dead labels answers it worse than a short row.
//
// ## The penalty bar
//
// Not here: the core writes it as the DS does, into OAM entries 36-40
// (sub_0202D16C), and the view's sprite pass draws it where the DS does,
// at the top screen's top right.
//
// ## Why it draws its own glyphs
//
// The game's text canvas belongs to the dialogue. Borrowing it for the
// strip would put an instrument on the surface it watches, which this
// project has paid for four times (notes\docs\render.md). So this blits
// the font straight into the strip's own rows, out of the same
// `aa_font_bits` the canvas uses -- the game's font, drawn by the port,
// on a surface the game never touches.
//

#include <stdint.h>
#include <string.h>

#include "lp_platform.h"
#include "lp_sprite.h"
#include "aa_vm.h"
#include "aa_screen.h"
#include "aa_touch.h"
#include "aa_font_gen.h"
#include "aa_title.h"
#include "aa_settings.h"
#include "aa_save.h"
#include "aa_touch_inv.h"
#include "aa_gen/aa_picture_gen.h"
#include "lp_mouse.h"
#include "lp_mouse_auto.h"
#include "aa_title_gen.h"

#include "lp_cursor.h"
#include "lp_game.h"
#include "lp_menu.h"
#include "lp_record.h"
#include "lp_strip.h"
#include "lp_window.h"
#include "lp_text.h"
#include "lp_video.h"

// The row the labels sit on, and the one the marks do. The font is 16
// pixels tall and the strip is 32, so this is the top half and the
// bottom.
#define LABEL_Y   (AA_STRIP_Y + 1)
#define LABEL2_Y  (AA_STRIP_Y + 16)
#define LABEL_X   4

// ## The investigation's command menu (decision D18)
//
// Touch state 05's mode 4 (sub_02059464) offers Examine / Move / Talk /
// Present as four plates and moves a highlight between them on the
// pad's directions -- the pad works there on the DS too -- and opens
// the highlighted one on A. The port has no plates: the machine says
// which is highlighted and how many are offered (AaPort_CommandMenu),
// and this row shows the four words in the plates' own order, the
// highlighted one in the key's bright ink and a plate the room has no
// use for left out, which is the DS drawing it blank and unlit.
//
// The plates' art is not drawn; the words are the game's font, the
// same rule as the other labels here.
static const char *const command_name[4] = {
	"Examine", "Move", "Talk", "Present"
};
static const int command_x[4] = { 4, 84, 140, 190 };
static unsigned cmd_cursor, cmd_count;
static int cmd_on;

void AaPort_CommandMenu(unsigned cursor, unsigned count, int on)
{
	cmd_cursor = cursor;
	cmd_count = count;
	cmd_on = on;
}

// The strip's own ink: the font's four fixed entries (white 3, yellow 6,
// green 9, red 12; docs\text.md), so the strip costs the palette
// nothing -- the same property the dialogue box has. It used to have
// four entries of its own in the text layer's bank; the item icon
// window's box took three of them for its browns (tools/aa_window_gen.py),
// and the band's dark blue, 11, is the one left.
#define C_LABEL   3             // a label's letters, white
#define C_KEY     6             // the key's own name, orange

static unsigned draws;
unsigned LP_StripDraws(void) { return draws; }

// One glyph of the game's font, straight into the framebuffer. One bit a
// pixel, 16 rows of two bytes, most significant bit leftmost -- the shape
// tools/aa_font_gen.py proved over all 273 glyphs.
//
// Every glyph of the strip, every frame, so it runs from work RAM, and a
// glyph wholly on the surface -- all of the strip's -- is tested once
// rather than a pixel at a time: blank rows are skipped and a row stops
// at its last set bit.
LP_RAMLEAF static void Glyph(unsigned glyph, int x, int y, uint8_t ink)
{
	const uint8_t *bits;
	uint8_t *fb = LP_Fb();
	unsigned row;

	if (glyph >= AA_FONT_GLYPHS - 1u)
		return;
	bits = aa_font_bits[glyph];
	if (x >= 0 && y >= 0 && x + 16 <= LP_FB_W && y + 16 <= LP_FB_H) {
		uint8_t *line = fb + (unsigned) y * LP_FB_W + (unsigned) x;

		for (row = 0; row < 16u; ++row, line += LP_FB_W) {
			unsigned word = (unsigned) (bits[row * 2] << 8) | bits[row * 2 + 1];
			uint8_t *p = line;

			for (; word; word = (word << 1) & 0xFFFFu, ++p)
				if (word & 0x8000u)
					*p = ink;
		}
		return;
	}
	for (row = 0; row < 16u; ++row) {
		unsigned word = (unsigned) (bits[row * 2] << 8) | bits[row * 2 + 1];
		int yy = y + (int) row;
		unsigned col;

		if (yy < 0 || yy >= LP_FB_H)
			continue;
		// The bit walks up to 0x8000 one place a pixel: `0x8000 >> col`
		// was a libgcc call a pixel on the SH-1 (docs/perf.md).
		for (col = 0; col < 16u; ++col, word <<= 1) {
			int xx = x + (int) col;

			if (xx < 0 || xx >= LP_FB_W)
				continue;
			if (word & 0x8000u)
				fb[yy * LP_FB_W + xx] = ink;
		}
	}
}

// The script's glyph numbering, not ASCII: 0..9 the digits, 0x0A..0x23
// 'A'..'Z', 0x24..0x3D 'a'..'z', and the punctuation the strip's words
// use from tools/aa_script.py's PUNCTUATION table. Without these the
// select's arrows, "Saving..."'s dots and the reveal's "? ? ?" were
// blank.
void LP_StripGlyph(unsigned glyph, int x, int y, unsigned ink)
{
	Glyph(glyph, x, y, (uint8_t) ink);
}

static unsigned GlyphOf(char c)
{
	if (c >= '0' && c <= '9')
		return (unsigned) (c - '0');
	if (c >= 'A' && c <= 'Z')
		return 0x0Au + (unsigned) (c - 'A');
	if (c >= 'a' && c <= 'z')
		return 0x24u + (unsigned) (c - 'a');
	switch (c) {
	case '!': return 0x3Eu;
	case '?': return 0x3Fu;
	case '.': return 0xE1u;
	case '<': return 0x107u;      /* 0xEC is a filled up-triangle */
	case ':': return 0xEDu;
	case ',': return 0xEFu;
	case '>': return 0x106u;
	case '-': return 0x100u;
	case '+': return 0xF0u;
	default:  return 0xFFu;         // the space
	}
}

// A word at `x`, in the original's own proportional advances, -> the x
// just past it.
static int Word(const char *s, int x, int y, uint8_t ink)
{
	for (; *s; ++s) {
		unsigned g = GlyphOf(*s);

		if (g != 0xFFu)
			Glyph(g, x, y, ink);
		x += (int) LP_TextAdvance(g);
	}
	return x;
}

// A word's width in the same advances, for a word blinked off: its
// place is kept, so what follows it does not move.
static int WordWidth(const char *s)
{
	int w = 0;

	for (; *s; ++s)
		w += (int) LP_TextAdvance(GlyphOf(*s));
	return w;
}

// LP_LOADING_HINT (platform/lp_scene.c): the DS has no such word -- its
// loads are spread over frames under the scene's fade -- so this is the
// port's own, for a look on the console before anything is decided. It
// is presented in the middle of a frame, before that frame has painted
// its strip, so it paints the whole strip first: entry 11, the strip's
// own in a scene (platform/lp_main.c, C_STRIP).
#define LOADING_BG 11
void LP_StripLoading(void)
{
	uint8_t *fb = LP_Fb();
	int y;

	for (y = AA_STRIP_Y; y < AA_STRIP_Y + AA_STRIP_H && y < LP_FB_H; ++y)
		memset(fb + y * LP_FB_W + AA_STRIP_X, LOADING_BG, AA_STRIP_W);
	Word("Loading...", LABEL_X, LABEL2_Y, C_LABEL);
	LP_FbTouch(AA_STRIP_X, AA_STRIP_Y, AA_STRIP_W, AA_STRIP_H);
}

// One control: its key, a thin gap, its name, and a wider gap before the
// next. The font is proportional and its advances are tight -- without
// the first gap the key runs into the name and "A Next" reads "ANext",
// which is what the first capture showed.
#define KEY_GAP   5
#define LABEL_GAP 14
#define CONTINUE_KEYS_X 176     // Continue's keys, right of its two rows
#define STRIP_ROW_H 16          // a row of the font, the mouse's target height

// The key a label names, as the core's bit: what a click on the label
// presses (decision D1, platform/lp_mouse.c). "<>" names two, and is
// only a hint.
static unsigned KeyOf(const char *key)
{
	if (key[1] != 0)
		return 0;
	switch (key[0]) {
	case 'A': return AA_KEY_A;
	case 'B': return AA_KEY_B;
	case 'L': return AA_KEY_L;
	case 'R': return AA_KEY_R;
	case 'S': return AA_KEY_START;
	case 'C': return AA_KEY_X;      /* the DS's X is the Loopy's C */
	default:  return 0;
	}
}

static int Label(const char *key, const char *name, int x, int y)
{
	int x0 = x;
	unsigned k = KeyOf(key);

	x = Word(key, x, y, C_KEY);
	x = Word(name, x + KEY_GAP, y, C_LABEL);
	if (k)
		LP_MouseTarget(x0, y, x - x0, STRIP_ROW_H, AA_MT_KEY, 0, 0, k);
	return x + LABEL_GAP;
}

// A label left out while the peek hides the box, when no key but the
// print's reaches the game (platform/lp_game.c): its place is kept, so
// "Down+S Print" after it does not move.
static int LabelUnlessPeek(const char *key, const char *name, int x, int y)
{
	if (!LP_WindowPeeking())
		return Label(key, name, x, y);
	return x + WordWidth(key) + KEY_GAP + WordWidth(name) + LABEL_GAP;
}

// "Down Hide" (the port's peek, platform/lp_window.c): a click on either
// word presses Down, which a click turns into the peek's toggle. While
// the box is hidden, Start prints the view (platform/lp_game.c,
// "Stickers"), and the label says so: "Down+S Print", a click on which
// is Start (the user, perf43). For the mouse, whose click latches the
// hide, "Down" itself is still the toggle back.
static int PeekLabel(int x, int y)
{
	int x0 = x;

	x = Word("Down", x, y, C_KEY);
	if (!LP_WindowPeeking()) {
		x = Word("Hide", x + KEY_GAP, y, C_LABEL);
		LP_MouseTarget(x0, y, x - x0, STRIP_ROW_H, AA_MT_KEY, 0, 0, AA_KEY_DOWN);
		return x + LABEL_GAP;
	}
	LP_MouseTarget(x0, y, x - x0, STRIP_ROW_H, AA_MT_KEY, 0, 0, AA_KEY_DOWN);
	x0 = x;
	x = Word("+S", x, y, C_KEY);
	x = Word("Print", x + KEY_GAP, y, C_LABEL);
	LP_MouseTarget(x0, y, x - x0, STRIP_ROW_H, AA_MT_KEY, 0, 0, AA_KEY_START);
	return x + LABEL_GAP;
}

// A word that presses a key when clicked.
static int KeyWord(const char *s, int x, int y, uint8_t ink, unsigned key)
{
	int x0 = x;

	x = Word(s, x, y, ink);
	LP_MouseTarget(x0, y, x - x0, STRIP_ROW_H, AA_MT_KEY, 0, 0, key);
	return x;
}

// A word that is item `index` of list `list`: a click chooses it and
// presses `key`.
static int ChoiceWord(const char *s, int x, int y, uint8_t ink, unsigned list,
                      unsigned index, unsigned key)
{
	int x0 = x;

	x = Word(s, x, y, ink);
	LP_MouseTarget(x0, y, x - x0, STRIP_ROW_H, AA_MT_CHOOSE, list, index, key);
	return x;
}

// The lists the strip's words belong to: the shared cursor (g[0x23]:
// the title's menu, the episode select, Yes / No) and the command menu's.
static unsigned CardOption(const void *arg)
{
	return ((const AaGlobals *) arg)->card_option;
}

static unsigned CommandCursor(const void *arg)
{
	return ((const AaGlobals *) arg)->ui_bytea;
}

static unsigned title_list = AA_MOUSE_NO_LIST;

// state3_sub1's own test for whether a key is offered (sub_0202FA04 and
// sub_0202F9BC), transcribed rather than approximated.
static int KeyOffered(const AaCtx *ctx, const AaGlobals *g, uint32_t off_flag)
{
	if (AaTouch_Busy(g->touch))
		return 0;
	if (!(ctx->flags & (AA_CF_IN_WAIT | AA_CF_FIXED_SPEED)))
		return 0;
	if (g->flags1 & off_flag)
		return 0;
	if (g->scene->scrolling && !(g->scene->flags15 & 2))
		return 0;
	return 1;
}

// **The title's plates** (touch state 01, src/aa_title.c): the DS's
// touch screen shows them as art; the strip shows their words, the
// highlighted one in the key's ink, as the investigation's menu (D18).
// The menu: New Game, Continue when a save exists, and the port's
// Settings, Up and Down between them, A to take one. The episode select: the case's number
// and name with arrows where Left or Right leads, A to start it, B
// back. Continue: its one plate. BLINK hides the chosen word, as the
// DS blinks its plate.
static unsigned title_what, title_cursor, title_count;

unsigned LP_StripTitleWhat(void)
{
	return title_what & 0x7Fu;
}

void LP_StripTitle(unsigned what, unsigned cursor, unsigned count)
{
	title_what = what;
	title_cursor = cursor;
	title_count = count;
}

static void TitleDraw(const AaGlobals *g)
{
	unsigned what = title_what & 0x7Fu;
	int blink = (title_what & AA_TITLE_MENU_BLINK) != 0;
	int x = LABEL_X;

	if (what == AA_TITLE_MENU_NEW) {
		// New Game, Continue with a save, and the port's Settings. Blinked
		// off, a word's place is kept (WordWidth): a guess at it moved
		// Continue left and right with the blink (the user, perf21).
		static const char *const words[3] = { "New Game", "Continue", "Settings" };
		unsigned i;

		for (i = 0; i < 3u; ++i) {
			if (i == 1u && title_count < 2u)
				continue;
			if (i != 0)
				x += LABEL_GAP;
			if (!(blink && title_cursor == i))
				x = ChoiceWord(words[i], x, LABEL_Y, title_cursor == i ? C_KEY : C_LABEL,
				               title_list, i, AA_KEY_A);
			else
				x += WordWidth(words[i]);
		}
		Label("A", "OK", LABEL_X, LABEL2_Y);
	} else if (what == AA_TITLE_MENU_SETTINGS) {
		// The port's settings screen (src/aa_title.c, mode 1 phase 5):
		// the list is in the view (LP_SettingsDraw); here, its keys.
		if (title_count > 1u) {
			x = KeyWord("Up", x, LABEL_Y, C_KEY, AA_KEY_UP);
			x = KeyWord("Down", x + 4, LABEL_Y, C_KEY, AA_KEY_DOWN);
			x = Word("Choose", x + KEY_GAP, LABEL_Y, C_LABEL) + LABEL_GAP;
		}
		x = Label("A", "Change", x, LABEL_Y);
		Label("B", "Back", x, LABEL_Y);
	} else if (what == AA_TITLE_MENU_EPISODE) {
		char num[12] = "Episode ";

		num[8] = (char) ('1' + (title_cursor < 9u ? title_cursor : 0u));
		num[9] = 0;
		x = Word(num, x, LABEL_Y, C_LABEL);
		x = Label("A", "Start", x + LABEL_GAP, LABEL_Y);
		Label("B", "Back", x, LABEL_Y);
		x = LABEL_X;
		if (title_cursor > 0)
			x = KeyWord("<", x, LABEL2_Y, C_KEY, AA_KEY_LEFT) + 4;
		if (!blink && title_cursor < AA_EPISODES)
			x = KeyWord(aa_episode_name[title_cursor], x, LABEL2_Y, C_KEY, AA_KEY_A) + 4;
		if (title_cursor + 1u < title_count)
			x = KeyWord(">", x, LABEL2_Y, C_KEY, AA_KEY_RIGHT);
		// The art's scroll (src/aa_title.c, AA_SELECT_SCROLL_BY_HAND):
		// Up and Down, each a click for the mouse.
		if (AaTitle_TopArt(g)) {
			x = KeyWord("Up", x + LABEL_GAP, LABEL2_Y, C_KEY, AA_KEY_UP);
			KeyWord("Down", x + 4, LABEL2_Y, C_KEY, AA_KEY_DOWN);
		}
	} else if (what == AA_TITLE_MENU_CONTINUE) {
		// Continue's plates (conti0, conti1): with a suspended game both,
		// "From save point." and "From chapter start.", Up and Down
		// between them; otherwise the second alone, the DS's one plate.
		// Too wide for one row together, so one a row, the keys at the
		// right.
		static const char *const rows[2] = { "From save point.", "From chapter start." };
		unsigned i, first = title_count > 1u ? 0u : 1u;

		for (i = first; i < 2u; ++i) {
			int y = i == first ? LABEL_Y : LABEL2_Y;

			if (!(blink && title_cursor == i))
				ChoiceWord(rows[i], LABEL_X, y, title_cursor == i ? C_KEY : C_LABEL,
				           title_list, i, AA_KEY_A);
		}
		Label("A", "OK", CONTINUE_KEYS_X, LABEL_Y);
		Label("B", "Back", CONTINUE_KEYS_X, LABEL2_Y);
	} else if (what == AA_TITLE_MENU_QUESTION) {
		// The save question and the erase prompt (src/aa_save.c): Yes
		// and No side by side as the DS's plates are, Left or Right
		// between them; "Saving..." takes Yes's place. B is offered
		// where it answers No (from Start, and the erase).
		if (title_count & AA_SAVE_SHOW_SAVING) {
			x = Word(title_count & AA_SAVE_SHOW_DELETING ? "Deleting..." : "Saving...",
			         x, LABEL_Y, C_KEY);
		} else {
			if (title_count & AA_SAVE_SHOW_YES)
				ChoiceWord("Yes", x, LABEL_Y, title_cursor == 0 ? C_KEY : C_LABEL,
				           title_list, 0, AA_KEY_A);
			if (title_count & AA_SAVE_SHOW_NO)
				ChoiceWord("No", x + 48, LABEL_Y, title_cursor == 1 ? C_KEY : C_LABEL,
				           title_list, 1, AA_KEY_A);
			if ((title_count & (AA_SAVE_SHOW_YES | AA_SAVE_SHOW_NO))
			    == (AA_SAVE_SHOW_YES | AA_SAVE_SHOW_NO)) {
				x = Label("<>", "Choose", LABEL_X, LABEL2_Y);
				x = Label("A", "OK", x, LABEL2_Y);
				if (title_count & AA_SAVE_SHOW_B)
					Label("B", "No", x, LABEL2_Y);
			}
		}
	} else if (what == AA_TITLE_MENU_REVEAL) {
		// The case-end reveal (touch 01 mode 5): the carousel's centred
		// plate, "? ? ?" on the new case until it has turned.
		char num[12] = "Episode ";

		num[8] = (char) ('1' + (title_cursor < 9u ? title_cursor : 0u));
		num[9] = 0;
		Word(num, x, LABEL_Y, C_LABEL);
		if (title_count && title_cursor < AA_EPISODES)
			Word(aa_episode_name[title_cursor], LABEL_X, LABEL2_Y, C_KEY);
		else
			Word("? ? ?", LABEL_X, LABEL2_Y, C_KEY);
	}
}

// Whether the strip is the title's: the boot and the title, the save
// question (state 10) and the erase (14), a case's end -- the closing
// card with the reveal over it (11), and the episode select after the
// question (12).
static int TitleStrip(const AaGlobals *g)
{
	const AaTouch *t = g->touch;

	if (g->state <= 1 || g->state == 10 || g->state == 12 || g->state == 14)
		return 1;
	return g->state == 11 && t && t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0]
	       == AA_TS_TITLE;
}

void LP_StripDraw(const AaCtx *ctx, const AaGlobals *g)
{
	int x = LABEL_X;
	unsigned i;

	draws++;
	if (!ctx || !g)
		return;
	if (TitleStrip(g)) {
		// The boot, the title and the save's questions: the plates'
		// words, or nothing. Their list is the shared cursor, moved by
		// Right on the title's menu (platform/lp_game.c turns it into
		// the core's Down) and on Yes / No -- one key goes round.
		// (Continue's two rows toggle on Up and Down.)
		{
			unsigned w = title_what & 0x7Fu;
			unsigned k = w == AA_TITLE_MENU_CONTINUE ? AA_KEY_DOWN : AA_KEY_RIGHT;

			title_list = LP_MouseList(CardOption, g, k, k, 1);
		}
		if (title_what != AA_TITLE_MENU_OFF)
			TitleDraw(g);
		return;
	}

	// A sticker on its way, or one that could not be printed: that, and
	// no keys (platform/lp_game.c, "Stickers").
	{
		const char *said = LP_GamePrintWord();

		if (said) {
			Word(said, LABEL_X, LABEL_Y, C_LABEL);
			return;
		}
	}
	if (LP_PopupUp(g)) {
		// The pop-up: the list's forced show blinks on the touch screen
		// until any key (sub_02094A00's phase 3, A or B); the text box
		// waits on the same key.
		x = Label("A", "Next", x, LABEL_Y);
		return;
	}
	if (LP_RecordUp(g)) {
		// **The court record's two screens** (src/aa_touch_record.c).
		// The DS's plates are the strip's words, as everywhere (D12):
		// Back at (0, 160) is B; the plate at (176, 0) that names the
		// *other* tab is R; Present at (88, 0) is X, on the Loopy's C;
		// Check at (176, 160) is A on the detail. A on the list opens
		// the item, which state7_sub1 does with no plate at all.
		const AaTouch *t = g->touch;
		unsigned kind = t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
		// b3 1 is the record opened in a testimony (R of state6_sub1),
		// b3 2 from the investigation: in both X presents
		// (sub_02031514) and R turns no tab (sub_020954C0).
		int present = t->by_present || g->state_b3 == 1 || g->state_b3 == 2;
		unsigned mode = t->mode[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
		unsigned phase = t->phase[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];
		static int last_present;

		// The game word is rewritten before the list's plates drop
		// (0x020957E4, mode 9's present), so for the seven frames of
		// the leave the row would flip to the other set: the last row
		// shown stays until the list is gone.
		if (kind == AA_TS_RECORD && (mode == 3 || mode == 9))
			present = last_present;
		else
			last_present = present;

		if (AaRecord_CheckUp(g)) {
			// The Check: A and the directions turn a paged one.
			if (AaRecord_CheckPaged(g))
				x = Label("A", "Next", x, LABEL_Y);
			x = Label("B", "Back", x, LABEL_Y);
			return;
		}
		if (kind == AA_TS_RECORD)
			x = Label("A", "Open", x, LABEL_Y);
		else if (AaRecord_HasCheck(g))
			x = Label("A", "Check", x, LABEL_Y);
		// The detail steps to the item either side with Left and
		// Right (the DS's arrows on its touch screen): named here, and
		// clickable.
		int row2 = LABEL_X;

		if (kind == AA_TS_DETAIL) {
			int x2 = KeyWord("<", LABEL_X, LABEL2_Y, C_KEY, AA_KEY_LEFT);
			int px, py, pw, ph;

			row2 = KeyWord(">", x2 + 8, LABEL2_Y, C_KEY, AA_KEY_RIGHT) + LABEL_GAP;
			// Start prints the item's picture as a sticker
			// (platform/lp_game.c, "Stickers").
			if (LP_RecordPrintable(g, &px, &py, &pw, &ph))
				row2 = Label("S", "Print", row2, LABEL2_Y);
		}
		x = Label("B", "Back", x, LABEL_Y);
		// The tab reads 1 through the record's entry and flips to 0 as
		// it ends (src/aa_touch_record.c, ListSetup / ListEnter): the
		// list coming up is the evidence, so R names the profiles from
		// the first frame, not "Evidence" for the entry's few (the
		// user, perf21).
		if (!present) {
			int profiles = t->cursor.profiles;

			if (kind == AA_TS_RECORD && (mode == 0 || (mode == 1 && phase == 0)))
				profiles = 0;
			x = Label("R", profiles ? "Evidence" : "Profiles", x, LABEL_Y);
		}
		if (present)
			x = Label("C", "Present", x, LABEL_Y);
		// The list on show is not named on the second row: the record's
		// own tab says it, and the word under "R Profiles" read as a
		// second, stray label (the user, perf20).
	} else if (cmd_on) {
		// The command menu: the four plates as words (D18). The
		// Court Record plate is in the menu's pool too (notes,
		// "The investigation's touch flow"), behind the same flag
		// game state 4's [6] and [8] put R behind.
		// One row on the port, stepped by Left and Right round its
		// ends; Up and Down are inert here (src/aa_touch_inv.c,
		// DIFFERENCES.md), so a click reaches its word by Right alone.
		unsigned list = LP_MouseList(CommandCursor, g, AA_KEY_LEFT, AA_KEY_RIGHT, 1);

		for (i = 0; i < 4u && i < cmd_count; ++i)
			ChoiceWord(command_name[i], command_x[i], LABEL_Y,
			           i == cmd_cursor ? C_KEY : C_LABEL, list, i, AA_KEY_A);
		// R and Start under the one flag game state 4's [6] and [8]
		// test for both (src/aa_invest.c): the record, and the save
		// question (sub_02025C24).
		{
			int x2 = LABEL_X;

			if (!(g->flags1 & AA_GF1_BIT4)) {
				x2 = Label("R", "Record", x2, LABEL2_Y);
				x2 = Label("S", "Menu", x2, LABEL2_Y);
			}
			// L pans a wide room here as well (game state 4's [1],
			// src/aa_invest.c; the DS's arrow plates sit on this
			// screen, AaInv_PanArrows): named only in Examine until
			// the user missed it (perf21).
			if (AaInv_RoomPans(g) && !g->scene->scrolling)
				Label("L", "Pan", x2, LABEL2_Y);
		}
	} else if (LP_CursorUp() && !(g->touch
	                              && g->touch->state[g->touch->depth] == AA_TS_XEXAM)) {
		// (The trial's evidence examine shows the same cursor, and
		// has its own words below.)
		// Examine (touch state 06, mode 2): A examines at the box --
		// always, "No clue" when nothing is there -- and B is the
		// Back plate; the Court Record plate is in this pool as
		// well.
		x = Label("A", "Examine", x, LABEL_Y);
		x = Label("B", "Back", x, LABEL_Y);
		if (!(g->flags1 & AA_GF1_BIT4)) {
			x = Label("R", "Record", x, LABEL_Y);
			Label("S", "Menu", LABEL_X, LABEL2_Y);
		}
		// L pans a wide room, from either rest (game state 4's [1]
		// and touch 06's mode 2): unnamed until now, for the pad as
		// much as the mouse.
		if (AaInv_RoomPans(g) && !g->scene->scrolling)
			x = Label("L", "Pan", x, LABEL_Y);
	} else if (g->touch && g->touch->state[g->touch->depth] == AA_TS_XEXAM
	           && g->touch->mode[g->touch->depth] == 3) {
		// **The evidence examine** (touch 0E, mode 3): C -- the DS's
		// X -- checks the point under the cursor (opcode 3F's request
		// 0x1E), L pans a wide picture. A click in the picture is the
		// check (below), the cursor being where the pointer is.
		unsigned pic = g->scene->picture & 0x7FFFu;

		x = Label("C", "Check", x, LABEL_Y);
		if (pic < AA_PICTURES && (aa_picture_flags[pic] & 3u))
			x = Label("L", "Pan", x, LABEL_Y);
		// B hides the prompt's box and shows it again (lp_game.c).
		if (LP_WindowPeekOffered())
			x = Label("B", LP_WindowPeeking() ? "Show" : "Hide", x, LABEL_Y);
		LP_MouseTarget(0, 0, AA_VIEW_W, AA_VIEW_H, AA_MT_KEY, 0, 0, AA_KEY_X);
	} else if (LP_MenuUp()) {
		// Talk (08) and Move (07): A takes the highlighted row, B
		// is Back, and the same Court Record plate.
		unsigned kind = g->touch ? g->touch->state[g->touch->depth] : 0u;

		x = Label("A", kind == AA_TS_MOVE ? "Move" : "Talk", x, LABEL_Y);
		x = Label("B", "Back", x, LABEL_Y);
		// R and Start: src/aa_touch_menu.c's modes 2, under the one flag.
		if (!(g->flags1 & AA_GF1_BIT4)) {
			x = Label("R", "Record", x, LABEL_Y);
			Label("S", "Menu", LABEL_X, LABEL2_Y);
		}
	} else if (g->state == 6 && g->sub_state == 1 && (ctx->flags & AA_CF_HALTED)
	           && !(ctx->scratch & 1) && g->fade_kind == 0
	           && !(ctx->flags & (AA_CF_ARMED | AA_CF_WAIT_KEY))
	           && !AaTouch_Busy(g->touch)) {
		// **A testimony's statement, halted** (state6_sub1, 0x0202E4FC;
		// src/aa_trial.c). The DS's touch screen shows the two arrows,
		// Press and Present; the keys are the routine's own, under its
		// own tests: A (or Right) the next statement, B (or Left) the
		// one before unless this is the first, L presses when the
		// statement has a press to give (its message, word58), R opens
		// the record to present from. Start is the menu under the
		// usual flag.
		int x2 = LABEL_X;

		x = LabelUnlessPeek("A", "Next", x, LABEL_Y);
		if ((unsigned) (ctx->message - 1u) != g->testimony_first)
			x = LabelUnlessPeek("B", "Back", x, LABEL_Y);
		if (ctx->word58 != 0)
			x = LabelUnlessPeek("L", "Press", x, LABEL_Y);
		x2 = LabelUnlessPeek("R", "Present", x2, LABEL2_Y);
		// (Start prints while the box is hidden: "Down+S Print".)
		if (!(g->flags1 & AA_GF1_BIT11) && !LP_WindowPeeking())
			x2 = Label("S", "Menu", x2, LABEL2_Y);
		if (LP_WindowPeekOffered())
			x2 = PeekLabel(x2, LABEL2_Y);
		(void) x2;
	} else {
		// A: the script is waiting for the player. The other two
		// are only ever offered while it is, so this is the first
		// test either way.
		if (ctx->flags & AA_CF_IN_WAIT)
			x = LabelUnlessPeek("A", "Next", x, LABEL_Y);
		if (KeyOffered(ctx, g, AA_GF1_BIT4))
			x = LabelUnlessPeek("R", "Record", x, LABEL_Y);
		if (KeyOffered(ctx, g, AA_GF1_BIT11) && !LP_WindowPeeking())
			x = Label("S", "Menu", x, LABEL_Y);
		// The peek, on the second row (its own; lp_window.c).
		if (LP_WindowPeekOffered())
			PeekLabel(LABEL_X, LABEL2_Y);
	}

#ifdef LP_MOUSE_AUTOPILOT
	// The mouse autopilot's step in the bottom-right corner, for a
	// capture: its number, then "X" where it stopped or "E" at the end.
	{
		char n[24];
		unsigned v = LP_MouseAutoStep(), k = 0;
		unsigned mx = (unsigned) LP_MouseX(), my = (unsigned) LP_MouseY();

		n[k++] = (char) ('0' + (v / 10u) % 10u);
		n[k++] = (char) ('0' + v % 10u);
		n[k++] = ' ';
		n[k++] = LP_MouseAutoFailed() ? 'X' : LP_MouseAutoDone() ? 'E' : LP_MouseAutoPhase();
		n[k++] = ' ';
		n[k++] = (char) ('0' + mx / 100u);
		n[k++] = (char) ('0' + (mx / 10u) % 10u);
		n[k++] = (char) ('0' + mx % 10u);
		n[k++] = ' ';
		n[k++] = (char) ('0' + my / 100u);
		n[k++] = (char) ('0' + (my / 10u) % 10u);
		n[k++] = (char) ('0' + my % 10u);
		n[k] = 0;
		Word(n, AA_VIEW_W - 110, LABEL_Y, C_KEY);
	}
#endif
}

// A bring-up readout on the second row's right half, in the game's own
// digits: what a capture cannot otherwise say about the machine.
// **The title's Settings screen** (src/aa_title.c, mode 1 phase 5): the
// list in the view, over the logo the screen has dimmed, in the strip's
// own inks -- "Settings" and the chosen row's name in the keys' (entry 9
// is a dark grey at the title), the rest and each value, at the right,
// in white: on the name's line when the name and its longest value fit
// there ("Fast Forward Text" and "Read Only", 220 of the 224 pixels), on
// the line under it when not, so nothing moves as the value is stepped;
// and after a blank line the setting's help, wrapped at the spaces. A
// click anywhere on a setting chooses it and steps it (the list's A).
// Kept inside the view's safe area: 16 in from the sides (the user's
// television hides 5-8 at the left, 1-4 at the right), the first setting
// 64 down, the last well above the logo's copyright line.
#define SET_TITLE_Y 40
#define SET_TOP     64
#define SET_LINE    16          // a line of the font
#define SET_GAP     8           // between one setting and the next
#define SET_LEFT    16
#define SET_RIGHT   (LP_FB_W - 16)
#define SET_SPACE   12          // the least room between a name and its value

static unsigned SettingsCursor(const void *arg)
{
	unsigned c = 0;

	AaTitle_SettingsUp((const AaGlobals *) arg, &c);
	return c;
}

// `s` from SET_LEFT, broken at its spaces so no line passes SET_RIGHT,
// a line each SET_LINE from y -> the y past the last line.
static int Wrapped(const char *s, int y)
{
	char line[64];

	while (*s) {
		unsigned n = 0, fit = 0;

		// The most words that fit, or the first alone if it is too wide.
		for (;;) {
			unsigned end = n;

			while (s[end] && s[end] != ' ' && end < sizeof line - 1u)
				++end;
			memcpy(line, s, end);
			line[end] = '\0';
			if (fit && WordWidth(line) > SET_RIGHT - SET_LEFT)
				break;
			fit = end;
			if (!s[end] || end >= sizeof line - 1u)
				break;
			n = end + 1u;
		}
		line[fit] = '\0';
		memcpy(line, s, fit);
		Word(line, SET_LEFT, y, C_LABEL);
		y += SET_LINE;
		s += fit;
		while (*s == ' ')
			++s;
	}
	return y;
}

void LP_SettingsDraw(const AaGlobals *g)
{
	unsigned cur, i, list;
	int y = SET_TOP;

	if (!AaTitle_SettingsUp(g, &cur))
		return;
	Word("Settings", (LP_FB_W - WordWidth("Settings")) / 2, SET_TITLE_Y, C_KEY);
	list = LP_MouseList(SettingsCursor, g, AA_KEY_UP, AA_KEY_DOWN, 1);
	for (i = 0; i < AA_SETTINGS; ++i) {
		const char *name = AaSettings_Name(i), *v = AaSettings_ValueName(i);
		int top = y, vy = y, widest = 0;
		unsigned k;

		for (k = 0; k < AaSettings_Count(i); ++k) {
			int w = WordWidth(AaSettings_ValueNameOf(i, k));

			if (w > widest)
				widest = w;
		}
		Word(name, SET_LEFT, y, i == cur ? C_KEY : C_LABEL);
		if (WordWidth(name) + SET_SPACE + widest > SET_RIGHT - SET_LEFT)
			vy = y += SET_LINE;
		Word(v, SET_RIGHT - WordWidth(v), vy, C_LABEL);
		y += SET_LINE;
		if (*AaSettings_Help(i))
			y = Wrapped(AaSettings_Help(i), y + SET_LINE);   // a blank line first
		LP_MouseTarget(SET_LEFT - 8, top, SET_RIGHT - SET_LEFT + 16, y - top,
		               AA_MT_CHOOSE, list, i, AA_KEY_A);
		y += SET_GAP;
	}
	LP_FbTouch(0, SET_TITLE_Y, LP_FB_W, y - SET_TITLE_Y);
}

void LP_StripDebug(const char *s)
{
	Word(s, LABEL_X + 150, LABEL2_Y, C_KEY);   /* the second row's tail: clear of the commands */
}
