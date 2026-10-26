// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The trial's own game states**, starting with 5, the testimony's
// banner. Split from src/aa_state.c (which the tree guard caps at 64 KB)
// on 2026-09-23; the readings are in notes\docs\frame.md.

#include <stdint.h>

#include "aa_vm.h"
#include "aa_state.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_sound.h"
#include "aa_touch.h"
#include "aa_gen/aa_present_gen.h"
#include <string.h>
#include "aa_gen/aa_item_gen.h"
#include "aa_section.h"
#include "aa_spot.h"
#include "aa_gen/aa_verdict_gen.h"
#include "aa_gen/aa_picture_gen.h"

// state_05 (0x0202EEDC): **the testimony's banner**, the sibling of the
// cross-examination's title card (state6_sub3). Opcode 28 with a
// non-zero argument enters it, keeping the state to come back to, and
// its four sub-states through 0x020B4588 run 0 -> 3 -> 1 -> 2:
//
//   0  (0x0202EE3C) the sheet 0x01A961F4 (0x800 bytes) to 0x3A00 in
//      slot 0x0F and the palette 0x01AB0D34 to 0xA0 in slot 0x0E --
//      English; the Japanese pair 0x01A959F4 / 0x01AB0D14 is not
//      transcribed (DIFFERENCES.md, Content) -- then the block's byte 1
//      cleared and sub-state 3. **Game state 8's pop-up restores the
//      same two** on its way back, because it can interrupt this state.
//   3  (0x0202EF04) the card, by b2:
//      0  objects 0x16 and 0x17 (the two halves) made, effect 0x53, the
//         block's byte 6 = 0; 1
//      1  the two moved apart ten a frame (flag bit 29 set: drawn)
//         until 0x16's x reaches 0x80; then a fade from white
//         (sub_02017E54(3, 1, 8, 0x1F)), both removed, object 0x14
//         (the joined card) made; 2
//      2  the fade waited; 3
//      3  while 0x14 is live: its animation waited for (bit 31), then it
//         is removed and the two halves made again at (0x80, y) with
//         y 0x3A for English (0x4C otherwise; sub_0202219C); 4
//      4  the two moved apart by the block's byte 6, which counts up a
//         frame to 12, until 0x16's x passes 0x12C; both removed;
//         **sub-state 1**
//   1  (0x0202ED68) the testimony plays under the script. While no
//      fade runs and the machine is not busy, with the context waiting
//      (flags 1 or 4): Start suspends (sub_02025C24(0), effect 0x31)
//      and R opens the record (game state 7 with the return word,
//      effect 0x31), each behind its key gate (sub_0202FA04,
//      sub_0202F9BC). Every frame then runs sub_0202EC90: 0 steps the
//      block's byte 1 (wrapping past 0x64) and shows OAM entry 34
//      (0x4000, 0xC000, 0x5874) while it is 0x50 or under, hidden
//      above -- the blinking marker; 1, on R, shows it and zeroes the
//      count. The script's `28 0` steps the sub-state on.
//   2  (0x0202ED48) entry 34 hidden; game state 3 sub-state 1.
#define S5_SHEET_AT      0x01A961F4u
#define S5_SHEET_DEST    0x3A00u
#define S5_SHEET_LEN     0x800u
#define S5_SHEET_SLOT    0x0Fu
#define S5_PAL_AT        0x01AB0D34u
#define S5_PAL_DEST      0xA0u
#define S5_PAL_LEN       0x20u
#define S5_PAL_SLOT      0x0Eu
#define S5_HALF_LEFT     0x16u
#define S5_HALF_RIGHT    0x17u
#define S5_JOINED        0x14u
#define S5_EFFECT_CARD   0x53u
#define S5_CARD_STEP     10
#define S5_CARD_MIDDLE   0x80
#define S5_CARD_Y_EN     0x3A          /* 0x4C when not English */
#define S5_CARD_GONE     0x12C
#define S5_PART_TOP      0x0Cu
#define S5_FADE_WHITE    3u
#define S5_FADE_LAYERS   0x1Fu
#define S5_MARK_ENTRY    34u           /* 0x020D0164: the shadow + 0x110 */
#define S5_MARK_ATTR0    0x4000u
#define S5_MARK_ATTR1    0xC000u
#define S5_MARK_ATTR2    0x5874u
#define S5_MARK_SHOWN    0x50u
#define S5_MARK_WRAP     0x64u
#define S5_EFFECT_KEY    0x31u
#define S5_STATE_RECORD  7u
#define S5_STATE_TALK    0x0103u       /* game state 3, sub-state 1 */

// sub_0202FA04 and sub_0202F9BC, as src/aa_state.c has them for the
// talk state: each key is off while its own flag is set, and both while
// the background scrolls unless the scene says otherwise.
static int KeyAllowed(const AaGlobals *g, uint32_t off_flag)
{
	if (g->flags1 & off_flag)
		return 0;
	if (g->scene->scrolling && !(g->scene->flags15 & 2))
		return 0;
	return 1;
}

// sub_0202EC90(how): the marker.
static void Marker(AaGlobals *g, unsigned how)
{
	switch (how) {
	case 0:
		if (++g->ui2_byte1 > S5_MARK_WRAP)
			g->ui2_byte1 = 0;
		if (g->ui2_byte1 > S5_MARK_SHOWN)
			AaPort_HideSprite(S5_MARK_ENTRY);
		else
			AaPort_SpriteOam(S5_MARK_ENTRY, S5_MARK_ATTR0, S5_MARK_ATTR1, S5_MARK_ATTR2);
		break;
	case 1:
		AaPort_SpriteOam(S5_MARK_ENTRY, S5_MARK_ATTR0, S5_MARK_ATTR1, S5_MARK_ATTR2);
		g->ui2_byte1 = 0;
		break;
	case 2:
		AaPort_HideSprite(S5_MARK_ENTRY);
		g->ui2_byte1 = 0;
		break;
	default:
		break;
	}
}

static void Fade(AaGlobals *g, unsigned kind, unsigned period, unsigned step)
{
	g->fade_kind = (uint16_t) kind;
	g->fade_period = (uint8_t) period;
	g->fade_step = (uint8_t) step;
	g->fade_counter = 0;
	g->fade_layers = S5_FADE_LAYERS;
	AaPort_Fade(kind, S5_FADE_LAYERS);
}

static AaObject *ObjectAt(AaGlobals *g, unsigned id, int x, int y)
{
	AaObject *obj = AaAnim_Object(g, id, 0);

	if (obj) {
		obj->x = (int16_t) x;
		obj->y = (int16_t) y;
	}
	return obj;
}

static void Card(AaGlobals *g)
{
	AaObject *left, *right, *joined;

	switch (g->state_b2) {
	case 0:
		AaAnim_Object(g, S5_HALF_LEFT, 0);
		AaAnim_Object(g, S5_HALF_RIGHT, 0);
		AaSound_Effect(S5_EFFECT_CARD);
		g->ui2_byte6 = 0;
		g->state_b2++;
		break;
	case 1:
		left = AaAnim_Find(g, S5_HALF_LEFT);
		right = AaAnim_Find(g, S5_HALF_RIGHT);
		if (!left || !right)
			return;
		left->x = (int16_t) (left->x + S5_CARD_STEP);
		left->flags |= AA_OF_DRAWN;
		right->x = (int16_t) (right->x - S5_CARD_STEP);
		right->flags |= AA_OF_DRAWN;
		if (left->x < S5_CARD_MIDDLE)
			return;
		Fade(g, S5_FADE_WHITE, 1, 8);
		AaAnim_Remove(left);
		AaAnim_Remove(right);
		AaAnim_Object(g, S5_JOINED, 0);
		g->state_b2++;
		break;
	case 2:
		if (g->fade_kind == 0)
			g->state_b2++;
		break;
	case 3:
		joined = AaAnim_Find(g, S5_JOINED);
		if (joined && (joined->flags & AA_OF_PLAYING))
			return;
		AaAnim_Remove(joined);
		// English only (DIFFERENCES.md, Content): y is 0x3A.
		ObjectAt(g, S5_HALF_LEFT, S5_CARD_MIDDLE, S5_CARD_Y_EN);
		ObjectAt(g, S5_HALF_RIGHT, S5_CARD_MIDDLE, S5_CARD_Y_EN);
		g->state_b2++;
		break;
	case 4:
		left = AaAnim_Find(g, S5_HALF_LEFT);
		right = AaAnim_Find(g, S5_HALF_RIGHT);
		if (!left || !right)
			return;
		left->x = (int16_t) (left->x + g->ui2_byte6);
		left->flags |= AA_OF_DRAWN;
		right->x = (int16_t) (right->x - g->ui2_byte6);
		right->flags |= AA_OF_DRAWN;
		if (++g->ui2_byte6 > S5_PART_TOP)
			g->ui2_byte6 = S5_PART_TOP;
		if (left->x <= S5_CARD_GONE)
			return;
		AaAnim_Remove(left);
		AaAnim_Remove(right);
		g->sub_state = 1;
		break;
	default:
		return;                 // the original returns past 4
	}
}

static void Marked(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	if (g->fade_kind == 0 && !AaTouch_Busy(g->touch) &&
	    (ctx->flags & (AA_CF_IN_WAIT | AA_CF_FIXED_SPEED))) {
		if ((pad->pressed & AA_KEY_START) && KeyAllowed(g, AA_GF1_BIT11)) {
			AaState_Suspend(ctx, g);        /* sub_02025C24(0) */
			AaSound_Effect(S5_EFFECT_KEY);
		} else if ((pad->pressed & AA_KEY_R) && KeyAllowed(g, AA_GF1_BIT4)) {
			AaSound_Effect(S5_EFFECT_KEY);
			g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
			                              g->state_b2 << 16 | g->state_b3 << 24);
			g->state = S5_STATE_RECORD;
			g->sub_state = 0;
			g->state_b2 = 0;
			g->state_b3 = 0;
			Marker(g, 1);
			return;
		}
	}
	Marker(g, 0);
}

void AaState_Testimony(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	switch (g->sub_state) {
	case 0:                         /* 0x0202EE3C */
		AaPort_Transfer(S5_SHEET_AT, S5_SHEET_DEST, S5_SHEET_LEN, S5_SHEET_SLOT);
		AaPort_Transfer(S5_PAL_AT, S5_PAL_DEST, S5_PAL_LEN, S5_PAL_SLOT);
		g->ui2_byte1 = 0;
		g->sub_state = 3;
		break;
	case 3:                         /* 0x0202EF04 */
		Card(g);
		break;
	case 1:                         /* 0x0202ED68 */
		Marked(ctx, g, pad);
		break;
	case 2:                         /* 0x0202ED48 */
		AaPort_HideSprite(S5_MARK_ENTRY);
		g->state = (uint8_t) (S5_STATE_TALK & 0xFFu);
		g->sub_state = (uint8_t) (S5_STATE_TALK >> 8);
		g->state_b2 = 0;
		g->state_b3 = 0;
		break;
	default:
		g->state_trap = 1;      // past the four-entry table: not this state's
		break;
	}
}

// -- game state 6, the cross-examination -----------------------------------
//
// `state_06` (0x0202E9EC) is a bare dispatch on globals + 9 through the
// six-entry table at 0x020B4598, all six transcribed here: the entry, the
// testimony, the stub, the "Cross" / "Examination" title card, the press
// and the testimony's ending. **What `[3]` and `[5]` actually want was
// got wrong once**, so it is written out:
//
//   `[3]`  `sub_02017AA8`, the **second screen's** fade, which is
//          deliberately unported (src\aa_render.h, DIFFERENCES.md);
//          `sub_0203ADD0(7)`, the touch screen's VRAM set-up, which the
//          status strip stands in for; and `sub_0202219C(id, x, y)`,
//          which is `sub_02022038` with a position -- the creator
//          AaAnim_Object already is, wanting only the two coordinates.
//          **Nothing to do with the slides.**
//   `[5]`  `sub_0202D16C`, the penalty bar's slide and draw
//          (AaState_PenaltyPanel, src/aa_state.c), and `sub_02017F44`,
//          the *other* copy routine.
//
// `sub_0202C154` is neither: it is the **slide's setter**, and it writes
// exactly what Op1A writes into AaSlide (kind = (a << 1) | (b & 1),
// character, slot). The port has had those fields all along.
#define XE_TITLE_LEFT   0x18u           // "Cross"
#define XE_TITLE_RIGHT  0x19u           // "Examination"
#define XE_PRESS_OBJECT 0x01u
#define XE_EFFECT_MOVE  0x2Bu           // stepping between statements
#define XE_EFFECT_PRESS 0x47u
#define XE_EFFECT_KEY   0x31u           // the menu, and present
#define XE_REQUEST_NEXT 0x47u
#define XE_REQUEST_PREV 0x46u
#define XE_REQUEST_PRESS 0x0Cu
#define XE_FADE_WHITE   3u              // kind 3: from white
#define XE_FADE_LAYERS  0x1Fu
// The four the press sets on the block at 0x020CDEC4.
#define XE_PANEL_TOP    0xE0u
#define XE_PANEL_WIDE   0x100u
#define XE_PRESS_COUNT  0x39u
// The two 16 x 16 sprites the entry puts in the pair of OBJ slots the
// court record's page arrows share (0x3A00 and 0x3A80).
#define XE_ARROW_ART_1  0x01A8CE74u
#define XE_ARROW_ART_2  0x01A8CFF4u

// state6_sub0 (0x0202E910): the entry. Five transfers -- the penalty
// mark's frames and palette re-armed, and two 16 x 16 sprites into the
// pair of OBJ slots the court record's page arrows also use -- then the
// message it began on is saved, the panel block is set up, and it goes
// to `[3]`.
static void Xe0(AaCtx *ctx, AaGlobals *g)
{

	AaPort_Transfer(SCENE_ART_3, 0x3E00, 0x80, 0x0F);
	AaPort_Transfer(SCENE_ART_3, 0x3E00, 0x80, 0x0F);   // twice, as the DS does
	AaPort_Transfer(SCENE_ART_4, 0x60, 0x20, 0x0E);
	AaPort_Transfer(XE_ARROW_ART_1, 0x3A00, 0x80, 0x0F);
	AaPort_Transfer(XE_ARROW_ART_2, 0x3A80, 0x80, 0x0F);
	g->testimony_first = ctx->message;
	g->screen->byte9 = 0;
	g->screen->counter++;
	g->ui2_word4 = XE_PANEL_WIDE;
	g->ui2_byte2 = XE_PANEL_TOP;
	g->ui2_byte0 = 0;
	g->ui2_byte3 = g->ui2_byte2;
	g->sub_state = 3;
}

static void XeArrowsHide(void);          /* below, with the testimony */

// state6_sub4 (0x0202E348): **the press.** By b2:
//   0  (0x0202E374) the block's byte 1 counts the "Hold it!" down (0x39
//      frames); then the slide's setter sub_0202C154(0, 1, 2, 1) (kind
//      1, character 2, slot 1), the slide's art (sub_02017F44), the
//      window sent away (sub_0201C4B0(4)); b2 1. The fifth case's
//      section 0x1F at message 0x9E does a picture and a sprite first:
//      out of scope.
//   1  (0x0202E424) **once the slide has stopped** (the slide block's
//      +4, not the panel's width: corrected 2026-09-23): `byte5a`
//      decides whether the window stays up (the script on, the window
//      shown, the text's scroll 0, the halt cleared) or is slid in
//      (sub_0201C4B0(3)); `word58` is the message to resume at; the
//      block reset for the testimony; sub-state 1 at b2 0.
// Then, every frame, the bar's frame with the keys off and the arrows
// hidden.
#define XE_PRESS_SLIDE_SLOT 1u
#define XE_PRESS_SLIDE_CHAR 2u

// The rest of sub_02017F44(art, 0x1E, 0x1F, 1): it is not only the art's
// copy -- it starts the slide itself (0x02017F7C-0x02017F88: running =
// 1, counter = 0x1E, limit = 0x1F, and the scene's scroll stopped).
// Opcode 1A writes the same words after it; the cross-examination's
// press and its end did not, so the [1] after each, which waits for the
// slide to finish, went on at once and the court never slid across
// (the routine review, 2026-10-26).
static void SlideRun(AaGlobals *g)
{
	g->slide->running = 1;
	g->slide->counter = 0x1E;
	g->slide->limit = 0x1F;
	g->scene->scrolling = 0;
}

static void Xe4(AaCtx *ctx, AaGlobals *g)
{
	switch (g->state_b2) {
	case 0:
		if (g->ui2_byte1 != 0) {
			g->ui2_byte1--;
			break;
		}
		g->slide->kind = 1;
		g->slide->character = XE_PRESS_SLIDE_CHAR;
		g->slide->slot = XE_PRESS_SLIDE_SLOT;
		AaPort_SlideGraphics();         // sub_02017F44(0x021F2F00, 0x1E, 0x1F, 1): opcode 1A's read
		SlideRun(g);
		AaFrame_WindowStart(ctx, g, 4);
		g->state_b2++;
		break;
	case 1:
		if (g->slide->running != 0)
			break;
		if (ctx->byte5a != 0) {
			g->script_on = 1;
			ctx->window_shown = 1;
			g->display->text_scroll_y = 0;
			ctx->halt = 0;
		} else {
			AaFrame_WindowStart(ctx, g, 3);
		}
		AaVm_GoTo(ctx, g, ctx->word58);
		g->ui2_byte2 = XE_PANEL_TOP;
		g->ui2_byte3 = g->ui2_byte2;
		g->ui2_word4 = XE_PANEL_WIDE;
		g->ui2_byte0 = 0;
		g->sub_state = 1;
		g->state_b2 = 0;
		break;
	default:
		break;
	}
	AaState_PenaltyPanel(ctx, g, 0);
	XeArrowsHide();
}

// The two arrows at OAM 34 and 35 (0x020D0164): sub_02030DC8 animates
// their art every fifth frame -- frame (frames / 5) & 3, the sheets at
// 0x01A8CE74 + {0, 4, 8, 4} * 0x20 to 0x3A00 and + {0xC, 0x10, 0x14,
// 0x10} * 0x20 to 0x3A80, 0x80 bytes each in slot 0x0F, the frame kept
// in the screen record's +8. While the statement has halted they show
// at y 0x98 (0xA0 when not English), "previous" hidden on the first
// statement and "next" hidden on the last (opcode 6F's word, globals
// +0x2E); otherwise both are hidden.
#define XE_ARROW_PREV   34u
#define XE_ARROW_NEXT   35u
#define XE_ARROW_PERIOD 5u
#define XE_ARROW_Y      0x98u           /* English; 0xA0 otherwise */
#define XE_ARROW_ATTR1_PREV 0x4000u
#define XE_ARROW_ATTR1_NEXT 0x40F0u
#define XE_ARROW_ATTR2_PREV 0x3074u
#define XE_ARROW_ATTR2_NEXT 0x3075u
#define XE_ARROW_SHEET_A 0x3A00u
#define XE_ARROW_SHEET_B 0x3A80u
#define XE_ARROW_SHEET_LEN 0x80u
#define XE_ARROW_SLOT   0x0Fu
#define XE_KEY_Y        0x0800u         /* the DS's Y, held: no present */
#define XE_TOUCH_XE     4u              /* the touch record's kind, mode and phases */
#define XE_TOUCH_PANEL_MODE 3u
#define XE_TOUCH_PANEL_LAST 5u

static void XeArrowsHide(void)
{
	AaPort_HideSprite(XE_ARROW_PREV);
	AaPort_HideSprite(XE_ARROW_NEXT);
}

static void XeArrows(AaCtx *ctx, AaGlobals *g)
{
	static const uint8_t frame_a[4] = { 0, 4, 8, 4 };
	static const uint8_t frame_b[4] = { 0x0C, 0x10, 0x14, 0x10 };

	if (g->frames % XE_ARROW_PERIOD == 0) {
		unsigned f = (g->frames / XE_ARROW_PERIOD) & 3u;

		g->screen->counter = (uint8_t) f;
		AaPort_Transfer(XE_ARROW_ART_1 + frame_a[f] * 0x20u, XE_ARROW_SHEET_A,
		                XE_ARROW_SHEET_LEN, XE_ARROW_SLOT);
		AaPort_Transfer(XE_ARROW_ART_1 + frame_b[f] * 0x20u, XE_ARROW_SHEET_B,
		                XE_ARROW_SHEET_LEN, XE_ARROW_SLOT);
	}
	if (!(ctx->flags & AA_CF_HALTED)) {
		XeArrowsHide();
		return;
	}
	if ((unsigned) (ctx->message - 1) == g->testimony_first)
		AaPort_HideSprite(XE_ARROW_PREV);
	else
		AaPort_SpriteOam(XE_ARROW_PREV, XE_ARROW_Y, XE_ARROW_ATTR1_PREV, XE_ARROW_ATTR2_PREV);
	if (ctx->next_message == g->word2e)
		AaPort_HideSprite(XE_ARROW_NEXT);
	else
		AaPort_SpriteOam(XE_ARROW_NEXT, XE_ARROW_Y, XE_ARROW_ATTR1_NEXT, XE_ARROW_ATTR2_NEXT);
}

// The way into the record from the testimony: the state to come back to
// goes where it always goes (globals + 0x0C), and b3 says whether the
// record opens to present.
static void XeRecord(AaGlobals *g, unsigned present)
{
	AaSound_Effect(XE_EFFECT_KEY);
	g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
	                              g->state_b2 << 16 | g->state_b3 << 24);
	g->state = 7;
	g->sub_state = 0;
	g->state_b2 = 0;
	g->state_b3 = (uint8_t) present;
}

// state6_sub1 (0x0202E4FC): **the testimony.** Rewritten 2026-09-23
// against the listing, which the first reading had loosened: the four
// keys are read **only once the statement has halted** (context flag
// 8), not while it types, and not on the halt's own first frame (the
// opcode counter's bit 0). In order:
//   - the context armed or waiting for a key (flags 0x80, 0x100): the
//     penalty panel (sub_0202D16C) with the keys on, and nothing else;
//   - a fade running, the context not waiting (flags 1, 4, 8), the
//     touch screen busy: the tail;
//   - Start (behind sub_0202FA04, and refused while the touch record
//     is 04 at mode 3 with its phase at most 1 or 5): the menu;
//   - halted: sub_020973B4(1), the microphone (none here); A or Right
//     asks 0x47 and goes to the next message with effect 0x2B and the
//     script's frame run at once (sub_0202513C); B or Left likewise
//     back one, unless that is the testimony's head; L (or the shout)
//     presses: "Hold it!" (object 1), effect 0x47, a flash from white
//     (period 1, step 4), the block set for the press, the text layer
//     off, the script off and the window down, the name tag away,
//     sub-state 4 at b2 0, request 0x0C, the arrows hidden -- and no
//     tail; R with the DS's Y not held: the record, to present, the
//     arrows hidden, no tail;
//   - not halted: R while the script waits (flags 1, 4), behind
//     sub_0202F9BC: the record.
// The tail: the penalty panel with the keys on; opcode 43's bar (flags1
// bit 10) eased back to 0xB0 and drawn; the arrows.
static void Xe1(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned pressed = pad->pressed;
	AaTouch *t = g->touch;

	if (ctx->flags & (AA_CF_ARMED | AA_CF_WAIT_KEY)) {
		AaState_PenaltyPanel(ctx, g, 1);
		return;
	}
	if (g->fade_kind == 0 && (ctx->flags & (AA_CF_IN_WAIT | AA_CF_FIXED_SPEED | AA_CF_HALTED)) &&
	    !((ctx->flags & AA_CF_HALTED) && (ctx->scratch & 1)) &&
	    !AaTouch_Busy(t)) {
		if (pressed & AA_KEY_START) {
			int refused = t->state[t->depth] == XE_TOUCH_XE &&
			              t->mode[t->depth] == XE_TOUCH_PANEL_MODE &&
			              (t->phase[t->depth] <= 1 ||
			               t->phase[t->depth] == XE_TOUCH_PANEL_LAST);

			if (KeyAllowed(g, AA_GF1_BIT11) && !refused) {
				AaState_Suspend(ctx, g);        /* sub_02025C24(0) */
				AaSound_Effect(XE_EFFECT_KEY);
			}
		} else if (ctx->flags & AA_CF_HALTED) {
			/* sub_020973B4(1): the microphone's shout; none here */
			if (pressed & (AA_KEY_A | AA_KEY_RIGHT)) {
				unsigned m = ctx->next_message;

				AaTouch_Request(t, XE_REQUEST_NEXT, g->lives);
				AaSound_Effect(XE_EFFECT_MOVE);
				AaVm_GoTo(ctx, g, m);
				AaVm_Frame(ctx, g, pad);        /* sub_0202513C */
			} else if (pressed & (AA_KEY_B | AA_KEY_LEFT)) {
				unsigned m = (unsigned) (ctx->message - 1);

				if (m != g->testimony_first) {
					AaTouch_Request(t, XE_REQUEST_PREV, g->lives);
					AaSound_Effect(XE_EFFECT_MOVE);
					AaVm_GoTo(ctx, g, m);
					AaVm_Frame(ctx, g, pad);
				}
			} else if (pressed & AA_KEY_L) {
				if (ctx->word58 == 0)
					goto tail;
				AaAnim_Object(g, XE_PRESS_OBJECT, 0);
				AaSound_Effect(XE_EFFECT_PRESS);
				g->fade_kind = XE_FADE_WHITE;
				g->fade_period = 1;
				g->fade_step = 4;
				g->fade_counter = 0;
				g->fade_layers = XE_FADE_LAYERS;
				AaPort_Fade(XE_FADE_WHITE, XE_FADE_LAYERS);
				g->ui2_word4 = XE_PANEL_WIDE;
				g->ui2_byte2 = XE_PANEL_TOP;
				g->ui2_byte1 = XE_PRESS_COUNT;
				g->ui2_byte3 = g->ui2_byte2;
				g->display->flags &= ~AA_DF_TEXT_LAYER;
				g->script_on = 0;
				ctx->window_shown = 0;
				AaPort_NameTag(0, 0);
				g->sub_state = 4;
				g->state_b2 = 0;
				AaTouch_Request(t, XE_REQUEST_PRESS, g->lives);
				XeArrowsHide();
				return;
			} else if (pressed & AA_KEY_R) {
				if (pad->held & XE_KEY_Y)
					goto tail;
				XeRecord(g, 1);
				XeArrowsHide();
				return;
			}
		} else if ((pressed & AA_KEY_R) &&
		           (ctx->flags & (AA_CF_IN_WAIT | AA_CF_FIXED_SPEED)) &&
		           KeyAllowed(g, AA_GF1_BIT4)) {
			XeRecord(g, 0);
		}
	}
tail:
	AaState_PenaltyPanel(ctx, g, 1);
	if (g->flags1 & AA_GF1_BIT10) {         /* opcode 43's bar */
		if (g->ui2_word4 > 0xB0u)
			g->ui2_word4 = (uint16_t) (g->ui2_word4 - 4);
		AaState_PenaltyBar(g, g->ui2_word4);
	}
	XeArrows(ctx, g);
}

// sub_0202219C(id, x, y): `sub_02022038(id, x, y, 0)`, which is the
// creator AaAnim_Object already is with a position instead of the
// record's own. Expressed as the creation and the two coordinates,
// because that is what it amounts to.
static AaObject *XeObjectAt(AaGlobals *g, unsigned id, int x, int y)
{
	AaObject *obj = AaAnim_Object(g, id, 0);

	if (obj) {
		obj->x = (int16_t) x;
		obj->y = (int16_t) y;
	}
	return obj;
}

// state6_sub3 (0x0202EA14): **the title card.** "Cross" (object 0x18)
// comes in from the left and "Examination" (0x19) from the right, they
// meet in the middle, the joined card (0x15) plays its twelve frames,
// and then the two words come back stacked at the centre and rise.
// Every number is the original's; the art was named by rendering it
// (notes\docs\frame.md).
#define XE_CARD_STEP    10              // pixels a frame, toward the middle
#define XE_CARD_MIDDLE  0x80
#define XE_CARD_RISE    7               // pixels a frame, once it is joined
#define XE_CARD_GONE    (-0x4C)         // the left word this far up ends the card
#define XE_CARD_Y_EN    0x3Au           // 58; Japanese is 0x4C
#define XE_CARD_JOINED  0x15u
#define XE_EFFECT_CARD  0x53u
#define XE_TOUCH_READY  4u              // the record's byte 0, before it starts
#define XE_TOUCH_RISEN  3u              // and byte 3, before the words rise

static void Xe3(AaGlobals *g)
{
	AaObject *left, *right, *joined;

	switch (g->state_b2) {
	case 0:
		if (g->touch->state[g->touch->depth] != XE_TOUCH_READY)
			return;
		AaAnim_Object(g, XE_TITLE_LEFT, 0);
		AaAnim_Object(g, XE_TITLE_RIGHT, 0);
		AaSound_Effect(XE_EFFECT_CARD);
		g->state_b2++;
		break;
	case 1:
		left = AaAnim_Find(g, XE_TITLE_LEFT);
		right = AaAnim_Find(g, XE_TITLE_RIGHT);
		if (!left || !right)
			return;
		left->x = (int16_t) (left->x + XE_CARD_STEP);
		left->flags |= AA_OF_DRAWN;
		right->x = (int16_t) (right->x - XE_CARD_STEP);
		right->flags |= AA_OF_DRAWN;
		if (left->x < XE_CARD_MIDDLE)
			return;
		// sub_02017E54(3, 1, 8, 0x1F). The original's second call is
		// sub_02017AA8, the **second screen's** fade, which this port
		// has not got (src\aa_render.h, DIFFERENCES.md); and
		// sub_0203ADD0(7) sets the touch screen's VRAM up, which the
		// status strip stands in for.
		g->fade_kind = XE_FADE_WHITE;
		g->fade_period = 1;
		g->fade_step = 8;
		g->fade_counter = 0;
		g->fade_layers = XE_FADE_LAYERS;
		AaPort_Fade(XE_FADE_WHITE, XE_FADE_LAYERS);
		AaAnim_Remove(left);
		AaAnim_Remove(right);
		AaAnim_Object(g, XE_CARD_JOINED, 0);
		g->state_b2++;
		break;
	case 2:
		if (g->fade_kind != 0)
			return;
		g->state_b2++;
		break;
	case 3:
		joined = AaAnim_Find(g, XE_CARD_JOINED);
		if (joined) {
			if (joined->flags & AA_OF_PLAYING)
				return;         // its twelve frames are not done
			AaAnim_Remove(joined);
			// The original picks 0x3A or 0x4C off the language
			// byte; this port is **English only** (DIFFERENCES.md,
			// Content), so it is always 0x3A -- which is also the
			// animation records' own default y for all three of
			// these objects, and that is the check on the branch.
			XeObjectAt(g, XE_TITLE_LEFT, XE_CARD_MIDDLE, XE_CARD_Y_EN);
			XeObjectAt(g, XE_TITLE_RIGHT, XE_CARD_MIDDLE, XE_CARD_Y_EN);
			return;
		}
		if (g->touch->state_b3[g->touch->depth] == XE_TOUCH_RISEN)
			g->state_b2++;
		break;
	case 4:
		// 0x0202EBF8: "Cross" rises seven a frame and "Examination"
		// sinks, until "Cross" is past -0x4C; then both go, the
		// pop-up block's byte 0 is set, and the testimony (sub-state
		// 1) begins. **The ending was missing** until 2026-09-23: the
		// words rose for ever and the walker stood still on 6.3.
		left = AaAnim_Find(g, XE_TITLE_LEFT);
		right = AaAnim_Find(g, XE_TITLE_RIGHT);
		if (!left || !right)
			return;
		left->y = (int16_t) (left->y - XE_CARD_RISE);
		left->flags |= AA_OF_DRAWN;
		right->y = (int16_t) (right->y + XE_CARD_RISE);
		right->flags |= AA_OF_DRAWN;
		if (left->y >= XE_CARD_GONE)
			return;
		AaAnim_Remove(left);
		AaAnim_Remove(right);
		g->byte_df10 = 1;
		g->sub_state = 1;
		g->state_b2 = 0;
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// state6_sub5 (0x0202E110): **the testimony's ending.** A timed
// sequence, counted down on the block's byte 1: a fade, forty-six
// frames, the character sliding off, the window away, twenty more.
//
// Case 3's tail branches on `ctx[0x5F]`: whether the window stays up or
// is slid in again.
#define XE_END_WAIT_1   0x2Eu
#define XE_END_WAIT_2   0x14u
#define XE_SLIDE_CHAR   2u              // sub_0202C154(0, 1, 2, 0x0B)
#define XE_SLIDE_SLOT   0x0Bu

static void Xe5(AaCtx *ctx, AaGlobals *g)
{
	switch (g->state_b2) {
	case 0:
		if (g->ui2_byte1 != 0) {
			g->ui2_byte1--;
			break;
		}
		g->fade_kind = XE_FADE_WHITE;
		g->fade_period = 1;
		g->fade_step = 4;
		g->fade_counter = 0;
		g->fade_layers = XE_FADE_LAYERS;
		AaPort_Fade(XE_FADE_WHITE, XE_FADE_LAYERS);
		g->ui2_byte1 = XE_END_WAIT_1;
		g->state_b2++;
		break;
	case 1:
		if (g->ui2_byte1 != 0) {
			g->ui2_byte1--;
			break;
		}
		// sub_0202C154(0, 1, 2, 0x0B): the **slide's setter**, which
		// writes what opcode 1A writes -- kind = (0 << 1) | 1.
		g->slide->kind = 1;
		g->slide->character = XE_SLIDE_CHAR;
		g->slide->slot = XE_SLIDE_SLOT;
		// sub_02017F44 here where [4] sends the same block through
		// sub_02019878: two copy routines, one piece of art.
		AaPort_SlideGraphics();         // sub_02017F44(0x021F2F00, 0x1E, 0x1F, 1), as opcode 1A
		SlideRun(g);
		AaFrame_WindowStart(ctx, g, 4);
		g->state_b2++;
		break;
	case 2:
		// The slide block's +4 (0x020CDECC), not the panel's width:
		// corrected 2026-09-23 with the press's same wait.
		if (g->slide->running != 0)
			return;
		g->ui2_byte1 = XE_END_WAIT_2;
		g->state_b2++;
		break;
	case 3:
		if (g->ui2_byte1 != 0) {
			g->ui2_byte1--;
			break;
		}
		g->ui2_byte2 = XE_PANEL_TOP;
		g->ui2_byte3 = g->ui2_byte2;
		g->ui2_word4 = XE_PANEL_WIDE;
		g->ui2_byte0 = 0;
		// **`ctx + 0x5F` is `+0x5A` again**, for the ending: set, the
		// window stays up; clear, it is slid in.
		if (ctx->byte5f != 0) {
			g->script_on = 1;
			ctx->window_shown = 1;
			g->display->text_scroll_y = 0;
			ctx->halt = 0;
		} else {
			AaFrame_WindowStart(ctx, g, 3);
		}
		// And **the state the cross-examination interrupted comes
		// back**, out of globals + 0x0C -- the fourth place that word
		// is seen doing this job: the evidence opcode saves there
		// going into state 8, state 7's `[2]` restores from it, the
		// testimony saves there to present, and this puts it back.
		g->state = (uint8_t) (g->return_state & 0xFFu);
		g->sub_state = (uint8_t) ((g->return_state >> 8) & 0xFFu);
		g->state_b2 = (uint8_t) ((g->return_state >> 16) & 0xFFu);
		g->state_b3 = (uint8_t) ((g->return_state >> 24) & 0xFFu);
		break;
	default:
		g->state_trap = 1;
		break;
	}
	AaState_PenaltyPanel(ctx, g, 0);
}

void AaState_CrossExamination(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	switch (g->sub_state) {
	case 0:
		Xe0(ctx, g);
		break;
	case 1:
		Xe1(ctx, g, pad);
		break;
	case 2:
		break;                  // 0x0202E4F8, a stub
	case 3:
		Xe3(g);
		break;
	case 4:
		Xe4(ctx, g);
		break;
	case 5:
		Xe5(ctx, g);
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// -- the trial's present ----------------------------------------------------

// sub_02031514: **X on the court record in a trial.** Called every
// frame by the record's list (0x020923B0) and detail (0x02095988) while
// they wait with b3 1 or 2.
//
// **b3 1, the present.** The pop-up block's byte 0 set if clear; the
// microphone asked for a shout (sub_020973B4(2) with flags1 bit 8 or 9,
// (0) otherwise: none here); with neither X nor a shout, nothing. Then
// request 0x1B, and by flags1:
//   - bit 9 clear: bit 8 clear makes object 2 with effect 0x51, set
//     makes "Take That!" (object 4) with effect 0x37, drops objects
//     0x45 and 0x46, starts the palette effect (sub_02016E5C(4, 1, 1,
//     3)) and unpauses the character; then a flash from white (period
//     1, step 4), the text layer off, the block's byte 1 = 10, the
//     script off, the window down; unless flags1 bit 0, the display's
//     eight halfwords saved in the context (+0x34); a shake of 0x1E
//     frames, size 1, bit 0 set; display bit 0x400 off; and the table
//     (sub_0203054C) asked for the statement and the item:
//       no row  -- wrong: without the context's flag 0x10 (opcode 21's),
//                  one of resident messages 0x2D-0x30 by the random
//                  draw's low two bits (0x2D and 0x2E keep the window
//                  up: +0x5F = 1), with the statement as the message to
//                  come back to; with it, the message after the
//                  statement; the flag cleared; the word to come back to
//                  0x0106 (the testimony);
//       a row   -- right: the music stopped, the go-to; the word to come
//                  back to 0x0103 (the dialogue), or 0x0106 for six of
//                  the fifth case's (sections 0x13-0x20: out of scope);
//     and game state 6 at sub-state 5 (the testimony's ending).
//   - bit 9 set: game state 7 at sub-state 7 (the record presents the
//     item itself) with the window down.
//   Then the name tag away and bits 8 and 9 cleared.
// **b3 2**, X: effect 0x2B, the list block's +0xD = 0xF0, +0xC = 3, +7 =
// 8, game state 4 at sub-state 1, request 0x1B -- the record's own code
// does this one (src/aa_touch_record.c, ListInput).
#define TP_REQUEST        0x1Bu
#define TP_OBJECT_PLAIN   0x02u     /* object 2: the third shout (to render) */
#define TP_OBJECT_TAKE    0x04u     /* "Take That!" */
#define TP_EFFECT_PLAIN   0x51u
#define TP_EFFECT_TAKE    0x37u
#define TP_BANNER_A       0x45u
#define TP_BANNER_B       0x46u
#define TP_FADE_WHITE     3u
#define TP_FADE_LAYERS    0x1Fu
#define TP_PANEL_COUNT    10u
#define TP_SHAKE_FRAMES   0x1Eu
#define TP_SHAKE_SIZE     1u
#define TP_WRONG_FIRST    0x2Du     /* resident messages 0x2D-0x30 */
#define TP_STATE_ENDING   0x0506u   /* game state 6, sub-state 5 */
#define TP_STATE_RECORD   0x0707u   /* game state 7, sub-state 7 */
#define TP_BACK_TALK      0x0103u
#define TP_BACK_TESTIMONY 0x0106u
#define TP_FIFTH_FIRST    0x13u

// sub_0203054C(statement, item): the row for the pair, or 0. The
// context's +0x5F follows the row's window byte (1 when it is 0), and
// is 0 with no row.
static unsigned TrialLookup(AaCtx *ctx, const AaGlobals *g, unsigned statement, unsigned item)
{
	unsigned section = g->section < AA_PRESENT_SECTIONS ? g->section : 0u;
	const AaPresentRange *r = &aa_trial_present_range[section];
	unsigned i;

	for (i = 0; i < r->count; ++i) {
		const AaTrialPresentRow *row = &aa_trial_present_rows[r->first + i];

		if (row->flag != 0xFF && !AaGlobals_Flag(g, 0, row->flag))
			continue;
		if (row->statement != statement || row->item != item)
			continue;
		ctx->byte5f = (uint8_t) (row->window == 0);
		return row->hit;
	}
	ctx->byte5f = 0;
	return 0;
}

static void SetWord(AaGlobals *g, unsigned word)
{
	g->state = (uint8_t) (word & 0xFFu);
	g->sub_state = (uint8_t) ((word >> 8) & 0xFFu);
	g->state_b2 = (uint8_t) ((word >> 16) & 0xFFu);
	g->state_b3 = (uint8_t) ((word >> 24) & 0xFFu);
}

void AaState_TrialPresent(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaDisplay *d = g->display;
	AaObject *obj;
	unsigned item, hit, back;

	if (g->state_b3 != 1)
		return;                 /* b3 2 is the record's own (ListInput) */
	if (g->byte_df10 == 0)
		g->byte_df10 = 1;
	/* sub_020973B4(2) / (0): the microphone's shout; none here */
	if (!(pad->pressed & AA_KEY_X))
		return;
	AaTouch_Request(g->touch, TP_REQUEST, g->lives);
	if (!(g->flags1 & AA_GF1_BIT9)) {
		if (!(g->flags1 & AA_GF1_BIT8)) {
			AaAnim_Object(g, TP_OBJECT_PLAIN, 0);
			AaSound_Effect(TP_EFFECT_PLAIN);
		} else {
			AaAnim_Object(g, TP_OBJECT_TAKE, 0);
			AaSound_Effect(TP_EFFECT_TAKE);
			if ((obj = AaAnim_Find(g, TP_BANNER_A)) != 0)
				AaAnim_Remove(obj);
			if ((obj = AaAnim_Find(g, TP_BANNER_B)) != 0)
				AaAnim_Remove(obj);
			g->palfx_kind = 4;      /* sub_02016E5C(4, 1, 1, 3) */
			g->palfx_period = 1;
			g->palfx_level = 1;
			g->palfx_mode = 3;
			g->palfx_counter = 0;
			g->character->flags &= ~AA_OF_PAUSED;   /* sub_020229C4(0xFF) */
		}
		g->fade_kind = TP_FADE_WHITE;
		g->fade_period = 1;
		g->fade_step = 4;
		g->fade_counter = 0;
		g->fade_layers = TP_FADE_LAYERS;
		AaPort_Fade(TP_FADE_WHITE, TP_FADE_LAYERS);
		d->flags &= ~AA_DF_TEXT_LAYER;
		g->ui2_byte1 = TP_PANEL_COUNT;
		g->script_on = 0;
		ctx->window_shown = 0;
		if (!(g->flags1 & AA_GF1_SHAKING)) {
			/* the eight halfwords at display +0x14, +0x16, +0x10,
			   +0x12, +0x0C, +0x0E, +0x08, +0x0A (the second screen's
			   +0x68.. when the context is its: not ported) */
			ctx->layers_saved[0] = d->layer1_x;
			ctx->layers_saved[1] = d->layer1_y;
			ctx->layers_saved[2] = d->layer2_x;
			ctx->layers_saved[3] = d->layer2_y;
			ctx->layers_saved[4] = 0;
			ctx->layers_saved[5] = d->text_scroll_y;
			ctx->layers_saved[6] = 0;
			ctx->layers_saved[7] = 0;
		}
		g->shake_frames = TP_SHAKE_FRAMES;
		g->shake_size = TP_SHAKE_SIZE;
		g->flags1 |= AA_GF1_SHAKING;
		d->flags &= ~AA_DF_LAYER_2;
		item = g->screen->profiles ? g->screen->profile[g->screen->selected]
		                           : g->screen->evidence[g->screen->selected];
		hit = TrialLookup(ctx, g, ctx->message, item);
		if (hit == 0) {
			unsigned statement = ctx->message;

			if (!(ctx->flags & AA_CF_BIT4)) {
				unsigned draw = AaFrame_Random(g) & 3u;

				AaVm_GoTo(ctx, g, TP_WRONG_FIRST + draw);
				if (draw < 2)
					ctx->byte5f = 1;
				ctx->next_message = (uint16_t) statement;
			} else {
				AaVm_GoTo(ctx, g, statement + 1);
			}
			ctx->flags &= ~AA_CF_BIT4;
			g->return_state = TP_BACK_TESTIMONY;
		} else {
			AaSound_MusicStop(g->sound);    /* sub_02025788 */
			AaVm_GoTo(ctx, g, hit);
			back = TP_BACK_TALK;
			if (g->section >= TP_FIFTH_FIRST)
				g->state_trap = 1;      /* the fifth case's six: out of scope */
			g->return_state = back;
		}
		SetWord(g, TP_STATE_ENDING);
	} else {
		SetWord(g, TP_STATE_RECORD);
		ctx->window_shown = 0;
	}
	AaPort_NameTag(0, 0);
	g->flags1 &= ~AA_GF1_BITS89;
}

// state7_sub7 (0x020311C0): **the record presenting the item itself**,
// which sub_02031514 hands over to with flags1 bit 9 (after opcode 21).
// By b2:
//   0  "Take That!" (object 4) with effect 0x37, the block's byte 1 = 6,
//      objects 0x45 and 0x46 dropped, the palette effect
//      (sub_02016E5C(4, 1, 1, 3)), the character unpaused, the text
//      layer off, the script off, the window down, the count (globals
//      +0x245) 0; b2 1, b3 0.
//   1, 2  eight frames counted, then a flash from white on both screens
//      (sub_02017E54 and sub_02017AA8 with (3, 1, 6, 0x1F)), the count 0;
//      b2 + 1, b3 0.
//   3  forty frames counted (0x27 < count); then the text layer's scroll
//      cleared (its high byte written 8, which a nine-bit scroll
//      register ignores), the text layer on, the script on, the window
//      shown, and the table (sub_0203054C) asked for the statement and
//      the item the record's cursor is on: no row and no opcode-21 flag,
//      one of resident messages 0x2D-0x30 by the random draw with the
//      statement as the message to come back to; no row with the flag,
//      the message after the statement; a row, its message. The flag
//      cleared, and **the state the record interrupted put back whole**
//      (globals + 0x0C).
#define RP_OBJECT       0x04u
#define RP_EFFECT       0x37u
#define RP_PANEL_COUNT  6u
#define RP_FLASH_AFTER  8u
#define RP_HOLD_AFTER   0x27u
#define RP_FADE_WHITE   3u
#define RP_FADE_STEP    6u
#define RP_FADE_LAYERS  0x1Fu

void AaState_RecordPresent(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;
	AaObject *obj;
	unsigned item, hit;

	switch (g->state_b2) {
	case 0:
		AaAnim_Object(g, RP_OBJECT, 0);
		AaSound_Effect(RP_EFFECT);
		g->ui2_byte1 = RP_PANEL_COUNT;
		if ((obj = AaAnim_Find(g, TP_BANNER_A)) != 0)
			AaAnim_Remove(obj);
		if ((obj = AaAnim_Find(g, TP_BANNER_B)) != 0)
			AaAnim_Remove(obj);
		g->palfx_kind = 4;              /* sub_02016E5C(4, 1, 1, 3) */
		g->palfx_period = 1;
		g->palfx_level = 1;
		g->palfx_mode = 3;
		g->palfx_counter = 0;
		g->character->flags &= ~AA_OF_PAUSED;   /* sub_020229C4(0xFF) */
		d->flags &= ~AA_DF_TEXT_LAYER;
		g->script_on = 0;
		ctx->window_shown = 0;
		g->byte245 = 0;
		g->state_b2++;
		g->state_b3 = 0;
		return;
	case 1:
	case 2:
		if (g->byte245 < RP_FLASH_AFTER) {
			g->byte245++;
			return;
		}
		g->fade_kind = RP_FADE_WHITE;
		g->fade_period = 1;
		g->fade_step = RP_FADE_STEP;
		g->fade_counter = 0;
		g->fade_layers = RP_FADE_LAYERS;
		AaPort_Fade(RP_FADE_WHITE, RP_FADE_LAYERS);
		/* sub_02017AA8(3, 1, 6, 0x1F): the second screen's, not ported */
		g->byte245 = 0;
		g->state_b2++;
		g->state_b3 = 0;
		return;
	case 3:
		if (g->byte245 <= RP_HOLD_AFTER) {
			g->byte245++;
			return;
		}
		d->text_scroll_y = 0;
		d->flags |= AA_DF_TEXT_LAYER;
		g->script_on = 1;
		ctx->window_shown = 1;
		item = g->screen->profiles ? g->screen->profile[g->screen->selected]
		                           : g->screen->evidence[g->screen->selected];
		hit = TrialLookup(ctx, g, ctx->message, item);
		if (hit == 0) {
			unsigned statement = ctx->message;

			if (!(ctx->flags & AA_CF_BIT4)) {
				AaVm_GoTo(ctx, g, TP_WRONG_FIRST + (AaFrame_Random(g) & 3u));
				ctx->next_message = (uint16_t) statement;
			} else {
				AaVm_GoTo(ctx, g, statement + 1);
			}
			ctx->flags &= ~AA_CF_BIT4;
		} else {
			AaVm_GoTo(ctx, g, hit);
		}
		SetWord(g, g->return_state);
		return;
	default:
		return;
	}
}

