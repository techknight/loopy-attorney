// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The script's own sprites, once a frame** (opcodes 38-40, 4B make and
// move them; notes\docs\script_vm.md has the records). sub_0202513C, the
// script's frame, runs the script when globals +0x24 says so and then
// sub_02023E58(ctx), whose first half is this and whose second is the
// text canvas's upload and the text sprites' hiding -- the platform's.

#include <stdint.h>

#include "aa_vm.h"

#define SPRITE_FIRST_OAM  0x29u
#define SPRITE_HIDDEN     0x0200u
#define SPRITE_X_MASK     0x1FFu
#define SPRITE_Y_LIMIT    0xC1
#define SPRITE_BLINK_MASK 0x1Fu
#define SPRITE_BLINK_ON   0x10u
#define SPRITE_MOVE_6B    4u

// sub_02023E58(ctx), the sprites: skipped while the context's flag 4 is
// set. For each of the eight records: a free one hides its entry;
// otherwise the entry takes the record's two words; a record with byte
// 1 set blinks (byte 2 counts to 0x1F, hidden below 0x10); not busy, the
// context's offsets (+0x6C, +0x6E) shift it, off the bottom past 0xC0
// hiding it; busy with byte 4 = 4, opcode 6B's words move the entry each
// frame (+0x8E frames, +0x8C to y, +0x8A to x) and the record takes the
// place when the count ends; busy otherwise, byte 7 climbs by byte 3
// until it reaches byte 6 (the last step trimmed to land exactly), the
// busy bit clears, and byte 4 says which way the record moves: 0 up, 1
// down, 2 left, 3 right. Flag 4 hides the entry last of all.
void AaSprite_Pass(AaCtx *ctx, AaGlobals *g)
{
	unsigned i;

	if (ctx->flags & AA_CF_FIXED_SPEED)
		return;
	for (i = 0; i < AA_SCRIPT_SPRITES; ++i) {
		AaSprite *sp = &g->scene->sprite[i];
		unsigned oam = SPRITE_FIRST_OAM + i;
		unsigned attr0, attr1, old0, old1;

		if (sp->id == AA_SPRITE_FREE) {
			AaPort_ScriptSpriteHide(oam);
			continue;
		}
		old0 = sp->attr0;               /* the entry's words before */
		old1 = sp->attr1;
		attr0 = sp->attr0;
		attr1 = sp->attr1;
		if (sp->byte1 != 0) {
			sp->byte2 = (uint8_t) ((sp->byte2 + 1u) & SPRITE_BLINK_MASK);
			if (sp->byte2 < SPRITE_BLINK_ON)
				attr0 = SPRITE_HIDDEN;
		}
		if (!(sp->flags & AA_SPF_BUSY)) {
			if ((int) (attr0 & 0xFFu) + ctx->sprite_dy < SPRITE_Y_LIMIT)
				attr0 = (attr0 + (unsigned) ctx->sprite_dy) & 0xFFFFu;
			else
				attr0 = SPRITE_HIDDEN;
			attr1 = (attr1 + (unsigned) ctx->sprite_dx) & 0xFFFFu;
		} else if (sp->byte4 == SPRITE_MOVE_6B) {
			unsigned y, x;

			ctx->word8e--;
			y = ((old0 & 0xFFu) + ctx->word8c) & 0xFFu;
			x = ((old1 & SPRITE_X_MASK) + ctx->word8a) & SPRITE_X_MASK;
			if (ctx->word8e == 0) {
				sp->flags &= (uint8_t) ~AA_SPF_BUSY;
				sp->attr0 = (uint16_t) ((sp->attr0 & 0xFF00u) | y);
				sp->attr1 = (uint16_t) ((sp->attr1 & 0xFE00u) | x);
			}
			attr0 = (attr0 & 0xFF00u) | y;
			attr1 = (attr1 & 0xFE00u) | x;
		} else {
			unsigned step;

			sp->byte7 = (uint8_t) (sp->byte7 + sp->byte3);
			if (sp->byte7 >= sp->byte6) {
				sp->byte3 = (uint8_t) (sp->byte3 - (sp->byte7 - sp->byte6));
				sp->flags &= (uint8_t) ~AA_SPF_BUSY;
			}
			step = sp->byte3;
			switch (sp->byte4) {
			case 0:
				sp->attr0 = (uint16_t) ((sp->attr0 & 0xFF00u) | (((sp->attr0 & 0xFFu) - step) & 0xFFu));
				attr0 = sp->attr0;
				break;
			case 1:
				sp->attr0 = (uint16_t) ((sp->attr0 & 0xFF00u) | (((sp->attr0 & 0xFFu) + step) & 0xFFu));
				attr0 = sp->attr0;
				break;
			case 2:
				sp->attr1 = (uint16_t) ((sp->attr1 & 0xFE00u) | (((sp->attr1 & SPRITE_X_MASK) - step) & SPRITE_X_MASK));
				attr1 = sp->attr1;
				break;
			case 3:
				sp->attr1 = (uint16_t) ((sp->attr1 & 0xFE00u) | (((sp->attr1 & SPRITE_X_MASK) + step) & SPRITE_X_MASK));
				attr1 = sp->attr1;
				break;
			default:
				break;
			}
		}
		if (sp->flags & AA_SPF_HIDDEN)
			attr0 = SPRITE_HIDDEN;
		// Bit 9 with bit 8 clear is the hardware's disable, whatever
		// the offset left in the low byte (0x200 + dy is hidden too).
		if ((attr0 & 0x0300u) == SPRITE_HIDDEN)
			AaPort_ScriptSpriteHide(oam);
		else
			AaPort_ScriptSprite(oam, attr0, attr1, sp->attr2);
	}
}

AaSprite *AaSprite_Find(AaGlobals *g, unsigned id)
{
	unsigned i;

	for (i = 0; i < AA_SCRIPT_SPRITES; ++i)
		if (g->scene->sprite[i].id == id)
			return &g->scene->sprite[i];
	return 0;
}

void AaVm_Frame(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	if (g->script_on)
		AaVm_Run(ctx, g, pad);
	AaSprite_Pass(ctx, g);
}
