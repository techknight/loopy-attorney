// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The script interpreter: sub_020249E8's loop and the opcode handlers, in
// the order of the original's table at 0x020B3F98 (USA ROM). Each handler
// names the routine it was transcribed from. A handler reads its arguments
// from the tokens after the opcode and steps the script pointer itself, as
// the original's do; its return value is the original's: non-zero ends this
// frame's run.
//
// An opcode that is not ported yet traps (ctx->trap_op) and ends the run,
// so that nothing is ever skipped silently.

#include "aa_vm.h"
#include "aa_sound.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_text_gen.h"
#include "aa_picture_gen.h"
#include "aa_over_gen.h"
#include "aa_sprite_gen.h"

typedef int (*Handler)(AaCtx *ctx, AaGlobals *g, const AaPad *pad);

#define ARG(n) (ctx->pc[n])

// sub_0201A170.
void AaGlobals_FlagSet(AaGlobals *g, unsigned group, unsigned bit, int value)
{
	uint32_t *words = (group == 0) ? g->flags0 :
	                  (group == 1) ? &g->flags1 :
	                  (group == 2) ? g->flags2 : g->flags3;
	uint32_t mask = (uint32_t) 1 << (bit & 0x1F);

	if (value)
		words[bit >> 5] |= mask;
	else
		words[bit >> 5] &= ~mask;
}

// sub_0201A144.
int AaGlobals_Flag(const AaGlobals *g, unsigned group, unsigned bit)
{
	const uint32_t *words = (group == 0) ? g->flags0 :
	                        (group == 1) ? &g->flags1 :
	                        (group == 2) ? g->flags2 : g->flags3;

	return (words[bit >> 5] & ((uint32_t) 1 << (bit & 0x1F))) != 0;
}

// sub_02017E54: ask for a screen fade; sub_02017ADC (the frame's fade step)
// does the rest.
static void FadeStart(AaGlobals *g, unsigned kind, unsigned period, unsigned step,
                      unsigned layers)
{
	g->fade_layers = (uint16_t) layers;
	g->fade_kind = (uint16_t) kind;
	g->fade_period = (uint8_t) period;
	g->fade_step = (uint8_t) step;
	g->fade_counter = 0;
}

// **Fast-forwarding.** The DS lets B fast-forward a message only once it
// has been read (a second playthrough), and so does the game by default.
// The title's Settings ("Fast Forward Text", src/aa_settings.c) can let
// B take every message, read or not, or none, which the platform keeps
// in the save RAM (AaVm_SetFastForward). AA_SKIP_ALL=1 forces every
// message for the capture builds that hold B to get through a case: the
// route player's and LP_GAME_AUTO_SKIP's. The host keeps the DS's rule,
// so its tests and the walk goldens go on checking it.
#ifndef AA_SKIP_ALL
#if (defined(LP_GAME_ROUTE) && LP_GAME_ROUTE) || defined(LP_GAME_AUTO_SKIP)
#define AA_SKIP_ALL 1
#else
#define AA_SKIP_ALL 0
#endif
#endif

static uint8_t fast_forward = AA_SKIP_ALL ? AA_FF_ALL : AA_FF_READ;

void AaVm_SetFastForward(unsigned mode)
{
	fast_forward = (uint8_t) (AA_SKIP_ALL ? AA_FF_ALL : mode < AA_FF_MODES ? mode : AA_FF_READ);
}

unsigned AaVm_FastForward(void)
{
	return fast_forward;
}

void AaVm_FastForwardApply(AaCtx *ctx)
{
	if (fast_forward == AA_FF_ALL)
		ctx->flags |= AA_CF_SKIP_OK;
	else if (fast_forward == AA_FF_OFF)
		ctx->flags &= ~(AA_CF_SKIP_OK | AA_CF_SKIPPING);
}

// Whether B may fast-forward `message` (AA_CF_SKIP_OK), by the setting.
static int SkipOk(const AaGlobals *g, unsigned message)
{
	if (fast_forward == AA_FF_OFF)
		return 0;
	return fast_forward == AA_FF_ALL || AaGlobals_WasRead(g, message);
}

// The read-message bits. 0xFFFF is never marked or found (the original's
// literal at 0x020237C0); nor is a resident message (below 0x80).
#define READ_BITS (12u * 32u)
#define NO_MESSAGE 0xFFFFu

// sub_0202376C.
void AaGlobals_MarkRead(AaGlobals *g, unsigned message)
{
	unsigned bit = message - 0x80;

	if (message == NO_MESSAGE || message < 0x80 || bit >= READ_BITS)
		return;
	g->read_msgs[bit >> 5] |= (uint32_t) 1 << (bit & 0x1F);
}

// sub_02023720.
int AaGlobals_WasRead(const AaGlobals *g, unsigned message)
{
	unsigned bit = message - 0x80;

	if (message == NO_MESSAGE || message < 0x80 || bit >= READ_BITS)
		return 0;
	return (g->read_msgs[bit >> 5] & ((uint32_t) 1 << (bit & 0x1F))) != 0;
}

// (The section's table used to be read here, with Read32 and Word32. It
// is the host's now -- src/aa_script_data.h has those two, because both
// hosts need the same reading and it must be one reading. aa_vm.h's
// AaPort_Script* is what the VM asks through.)

// sub_02024D58: set a context up at the start of message ctx->message.
// Its display side: sub_020244D0 places the text's sprites at (margin,
// text_y), which is AaPort_TextPlace -- without it the text stayed where
// the part's card had put it, 72 rows above its box, once the game ran
// from the card into the scene (2026-09-24).
//
// **And every message frees the script's sprites** (0x02024F6C): for the
// main context (+0x2C clear) the set-up ends in sub_02024484, which puts
// the tile cursor (+0x68) back to 0x6900 and frees all eight records --
// id 0xFF, byte 1 and the flags 0, the first OAM word 0x200. Missing
// here, case 3's V stayed up from 0xEB, where it is put over the
// guidemap, through the examine and over Phoenix in 0xEE (the user,
// perf32); seen freed at 0xEC's start on the DS (BizHawk,
// notes\bizhawk\v_check.lua). The examine's own cursor (0x1F) survives
// a go-to only because the touch machine puts it up after one.
#define SCRIPT_SPRITE_VRAM 0x6900u
#define SCRIPT_SPRITE_GONE 0x0200u

static void MessageStart(AaCtx *ctx, AaGlobals *g)
{
	unsigned index;
	int current;

	AaPort_TextClear();                     // sub_0202424C
	// The touch screen's context (+0x2C) puts that screen's level at 0
	// (0x02024E1C). The port types that context's messages in its one
	// context with g[0x25] at 1 (src/aa_save.c, Say).
	if ((ctx->second_screen || g->second_ctx == 1) && g->display)
		g->display->brightness2 = 0;
	ctx->margin = 9;                        // the English values
	ctx->text_y = 0x86;
	AaPort_TextPlace((unsigned) ctx->margin, ctx->text_y);  // sub_020244D0
	ctx->token = 0;
	ctx->prev_token = 0;
	ctx->column = 0;
	ctx->pen_x = 0;
	ctx->line = 0;
	ctx->centre = 0;
	ctx->blip_hold = 2;                     // English
	ctx->voice = 0;
	ctx->next_message = (uint16_t) (ctx->message + 1);
	ctx->word58 = 0;
	ctx->byte5a = 0;
	ctx->speaker = 0;
	ctx->flags = 0;
	ctx->colour = 0;
	ctx->speed = 3;
	ctx->speed_saved = 3;
	ctx->wait = 0;
	ctx->dirty_lines = 0;
	// Which of the two sections, and the entry in its table. The bytes
	// come from the host, because the cartridge cannot hold a whole
	// section and the harness can (aa_vm.h, AaPort_Script*).
	current = ctx->message >= 0x80;
	index = current ? ctx->message - 0x80u : ctx->message;
	ctx->pc = ctx->msg = (const uint16_t *) (const void *)
	        AaPort_ScriptBody(current, AaPort_ScriptWord(current, index));
	ctx->message_count = (uint16_t) AaPort_ScriptCount(current);
	if (!ctx->second_screen && g->scene) {          /* sub_02024484 */
		unsigned i;

		ctx->vram = SCRIPT_SPRITE_VRAM;
		for (i = 0; i < AA_SCRIPT_SPRITES; ++i) {
			AaSprite *sp = &g->scene->sprite[i];

			sp->id = AA_SPRITE_FREE;
			sp->byte1 = 0;
			sp->flags = 0;
			sp->attr0 = SCRIPT_SPRITE_GONE;
		}
	}
}

// sub_02024FA4, reached through sub_020250B4.
void AaVm_GoTo(AaCtx *ctx, AaGlobals *g, unsigned message)
{
	unsigned bank = ctx->message_bank;

	ctx->message_bank = g->bank_flag ? 0x100 : 0;
	if (!(ctx->flags & AA_CF_NO_MARK))
		AaGlobals_MarkRead(g, ctx->message + bank);
	else
		ctx->flags &= ~AA_CF_NO_MARK;
	ctx->message = (uint16_t) message;
	MessageStart(ctx, g);
	ctx->pc += 1;                           // over the message's first token
	if (SkipOk(g, ctx->message + ctx->message_bank))
		ctx->flags |= AA_CF_SKIP_OK;
	else
		ctx->flags &= ~AA_CF_SKIP_OK;
	AaFx_GoTo(ctx, g);
}

// The far jump shared by 35, 36 and 78: through entry `label` of the current
// section's table, which holds message << 16 | byte offset.
static void FarJump(AaCtx *ctx, AaGlobals *g, unsigned label)
{
	uint32_t w;

	if (!(ctx->flags & AA_CF_NO_MARK))
		AaGlobals_MarkRead(g, ctx->message);
	else
		ctx->flags &= ~AA_CF_NO_MARK;
	w = AaPort_ScriptWord(1, label);
	ctx->message = (uint16_t) ((w >> 16) + 0x80);
	ctx->msg = (const uint16_t *) (const void *)
	        AaPort_ScriptBody(1, AaPort_ScriptWord(1, w >> 16));
	ctx->pc = (const uint16_t *) (const void *) ((const uint8_t *) ctx->msg + (w & 0xFFFEu));
	if (SkipOk(g, ctx->message))
		ctx->flags |= AA_CF_SKIP_OK;
	else
		ctx->flags &= ~AA_CF_SKIP_OK;
}

// sub_020249B0: called before every opcode.
static void PreOpcode(AaCtx *ctx)
{
	uint16_t op = ctx->token;

	if (ctx->last_op == op)
		return;
	if (op != 0x0C)
		ctx->flags &= ~AA_CF_GLYPH_SEEN;
	ctx->scratch_saved = ctx->scratch;
	ctx->scratch = 0;
	ctx->last_op = op;
}

// The per-run state function, table 0x020B3C1C indexed by +0x70. Entries
// 0-3 are sub_020679BC; entry 4 (sub_02068B7C) belongs to the fifth case.
static void StateFunction(AaCtx *ctx, AaGlobals *g)
{
	unsigned i;

	if (ctx->mode_index > 3) {
		ctx->trap_op = AA_TRAP_MODE;
		return;
	}
	if (ctx->mode == 0x62) {
		AaFx_Run(ctx, g);
		return;
	}
	if (ctx->mode != 0)
		return;
	for (i = 0; i < 8; ++i)                 // sub_02025360
		ctx->mode_words[i] = 0;
	ctx->mode = 0x63;
}

static int Unported(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->trap_op = (uint16_t) (ctx->token + 1);
	return 1;
}

// 00, 0x0202B3E0.
static int Op00(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->pc += 1;
	return 0;
}

// 01, 0x0202B3B4: new line.
static int Op01(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->column = 0;
	ctx->pen_x = 0;
	ctx->line++;
	ctx->pc += 1;
	return 0;
}

// sub_02023A08(ctx, 0), main context: the advance arrow. (The layer's scroll,
// which the original adds so that the arrow shakes with the text box, is the
// host's to add when it places the sprite.)
static void Arrow(const AaCtx *ctx, const AaGlobals *g)
{
	static const uint8_t bob[6] = { 0, 1, 2, 3, 2, 1 };    // the words at 0x020B3C30

	AaPort_Arrow(0xF3u + bob[(g->frames / 3) % 6], ctx->text_y + 0x24u);
}

// 02, 07, 0A and 2D, 0x0202B068: wait for the player.
static int Op02(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	struct AaTouch *touch = g->touch;

	if (AaTouch_Busy(touch))
		return 1;
	ctx->flags |= AA_CF_IN_WAIT;
	if (g->sub_state != 1 && (g->state == 5 || g->state == 6))
		return 1;
	if (g->second_ctx == 0 && g->state == 7 && touch->depth != 0 &&
	    touch->state[touch->depth - 1] != 0x10)
		return 1;
	if ((ctx->scratch & 0xFF) == 0) {       // the first frame
		if (!ctx->second_screen)
			AaAnim_Set(g->character, g->anim_idle, 0);
		ctx->scratch++;
		return 1;
	}
	if ((ctx->scratch & 0xF0) == 0x80) {
		ctx->scratch &= 0xFF7F;
		return 1;
	}
	ctx->scratch++;
	ctx->flags &= ~AA_CF_SKIPPING;
	if ((ctx->flags & AA_CF_SKIP_OK) && (pad->held & AA_KEY_B))
		ctx->flags |= AA_CF_SKIPPING;
	if ((ctx->flags & AA_CF_SKIPPING) && (ctx->scratch & 0xFF) < 8)
		return 1;
	if (ctx->flags & AA_CF_SKIPPING)
		touch->skipped = 1;
	ctx->scratch--;
	if (!((g->state > 2 && g->state < 7) || g->second_ctx == 1 ||
	      (ctx->flags & AA_CF_ADVANCE)))
		return 1;
	// Not in game state 7 either: state_07 hides the arrow first thing
	// every frame (sub_02023990 at 0x02031ABC), after the script put it.
	if (g->state != 9 && g->state != 7 && ctx->token != 0x07)
		Arrow(ctx, g);
	if (!((pad->pressed & AA_KEY_A) || (ctx->flags & AA_CF_SKIPPING) ||
	      (ctx->flags & AA_CF_ADVANCE_2) || (ctx->flags & AA_CF_ADVANCE) ||
	      ctx->token == 0x07))
		return 1;
	ctx->flags &= ~(AA_CF_SKIPPING | AA_CF_ADVANCE_2 | AA_CF_ADVANCE | AA_CF_IN_WAIT |
	                AA_CF_HALTED);
	AaSound_Effect(0x2F);
	if (ctx->token == 0x0A) {
		AaVm_GoTo(ctx, g, ARG(1));
		return 1;
	}
	if (ctx->token == 0x02) {
		if (!ctx->second_screen)
			AaAnim_Set(g->character, g->anim_talk, 0);
	} else if (ctx->token == 0x07) {
		ctx->pc += 1;
		ctx->flags |= AA_CF_FIXED_SPEED;
		AaTouch_Request(touch, 7, g->lives);
		return 0;
	}
	ctx->scratch &= 0xFF00;
	ctx->column = 0;
	ctx->pen_x = 0;
	ctx->line = 0;
	AaPort_TextClear();
	ctx->pc += 1;
	return 1;
}

// 03, 0x0202B03C: text colour.
static int Op03(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->colour = (uint8_t) ARG(1);
	ctx->pc += 2;
	return 0;
}

// 05, music: sub_020254E4(fade frames = arg2, track = arg1).
static int Op05(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	AaSound_Music(g->sound, ARG(2), ARG(1));
	ctx->pc += 3;
	return 0;
}

// 06, 0x0202AF4C: play effect arg1 (arg2 bit 0 set) or stop it.
static int Op06(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	if (ARG(2) & 1)
		AaSound_Effect(ARG(1));
	else
		AaSound_EffectStop(ARG(1));
	ctx->pc += 3;
	return 0;
}

// 08 and 09, 0x0202ADD4 and 0x0202AC84: a choice of two or three. The
// handler moves the cursor and confirms; the touch screen's choice state
// takes the outcome (AaVm_ChoiceResolve).
static int Choice(AaCtx *ctx, AaGlobals *g, const AaPad *pad, unsigned options)
{
	struct AaTouch *touch = g->touch;

	if (AaTouch_Busy(touch))
		return 1;
	if (ctx->flags & AA_CF_CHOSEN) {
		if (ctx->chosen_wait == 0) {
			ctx->flags &= ~AA_CF_CHOSEN;
			ctx->pc += 1 + options;
		} else {
			ctx->chosen_wait--;
		}
		return 1;
	}
	if (ctx->choice_hold != 0) {
		ctx->choice_hold--;
		return 1;
	}
	if (!((g->state > 2 && g->state < 7) ||
	      (touch->depth != 0 && touch->state[touch->depth - 1] == 0x10)))
		return 1;
	if (pad->pressed & AA_KEY_UP) {
		AaSound_Effect(0x2A);
		ctx->selection--;
		if (ctx->selection > options - 1)
			ctx->selection = (uint8_t) (options - 1);
	} else if (pad->pressed & AA_KEY_DOWN) {
		AaSound_Effect(0x2A);
		ctx->selection++;
		if (ctx->selection > options - 1)
			ctx->selection = 0;
	} else if (pad->pressed & AA_KEY_A) {
		AaSound_Effect(0x2B);
		AaTouch_Request(touch, 8, g->lives);
		return 0;                       // run again at once: now the machine is busy
	}
	return 1;
}

static int Op08(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	return Choice(ctx, g, pad, 2);
}

static int Op09(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	return Choice(ctx, g, pad, 3);
}

// 0B, 0x0202AC48: text speed.
static int Op0B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->speed = (uint8_t) ARG(1);
	if (ctx->speed == 0xFF)
		ctx->speed = 3;
	ctx->pc += 2;
	return 0;
}

// 0C, 0x0202ABB4: delay. The counter is the low byte of the scratch word.
static int Op0C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	if ((ctx->scratch & 0xFF) == 0)
		ctx->scratch = (uint16_t) (ctx->scratch | (ARG(1) & 0xFF));
	else
		ctx->scratch = (uint16_t) (ctx->scratch - 1);
	if ((ctx->flags & AA_CF_SKIP_OK) && (ctx->flags & AA_CF_SKIPPING) &&
	    (ctx->flags & AA_CF_GLYPH_SEEN) && ARG(2) > 0x80)
		ctx->scratch &= 0xFF00;
	if ((ctx->scratch & 0xFF) == 0) {
		ctx->pc += 2;
		ctx->last_op = 0;
		return 0;
	}
	return 1;
}

// 0D, 0x0202AB94: go to the next message.
static int Op0D(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	AaVm_GoTo(ctx, g, ctx->next_message);
	return 0;
}

// 0E, 0x0202AADC: the speaker. arg1: speaker << 8 | (non-zero: tag on the
// right). The blip voice follows the speaker.
static int Op0E(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);

	(void) pad;
	ctx->speaker = (uint8_t) ((a >> 8) & 0x7F);
	if (ctx->window_shown == 1) {
		AaPort_NameTag(ctx->speaker, (a & 0xFF) != 0);
		g->tag_side = (uint8_t) (a & 0xFF);     // sub_0201ABB0 keeps its arguments
	}
	ctx->voice = (ctx->speaker < AA_TEXT_VOICES) ? aa_text_voice[ctx->speaker] : 0;
	if (ctx->voice == 2)
		ctx->blip_hold = 0;
	if ((a & 0xFF) != 0)
		ctx->speaker |= 0x80;
	ctx->pc += 2;
	return 0;
}

// 0F, 0x0202AA98.
static int Op0F(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->word58 = ARG(1);
	ctx->byte5a = (uint8_t) ARG(2);
	ctx->pc += 3;
	return 0;
}

// 10, 0x0202AA50: set or clear a flag.
static int Op10(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);

	(void) pad;
	ctx->pc += 2;
	AaGlobals_FlagSet(g, (a & 0x7F00u) >> 8, a & 0xFFu, a >> 15);
	return 0;
}

// 12, 0x0202A978: screen fade or flash. (The second screen's context calls
// sub_02017AA8 instead; the port has no second context.)
static int Op12(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);

	(void) pad;
	FadeStart(g, a >> 8, a & 0xFFu, ARG(2) & 0xFFu, ARG(3));
	ctx->pc += 4;
	return 0;
}

// 13, 0x0202A8D8: show court-record item arg1's icon in a window that grows
// from the left, or from the right when arg1's high byte is not 0. The script
// waits 16 frames (the counter's high nibble), while run state 3 keeps it from
// running at all until the window's machine has started the growth.
static int Op13(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	if ((ctx->scratch & 0xFF) == 0) {
		ctx->run_state = 3;
		ctx->icon_direct = 0;
		ctx->icon_item = (uint8_t) ARG(1);
		ctx->icon_style = (uint8_t) (ARG(1) >> 8);
		AaSound_Effect(0x33);
	}
	if (ctx->scratch & 0xF0) {
		ctx->pc += 2;
		return 0;
	}
	ctx->scratch++;
	return 1;
}

// 14, 0x0202A888: put that window away, the same 16 frames.
static int Op14(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	if ((ctx->scratch & 0xFF) == 0) {
		ctx->run_state = 1;
		AaSound_Effect(0x33);
	}
	if (ctx->scratch & 0xF0) {
		ctx->pc += 1;
		return 0;
	}
	ctx->scratch++;
	return 1;
}

// 15, 45 and 79, 0x0202A7F4: halt. Something else moves the script on.
static int Op15(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ctx->token == 0x79)
		return 1;
	if (!(ctx->scratch & 2))
		ctx->scratch++;
	if (!(ctx->flags & AA_CF_HALTED)) {
		if (ctx->token == 0x15 && !ctx->second_screen)
			AaAnim_Set(g->character, g->anim_idle, 0);
		ctx->flags &= ~AA_CF_SKIPPING;
		ctx->flags |= AA_CF_HALTED;
	}
	return 1;
}

// The hand-over 17 and 19 make when the item is to be shown: game state 8
// (the pop-up), remembering the state word to come back to.
static void PopUp(AaGlobals *g, unsigned item)
{
	g->popup_step = 0;
	g->popup_item = (uint8_t) item;
	g->return_state = (uint32_t) g->state | (uint32_t) g->sub_state << 8 |
	                  (uint32_t) g->state_b2 << 16 | (uint32_t) g->state_b3 << 24;
	g->state = 8;
	g->sub_state = 0;
	g->state_b2 = 0;
	g->state_b3 = 0;
}

// 16, 0x0202A774: the section is over. The script is switched off, the window
// hidden, game state 3 sub-state 2 (the section's ending) takes over, and the
// section number goes up -- 0x1C to 0x1F, not 0x1D.
static int Op16(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	ctx->pc += 1;
	g->script_on = 0;
	ctx->window_shown = 0;
	if (g->touch->byteea4 == 1)
		g->touch->byteea4 = 0;
	g->ui_bytea = 0;
	g->ui_byteb = 0;
	g->state = 3;
	g->sub_state = 2;
	g->state_b2 = 0;
	g->state_b3 = 0;
	g->section = (g->section == 0x1C) ? 0x1F : (uint8_t) (g->section + 1);
	return 0;
}

// 17, 0x0202A694: add an item to the court record, unless it is there or the
// list is full. Ends the frame's run either way.
static int Op17(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaRecord *r = g->record;
	uint16_t a = ARG(1);
	unsigned item = a & AA_ITEM_NUMBER;
	int profiles = (a & AA_ITEM_PROFILE) != 0;
	int slot;

	(void) pad;
	if (AaRecord_Find(r, profiles, item) < 0 && (slot = AaRecord_FreeSlot(r, profiles)) >= 0) {
		if (profiles) {
			r->profile[slot] = (uint8_t) item;
			r->profile_count++;
		} else {
			r->evidence[slot] = (uint8_t) item;
			r->evidence_count++;
		}
		if (a & AA_ITEM_SHOW)
			PopUp(g, (uint8_t) item);
	}
	ctx->pc += 2;
	return 1;
}

// 18, 0x0202A5F0: remove an item; bit 14 plays effect 0x0F whether or not
// it was there.
static int Op18(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaRecord *r = g->record;
	uint16_t a = ARG(1);
	int profiles = (a & AA_ITEM_PROFILE) != 0;
	int at = AaRecord_Find(r, profiles, a & AA_ITEM_NUMBER);

	(void) pad;
	if (at >= 0) {
		(profiles ? r->profile : r->evidence)[at] = AA_RECORD_EMPTY;
		AaRecord_Compact(r);
	}
	if (a & AA_ITEM_SHOW)
		AaSound_Effect(0x0F);
	ctx->pc += 2;
	return 0;
}

// 19, 0x0202A530: replace item arg1 by item arg2 in its slot, if it is there.
static int Op19(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaRecord *r = g->record;
	uint16_t a = ARG(1);
	int profiles = (a & AA_ITEM_PROFILE) != 0;
	int at = AaRecord_Find(r, profiles, a & AA_ITEM_NUMBER);

	(void) pad;
	if (at >= 0) {
		uint8_t item = (uint8_t) (ARG(2) & AA_ITEM_NUMBER);

		(profiles ? r->profile : r->evidence)[at] = item;
		if (ARG(2) & AA_ITEM_SHOW)
			PopUp(g, item);
	}
	ctx->pc += 3;
	return 0;
}

// 1A, 0x0202A47C: slide the character on or off. It yields a frame first,
// then fills the slide's block: arg1 and bit 0 of arg2 pick one of six ways,
// arg3 and arg4 are the character and animation to drop in mid-slide, and
// arg2's bit 0 also says which end the counter starts from.
static int Op1A(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaSlide *slide = g->slide;

	(void) pad;
	if ((ctx->scratch & 0xFF) == 0) {
		ctx->scratch |= 1;
		return 1;
	}
	slide->kind = (uint8_t) ((ARG(1) << 1) | (ARG(2) & 1));
	slide->character = ARG(3);
	slide->slot = ARG(4);
	AaPort_SlideGraphics();                 // sub_02017F44
	slide->running = ARG(2);
	slide->counter = (int16_t) ((ARG(2) & 1) ? 0x1E : 0);
	slide->limit = 0x1F;
	g->scene->scrolling = 0;
	ctx->pc += 5;
	ctx->scratch &= 0xFF00;
	return 0;
}

// 1B, 0x0202A438: ask for background picture arg1. Ends the frame's run.
static int Op1B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaScene *scene = g->scene;

	(void) pad;
	scene->picture_before = scene->picture;
	AaScene_SetPicture(scene, ARG(1));
	scene->picture_changed = 1;
	ctx->pc += 2;
	return 1;
}

// 1C, 0x0202A148: the text window.
static int Op1C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaDisplay *d = g->display;
	uint16_t mode = ARG(1);

	(void) pad;
	ctx->pc += 1;
	switch (mode) {
	case 0:                                 // show it at once
		ctx->window_shown = 1;
		AaPort_NameTag(ctx->speaker, g->tag_side != 0);    // the byte as it is, bit 7 and all
		d->flags |= AA_DF_TEXT_LAYER;
		d->text_scroll_y = 0;
		AaPort_WindowShow();
		break;
	case 1:                                 // clear it, and call it hidden
		ctx->window_shown = 0;
		// fall through
	case 4:                                 // clear it
		AaPort_WindowClear();
		d->text_scroll_y = 0;
		break;
	case 2:                                 // slide in, the character leaving in game state 3
	case 3:                                 // put away, likewise
		if (g->state == 3) {
			AaAnim_Remove(g->character);
			g->character_shown = 0;
		}
		if (mode == 3)
			g->byte244 = 1;
		AaFrame_WindowStart(ctx, g, mode == 2 ? 3 : 4);
		if (mode == 3 && g->state == 4) {
			g->ui_bytee = 0;
			if (g->sub_state == 8) {
				g->ui_bytec = 4;
				g->ui_byted = 0xE0;
			}
		}
		break;
	case 8:
		AaFrame_WindowStart(ctx, g, 5);
		ctx->pc += 1;
		return 1;
	case 0x10:
		AaFrame_WindowStart(ctx, g, 6);
		ctx->pc += 1;
		return 1;
	default:
		break;
	}
	ctx->pc += 1;
	g->ui_byte6 = 0;
	return 0;
}

// 1D, 0x0202A08C: the background's scroll speed. arg1's high byte is the
// direction (0 left, 1 right, 2 up, 3 down), its low byte the speed, a
// signed byte. Whether the picture is a wide one comes from its record's
// flags (sub_0201C82C).
static int Op1D(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaScene *scene = g->scene;
	int8_t speed = (int8_t) ARG(1);
	uint32_t flags = scene->picture < AA_PICTURES ? aa_picture_flags[scene->picture] : 0;

	(void) pad;
	scene->scrolling = (flags & 0xF) != 0;
	switch (ARG(1) >> 8) {
	case 0: scene->scroll_dx = (int8_t) -speed; break;
	case 1: scene->scroll_dx = speed; break;
	case 2: scene->scroll_dy = (int8_t) -speed; break;
	case 3: scene->scroll_dy = speed; break;
	default: break;
	}
	ctx->pc += 2;
	return 0;
}

// 1E, 0x02029FD8: the character. args: the character word (0 removes it),
// the talking slot, the idle slot. It appears talking.
static int Op1E(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t who = ARG(1);

	(void) pad;
	g->anim_talk = ARG(2);
	g->anim_idle = ARG(3);
	ctx->pc += 4;
	if (who == 0) {
		AaAnim_Remove(g->character);
		g->character_shown = 0;
	} else {
		AaAnim_Character(g->character, g, who, g->anim_talk);
		g->character_shown = 1;
	}
	return 0;
}

// 1F, 0x02029F24: put the screen back to bare text. The layer the gavel uses
// goes off and the one below it on, that layer's map is cleared, a shake is
// ended, and the background stops scrolling.
static int Op1F(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaDisplay *d = g->display;

	(void) pad;
	ctx->pc += 1;
	d->flags &= ~AA_DF_LAYER_2;
	d->flags |= AA_DF_LAYER_1;
	AaPort_Layer2Clear();
	AaFrame_ShakeStop(g);                   // sub_020193A8
	g->scene->scroll_dx = 0;
	g->scene->flags15 &= (uint8_t) ~6u;
	d->layer1_y = 8;
	d->layer1_x = 8;
	d->layer2_y = 0;
	d->layer2_x = 8;
	return 0;
}

// 24, 0x02029DC4: over to game state 2, and out of the script.
static int Op24(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	ctx->pc += 1;
	g->script_on = 0;
	ctx->window_shown = 0;
	g->state = 2;
	g->sub_state = 0;
	g->state_b2 = 0;
	g->state_b3 = 0;
	return 1;
}

// 20, 0x02029EF8: name the message opcode 0D will go to, and nothing else.
static int Op20(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->next_message = ARG(1);
	ctx->pc += 2;
	return 0;
}

// 21, 0x02029E9C: over to the court record (game state 7), keeping the state
// to come back to.
static int Op21(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	ctx->pc += 1;
	AaSound_Effect(0x31);
	ctx->flags |= AA_CF_BIT4;
	g->flags1 |= AA_GF1_BITS89;
	g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
	                              g->state_b2 << 16 | g->state_b3 << 24);
	g->state = 7;
	g->sub_state = 0;
	g->state_b2 = 0;
	g->state_b3 = 1;
	return 0;
}

// 28, 0x02029BF8: arg1 zero steps the game state's sub-state on; anything
// else hands over to game state 5, keeping the state to come back to.
static int Op28(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(1) == 0) {
		g->sub_state++;
	} else {
		g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
		                              g->state_b2 << 16 | g->state_b3 << 24);
		g->state = 5;
		g->sub_state = 0;
		g->state_b2 = 0;
		g->state_b3 = 0;
	}
	ctx->pc += 2;
	return 0;
}

// 29, 0x02029AAC: hand the screen over, by arg1. Cases 1-4 use 0, 1 and 2.
static int Op29(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaDisplay *d = g->display;
	unsigned slot;

	(void) pad;
	switch (ARG(1)) {
	case 0:                                 // back to the talk state
		g->state = 3;
		g->sub_state = 1;
		g->state_b2 = 0;
		g->state_b3 = 0;
		AaTouch_Request(g->touch, 0x0B, g->lives);
		break;
	case 2:                                 // the testimony's screen, text shown
	case 3:                                 // the same with the text layer off
		g->ui2_byte2 = 0xE0;
		g->ui2_word4 = 0x100;
		g->ui2_byte3 = g->ui2_byte2;
		g->ui2_byte0 = (ARG(1) == 2) ? 0 : 2;
		if (ARG(1) == 2)
			d->flags |= AA_DF_TEXT_LAYER;
		else
			d->flags &= ~AA_DF_TEXT_LAYER;
		AaTouch_Request(g->touch, 0x0A, g->lives);
		if (ARG(1) == 2)
			for (slot = 36; slot <= 40; ++slot)
				AaPort_HideSprite(slot);
		break;
	case 4:
		AaTouch_Request(g->touch, 0x0B, g->lives);
		break;
	default:                                // 1: the cross-examination
		g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
		                              g->state_b2 << 16 | g->state_b3 << 24);
		g->state = 6;
		g->sub_state = 0;
		g->state_b2 = 0;
		g->state_b3 = 0;
		AaTouch_Request(g->touch, 9, g->lives);
		break;
	}
	ctx->pc += 2;
	return 0;
}

// 22: stop the music (arg2 == 0) or fade it out over arg2 frames. arg1 is
// stepped over unread.
static int Op22(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(2) == 0)
		AaSound_MusicStop(g->sound);
	else
		AaSound_MusicFadeOut(g->sound, ARG(2));
	ctx->pc += 3;
	return 0;
}

// 23, 0x02029DF4: pause the music (arg2 == 0) or resume it. arg1 unread.
static int Op23(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(2) == 0)
		AaSound_MusicPause(g->sound);
	else
		AaSound_MusicResume(g->sound);
	ctx->pc += 3;
	return 0;
}

// 26, 0x02029D54.
static int Op26(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(1) == 0)
		g->flags1 &= ~AA_GF1_BIT4;
	else
		g->flags1 |= AA_GF1_BIT4;
	ctx->pc += 2;
	return 0;
}

// 27, 0x02029C50: shake the screen for arg1 frames at size arg2. The frame's
// update (sub_02019490) does the shaking.
static int Op27(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	AaFrame_ShakeBegin(g);          /* 0x02029C6C: the offsets kept */
	g->shake_frames = ARG(1);
	g->flags1 |= AA_GF1_SHAKING;
	g->shake_size = (uint8_t) ARG(2);
	ctx->pc += 3;
	return 0;
}

// 2A, 0x02029A28: the next message by a flag of group 0.
static int Op2A(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	ctx->next_message = AaGlobals_Flag(g, 0, ARG(1)) ? ARG(2) : ARG(3);
	ctx->pc += 4;
	return 0;
}

// 2B, 0x020299B4: a penalty. The last of them sends the next message to the
// section's game-over one.
static int Op2B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	ctx->pc += 1;
	g->penalty_from = (uint8_t) g->lives;
	g->lives--;
	g->penalty_frame = 1;                   // the first frame goes up at once
	g->penalty_tick = 3;
	AaSound_Effect(0x4C);
	if (g->lives < 1 && g->section < AA_GAME_OVER_MESSAGES)
		ctx->next_message = aa_game_over_message[g->section];
	return 0;
}

// 2C, 0x0202991C: name the next message and clear the text.
static int Op2C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	ctx->next_message = ARG(1);
	ctx->pc += 2;
	ctx->column = 0;
	ctx->pen_x = 0;
	ctx->line = 0;
	AaPort_TextClear();
	if (!ctx->second_screen)
		AaAnim_Set(g->character, g->anim_idle, 0);
	return 0;
}

// 2E, 0x02029894: clear the text and end the frame's run. (The glyph log's
// drawn bits and +0x62, +0x63 go too; like the message start, the port keeps
// neither.)
static int Op2E(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->flags &= ~(AA_CF_IN_WAIT | AA_CF_ADVANCE | AA_CF_SKIPPING | AA_CF_ADVANCE_2);
	ctx->pc += 1;
	ctx->column = 0;
	ctx->pen_x = 0;
	ctx->line = 0;
	AaPort_TextClear();
	return 1;
}

// 2F, 0x0202983C: make the object animation ID arg1 names, or with arg2 zero
// remove it.
static int Op2F(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(2) == 0)
		AaAnim_Remove(AaAnim_Find(g, ARG(1)));
	else
		AaAnim_Object(g, ARG(1), 0);
	ctx->pc += 3;
	return 0;
}

// 30, 0x02029800: blip voice.
static int Op30(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->voice = (uint8_t) ARG(1);
	if (ctx->voice == 2)
		ctx->blip_hold = 0;
	ctx->pc += 2;
	return 0;
}

// 31, 0x020297BC: blend the character, or an object, in or out.
static int Op31(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	AaAnim_Fade(g, ARG(1), ARG(2) & 0xFFu);
	ctx->pc += 3;
	return 0;
}

// 32, 0x02029784: the scene of room arg1 = arg2.
static int Op32(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(1) < AA_ROOM_RECORDS)           // the port's guard
		g->room[ARG(1)][0] = (uint8_t) ARG(2);
	ctx->pc += 3;
	return 0;
}

// 33, 0x020296DC: the four exits of room arg1 = arg2 to arg5. This is
// how the script opens a new place on the Move screen.
static int Op33(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned i;

	(void) pad;
	if (ARG(1) < AA_ROOM_RECORDS)
		for (i = 0; i < 4; ++i)
			g->room[ARG(1)][4 + i] = (uint8_t) ARG(2 + i);
	ctx->pc += 6;
	return 0;
}

// 37, 0x0202942C: byte 3 of Talk record arg1 = arg2 -- it writes
// *(u8 *) (0x020CE60B + arg1 * 0x14), which is byte 3 of the record at
// 0x020CE608 + arg1 * 0x14. The eight records the
// original resets at every message start are these same ones (text.md).
static int Op37(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (ARG(1) < AA_TALK_RECORDS)
		g->scene->talk[ARG(1)][3] = (uint8_t) ARG(2);
	ctx->pc += 3;
	return 0;
}

// 38, 0x020293D0: the character shown (arg1 non-zero) or hidden.
static int Op38(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	AaAnim_Show(g->character, ARG(1) != 0);
	ctx->pc += 2;
	return 0;
}

// sub_0201E164: sub_0201D3D4(main scene, word, 0), the picture's load.
// Every load but 0x4A and 0x4B (which leave at 0x0201D404) puts BG3's
// offsets, display +0x14 and +0x16, at 8 (0x0201D4A4); then the
// platform shows it.
void AaScene_PictureShow(AaGlobals *g, unsigned word)
{
	if (word != 0x4Au && word != 0x4Bu) {
		g->display->layer1_x = 8;
		g->display->layer1_y = 8;
	}
	AaPort_PictureShow(word);
}

void AaScene_Clear(AaScene *scene)
{
	unsigned i;

	for (i = 0; i < AA_SCRIPT_SPRITES; ++i)
		scene->sprite[i].id = AA_SPRITE_FREE;
}

// The 512-wide loader clears +0x16 and +0x1C..+0x1F, keeps the flags
// word of the scene table (aa_picture_flags) at +0x22 -- with its
// direction bit turned round when the ID's bit 15 says the picture is
// shown from its other end -- and, for a picture whose next pan goes
// left (0x10) or up (0x40), starts the view at the far rest: 0x100 for
// a 512-wide picture (pan_probe.lua read 256 at the office's entry),
// 0xC0 for a 256 x 384 one (the tall loader's `[0x1E] = 0xC0`). The
// 384-wide kind (bit 1) has no picture in cases 1-4 and is not here.
void AaScene_SetPicture(AaScene *scene, unsigned picture)
{
	unsigned id = picture & 0x7FFFu;
	uint32_t flags = id < AA_PICTURES ? aa_picture_flags[id] : 0;
	unsigned dir = (unsigned) (flags & 0xF0u);

	scene->picture = (uint16_t) id;         // +0x0C takes the ID bare
	scene->scrolling = 0;
	scene->scroll_x = 0;
	scene->scroll_y = 0;
	if (picture & 0x8000u) {
		if (dir & 0x40u)
			dir = 0x80u;
		else if (dir & 0x80u)
			dir = 0x40u;
		else if (dir & 0x10u)
			dir = 0x20u;
		else if (dir & 0x20u)
			dir = 0x10u;
	}
	scene->flags22 = (uint16_t) ((flags & 0xFF0Fu) | dir);
	if ((dir & 0x10u) && (flags & 1u))
		scene->scroll_x = AA_SCROLL_REST_X;
	if ((dir & 0x40u) && (flags & 4u))
		scene->scroll_y = AA_SCROLL_REST_Y;
	// The loader's own branch for an overlay kept up (+0x15 bit 2,
	// 0x0201D4E4) and a picture with table bit 24 -- 0x42 alone, the
	// speed lines: the picture repeated across a map twice its width,
	// and +0x16 set (0x0201D674), which AaFrame_Scroll steps.
	if ((scene->flags15 & 4u) && (flags & 0x01000000u))
		scene->scrolling = 1;
}

// sub_0202899C: the record of this ID, or 0 when there is none. (The original
// returns an index and its callers then write at index 0xFF, past the eight
// records; the port hands back nothing instead.)
static AaSprite *Sprite(AaGlobals *g, unsigned id)
{
	unsigned i;

	for (i = 0; i < AA_SCRIPT_SPRITES; ++i)
		if (g->scene->sprite[i].id == id)
			return &g->scene->sprite[i];
	return 0;
}

// 39, 0x020290FC: put the sprite of ID arg1 >> 8 on screen, or, with bit 0 of
// arg1 clear, take it off. A sprite that has been up before keeps its record
// and only needs its OAM words put back.
#define OP39_PALETTE_AT   0x01C043B4u   /* /data.bin */
#define OP39_PALETTE_DEST 0xC0u
#define OP39_PALETTE_LEN  0x20u
#define OP39_PALETTE_SLOT 0x0Eu

static int Op39(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned id = ARG(1) >> 8;
	AaSprite *sp = Sprite(g, id);
	unsigned mode = ARG(1) & 1;

	(void) pad;
	if (!mode) {
		if (sp)
			sp->flags |= AA_SPF_HIDDEN;
		ctx->pc += 2;
		return 0;
	}
	if (id >= AA_SPRITE_IDS) {
		ctx->trap_op = (uint16_t) (0x39 + 1);
		return 1;
	}
	ctx->pc += 2;
	AaVm_SpriteShow(ctx, g, id);
	return 0;
}

// sub_02028F38(id, 1, 0x800), which opcode 39 and the trial's evidence
// examine (sub_020290EC(0x1F, 1)) both reach: the sprite of this ID
// shown, its words back if it is up (0x0202905C), else made in the first
// free record. ID 0x1F is no different: the two tables read after the
// art are attr0 and attr1 by the ID (0x020AABA2/A4 at id * 16, here
// aa_sprite_art), not by the VRAM cursor, as this was misread -- it
// trapped, and the evidence examine's mark at the spot checked never
// came (the routine review, 2026-10-26).
AaSprite *AaVm_SpriteShow(AaCtx *ctx, AaGlobals *g, unsigned id)
{
	AaSprite *sp = Sprite(g, id);
	unsigned i, tiles;

	if (id >= AA_SPRITE_IDS)
		return 0;
	if (sp) {                               // already there: its words back
		AaPort_ScriptSprite(sp->oam, sp->attr0, sp->attr1, sp->attr2);
		sp->flags &= (uint8_t) ~AA_SPF_HIDDEN;
		return sp;
	}
	for (i = 0; i < AA_SCRIPT_SPRITES; ++i)
		if (g->scene->sprite[i].id == AA_SPRITE_FREE)
			break;
	if (i == AA_SCRIPT_SPRITES)             // the original would write past them
		return 0;
	sp = &g->scene->sprite[i];
	sp->id = (uint8_t) id;
	sp->tiles = ctx->vram;
	AaPort_SpriteArt(aa_sprite_art[id].offset, aa_sprite_art[id].size, ctx->vram);
	// sub_02019878(DAT_020293AC = 0x01C043B4, 0xC0, 0x20, 0x0E): OBJ
	// palette 6, the one attr2's 0x6800 names below.
	AaPort_Transfer(OP39_PALETTE_AT, OP39_PALETTE_DEST, OP39_PALETTE_LEN,
	                OP39_PALETTE_SLOT);
	sp->oam = (uint16_t) (i + 0x29);
	sp->attr0 = aa_sprite_art[id].attr0;
	sp->attr1 = aa_sprite_art[id].attr1;
	sp->attr2 = (uint16_t) ((ctx->vram >> 7) + 0x6800);
	AaPort_ScriptSprite(sp->oam, sp->attr0, sp->attr1, sp->attr2);
	tiles = aa_sprite_art[id].size >> 7;
	if (aa_sprite_art[id].size & 0x7F)
		tiles++;
	ctx->vram += tiles * 0x80;
	return sp;
}

// 3A, 0x02028E30: where the sprite sits -- nine bits of x in its second OAM
// word, a byte of y in its first.
static int Op3A(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaSprite *sp = Sprite(g, ARG(1));

	(void) pad;
	if (sp) {
		sp->attr1 = (uint16_t) ((sp->attr1 & 0xFE00u) | (ARG(2) & 0x1FFu));
		sp->attr0 = (uint16_t) ((sp->attr0 & 0xFF00u) | (ARG(3) & 0xFFu));
	}
	ctx->pc += 4;
	return 0;
}

// 3B, 0x02028D60: four bytes of the record, and the flag 3D waits on.
static int Op3B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaSprite *sp = Sprite(g, ARG(1) >> 8);

	(void) pad;
	if (sp) {
		sp->byte4 = (uint8_t) ARG(1);
		sp->byte3 = (uint8_t) (ARG(2) >> 8);
		sp->byte6 = (uint8_t) ARG(2);
		sp->flags |= AA_SPF_BUSY;
		sp->byte7 = 0;
	}
	ctx->pc += 3;
	return 0;
}

// 3C, 0x02028CC4: a byte of the record, and, with bit 0 of arg1 clear, the
// sprite's x put into the OAM entry it is using.
static int Op3C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaSprite *sp = Sprite(g, ARG(1) >> 8);

	(void) pad;
	if (sp) {
		sp->byte1 = (uint8_t) ARG(1);
		if (!(ARG(1) & 1))
			AaPort_ScriptSprite(sp->oam, sp->attr0, sp->attr1, sp->attr2);
		sp->byte2 = 0;
	}
	ctx->pc += 2;
	return 0;
}

// 3D, 0x02028C50: wait while the sprite of ID arg1 >> 8 is busy.
static int Op3D(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaSprite *sp = Sprite(g, ARG(1) >> 8);

	(void) pad;
	if (sp && (sp->flags & AA_SPF_BUSY))
		return 1;
	ctx->pc += 2;
	return 0;
}

// 3F, 0x02028A70: the other half of 3E. Armed, it asks the touch screen for
// one of two things by the part and the byte 3E left, and plays its effect
// once; after that it waits for X. Like 34 it never steps the pointer (the
// listing writes only the flags word and the touch byte), so the screen is
// what moves the script on; where the original would return "go on" and then
// spin on this token, the port says so.
static int Op3F(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	struct AaTouch *touch = g->touch;

	if (ctx->flags & AA_CF_ARMED) {
		if (g->ui_byte8 == 0) {
			ctx->flags &= ~AA_CF_ARMED;
			ctx->flags |= AA_CF_WAIT_KEY | AA_CF_HALTED;
			if (g->section == 0x14 && (g->ui_byte9 == 8 || g->ui_byte9 == 9)) {
				AaTouch_Request(touch, 0x30, g->lives);
				touch->byteea0 = 1;
			} else {
				AaTouch_Request(touch, 0x1D, g->lives);
			}
		}
		if (ctx->flags & AA_CF_EFFECT_DUE) {
			AaSound_Effect(0x31);
			ctx->flags &= ~AA_CF_EFFECT_DUE;
		}
		return 1;
	}
	if (!(ctx->flags & AA_CF_WAIT_KEY))
		return 1;
	if (AaTouch_Busy(touch))
		return 1;
	if (pad->pressed & AA_KEY_X) {
		ctx->flags &= ~AA_CF_WAIT_KEY;
		AaTouch_Request(touch, 0x1E, g->lives);
		if (touch->byteea0 == 1) {
			ctx->trap_op = (uint16_t) (0x3F + 1);
			return 1;
		}
	} else if (!(ctx->flags & AA_CF_HALTED)) {
		ctx->trap_op = (uint16_t) (0x3F + 1);
	}
	return 1;
}

// 40, 0x0202BF38: the sprite of ID 0x1F hidden -- in its record, as the
// DS does (0x0202BF64: 0x200 into the record's +0x8, its first OAM word),
// so the sprites' pass (AaSprite_Pass) hides its entry from then on. The
// evidence examine's mark is that sprite: hiding the entry alone, the
// pass put it back the next frame, and the mark stayed on screen past
// the cut away from the photo (case 3's gate, the user, perf52).
static int Op40(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaSprite *sp = Sprite(g, 0x1F);

	(void) pad;
	ctx->flags &= ~AA_CF_BIT10;
	if (sp)
		sp->attr0 = 0x200u;
	ctx->pc += 1;
	return 0;
}

// 4B, 0x0202B810: the sprite's flip bits, bits 12 and 13 of its second OAM
// word.
static int Op4B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaSprite *sp = Sprite(g, ARG(1));

	(void) pad;
	if (sp) {
		sp->attr1 = (uint16_t) ((sp->attr1 & 0xCFFFu) + ((ARG(2) & 3u) << 12));
		sp->byte2 = 0;
	}
	ctx->pc += 3;
	return 0;
}

// 3E, 0x02028C08: two bytes of the interface block, and two context flags.
static int Op3E(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	g->ui_byte8 = 0;
	g->ui_byte9 = (uint8_t) ARG(1);
	ctx->flags |= AA_CF_BITS79;
	ctx->pc += 2;
	return 0;
}

// 41, 0x0202BECC: over to the investigation (game state 4, sub-state 1).
static int Op41(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	struct AaTouch *touch = g->touch;

	(void) pad;
	AaTouch_Request(touch, 0x20, g->lives);
	if (touch->depth < AA_TOUCH_DEPTH && touch->state[touch->depth] == 10) {
		g->fade2_layers = 0x1F;         // sub_02017AA8(2, 1, 1, 0x1F)
		g->fade2_kind = 2;
		g->fade2_period = 1;
		g->fade2_step = 1;
		g->fade2_counter = 0;
	}
	ctx->pc += 1;
	g->state = 4;
	g->sub_state = 1;
	g->state_b2 = 0;
	g->state_b3 = 0;
	return 0;
}

// 43, 0x0202BDE4: a flag of the globals, and with it the five sprites the
// testimony's screen uses (the same ones opcode 29 hides).
static int Op43(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned slot;

	(void) pad;
	g->ui2_word4 = 0x100;
	if (ARG(1) == 0) {
		g->flags1 &= ~AA_GF1_BIT10;
		for (slot = 36; slot <= 40; ++slot)
			AaPort_HideSprite(slot);
	} else {
		g->flags1 |= AA_GF1_BIT10;
	}
	ctx->pc += 2;
	return 0;
}

// 44, 0x0202BC78: **the verdict**. The game state to come back to is
// kept and game state 9 takes over, its b3 the word: arg1 zero is "Not
// Guilty" (b3 1; the pair of blocks 0x01A97DD4 / 0x01A98DD4 and palette
// 0x01AB0FF4, loaded in every language), anything else "Guilty" (b3 0;
// 0x01A985D4 in Japanese, nothing in English). Entry 64 is set to
// (0x3EF, 0xC1EF, 0x507C), an affine sprite parked at y 0xEF, and 65
// hidden. Cases 1-4 run it 15 times: five "Not Guilty"s, ten game overs.
// (Until 2026-10-26 this called it the testimony banner.)
static int Op44(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	ctx->word39c = 0x280;
	g->return_state = (uint32_t) (g->state | g->sub_state << 8 |
	                              g->state_b2 << 16 | g->state_b3 << 24);
	if (ARG(1) == 0) {
		AaPort_BannerArt(0);
		g->state_b3 = 1;
	} else {
		AaPort_BannerArt(1);            // English: nothing to load
		g->state_b3 = 0;
	}
	g->state = 9;
	g->sub_state = 0;
	g->state_b2 = 0;
	AaPort_SpriteOam(64, 0x03EF, 0xC1EF, 0x507C);
	AaPort_HideSprite(65);
	AaPort_BannerReady(g->state_b3, g->touch->state[g->touch->depth < AA_TOUCH_DEPTH
	                                                ? g->touch->depth : 0]);
	ctx->pc += 2;
	return 0;
}

// 46, 0x0202BA70: one of two fixed overlays over the background. A shake is
// ended first, and the low nibble and bit 4 of arg1 leave two bytes of the
// scene behind them.
static int Op46(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaScene *scene = g->scene;
	AaDisplay *d = g->display;
	unsigned a = ARG(1);

	(void) pad;
	AaFrame_ShakeStop(g);
	scene->scroll_dx = (int8_t) (((a & 0xF) == 1) ? 0xF2 : 0x0E);
	if (a & 0x10) {
		scene->scroll_dx = 0;
		scene->flags15 &= (uint8_t) ~2u;
	} else {
		scene->flags15 |= 2;
	}
	// The layer it goes on, and the one under it: BG2 on at sixteen
	// colours with its scroll zeroed, and **bit 5 takes BG3 away** --
	// the only time the layer below an overlay is turned off.
	d->layer2_x = 0;
	d->layer2_y = 0;
	d->flags |= AA_DF_LAYER_2;
	if (a & 0x20)
		d->flags &= ~AA_DF_LAYER_1;
	AaPort_Overlay((a & 0xF) == 1 ? 1 : 0);
	// 0x0202BC30-0x0202BC38: +0x15 bit 2, which the picture loader reads
	// (0x0201D4E4): the overlay stays up through the picture the script
	// asks for next, and picture 0x42 -- the speed lines behind every
	// close-up of Phoenix and Edgeworth -- scrolls under it. Without
	// it the load took the overlay down, and a close-up showed the face
	// alone in the overlay's hole (the user, perf9).
	scene->flags15 |= 4;
	ctx->pc += 2;
	return 0;
}

// 47, 0x0202BA2C: the music's volume to arg1 over arg2 frames.
static int Op47(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	// The >> 1 lives in AaSound_MusicRamp now, where sub_020253D4 has it.
	AaSound_MusicRamp(g->sound, ARG(1), ARG(2));
	ctx->pc += 3;
	return 0;
}

// 4D, 0x0202B774: ask for background arg1, as opcode 1B does, and set the
// scene's bit 0 when arg2 is zero. Ends the frame's run.
static int Op4D(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaScene *scene = g->scene;

	(void) pad;
	scene->picture_before = scene->picture;
	AaScene_SetPicture(scene, ARG(1));
	scene->picture_changed = 1;
	if (ARG(2) == 0)
		scene->flags15 |= 1;
	else
		scene->flags15 &= (uint8_t) ~1u;
	ctx->pc += 3;
	return 1;
}

// 6F, 0x0205AC18: a word of the globals, read by something not traced yet.
static int Op6F(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	g->word2e = ARG(1);
	ctx->pc += 2;
	return 0;
}

// 48, 0x0202B950: where the text is drawn. arg1 0xFFFF puts it back to the
// per-language default (English: 9, 0x86) and shows the text layer; any other
// pair is a place of its own, with the layer off.
static int Op48(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaDisplay *d = g->display;

	(void) pad;
	if (ARG(1) == 0xFFFF) {
		d->flags |= AA_DF_TEXT_LAYER;
		ctx->margin = 9;
		ctx->text_y = 0x86;
	} else {
		d->flags &= ~AA_DF_TEXT_LAYER;
		ctx->margin = (int16_t) ARG(1);
		ctx->text_y = ARG(2);
	}
	AaPort_TextPlace((unsigned) ctx->margin, ctx->text_y);
	ctx->pc += 3;
	return 0;
}

// 4A, 0x0202B8A4: wait until the game state's sub-state is 6 (arg1 zero) or 8.
static int Op4A(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (g->sub_state != (ARG(1) == 0 ? 6 : 8))
		return 1;
	ctx->pc += 2;
	return 0;
}

// 4E, 0x0202B6CC: wait arg1 frames, the character idle at both ends. The
// count lives in the high byte of the per-opcode counter.
static int Op4E(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if ((ctx->scratch & 0xFF) == 0) {
		AaAnim_Set(g->character, g->anim_idle, 0);
		ctx->scratch |= ARG(1);
	} else {
		ctx->scratch--;
	}
	if ((ctx->scratch & 0xFF) != 0)
		return 1;
	AaAnim_Set(g->character, g->anim_idle, 0);
	ctx->pc += 2;
	return 0;
}

// 4C, 0x0202B7E8: wait while the background is scrolling (opcode 1D).
static int Op4C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (g->scene->scrolling)
		return 1;
	ctx->pc += 1;
	return 0;
}

// 34, 0x0202969C: ask the touch screen to take the court record away, and
// wait for it. Like a halt this never steps the pointer -- the listing
// (0x0202969C-0x020296D8) writes nothing to +0xC -- and the tokens after it
// are reached by no jump: the record's screen moves the script on with a
// go-to once it has gone (state 07, sub-state 2, which is what consumes
// request 0x15; docs/input.md). Were the screen to stop being busy without
// doing that, the original would spin on this token inside one frame; the
// port says so instead, because that could only be its own screen's fault.
static int Op34(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if ((ctx->scratch & 0xFF) == 0) {
		AaTouch_Request(g->touch, 0x15, g->lives);
		ctx->scratch++;
	}
	if (!AaTouch_Busy(g->touch))
		ctx->trap_op = (uint16_t) (0x34 + 1);
	return 1;
}

// 35, 0x02029544: branch on a flag of group 0. arg1: flag << 8, bit 0 the
// sense wanted, bit 7 far.
static int Op35(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);
	int set = AaGlobals_Flag(g, 0, a >> 8);

	(void) pad;
	if ((a & 1) ? !set : set) {
		ctx->pc += 3;
		return 0;
	}
	if (a & 0x80)
		FarJump(ctx, g, ARG(2));
	else
		ctx->pc = (const uint16_t *) (const void *)
		          ((const uint8_t *) ctx->msg + (ARG(2) & 0xFFFEu));
	return 0;
}

// 36 and 78, 0x02029474: far jump; 78 then keeps the message jumped to from
// being marked as read when it is left.
static int Op36(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	FarJump(ctx, g, ARG(1));
	if (ctx->token == 0x78)
		ctx->flags |= AA_CF_NO_MARK;
	return 0;
}

// 42, 0x0202BE88: blips off (argument 0) or on.
static int Op42(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	if (ARG(1) == 0)
		ctx->flags2 |= AA_CF2_NO_BLIPS;
	else
		ctx->flags2 &= ~AA_CF2_NO_BLIPS;
	ctx->pc += 2;
	return 0;
}

// 7A, 0x0205A774: the far jump 36 makes, but only once the penalties are
// spent; otherwise the label is stepped over.
static int Op7A(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) pad;
	if (g->lives >= 1) {
		ctx->pc += 2;
		return 0;
	}
	FarJump(ctx, g, ARG(1));
	return 0;
}

// 5D, 0x0202B468: centring mode. Any other argument leaves it alone.
static int Op5D(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1);

	(void) g;
	(void) pad;
	if (a <= 2)
		ctx->centre = (uint8_t) ((ctx->centre & 0xF0) | a);
	ctx->pc += 2;
	return 0;
}

// 69, 0x0205ACF0: hand a sub-command to the per-run state function. arg2's
// high byte says how: 1 wait here until it is done (it steps the pointer on
// itself), 2 run it once and go on, 0 only name it; 8 or more only sets the
// high nibble of +0x72 from its top four bits, shifted down one.
static int Op69(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	uint16_t a = ARG(1), b = ARG(2);

	(void) pad;
	if ((b >> 8) >> 3 != 0) {
		ctx->mode_hi = (uint8_t) ((ctx->mode_hi & 0x0F) | (((b >> 8) & 0xF0) >> 1));
		ctx->pc += 3;
		return 0;
	}
	ctx->mode_index = (uint8_t) (a >> 8);
	ctx->mode = (uint8_t) a;
	ctx->mode_hi = (uint8_t) ((ctx->mode_hi & 0xF0) | (b >> 8));
	ctx->mode_arg = (uint8_t) b;
	switch (ctx->mode_hi & 0x0F) {
	case 1:
		StateFunction(ctx, g);
		return 1;
	case 2:
		StateFunction(ctx, g);
		break;
	default:
		break;
	}
	ctx->pc += 3;
	return 0;
}

// 65, 0x0205AE30: show or hide one of the touch screen's three controls.
// arg1 picks it, arg2 says whether it is up, and both are kept, a nibble
// each, where the rest of the game can read them.
static int Op65(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned which = ARG(1), on = ARG(2);

	(void) pad;
	g->byte240 = (uint8_t) (((which & 0xF) << 4) | (on & 0xF));
	if (which == 0) {
		if (on == 1) {
			AaPort_ControlArt(0);
			AaPort_Control(0, 0x20, 0x90, 1);
		} else {
			AaPort_Control(0, 0x20, 0x90, 0);
		}
	} else if (which == 1 || which == 2) {
		if (on == 1) {
			AaPort_ControlArt(1);
			if (which == 1)
				AaPort_Control(1, 0, 0x90, 1);
			else
				AaPort_Control(2, 0x30, 0x90, 1);
		} else {
			AaPort_Control(1, 0, 0, 0);     // both do the same here
		}
	}
	ctx->pc += 3;
	return 0;
}

// 6B, 0x0205AC4C.
static int Op6B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	(void) g;
	(void) pad;
	ctx->word8a = ARG(1);
	ctx->word8c = ARG(2);
	ctx->word8e = ARG(3);
	ctx->pc += 4;
	return 0;
}

// 74, 0x0205AA38: ask the touch screen for something, by arg1 (a branch table
// of 14; cases 1-4 use these four). arg2 is read as a signed byte.
static int Op74(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	unsigned what = ARG(1) & 0xFFu;
	int arg = (int8_t) ARG(2);

	(void) pad;
	switch (what) {
	case 1:
		AaTouch_Request(g->touch, 0x0B, g->lives);
		break;
	case 2:
		if (g->state == 4)
			AaTouch_Request(g->touch, 0x0D, g->lives);
		else if (g->state == 3)
			AaTouch_Request(g->touch, 0x05, g->lives);
		break;
	case 3:
		AaTouch_Request(g->touch, 0x42, g->lives);
		break;
	case 8:
		AaTouch_Request(g->touch, (unsigned) arg, g->lives);
		break;
	default:
		ctx->trap_op = (uint16_t) (ctx->token + 1);
		return 1;
	}
	ctx->pc += 3;
	return 0;
}

// The table at 0x020B3F98; a slot left empty here is an opcode not ported yet.
static const Handler handlers[0x80] = {
	[0x00] = Op00, [0x01] = Op01, [0x02] = Op02, [0x03] = Op03, [0x07] = Op02,
	[0x05] = Op05, [0x06] = Op06, [0x22] = Op22, [0x23] = Op23,
	[0x17] = Op17, [0x18] = Op18, [0x19] = Op19,
	[0x0E] = Op0E, [0x1B] = Op1B, [0x1C] = Op1C, [0x1D] = Op1D, [0x1E] = Op1E, [0x27] = Op27,
	[0x08] = Op08, [0x09] = Op09, [0x15] = Op15, [0x45] = Op15, [0x79] = Op15,
	[0x0A] = Op02, [0x0B] = Op0B, [0x0C] = Op0C, [0x2D] = Op02,
	[0x0D] = Op0D, [0x0F] = Op0F, [0x13] = Op13, [0x14] = Op14,
	[0x1A] = Op1A, [0x16] = Op16, [0x1F] = Op1F, [0x21] = Op21, [0x24] = Op24,
	[0x28] = Op28, [0x29] = Op29, [0x2B] = Op2B, [0x3E] = Op3E,
	[0x20] = Op20, [0x34] = Op34, [0x38] = Op38, [0x39] = Op39,
	[0x3F] = Op3F, [0x43] = Op43, [0x44] = Op44, [0x46] = Op46, [0x3A] = Op3A, [0x3B] = Op3B,
	[0x3C] = Op3C, [0x3D] = Op3D, [0x40] = Op40, [0x4B] = Op4B,
	[0x4A] = Op4A, [0x4E] = Op4E, [0x7A] = Op7A,
	[0x41] = Op41, [0x47] = Op47, [0x48] = Op48, [0x4D] = Op4D, [0x6F] = Op6F, [0x10] = Op10, [0x12] = Op12, [0x26] = Op26,
	[0x2A] = Op2A, [0x2C] = Op2C, [0x2E] = Op2E, [0x2F] = Op2F, [0x30] = Op30, [0x31] = Op31, [0x32] = Op32,
	[0x33] = Op33, [0x37] = Op37, [0x4C] = Op4C, [0x35] = Op35, [0x36] = Op36,
	[0x42] = Op42, [0x5D] = Op5D, [0x65] = Op65, [0x69] = Op69, [0x6B] = Op6B, [0x74] = Op74,
	[0x78] = Op36,
};

// sub_0203A070, step 3, once the chosen button has slid away.
void AaVm_ChoiceResolve(AaCtx *ctx, AaGlobals *g)
{
	struct AaTouch *touch = g->touch;
	unsigned which = (ctx->selection == 0) ? 1 : (ctx->selection == 1) ? 2 : 3;

	ctx->chosen_wait = 10;
	ctx->flags |= AA_CF_CHOSEN;
	AaVm_GoTo(ctx, g, ctx->pc[which]);
	ctx->column = 0;
	ctx->pen_x = 0;
	ctx->line = 0;
	ctx->flags &= ~AA_CF_FIXED_SPEED;
	ctx->margin = 9;
	ctx->text_y = 0x86;
	ctx->speed = ctx->speed_saved;
	if (touch->depth != 0)
		touch->depth--;
}

// sub_020249E8.
void AaVm_Run(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	if (ctx->run_state != 0 && ctx->run_state != 4)
		return;
	StateFunction(ctx, g);
	if (ctx->trap_op)
		return;
	if (g->fade_kind != 0 && !(ctx->flags & AA_CF_RUN_IN_FADE))
		return;
	if ((ctx->mode_hi & 0x0F) == 1)
		return;
	for (;;) {
		if (g->fade_kind != 0 && !(ctx->flags & AA_CF_RUN_IN_FADE))
			return;
		if (ctx->halt == 3)
			return;
		ctx->prev_token = ctx->token;
		ctx->token = *ctx->pc;
		if (ctx->token < 0x80) {
			Handler h = handlers[ctx->token];

			PreOpcode(ctx);
			if ((h ? h : Unported)(ctx, g, pad) != 0)
				return;
		} else if (AaText_Glyph(ctx, g, pad)) {
			return;
		}
	}
}
