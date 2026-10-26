// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The scene's background (platform/lp_scene.c). AaPort_Background itself
// is declared with the rest of the render interface in src/aa_render.h;
// what is here is what a bring-up ROM wants to say about it.

#ifndef __LP_SCENE_H__
#define __LP_SCENE_H__

#include <stdint.h>

// Backgrounds loaded since boot, and the last load's picture ID, result
// (bytes, or one of src/aa_inflate.h's negative errors) and milliseconds.
unsigned LP_SceneLoads(void);
// The closing card into the backdrop (game state 11; AaPort_ClosingCard).
void LP_SceneCard(void);
// The picture's colours through sub_0201C288 at `level` (AaPort_LogoLevel).
void LP_SceneLogoLevel(unsigned level);
// Whether a question has the top screen blank (AaPort_MenuScreen).
int LP_MenuBlank(void);
// The courtroom's slide strip under a character slide: once a frame,
// where the scene's frame (sub_0201F110) runs, after the pan.
struct AaCtx;
struct AaGlobals;
void LP_SceneSlideFrame(const struct AaCtx *ctx, const struct AaGlobals *g);
int LP_SceneSliding(void);
unsigned LP_ScenePaletteEnd(void);      // the first entry above the picture's colours
unsigned LP_ScenePaletteBase(void);     // the picture's first entry
unsigned LP_ScenePicture(void);
int LP_SceneLastResult(void);
uint32_t LP_SceneLastMS(void);

// The backdrop image itself, for a ROM that wants to look at it.
const uint8_t *LP_SceneBackdrop(void);

// This frame's shake offsets, which the core has already worked out
// (opcode 27). Vertical only on this hardware; see the note at the call.
void LP_SceneShake(int dx, int dy);

#endif

// The view's place on a wide or tall picture, from the scene's own
// scroll (AaScene.scroll_x / scroll_y, stepped by AaFrame_Scroll). Once
// a frame; a change moves the window the clear restores from.
void LP_SceneScroll(int x, int y);
// The next AaPort_Background keeps layer 2 (opcode 46's overlay).
void LP_SceneKeepLayer2(int keep);
// The loaded picture's own colours sent to the palette again, for a
// screen that borrowed the background's range (the court record).
void LP_SceneRepalette(void);

// **The court record's loan of the backdrop** (platform/lp_record.c): the
// buffer to compose its art into (LP_FB_W x LP_FB_H, 8 bits), shown as
// the backdrop by LP_SceneLendShow; LP_SceneLentCurrent is 0 again once a
// picture has been loaded over it (the Check's). LP_SceneGiveBack loads
// the scene's picture again when the record has gone.
uint8_t *LP_SceneLend(void);
unsigned LP_SceneLendSize(void);        // the whole buffer: the view, then scratch
void LP_SceneLendShow(void);
int LP_SceneLent(void);
int LP_SceneLentCurrent(void);
void LP_SceneGiveBack(unsigned picture);
