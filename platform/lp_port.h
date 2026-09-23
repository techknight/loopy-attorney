// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the Loopy backend could not answer (platform/lp_port.c).
//
// The port interface itself is declared with the core, in src/aa_vm.h,
// src/aa_sound.h and src/aa_render.h. This header is only the trap
// counters, so a bring-up ROM can run to its end and then say what the
// game asked for that this backend does not do yet.

#ifndef __LP_PORT_H__
#define __LP_PORT_H__

#include <stdint.h>

enum {
	LP_TRAP_MUSIC,          // a track the bake has no song for (platform/lp_sound.c)
	LP_TRAP_SOUND,          // an effect with no design in assets/audio/sfx.toml
	LP_TRAP_TRANSFER,       // art, which the asset pack has to supply
	LP_TRAP_PAIR,
	LP_TRAP_BACKGROUND,
	LP_TRAP_SECOND_SCREEN,  // the DS's second screen: the port has one
	LP_TRAP_OBJECT,
	LP_TRAP_WINDOW,
	LP_TRAP_EFFECT,
	LP_TRAP_TILEMAP,
	LP_TRAP_ICON,
	LP_TRAP_CONTROL,        // status-strip widgets (M5)
	LP_TRAP_PENALTY,
	LP_TRAP_SAVE,
	LP_TRAP_VERDICT,        // the verdict letters: read and baked, not drawn
	LP_TRAP_STATE,          // a game state with no code (platform/lp_game.c)
	LP_TRAP_OPCODE,         // an opcode or sub-command stepped over
	LP_TRAP_REQUEST,        // a touch request no screen answered
	LP_PORT_TRAPS
};

// Record an unanswered call. Most of them are recorded by the stubs in
// lp_port.c; a backend that is real for some of its arguments and not for
// others -- lp_scene.c, which draws the 256x192 backgrounds and has
// nowhere to put the wide ones -- calls this itself.
void LP_PortTrap(unsigned which);

// Which script section the host has unpacked and the VM is reading. A
// scene's set-up asks for the part's text (AaPort_SceneText), and on this
// cartridge that is already in hand -- but only if it is the same part,
// and saying so needs somebody to have said which. Unset until it is.
void LP_PortSectionLoaded(unsigned section);

// The last art transfer the game asked for, and a bit a slot for every
// distinct slot asked for since boot. A scene asks for four before it
// draws anything, and knowing *which* is what tells the next person
// whether the port is missing one block or a whole family.
uint32_t LP_PortTransferSource(void);
unsigned LP_PortTransferLen(void);
unsigned LP_PortTransferSlot(void);
uint32_t LP_PortTransferSlots(void);

// Every unanswered call since the last reset, and per kind.
uint32_t LP_PortTraps(void);
unsigned LP_PortTrapCount(unsigned which);
void LP_PortTrapsReset(void);

// The port's save record written (platform/lp_port.c, decision D24).
struct AaGlobals;
void LP_PortSaveWrite(const struct AaGlobals *g, unsigned part);

#endif
