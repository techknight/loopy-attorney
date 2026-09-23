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

// Draw the live entries this frame, in two passes: the ones at OBJ
// priority 3 first, over the characters and under the layer-2 picture
// and the window (LP_SpriteDrawUnder), then the rest over the window.
void LP_SpriteDrawUnder(void);
void LP_SpriteDraw(void);
// The verdict's letters this frame (game state 9), after the sprites.
void LP_VerdictDraw(void);

unsigned LP_SpriteDrawn(void);          // entries drawn last frame
unsigned LP_SpriteMissing(void);        // entries whose tiles no transfer covered

#endif
