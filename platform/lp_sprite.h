// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The interface sprites (platform/lp_sprite.c): the DS's OBJ VRAM and
// OBJ palette as the game fills them, and the OAM entries the game
// states set, drawn into the framebuffer.

#ifndef __LP_SPRITE_H__
#define __LP_SPRITE_H__

#include <stdint.h>

// A transfer into OBJ VRAM (slot 0x0F) or the OBJ palette (slot 0x0E)
// from a block the pack carries: 1 when taken, 0 when the block is not
// in the pack or the slot is somebody else's.
int LP_SpriteTransfer(uint32_t source, unsigned dest, unsigned len, unsigned slot);

// An OAM entry set or hidden by the game (AaPort_SpriteOam, HideSprite).
void LP_SpriteOam(unsigned slot, unsigned attr0, unsigned attr1, unsigned attr2);
void LP_SpriteHide(unsigned slot);
void LP_SpriteClear(void);
// The penalty marks' five entries, OAM 36-40: not the view's, the
// strip's. LP_SpriteEntry gives an entry's three words and says whether
// it is shown (live and not hidden by attr0).
int LP_SpriteIsTheStrips(unsigned slot);
int LP_SpriteEntry(unsigned slot, unsigned *a0, unsigned *a1, unsigned *a2);

// Everything the transfers and the OAM left, for a suspended game (the DS
// keeps its OAM shadow and replays its transfers): the VRAM regions as
// offsets into the interface's bytes, the OBJ palettes, the OAM.
typedef struct {
	uint32_t dest[12];
	uint32_t off[12];
	uint16_t len[12];
	uint16_t regions;
	uint8_t pal_have[16];
	uint16_t pal[16][16];
	uint16_t oam[128][3];
	uint8_t live[128];
} LP_SpriteState;
void LP_SpriteGet(LP_SpriteState *s);
void LP_SpritePut(const LP_SpriteState *s);

// Draw the live entries this frame, in two passes: the ones at OBJ
// priority 3 first, over the characters and under the layer-2 picture
// and the window (LP_SpriteDrawUnder), then the rest over the window.
// The display says where the box is: what lies wholly under it is not
// drawn.
struct AaDisplay;
void LP_SpriteDrawUnder(const struct AaDisplay *d);
// Before the characters' pass: whether the held entries under the box are
// about to change, and if so, what they covered put back first.
void LP_SpriteUnderCheck(const struct AaDisplay *d);
void LP_SpriteDraw(void);
// The script's sprites at priority 2, under the box: before the window.
void LP_SpriteDrawMid(void);
// The verdict's letters this frame (game state 9), after the sprites.
void LP_VerdictDraw(void);
// A game frame begins: the letters it hands over replace the last one's.
void LP_VerdictFrame(void);
// For a sprite drawn somewhere of the port's own (the strip's penalty
// marks): the art at an OBJ VRAM offset, and an OBJ palette's map into the
// live palette (made now if it is stale); 0 when either is not there.
const uint8_t *LP_SpriteArtAt(uint32_t vram, unsigned len);
const uint8_t *LP_SpriteMapOf(unsigned palette);

unsigned LP_SpriteDrawn(void);          // entries drawn last frame
unsigned LP_SpriteMissing(void);        // entries whose tiles no transfer covered

#endif
