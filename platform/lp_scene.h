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
unsigned LP_ScenePicture(void);
int LP_SceneLastResult(void);
uint32_t LP_SceneLastMS(void);

// The backdrop image itself, for a ROM that wants to look at it.
const uint8_t *LP_SceneBackdrop(void);

#endif
