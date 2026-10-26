// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Game state 4, the investigation (aa_state.h). In a file of its own
// because aa_state.c had reached the size the commit guard refuses, and
// because it is one: the rooms, their trees (src/aa_section.c) and the
// pan are the investigation's and nobody else's.

#include <stdint.h>

#include "aa_state.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_sound.h"
#include "aa_section.h"
#include "aa_spot.h"
#include "aa_gen/aa_picture_gen.h"

// ===========================================================================
// Game state 4, the investigation: state_04 (0x020363BC), sixteen
// instructions --
//
//     if (globals[9] != 5) table_C[globals[0x69]](globals);   // 0x020B44D8
//     table_4[globals[9]](globals, 0x020CDF24);               // 0x020B4788
//
// -- so every frame runs the section's own routine (src/aa_section.c)
// and then the sub-state's, handed the 0x18-byte block at 0x020CDF24,
// whose bytes are AaGlobals' ui_byte fields. notes\docs\frame.md has all
// ten sub-states read out; the transcription below follows them line
// for line. **The original has no bound check on the sub-state** and
// jumps through whatever follows its table; the port traps.

#define INV_REQUEST_MENU    0x42u   /* [0]: sections 1, 5, 11 and 17 */
#define INV_REQUEST_OTHER   0x0Du   /* [0]: every other section */
#define INV_REQUEST_RECORD  0x17u   /* [9]'s way back from the record */
#define INV_MENU_WORD       0x0100000Au /* [2]: state 10, b3 = 1 */
#define INV_INTERLUDE_WORD  0x0000000Bu /* [2]: state 11, b3 in the top byte */
#define INV_RECORD_WORD     0x02000007u /* [9]: state 7, b3 = 2 */
#define INV_FADE_LAYERS     0x1Fu
#define INV_PAN_STEP        6       /* [1]: six pixels a frame */
#define INV_REST_HALF       0x80    /* a 384-wide room's far rest */
#define INV_REST_FULL       0x100   /* a 512-wide room's */
#define INV_PICTURE_BARRED  0x73    /* [1]: one room, one section, one flag */
#define INV_SECTION_BARRED  0x12
#define INV_FLAG_BARRED     0x45u
#define INV_EFFECT_KEY      0x31u
#define INV_EFFECT_PAN      0x2Bu
#define INV_OAM_HIDE_FIRST  38      /* [5]: 0x020D0184 is entry 38 of the shadow */
#define INV_OAM_HIDE_COUNT  8
#define INV_OAM_PLATE_FIRST 49      /* 0x020D01DC is entry 49 */
#define INV_OAM_PLATE_COUNT 4
#define INV_OAM_PLATE_ATTR0 0x40E0u /* 64 x 64, y 0xE0 */
#define INV_OAM_PLATE_ATTR1 0xC000u /* x = 0x3C apart */
#define INV_OAM_PLATE_PITCH 0x3C
#define INV_SECTION_NO_BG1_A 11     /* [0]: BG1 off for these two */
#define INV_SECTION_NO_BG1_B 17
#define INV_PASTE_WIDE      0x101u  /* sub_0205D77C: the mode its calls pass */
#define INV_PASTE_PLAIN     0x100u

// The game-state word at globals + 8, as the original reads and writes
// it whole.
static uint32_t StateWord(const AaGlobals *g)
{
	return (uint32_t) (g->state | g->sub_state << 8 | g->state_b2 << 16
	                   | g->state_b3 << 24);
}

static void SetStateWord(AaGlobals *g, uint32_t word)
{
	g->state = (uint8_t) word;
	g->sub_state = (uint8_t) (word >> 8);
	g->state_b2 = (uint8_t) (word >> 16);
	g->state_b3 = (uint8_t) (word >> 24);
}

// sub_02017E54(kind, period, step, layers), as State12 has it.
static void InvFade(AaGlobals *g)
{
	g->fade_kind = 1;
	g->fade_period = 1;
	g->fade_step = 1;
	g->fade_counter = 0;
	g->fade_layers = INV_FADE_LAYERS;
	AaPort_Fade(1, INV_FADE_LAYERS);
}

// The two keys, which [1], [6] and [8] share under three different
// gates: Start is sub_02025C24(0) and effect 0x31; R is effect 0x31 and
// the court record with the state word put by at globals + 0x0C.
static void InvMenu(AaCtx *ctx, AaGlobals *g)
{
	AaState_Suspend(ctx, g);
	AaSound_Effect(INV_EFFECT_KEY);
}

static void InvRecord(AaGlobals *g)
{
	AaSound_Effect(INV_EFFECT_KEY);
	g->return_state = StateWord(g);
	SetStateWord(g, 7);
}

// sub_02035138: a scene folded to its **place**, the index of the
// "seen" byte at globals + 0x28C that [5] sets. A 0x49-way compare
// chain with a sixteen-entry branch table for 0x19..0x28, read from the
// listing (tools/ghidra) and laid out flat here. From section 5 on it
// agrees with the Move screen's fold of the room index -- host/vm_test.c
// checks that against the baked map -- and sections 1 and 3, whose rooms
// are numbered for themselves, are the original's own exceptions.
static unsigned PlaceOfScene(unsigned scene)
{
	static const uint8_t place[0x77] = {
		[0x00] = 0x00, [0x01] = 0x06, [0x09] = 0x01, [0x0B] = 0x0A,
		[0x0C] = 0x08, [0x13] = 0x0D, [0x18] = 0x09, [0x19] = 0x07,
		[0x1A] = 0x0B, [0x1E] = 0x02, [0x1F] = 0x04, [0x20] = 0x05,
		[0x27] = 0x03, [0x28] = 0x03, [0x2C] = 0x0C, [0x46] = 0x10,
		[0x47] = 0x11, [0x48] = 0x11, [0x49] = 0x12, [0x4D] = 0x13,
		[0x4E] = 0x14, [0x4F] = 0x0E, [0x50] = 0x0F, [0x71] = 0x17,
		[0x72] = 0x16, [0x73] = 0x15, [0x74] = 0x18, [0x75] = 0x1A,
		[0x76] = 0x19,
	};

	return scene < sizeof place ? place[scene] : 0;
}

// sub_0205D77C(scene, 0): a per-scene routine as a room is shown, for
// the scenes cases 1-4 walk into. Each is a flag test and a paste of a
// story detail into the picture (sub_0205D9BC; AaPort_ScenePaste names
// the ten records). The scenes from 0x72 up are the fifth case's and
// are not here. The masked argument (`& DAT_0205D9B8`) is the low bits
// of the scene word; every caller of ours passes a bare scene.
static unsigned Paste(int dry, unsigned overlay, unsigned mode)
{
	if (!dry)
		AaPort_ScenePaste(overlay, mode);
	return 1;
}

// `dry`: count what would be pasted and paste nothing (the host's
// census of frames a room is shown without its detail).
static unsigned RoomDetail(const AaGlobals *g, unsigned scene, int dry)
{
	unsigned n = 0;

	switch (scene) {
	case 0x00:                              // 0x02067C5C
		if (AaGlobals_Flag(g, 0, 0x49))
			n += Paste(dry, 3, INV_PASTE_WIDE);
		break;
	case 0x0C:                              // 0x02067AE4
		if (g->section != 7)
			break;
		if (!AaGlobals_Flag(g, 0, 0xB8)) {
			n += Paste(dry, 2, INV_PASTE_WIDE);
			n += Paste(dry, 4, INV_PASTE_WIDE);
		}
		break;
	case 0x0F:                              // 0x02067B5C: English takes the second pair
		if (!AaGlobals_Flag(g, 0, 0x2E))
			break;
		n += Paste(dry, 0, 0x110);
		n += Paste(dry, 1, 0x110);
		break;
	case 0x28:                              // 0x02067BFC
		if (g->section == 3 && !AaGlobals_Flag(g, 0, 0x72))
			n += Paste(dry, 5, INV_PASTE_PLAIN);
		break;
	case 0x48:                              // 0x02067A84
		if (g->section == 11 && !AaGlobals_Flag(g, 0, 0xA0))
			n += Paste(dry, 7, INV_PASTE_PLAIN);
		break;
	case 0x50:                              // 0x02067A40
		if (g->section != 13)
			n += Paste(dry, 6, INV_PASTE_PLAIN);
		break;
	default:
		break;
	}
	return n;
}

void AaInvest_RoomDetail(AaGlobals *g, unsigned scene)
{
	(void) RoomDetail(g, scene, 0);
}

unsigned AaInvest_RoomDetailWanted(const AaGlobals *g, unsigned scene)
{
	return RoomDetail(g, scene, 1);
}

// [0], 0x02035F2C: entering the investigation. The shape of state3_sub0
// -- the same clears, the same eight presets, the same two transfers --
// and then the section's own tables and its first room.
static void Invest0(AaCtx *ctx, AaGlobals *g)
{
	AaDisplay *d = g->display;
	AaScene *scene = g->scene;
	unsigned scene_id, request, i;

	// memset(0x020CDEC4, 0, 8) and memset(0x020CDF24, 0, 0x18): the
	// cross-examination's block and this state's own (its +0, +2 and +4,
	// Examine's eased cursor and the list cursor, among them).
	g->ui2_byte0 = g->ui2_byte1 = g->ui2_byte2 = g->ui2_byte3 = 0;
	g->ui2_word4 = 0;
	g->character_shown = 0;
	g->ex_x = g->ex_y = 0;
	g->menu_cursor = 0;
	g->ui_byte6 = g->ui_byte8 = g->ui_byte9 = 0;
	g->ui_bytea = g->ui_byteb = g->ui_bytec = 0;
	g->ui_byted = g->ui_bytee = g->ui_bytef = 0;

	AaPort_ClearOam();              /* sub_02018694 */
	AaPort_TextLayer();             /* sub_02020878 */
	d->layer2_y = 0;                /* and its 0x02020910-0x02020914: layer 2 at (8, 0) */
	d->layer2_x = 8;
	/* sub_020234E4: the sound bank's set-up, not ported (state3_sub0),
	   but for its head, the game's: the pool zeroed, the object pass
	   switched on. */
	AaAnim_ClearPool(g);            /* 0x020234F4 */
	g->byte37 |= 3;                 /* 0x02023504 */
	AaPort_SceneText(g->section);   /* sub_020251E8 */
	ctx->flags2 &= ~AA_CF2_NO_BLIPS;        /* and its 0x0202527C */
	d->flags = SCENE_DISPLAY_FLAGS;
	AaPort_DisplayPreset(1);        /* sub_020186B4's eight */
	AaPort_DisplayPreset(2);
	AaPort_DisplayPreset(3);
	AaPort_DisplayPreset(4);
	AaPort_DisplayPreset(0x12);
	AaPort_DisplayPreset(0x13);
	AaPort_DisplayPreset(0x14);
	AaPort_DisplayPreset(0x15);
	AaPort_Transfer(SCENE_ART_1, 0x3800, 0x800, 0x12);
	AaPort_Transfer(SCENE_ART_2, 0, 0x1000, 0x12);

	// table_A[section]: the rooms, the Talk records, the start room.
	if (!AaSection_Enter(g, g->section)) {
		g->state_trap = 1;
		return;
	}
	/* sub_0203ADD0(0): the touch screen's VRAM backdrop; the strip's. */

	// sub_0201EC30(scene), sub_0201E164(scene), sub_0201E164(0xFFF):
	// the room's picture loaded and shown, then the scene left showing
	// none -- the shape state3_sub0 has, and message 0x80 puts the
	// real one up.
	scene_id = g->room[g->room_index][0];
	scene->picture_before = 0;
	AaPort_PictureNow(scene_id);
	AaScene_PictureShow(g, scene_id);
	AaScene_PictureShow(g, SCENE_NO_PICTURE);
	scene->picture = SCENE_NO_PICTURE;
	d->text_scroll_y = 0;

	AaRecord_Start(g->record, g->section);  /* sub_02031AE8 */

	// The per-section flag reset. Cases 1-4 take the first arm only;
	// the 0x11, 0x16 and 0x1C arms, and sub_02023674 after them, are
	// the fifth case's.
	if (g->section < PART_CASE5_FIRST) {
		for (i = 0; i < 8u; ++i)
			g->flags0[i] = 0;
		if (g->section > 1)
			AaGlobals_FlagSet(g, 0, EXAMINE_FLAG, 1);     /* sub_0201A170(0, 0x41, 1) */
	}

	// sub_0203BE50: the investigation's menu, or the other one.
	request = (g->section == 1 || g->section == 5 || g->section == 11
	           || g->section == 17) ? INV_REQUEST_MENU : INV_REQUEST_OTHER;
	AaTouch_Request(g->touch, request, g->lives);
	AaSound_MusicStop(g->sound);    /* sub_02025788 */

	g->flags1 = 0;                  /* both keys live from the first frame */
	scene->flags15 = 0;
	scene->flags = SCENE_FLAGS_0F;
	g->script_on = 1;
	ctx->window_shown = 1;
	/* [0x020CF114 + 0x2D] = 0: the second context's; the port has none. */
	g->touch->restore_cursor = 0;   /* [sl + 0xE9C] = 0 */
	ctx->message = 0xFFFF;          /* [ctx + 0x4A] */
	AaVm_GoTo(ctx, g, SCENE_START_MSG);     /* sub_020250B4(0x80) */
	AaFrame_WindowStart(ctx, g, 3);         /* sub_0201C4B0(3) */

	// table_B[section]: the first room's own tree.
	if (!AaSection_Room(ctx, g, g->section, g->room_index)) {
		g->state_trap = 1;
		return;
	}
	AaState_PartReached(ctx, g);    /* sub_02025F18 */
	/* sub_02018054(0xF0, 0x0F): the pad's key repeat, which nothing
	   reads (src/aa_state.c, the scene's start). */
	InvFade(g);                     /* sub_02017E54(1, 1, 1, 0x1F) */
	d->brightness = 0x10;
	g->lives = SCENE_LIVES;
	if (g->section == INV_SECTION_NO_BG1_A || g->section == INV_SECTION_NO_BG1_B) {
		d->flags &= ~AA_DF_TEXT_LAYER;
		d->text_scroll_y = 0;
	}
	SetStateWord(g, 0x104);
}

// Which of the three gates the two keys are behind (docs\frame.md):
// [1] and [8] want the script waiting for the player (ctx->flags & 5);
// [6] takes that or an idle script.
#define KEY_WAITING(ctx) (((ctx)->flags & (AA_CF_IN_WAIT | AA_CF_FIXED_SPEED)) != 0)

// [1], 0x02035CC0: the idle frame. The pad is read twice under two
// guards, and the pan hangs off the second.
static void Invest1(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaScene *scene = g->scene;
	uint32_t flags;
	int x;

	if (g->fade_kind != 0)
		return;
	if (AaTouch_Busy(g->touch))
		return;
	// The first pass: allowed while the script runs, if it is waiting.
	if ((pad->pressed & AA_KEY_START) && !(g->flags1 & AA_GF1_BIT4)
	    && KEY_WAITING(ctx)) {
		InvMenu(ctx, g);
		return;
	}
	if ((pad->pressed & AA_KEY_R) && !(g->flags1 & AA_GF1_BIT4)
	    && !AaTouch_Busy(g->touch) && KEY_WAITING(ctx)) {
		InvRecord(g);
		return;
	}
	// The second pass: only once the script is idle, the box away, and
	// the countdown at globals + 0x244 spent.
	if (ctx->halt != 1)
		return;
	if (g->script_on)
		return;
	if (ctx->window_shown)
		return;
	if (g->byte244) {
		g->byte244--;
		return;
	}
	if ((pad->pressed & AA_KEY_START) && !(g->flags1 & AA_GF1_BIT4)) {
		InvMenu(ctx, g);
		return;
	}
	if (pad->pressed & AA_KEY_R) {
		if (!(g->flags1 & AA_GF1_BIT4))
			InvRecord(g);
		return;
	}
	// The pan: L slides a wide room six pixels a frame between its rest
	// positions, and [3] drives it. The Loopy pad has an L of its own
	// (platform/lp_main.c maps it); decision D16 also lets the mouse
	// push the cursor against the edge of the view for the same key.
	flags = scene->picture < AA_PICTURES ? aa_picture_flags[scene->picture] : 0;
	if (!(flags & 3))
		return;
	if (!(pad->pressed & AA_KEY_L))
		return;
	if (scene->picture == INV_PICTURE_BARRED
	    && AaGlobals_Flag(g, 0, INV_FLAG_BARRED)
	    && g->section == INV_SECTION_BARRED)
		return;
	x = scene->scroll_x;
	if (x != 0 && x != INV_REST_HALF && x != INV_REST_FULL)
		return;
	AaSound_Effect(INV_EFFECT_PAN);
	scene->scrolling = 1;
	scene->scroll_dx = (int8_t) (x == 0 ? INV_PAN_STEP : -INV_PAN_STEP);
	g->return_state = StateWord(g);
	g->sub_state = 3;
	g->state_b3 = 0;
	g->state_b2 = 0;
	g->ui_bytec = 3;
	/* sub_0203640C(block, 0x0F): bx lr */
}

// [2], 0x02035C20: the investigation's end. The globals put by, then the
// menu -- or, once each, the interlude that follows sections 1, 5 and
// 11, gated by bits 1-3 of the progress byte.
static void Invest2(AaGlobals *g)
{
	uint32_t word = INV_MENU_WORD;

	AaPort_SaveGlobals();           /* sub_02007580(globals, 0x02273600, 0x2CC) */
	switch (g->section) {
	case 1:
		if (!(g->progress & 2))
			word = INV_INTERLUDE_WORD | 0x01000000u;
		break;
	case 5:
		if (!(g->progress & 4))
			word = INV_INTERLUDE_WORD | 0x02000000u;
		break;
	case 11:
		if (!(g->progress & 8))
			word = INV_INTERLUDE_WORD | 0x03000000u;
		break;
	default:
		break;
	}
	SetStateWord(g, word);
}

// [3], 0x02035B58: the pan's wait. A 512-wide room rests at 0 or 0x100,
// a 384-wide one at 0 or 0x80; when the view is at one, a frame later
// the state that started the pan comes back.
static void Invest3(AaGlobals *g)
{
	AaScene *scene = g->scene;
	uint32_t flags;
	int x;

	/* sub_02035690: bx lr */
	if (g->state_b2 != 0) {
		SetStateWord(g, g->return_state);
		return;
	}
	flags = scene->picture < AA_PICTURES ? aa_picture_flags[scene->picture] : 0;
	x = scene->scroll_x;
	if (flags & 1) {
		if (x != 0 && x != INV_REST_FULL)
			return;
	} else {
		if (x != 0 && x != INV_REST_HALF)
			return;
	}
	g->ui_bytee = 0;
	g->ui_bytef = 0;
	g->ui_bytec = 1;
	g->state_b2++;
}

// [4], 0x02035B28: wait for the script to halt.
static void Invest4(AaCtx *ctx, AaGlobals *g)
{
	/* sub_02035690: bx lr */
	if (ctx->halt == 0)
		SetStateWord(g, 0x104);
}

// [5], 0x0203594C: entering a room, over two frames -- the picture
// loaded, then shown with the room's detail, the plates, the character
// taken down, the section's tree for the room, and a fade in.
static void Invest5(AaCtx *ctx, AaGlobals *g)
{
	AaScene *scene = g->scene;
	unsigned scene_id, place, i;

	if (ctx->halt != 1)
		return;
	if (g->fade_kind != 0)
		return;
	scene_id = g->room[g->room_index][0];
	place = PlaceOfScene(scene_id);
	if (place < AA_PLACES)
		g->place[place] = 1;    /* seen */
	if (g->state_b2 == 0) {
		if (g->sound->state == AA_MUS_STOP_PENDING)
			AaSound_Reset(g->sound);        /* sub_020259A0 */
		AaPort_PictureNow(scene_id);            /* sub_0201EC30 */
		g->state_b2 = 1;
		/* sub_0203ADD0(0): the strip's. */
		return;
	}
	AaInvest_RoomDetail(g, scene_id);               /* sub_0205D77C */
	AaScene_PictureShow(g, scene_id);                   /* sub_0201E164 */
	AaScene_SetPicture(scene, scene_id);
	// 0x020D0184: eight entries' first word set to 0x200, hidden;
	// 0x020D01DC: four 64 x 64 entries laid across the top.
	for (i = 0; i < INV_OAM_HIDE_COUNT; ++i)
		AaPort_HideSprite(INV_OAM_HIDE_FIRST + i);
	for (i = 0; i < INV_OAM_PLATE_COUNT; ++i)
		AaPort_SpritePlace(INV_OAM_PLATE_FIRST + i, INV_OAM_PLATE_ATTR0,
		                   INV_OAM_PLATE_ATTR1 + i * INV_OAM_PLATE_PITCH);
	/* sub_0203640C(block, 0x0F): bx lr */
	g->ui_byted = 0xE0;
	g->ui_bytee = 0;
	g->ui_bytef = 8;
	g->ui_bytea = 0;
	g->ui_byteb = 0;
	g->ui_bytec = 1;
	AaAnim_HideSprites(g);                          /* sub_020232C0 */
	AaAnim_Remove(g->character);                    /* sub_02021440(0x020D2CA8) */
	g->character_shown = 0;
	/* sub_0203640C(0x020CDF24, 0x0F): bx lr */
	if (!AaSection_Room(ctx, g, g->section, g->room_index)) {
		g->state_trap = 1;
		return;
	}
	/* sub_02035690: bx lr */
	InvFade(g);                                     /* sub_02017E54(1, 1, 1, 0x1F) */
	// sub_02017AA8(1, 1, 1, 0x0D): the second screen's fade. The port
	// has one screen and never steps the second's fields (State12,
	// DIFFERENCES.md), so [6] below does not wait on it either.
	SetStateWord(g, 0x104);
}

// [6], 0x02035830: [8]'s twin with a looser gate: either an idle script
// or one waiting for the player.
static void Invest6(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	int open = ctx->halt == 1 || KEY_WAITING(ctx);

	if (g->fade_kind != 0)
		return;
	/* [globals + 0x4E], the second screen's fade: not stepped here. */
	if (AaTouch_Busy(g->touch))
		return;
	if (g->byte244) {
		g->byte244--;
		return;
	}
	if (pad->pressed & AA_KEY_START) {
		if (g->flags1 & AA_GF1_BIT4)
			return;
		if (!open)
			return;
		InvMenu(ctx, g);
		return;
	}
	if (!(pad->pressed & AA_KEY_R))
		return;
	if (g->flags1 & AA_GF1_BIT4)
		return;
	if (!open)
		return;
	InvRecord(g);
}

// [8], 0x0203573C: the two keys while state_b2 is 3, and the two bytes
// cleared once the script halts.
static void Invest8(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	if (g->state_b2 != 3)
		return;
	if (g->fade_kind != 0)
		return;
	if (AaTouch_Busy(g->touch))
		return;
	if ((pad->pressed & AA_KEY_START) && !(g->flags1 & AA_GF1_BIT4)
	    && KEY_WAITING(ctx)) {
		InvMenu(ctx, g);
		return;
	}
	if ((pad->pressed & AA_KEY_R) && !(g->flags1 & AA_GF1_BIT4)
	    && KEY_WAITING(ctx)) {
		InvRecord(g);
		return;
	}
	if (ctx->halt == 1) {
		g->state_b2 = 0;
		g->state_b3 = 0;
	}
}

// [9], 0x02035698: the sub-state that visits the court record. Its
// case 0 writes the whole word -- state 7, b3 2 -- and then steps b2,
// so the record is entered with b2 at 1.
static void Invest9(AaCtx *ctx, AaGlobals *g)
{
	switch (g->state_b2) {
	case 0:
		g->return_state = StateWord(g);
		SetStateWord(g, INV_RECORD_WORD);
		g->state_b2++;
		break;
	case 1:
		if (ctx->halt == 0)
			SetStateWord(g, 0x104);
		break;
	case 3:
		SetStateWord(g, 0x104);
		AaTouch_Request(g->touch, INV_REQUEST_RECORD, g->lives);
		break;
	default:
		break;
	}
}

void AaState_Investigation(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	// table_C[section] every frame but in sub-state 5: nothing at all
	// in every section but 3 and 9 (src/aa_section.c).
	if (g->sub_state != 5
	    && !AaSection_Frame(ctx, g, g->section, g->room_index)) {
		g->state_trap = 1;
		return;
	}
	switch (g->sub_state) {
	case 0:
		Invest0(ctx, g);
		break;
	case 1:
		Invest1(ctx, g, pad);
		break;
	case 2:
		Invest2(g);
		break;
	case 3:
		Invest3(g);
		break;
	case 4:
		Invest4(ctx, g);
		break;
	case 5:
		Invest5(ctx, g);
		break;
	case 6:
		Invest6(ctx, g, pad);
		break;
	case 7:
		break;                  /* 0x0203582C: bx lr */
	case 8:
		Invest8(ctx, g, pad);
		break;
	case 9:
		Invest9(ctx, g);
		break;
	default:
		g->state_trap = 1;      /* the original jumps off its table */
		break;
	}
}

