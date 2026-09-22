// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// AaPort_ for the Casio Loopy: the half of the port interface that is not
// the text canvas (platform/lp_text.c owns AaPort_Glyph, AaPort_TextClear
// and AaPort_TextPlace, which are real).
//
// **Most of this is honestly unported, and says so.** The port's rule is
// that what cannot be traced -- or cannot yet be fed -- traps rather than
// guesses, exactly as an unported opcode does (src/aa_state.c). A stub
// here records itself in LP_PortTrap() instead of failing the frame, so a
// bring-up ROM runs to the end and then says what it asked for that this
// backend could not do. That is the difference between "the screen is
// blank" and "the screen is blank because nothing has answered
// AaPort_Background yet".
//
// The big reason most of these cannot be real is the **asset pack**: the
// generated headers carry descriptors -- a /data.bin offset with a packed
// and an unpacked length -- not art, and until the blocks themselves are
// in the cartridge there is nothing for a transfer to move. The font is
// the one exception, which is why it went first (tools/aa_font_gen.py).
//
// What each one will become is in notes docs\render.md: the background
// and the characters composite into BM0 (the Loopy draws at most 128
// sprite pixels on a scanline, and 59% of the game's animation frames are
// wider than that), and the text canvas is composited for the same
// reason.
//

#include <stdint.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_sound.h"
#include "aa_anim.h"
#include "aa_render.h"

#include "lp_video.h"
#include "lp_port.h"

// What the backend was asked for and could not do. Counted rather than
// fatal: a bring-up ROM wants to reach its end and then report.
static struct {
	uint16_t calls[LP_PORT_TRAPS];
	uint32_t total;
} traps;

void LP_PortTrap(unsigned which)
{
	if (which < LP_PORT_TRAPS && traps.calls[which] != 0xFFFFu)
		traps.calls[which]++;
	traps.total++;
}

#define Trap(which) LP_PortTrap(which)

uint32_t LP_PortTraps(void)
{
	return traps.total;
}

unsigned LP_PortTrapCount(unsigned which)
{
	return which < LP_PORT_TRAPS ? traps.calls[which] : 0u;
}

void LP_PortTrapsReset(void)
{
	memset(&traps, 0, sizeof traps);
}

// -- sound ------------------------------------------------------------
//
// The uPD937 is an FM synth with no PCM path, so none of this maps
// one-to-one; M7 replaces it, and the maps it needs are authoring work
// rather than a reading (notes\todo.md).

void AaPort_MusicStart(unsigned number) { (void) number; Trap(LP_TRAP_MUSIC); }
void AaPort_MusicVolume(unsigned target, unsigned frames)
{
	(void) target; (void) frames; Trap(LP_TRAP_MUSIC);
}
void AaPort_MusicPause(int on) { (void) on; Trap(LP_TRAP_MUSIC); }
void AaPort_MusicStop(void) { Trap(LP_TRAP_MUSIC); }
void AaPort_EffectStart(unsigned number) { (void) number; Trap(LP_TRAP_SOUND); }
void AaPort_EffectStop(unsigned number) { (void) number; Trap(LP_TRAP_SOUND); }

// -- art the pack has to supply ---------------------------------------

void AaPort_Transfer(uint32_t source, unsigned dest, unsigned len,
                     unsigned slot)
{
	(void) source; (void) dest; (void) len; (void) slot;
	Trap(LP_TRAP_TRANSFER);
}

void AaPort_TransferRam(const void *src, unsigned dest, unsigned len,
                        unsigned slot)
{
	(void) src; (void) dest; (void) len; (void) slot;
	Trap(LP_TRAP_TRANSFER);
}

void AaPort_TransferPacked(uint32_t source, unsigned packed_len,
                           unsigned dest, unsigned unpacked_len,
                           unsigned slot)
{
	(void) source; (void) packed_len; (void) dest; (void) unpacked_len;
	(void) slot;
	Trap(LP_TRAP_TRANSFER);
}

// AaPort_PairAnimations is real, and lives in platform/lp_anim.c: the pack
// carries the sprite pairs cases 1-4 use, and that file caches them and
// draws their layouts into BM0.

void AaPort_SpriteArt(uint32_t offset, unsigned size, uint32_t dest)
{
	(void) offset; (void) size; (void) dest; Trap(LP_TRAP_TRANSFER);
}

// AaPort_Background is real, and lives in platform/lp_scene.c: the pack
// carries every 256x192 background cases 1-4 reach, and it composites
// into BM0 as the framebuffer's backdrop.

void AaPort_PictureNow(unsigned picture) { (void) picture; Trap(LP_TRAP_BACKGROUND); }
void AaPort_PictureShow(unsigned word) { (void) word; Trap(LP_TRAP_BACKGROUND); }
void AaPort_PictureBlock(void) { Trap(LP_TRAP_BACKGROUND); }

// The DS's second screen. The port has one screen and a 32-line status
// strip (src/aa_screen.h), so this has no destination at all and its
// DIFFERENCES.md entry is already owed.
void AaPort_SecondPicture(unsigned picture)
{
	(void) picture;
	Trap(LP_TRAP_SECOND_SCREEN);
}

// -- objects and sprites ----------------------------------------------
//
// Characters composite into BM0 rather than becoming OAM entries
// (docs\render.md): 59% of the game's 8,638 animation frames put more
// than the Loopy's 128 sprite pixels on a scanline.

void AaPort_ObjectShown(struct AaObject *obj, int shown)
{
	(void) obj; (void) shown; Trap(LP_TRAP_OBJECT);
}
void AaPort_SpriteOam(unsigned slot, unsigned attr0, unsigned attr1,
                      unsigned attr2)
{
	(void) slot; (void) attr0; (void) attr1; (void) attr2;
	Trap(LP_TRAP_OBJECT);
}
void AaPort_HideSprite(unsigned slot) { (void) slot; Trap(LP_TRAP_OBJECT); }
void AaPort_SceneSprite(unsigned id, int on)
{
	(void) id; (void) on; Trap(LP_TRAP_OBJECT);
}
void AaPort_SlideGraphics(void) { Trap(LP_TRAP_OBJECT); }
void AaPort_ClearOam(void) { LP_OamHideAll(); }

// -- the text window and its furniture --------------------------------

// AaPort_NameTag is real, and lives in platform/lp_window.c beside the box
// it sits on: the tags are 37 pieces of art the generator takes from the
// ROM, three rows of six cells at column 0 or 26.
// AaPort_WindowShow, AaPort_WindowClear and AaPort_BoxClear are real, and
// live in platform/lp_window.c: the dialogue box is a nine-patch the port
// lays down under the text.
void AaPort_Arrow(unsigned x, unsigned y)
{
	(void) x; (void) y; Trap(LP_TRAP_WINDOW);
}
void AaPort_TextLayer(void) { Trap(LP_TRAP_WINDOW); }

// -- effects ----------------------------------------------------------

// The shake is the core's: it puts this frame's offsets in `shake_dx` and
// `shake_dy` every frame (src/aa_frame.c), and the backend applies them
// (platform/lp_scene.c, LP_SceneShake). These two only bracket it -- the
// DS remembers where its layers were and puts them back, and the port has
// nothing to remember, because the offset is applied at display time and
// never touches a pixel.
void AaPort_ShakeBegin(void) { }
void AaPort_ShakeEnd(void) { }
// AaPort_Fade is real, and lives in platform/lp_fade.c: the Loopy has no
// brightness register, so the fade is done in the palette once a frame.
void AaPort_Dim(unsigned level, unsigned what)
{
	(void) level; (void) what; Trap(LP_TRAP_EFFECT);
}
void AaPort_DisplayPreset(unsigned n) { (void) n; Trap(LP_TRAP_EFFECT); }
void AaPort_GavelLoad(void) { Trap(LP_TRAP_EFFECT); }
void AaPort_GavelClear(void) { Trap(LP_TRAP_EFFECT); }
void AaPort_BannerArt(int english) { (void) english; Trap(LP_TRAP_EFFECT); }
void AaPort_BannerReady(unsigned a, unsigned b)
{
	(void) a; (void) b; Trap(LP_TRAP_EFFECT);
}
void AaPort_Overlay(unsigned which) { (void) which; Trap(LP_TRAP_EFFECT); }
void AaPort_Layer2Clear(void) { Trap(LP_TRAP_EFFECT); }

// -- the court record's screen ----------------------------------------
//
// The tilemap surface the record, the pop-up and state 2 share. Whether
// the port scrolls a tilemap or copies is still open (docs\render.md);
// either answers these three.

void AaPort_TilemapClear(unsigned buffer) { (void) buffer; Trap(LP_TRAP_TILEMAP); }
void AaPort_TilemapScroll(unsigned buffer, int rows)
{
	(void) buffer; (void) rows; Trap(LP_TRAP_TILEMAP);
}
void AaPort_TilemapRow(unsigned buffer, unsigned row, uint32_t source)
{
	(void) buffer; (void) row; (void) source; Trap(LP_TRAP_TILEMAP);
}
void AaPort_IconLoad(unsigned item, unsigned style)
{
	(void) item; (void) style; Trap(LP_TRAP_ICON);
}
void AaPort_IconBox(unsigned level, unsigned style)
{
	(void) level; (void) style; Trap(LP_TRAP_ICON);
}
void AaPort_IconBoxClear(void) { Trap(LP_TRAP_ICON); }
void AaPort_IconShown(int shown) { (void) shown; Trap(LP_TRAP_ICON); }
void AaPort_IconCorners(void) { Trap(LP_TRAP_ICON); }

// -- the interface's own controls -------------------------------------
//
// On the DS these are touch-screen widgets; on the Loopy they are the
// status strip's business, and which of them it shows is an M5 design
// question the user has still to see mockups for (notes\todo.md).

void AaPort_Control(unsigned which, int x, int y, int on)
{
	(void) which; (void) x; (void) y; (void) on; Trap(LP_TRAP_CONTROL);
}
void AaPort_ControlArt(unsigned which) { (void) which; Trap(LP_TRAP_CONTROL); }

// -- the penalty meter and the save -----------------------------------

void AaPort_PenaltyFrame(unsigned frame) { (void) frame; Trap(LP_TRAP_PENALTY); }
void AaPort_PenaltySpin(void) { Trap(LP_TRAP_PENALTY); }

// The cartridge has 8 KB of battery-backed SRAM (Makefile) and
// platform/lp_save.c drives it; wiring the game's own save to it is M9.
void AaPort_SaveState(void) { Trap(LP_TRAP_SAVE); }
