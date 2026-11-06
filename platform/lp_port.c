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
#include "aa_touch.h"
#include "aa_element.h"
#include "aa_sound.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_save.h"

#include "lp_video.h"
#include "lp_port.h"
#include "lp_sprite.h"
#include "lp_window.h"
#include "lp_scene.h"
#include "aa_script_data.h"
#include "lp_menu.h"
#include "lp_choice.h"
#include "lp_game.h"
#include "lp_mouse.h"
#include "lp_statecrc.h"
#include "lp_save.h"
#include "lp_strip.h"
#include "lp_text.h"
#include "aa_title.h"
#include "aa_settings.h"
#include "aa_pack.h"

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
// AaPort_MusicStart/Volume/Pause/Stop and AaPort_EffectStart/Stop are
// platform/lp_sound.c's, over the sound library and the tables
// tools/aa_audio.py bakes; a track or an effect the bake has no table
// for is counted here as LP_TRAP_MUSIC / LP_TRAP_SOUND.

// -- art the pack has to supply ---------------------------------------

// **What it was asked for, not just that it was asked.** The slot table is
// read (notes\docs\render.md) and the blocks are counted -- 43 of them,
// 34,368 bytes for the top screen -- but *what each block is* has not
// been, and where a port with no VRAM should put one is an M5 design
// question rather than a reading. So this keeps the last request and the
// distinct slots seen, which is what the next person needs and is free.
static struct {
	uint32_t source;
	unsigned dest, len, slot;
	uint32_t slots_seen;            // a bit a slot, 0..31
} last_transfer;

uint32_t LP_PortTransferSource(void) { return last_transfer.source; }
unsigned LP_PortTransferLen(void) { return last_transfer.len; }
unsigned LP_PortTransferSlot(void) { return last_transfer.slot; }
uint32_t LP_PortTransferSlots(void) { return last_transfer.slots_seen; }

// The slots the pop-up and the item art go to (sub_02030D60,
// sub_02030A3C, state8_sub2's restores): the panel's palette and tiles
// and the item's icon and picture, all of which the pack holds and
// platform/lp_record.c draws from, so a transfer there is answered
// already. Every other slot is still art the pack has to learn to
// supply.
// Slot 0x12 is state3_sub0's two fixed transfers: the text layer's
// tile block (0x01A807D4, the dialogue box's nine-patch, the tag join
// and the item icon window's box, all in tools/aa_window_gen.py) and
// the block at 0x3800 the text sprites are cut from, which the port's
// own font replaces (tools/aa_font_gen.py).
static int SlotIsInThePack(unsigned slot)
{
	return slot == 0x0E || slot == 0x0F || slot == 0x11 || slot == 0x14
	       || slot == 0x12;
}

// Slot 3 is the sub engine's OBJ palette: the touch screen's plates'
// colours (the cross-examination's tap panel, the shout, the evidence
// examine's cursor -- src/aa_touch_xe.c, aa_touch_trial.c,
// aa_touch_xexam.c), whose sources are the 0x02F5xxxx literals no DS
// address map has (still to be read). The port draws no
// touch screen (the status strip stands for it, DIFFERENCES.md), so
// these have nowhere to go and are not a fault.
static int SlotIsTheTouchScreens(unsigned slot)
{
	return slot == 3;
}

void AaPort_Transfer(uint32_t source, unsigned dest, unsigned len,
                     unsigned slot)
{
	// The interface sprites' art and palettes, from the blocks the pack
	// carries (platform/lp_sprite.c).
	if (LP_SpriteTransfer(source, dest, len, slot))
		return;
	last_transfer.source = source;
	last_transfer.dest = dest;
	last_transfer.len = len;
	last_transfer.slot = slot;
	if (slot < 32u)
		last_transfer.slots_seen |= (uint32_t) 1 << slot;
	if (!SlotIsInThePack(slot) && !SlotIsTheTouchScreens(slot))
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
	if (!SlotIsInThePack(slot))
		Trap(LP_TRAP_TRANSFER);
}

// AaPort_PairAnimations is real, and lives in platform/lp_anim.c: the pack
// carries the sprite pairs cases 1-4 use, and that file caches them and
// draws their layouts into BM0.

// Opcode 39's tiles: from the interface blocks the pack carries
// (tools/aa_iface_gen.py collects every ID's), into the OBJ VRAM regions
// platform/lp_sprite.c draws from, as AaPort_Transfer's slot 0x0F.
void AaPort_SpriteArt(uint32_t offset, unsigned size, uint32_t dest)
{
	if (!LP_SpriteTransfer(offset, (unsigned) dest, size, 0x0Fu))
		Trap(LP_TRAP_TRANSFER);
}

// AaPort_Background is real, and lives in platform/lp_scene.c: the pack
// carries every 256x192 background cases 1-4 reach, and it composites
// into BM0 as the framebuffer's backdrop.

// AaPort_PictureNow, AaPort_PictureShow: platform/lp_scene.c, with the
// background. sub_0201EC30 loads the picture's tiles and sub_0201E164
// puts them on the layer; the port's load is the show, so Now loads and
// Show only takes a picture down (0xFFF) or brings one the port has not
// loaded. Block (sub_0201EC1C) waits for the DS's transfer, which the
// port has already done.
void AaPort_PictureBlock(void) { }
// AaPort_ScenePaste: platform/lp_scene.c, into the backdrop.

// The DS's second screen. The port has one screen and a 32-line status
// strip (src/aa_screen.h), so sub-command 71's picture (case 1 asks for
// 0x94 twice) has nowhere to go and goes nowhere: DIFFERENCES.md, "The
// second screen's picture".
void AaPort_SecondPicture(unsigned picture)
{
	(void) picture;
}

// -- objects and sprites ----------------------------------------------
//
// Characters composite into BM0 rather than becoming OAM entries
// (docs\render.md): 59% of the game's 8,638 animation frames put more
// than the Loopy's 128 sprite pixels on a scanline.

// An object's own OAM entries disabled when it is hidden (aa_vm.h). The
// port has no OAM entries for objects: LP_AnimDraw draws the live, shown
// ones from the object list every frame, so a hidden object is simply
// not drawn, and there is nothing here to do.
void AaPort_ObjectShown(struct AaObject *obj, int shown)
{
	(void) obj; (void) shown;
}
// OAM entries 41 to 51 are the record screen's seven (sub_0203093C)
// and the eleven sub_0203090C hides: the pop-up's item blocks, which
// ride rec->x and which platform/lp_record.c draws with the panel from
// the same offset. Anything else is still the object pass's, to come.
static int SlotIsTheRecordScreens(unsigned slot)
{
	return slot >= 41u && slot <= 51u;
}

// OAM entries 36 to 40 are the penalty marks (src/aa_state.c,
// PENALTY_FIRST_SLOT): drawn by the view's sprite pass where the DS draws
// them, at the top right. What shows them is the core's, as on the DS:
// sub_0202D16C's two switches, opcode 43's flag and the context's +0x58
// (set by every statement's press target and by the wrong-present
// messages' own `0F 0001`).

// Everything else is an interface sprite, drawn by platform/lp_sprite.c
// from the art the game transferred.
void AaPort_SpriteOam(unsigned slot, unsigned attr0, unsigned attr1,
                      unsigned attr2)
{
	if (SlotIsTheRecordScreens(slot))
		return;
	LP_SpriteOam(slot, attr0, attr1, attr2);
}
void AaPort_HideSprite(unsigned slot)
{
	if (SlotIsTheRecordScreens(slot))
		return;
	LP_SpriteHide(slot);
}
// The script's own sprites (aa_vm.h): the main screen's entries 41-48,
// which the record screens' filter above is not for. The frame draws no
// interface sprite while the record has the view (platform/lp_game.c).
void AaPort_ScriptSprite(unsigned slot, unsigned attr0, unsigned attr1, unsigned attr2)
{
	LP_SpriteOam(slot, attr0, attr1, attr2);
}
void AaPort_ScriptSpriteHide(unsigned slot)
{
	LP_SpriteHide(slot);
}
void AaPort_SpritePlace(unsigned slot, unsigned attr0, unsigned attr1)
{
	(void) slot; (void) attr0; (void) attr1; Trap(LP_TRAP_OBJECT);
}
// Opcode 1A's 62 KB read (sub_02017F44): the strip is in the pack and
// platform/lp_scene.c streams it as the scene's frame does.
void AaPort_SlideGraphics(void) { }
void AaPort_ClearOam(void) { LP_OamHideAll(); LP_SpriteClear(); }

// **Not a trap, and not a no-op either: it is already done.**
//
// sub_020251E8 loads the font and the part's own text, both compressed
// and both keyed by language. On this cartridge the font is baked in
// (tools/aa_font_gen.py, one bit a pixel) and the part's text is the
// **script section** -- tools/aa_scene_gen.py read the very descriptors
// this routine uses, and found them to be the sections the cartridge
// already carries.
//
// Which section is resident and which is being played is the host's.
// sub_020251E8 loads the part's text at the section's set-up, and that
// is what this does: the part's section is opened into the playing slot
// when it is not the one in hand (src/aa_script_data.c keeps its table
// in ROM and a two-chunk window over its body). The harness
// (platform/lp_message.c) opens its section itself and says so with
// LP_PortSectionLoaded. An open that fails is counted.
static unsigned section_loaded = 0xFFFFu;

void LP_PortSectionLoaded(unsigned section)
{
	section_loaded = section;
}

void AaPort_SceneText(unsigned part)
{
	// A part's start (both callers, src/aa_state.c and src/aa_invest.c),
	// or a resume, whose own tag replaces this one.
	LP_StateCrcLater("part");
	LP_WindowTextPalette();         /* its transfer to OBJ palette 0 */
	if (part == section_loaded)
		return;
	if (AaScript_Open(1, part))
		section_loaded = part;
	else
		Trap(LP_TRAP_TRANSFER);
}

// -- the text window and its furniture --------------------------------

// AaPort_NameTag is real, and lives in platform/lp_window.c beside the box
// it sits on: the tags are 37 pieces of art the generator takes from the
// ROM, three rows of six cells at column 0 or 26.
// AaPort_WindowShow, AaPort_WindowClear and AaPort_BoxClear are real, and
// live in platform/lp_window.c: the dialogue box is a nine-patch the port
// lays down under the text.
// AaPort_Arrow is real, and lives in platform/lp_window.c with the box it
// sits on: the advance arrow is the font's own ink, so it costs the
// palette nothing either.

// **Not a trap: a compositing port has nothing to build here.**
//
// sub_02020878 (notes\docs\frame.md) does three things: it clears the text
// layer's tiles with two blank 0x800 uploads, it clears the tilemap buffer,
// and it writes a 32 x 24 map in which cell *n* shows tile *n*. That map is
// the DS's way of making a **tile layer behave like a bitmap**, so that
// writing a glyph's tiles paints it at a fixed place on screen.
//
// The port's text layer is a bitmap already: platform/lp_text.c owns a
// 256 x 48 canvas and composites it, because 256 pixels of dialogue is
// double the Loopy's per-scanline sprite budget and a tile layer cannot
// hold the shape either (notes\docs\render.md). So the identity map has
// nothing to be identical to.
//
// What does survive is the **clear**. The two blank uploads take the
// layer's tiles away, and on the DS the name tag lives in those same tiles
// -- which is why opcode 1C's clear takes the tag down with the box
// (platform/lp_window.c). Both are done here, which is why this no-op has
// a body rather than being empty.
void AaPort_TextLayer(void)
{
	AaPort_TextClear();
	AaPort_NameTag(0, 0);           /* speaker 0 is "no tag" */
}

// -- effects ----------------------------------------------------------

// The shake is the core's: it puts this frame's offsets in `shake_dx` and
// `shake_dy` every frame (src/aa_frame.c), and the backend applies them
// (platform/lp_scene.c, LP_SceneShake). These two only bracket it -- the
// DS remembers where its layers were and puts them back, and the port has
// nothing to remember, because the offset is applied at display time and
// never touches a pixel.
void AaPort_ShakeBegin(void) { }
void AaPort_ShakeEnd(void) { }
// AaPort_Fade and AaPort_Dim are real, and live in platform/lp_fade.c:
// the Loopy has no brightness register, so the fade is done in the
// palette once a frame -- and so, in the same machine, is the dim the
// answer banner darkens the scene with.

// **Not a trap: the port has no registers for this to write.**
//
// sub_02018708 is 37 presets and every one of them writes a **BGxCNT**
// -- the DS's four background-control registers -- into the display
// shadow at 0x020CE23C: +0, +2, +4, +6 are the main engine's BG0..BG3 and
// +0x54, +0x56, +0x58, +0x5A the **sub** engine's. The whole table, and
// how the record's offsets were pinned to the DS's registers, is in
// notes\docs\render.md; every value cases 1-4 can ask for is listed there
// beside the preset that writes it.
//
// A BGxCNT says where a tile layer reads its map and its tiles, at what
// size, at 16 or 256 colours, and at which of four priorities. **The port
// has no tile layers**: the background and the characters composite into
// BM0, the text canvas and the dialogue box composite over them
// (notes\docs\render.md), and the second engine is a screen the Loopy has
// not got. Whether a layer is *shown* is not in these registers either --
// that is DISPCNT, which the core carries as `AaDisplay.flags` and the
// port already reads.
//
// The one field that could ever matter to a compositing port is
// **priority**, because a fixed draw order is what stands in for it. The
// presets do move priorities about -- BG2's runs 0, 1 and 2 across the
// ones cases 1-4 reach -- and which of the port's four things each DS
// layer holds is only **partly** read (BG1 is the text and window layer,
// BG2 and BG3 are the background module's pair and the gavel's). So this
// is a no-op because there is nothing to write it into, **not** because
// the reordering has been shown to be harmless: render.md carries that as
// an Open question with the whole table beside it.
void AaPort_DisplayPreset(unsigned n)
{
	(void) n;
}

// AaPort_GavelLoad, AaPort_GavelClear and AaPort_Overlay are real, and
// live together in platform/lp_layer2.c, because the gavel's burst and
// opcode 46's overlays are **the same layer** -- both go to slot 0x14,
// which is BG2, which is AA_DF_LAYER_2. They draw only while that flag is
// set, which is what lets AaPort_Layer2Clear below be a no-op.

// Opcode 44's two paths, read at sub_0202BC78. `english` is the opcode's
// own argument being non-zero, and that path loads the single 0x1000 block
// **only when globals + 4 is 0** -- Japanese. This port is English, so the
// original loads nothing there and neither does this.
//
// The zero path is three plain transfers (0x800 and 0x800 of tiles to
// 0x3E00 and 0x4600 in slot 0x0F, 0x20 of palette to 0xA0 in slot 0x0E),
// so it belongs to the transfer group and is counted there rather than as
// an effect.
void AaPort_BannerArt(int english)
{
	if (english)
		return;
	Trap(LP_TRAP_TRANSFER);
}

// sub_0204EBC4, read: not an effect either. It picks one of six 0x20-byte
// groups by the part (globals + 0x69) and by opcode 44's argument, and
// queues **four resource loads** through sub_02042FE8 -- a file name, a
// destination and a length each, through the touch screen's own interface
// module's loader (notes\docs\archive.md). So it is art, and the transfer
// group is where it is counted.
void AaPort_BannerReady(unsigned a, unsigned b)
{
	(void) a; (void) b; Trap(LP_TRAP_TRANSFER);
}


// **Not a trap: there is no map to clear.**
//
// Opcode 1F zeroes 21 rows of the map at 0x020D5580 -- the layer the gavel
// uses -- and it clears AA_DF_LAYER_2 in the same breath (src/aa_vm.c,
// Op1F). The port composites, so what that layer shows is decided by the
// flag every frame and by nothing else; emptying a map it does not have
// would be emptying nothing.
//
// This holds only while the gavel is drawn **under the flag**. When
// AaPort_GavelLoad becomes real it has to stay that way, and the comment
// on it says so.
void AaPort_Layer2Clear(void)
{
}

// -- the court record's screen ----------------------------------------
//
// The tilemap surface the record, the pop-up and state 2 share. Whether
// the port scrolls a tilemap or copies is still open (docs\render.md);
// either answers these three.

// **Answered by the offset the core already keeps.** The DS scrolls
// the pop-up's panel through its tilemap a row at a time; the position
// the sprites (and the port's panel) ride is rec->x in the screen
// record, which AaScreen_Slide steps whether or not these are called.
// platform/lp_record.c draws the panel at that x, so the three are
// nothing here. (Game state 2's full-screen panel and the episode
// card's twin slide will want the second buffer: still to come.)
void AaPort_TilemapClear(unsigned buffer) { (void) buffer; }
void AaPort_TilemapScroll(unsigned buffer, int rows) { (void) buffer; (void) rows; }
void AaPort_TilemapRow(unsigned buffer, unsigned row, uint32_t source)
{
	(void) buffer; (void) row; (void) source; Trap(LP_TRAP_TILEMAP);
}
// AaPort_IconLoad, IconBox, IconBoxClear, IconShown, IconCorners: the
// item icon window, platform/lp_icon.c.

// -- opcode 65's three groups of four sprites ----------------------------
//
// Not the strip's controls, whatever the plan once called them: four
// sprites on the **main** screen at y 0x90 (aa_vm.h). Case 1 shows
// group 0 three times in message 0xDF, at Sahwit's breakdown ("I...
// that day... the clock..."), between the {1B 0029} / {1B 0022}
// picture flashes. Group 0 (sub_0202CD98) is OAM entries 30 to 33: a
// 64x64 piece at x, its mirror at x + 0x80, and between them a 32x64
// piece and its mirror, tiles 0x1CE and 0x1DE in palette 4 -- the art
// sub_0202CEE4 transfers to 0xE700 (0xC00 bytes) with its palette to
// 0x80. Group 1 (sub_0202CBDC, art sub_0202CD08's 0x1900
// at 0x01A9B274 to 0xE700, palette 0x01AB1114 to 0x80) is three 64x64
// pieces side by side at (x, y), tiles 0x1CE, 0x1DE, 0x1EE, and a tall
// piece at x + 0xC0, y + 0x10, tile 0x1FE; group 2 (sub_0202CAA4) is
// group 1 mirrored: the tall piece first at x + 0x10 (size 2, flipped)
// and the three 64x64 pieces flipped, tiles 0x1EE, 0x1DE, 0x1CE, at
// x + 0x10 onward. All four entries hidden (attr0 0x200) when off.
#define CONTROL0_ART     0x01A9A674u
#define CONTROL0_ART_LEN 0xC00u
#define CONTROL0_PAL     0x01AB10F4u
#define CONTROL1_ART     0x01A9B274u
#define CONTROL1_ART_LEN 0x1900u
#define CONTROL1_PAL     0x01AB1114u
#define CONTROL_ENTRY    30u

void AaPort_Control(unsigned which, int x, int y, int on)
{
	unsigned yy = (unsigned) y & 0xFFu, xx = (unsigned) x & 0x1FFu, k;

	if (!on) {
		for (k = 0; k < 4u; ++k)
			LP_SpriteHide(CONTROL_ENTRY + k);
		return;
	}
	switch (which) {
	case 0: {
		unsigned y8 = ((unsigned) y + 8u) & 0xFFu;

		LP_SpriteOam(CONTROL_ENTRY, y8, xx + 0xC000u, 0x4DCEu);
		LP_SpriteOam(CONTROL_ENTRY + 1, y8 + 0x8000u, xx + 0xC040u, 0x4DDEu);
		LP_SpriteOam(CONTROL_ENTRY + 2, y8 + 0x8000u, xx + 0xD060u, 0x4DDEu);
		LP_SpriteOam(CONTROL_ENTRY + 3, y8, xx + 0xD080u, 0x4DCEu);
		break;
	}
	case 1:
		for (k = 0; k < 3u; ++k)
			LP_SpriteOam(CONTROL_ENTRY + k, yy, xx + 0xC000u + k * 0x40u,
			             0x4DCEu + k * 0x10u);
		// 0x0202CCC4-0x0202CCD8: x + 0x8000 + (3 << 6), size 2 of the
		// tall shape -- 16x32, as group 2's mirror has it. Read as size
		// 3 (32x64, 0xC0C0) it drew tiles past the piece's own, and the
		// right end of Phoenix's desk was missing (the user, perf9).
		LP_SpriteOam(CONTROL_ENTRY + 3, yy + 0x8010u, xx + 0x80C0u, 0x4DFEu);
		break;
	case 2:
		LP_SpriteOam(CONTROL_ENTRY, yy + 0x8010u, xx + 0x9000u, 0x4DFEu);
		for (k = 0; k < 3u; ++k)
			LP_SpriteOam(CONTROL_ENTRY + 1 + k, yy, xx + 0xD010u + k * 0x40u,
			             0x4DCEu + (2u - k) * 0x10u);
		break;
	default:
		Trap(LP_TRAP_CONTROL);
		break;
	}
}
void AaPort_ControlArt(unsigned which)
{
	int ok;

	if (which == 0)
		ok = LP_SpriteTransfer(CONTROL0_ART, 0xE700u, CONTROL0_ART_LEN, 0x0Fu)
		     && LP_SpriteTransfer(CONTROL0_PAL, 0x80u, 0x20u, 0x0Eu);
	else if (which == 1)
		ok = LP_SpriteTransfer(CONTROL1_ART, 0xE700u, CONTROL1_ART_LEN, 0x0Fu)
		     && LP_SpriteTransfer(CONTROL1_PAL, 0x80u, 0x20u, 0x0Eu);
	else
		ok = 0;
	if (!ok)
		Trap(LP_TRAP_CONTROL);
}

// -- the penalty meter and the save -----------------------------------

// The breaking mark's ten frames (uploaded one at a time on the DS) and
// its spin (the affine words from a sine): the view's sprite pass draws
// an affine entry upright, so the spin has nothing to keep.
// One frame of the mark being taken away into the breaking mark's tile
// (sub_0202CF70, 0x0202D080-0x0202D094): 0x80 bytes from 0x01A8D174 +
// frame * 0x80 to OBJ VRAM 0xE380, which its entry draws from.
void AaPort_PenaltyFrame(unsigned frame)
{
	if (frame < 10u)
		LP_SpriteTransfer(0x01A8D174u + frame * 0x80u, 0xE380u, 0x80u, 0x0Fu);
}
void AaPort_PenaltySpin(void) { }

// sub_02025C24's put-by, at Start: what the question will overwrite
// and No must put back. The port's display is drawn from the core's
// records every frame, so of the DS's four blocks only the text needs
// keeping -- the box's canvas, which the question is typed over
// (platform/lp_text.c). AaPort_RestoreState is state 10's restore.
// At Start the text kept, and where the script stands taken for a
// suspended game (the window may move under the question).
// The suspended game is the game ROM's alone: the bring-up ROMs have
// records of their own (platform/lp_message.c) and no room for these.
#ifdef LP_SCENE_game
#define SUSPEND_MARK()   LP_GameSuspendMark()
#define SUSPEND_WRITE()  LP_GameSuspendWrite()
#define SUSPEND_VALID()  LP_GameSuspendValid()
#define SUSPEND_READ()   LP_GameSuspendRead()
#else
#define SUSPEND_MARK()   ((void) 0)
#define SUSPEND_WRITE()  0
#define SUSPEND_VALID()  0
#define SUSPEND_READ()   0
#endif
void AaPort_SaveState(void) { LP_TextKeep(); SUSPEND_MARK(); }
void AaPort_RestoreState(void) { LP_TextRestore(); }
// The backup's lock (sub_020688AC) and its release (sub_02068850): the
// cartridge's SRAM has no card to share, so neither has anything to do.
void AaPort_SaveLock(void) {}
void AaPort_SaveUnlock(void) {}
// The part's start (game state 13): the backup always "loaded".
int AaPort_SaveLoaded(void) { return 1; }
// A case's closing card (game state 11): the title logo card the pack
// carries (tools/aa_pack_util.py, bake_card), platform/lp_scene.c.
void AaPort_ClosingCard(void) { LP_SceneCard(); }
void AaPort_LogoLevel(unsigned level) { LP_SceneLogoLevel(level); }
// sub_02007580(globals, 0x02273600, 0x2CC): the globals put by for the
// slot to copy. The port's slot takes what it keeps (decision D24)
// straight from the globals when it is written, so there is nothing to
// put by.
void AaPort_SaveGlobals(void) {}

// The touch machine (src/aa_touch.h): what it asks its host to draw,
// and where each answer lives on the Loopy.
//
//   * the piece layouts -> the menus (platform/lp_menu.c): layouts 7
//     and 8 are the Move and Talk screens' rows; the plates in every
//     layout -- Court Record, Back, the pan arrows -- are the strip's
//     labels (decision D12), so AaPort_Piece draws nothing;
//   * the art sets and button sets: the plates' art the strip does not
//     draw, and the button sets are the pad keys the pieces' rows
//     already carry (tools/aa_piece_gen.py);
//   * the highlight -> the frame round the highlighted label
//     (platform/lp_menu.c, platform/lp_cursor.c); the command menu's
//     row marks its plate by ink instead (platform/lp_strip.c);
//   * the Examine cursor -> platform/lp_cursor.c;
//   * the command menu -> platform/lp_strip.c (decision D18);
//   * the touch screen's VRAM backdrop: the strip is not a picture.
//
// None of these traps: each is answered by a surface the port has.

void AaPort_TouchLayout(unsigned layout) { LP_MenuLayout(layout); }
void AaPort_TouchVram(unsigned mode) { (void) mode; }
void AaPort_TouchArt(unsigned set) { (void) set; }

// sub_0203A7DC's look-up in the choice records, through the pack's copy.
unsigned AaPort_ChoiceShape(const AaCtx *ctx, const AaGlobals *g)
{
	int found = AaPack_ChoiceFind(g->section, ctx->message);
	unsigned n = found < 0 ? 2u : AaPack_ChoiceAnswers(found);

	return n > 2u ? n - 2u : 0u;
}
void AaPort_TouchButtons(unsigned set) { (void) set; }
void AaPort_Piece(unsigned n, unsigned kind, int x, int y, int pressed)
{
	(void) n; (void) kind; (void) x; (void) y; (void) pressed;
}

// -- the verdict letters ----------------------------------------------
//
// **The core calls these and no backend answered them**, so any cartridge
// build that links AaState_Run failed to link at all -- which is every
// SCENE= ROM, and was found by building one. The default ROM hid it:
// nothing there reaches AaState_Run, so --gc-sections dropped the calls
// before the linker could miss their targets.
//
// The reading is done and the art is baked -- src/aa_state.c drives the
// letters and the pack carries their table -- so this is a backend that
// has not been written rather than a behaviour that is unknown. It traps,
// like the rest of this file, so a ROM says what it could not draw
// instead of drawing nothing quietly.
// AaPort_VerdictLetter, AaPort_VerdictClear: platform/lp_sprite.c, which
// draws the letters as the affine OBJs they are.

// -- the title and the save (src/aa_title.c; docs\title.md, save.md) ---

// The title's top screen: the Ace Attorney logo is the closing card's
// picture (docs\title.md, state_01's sub-state 3), or nothing.
void AaPort_TitleArt(unsigned art)
{
	if (art == AA_TITLE_ART_LOGO) {
		LP_SceneCard();
	} else {
		// The backdrop goes black and the frame is cleared from it now,
		// in the step: this frame's clear came before the step, and
		// the part's first fade-in frame lit the logo's old pixels.
		AaPort_PictureShow(AA_PICTURE_NONE);
		LP_FbTouchAll();
		LP_FbClear();
	}
}

// The title's reset, this side's share (src/aa_title.c). sub_02018A84
// clears the palettes (0x02018AC0): the banner's dim, left at 0x12 by a
// quit from Start under a choice, darkened the logo and the next case's
// pictures. And a choice's answer screen left up by the same quit kept
// two banks of the cast's and gave the next case's first choice the old
// answers (LP_ChoiceOpen keeps a screen already open).
void AaPort_TitleReset(void)
{
	LP_ChoiceClose();
	AaPort_Dim(0, 0);
	// And from the statics audit (2026-10-26): the question's blank,
	// which the logo's load would take away a few frames on anyway, and
	// a mouse click's choice still pressing its keys.
	AaPort_MenuScreen(0);
	LP_MouseCancel();
	LP_StateCrcArm("title");
}

void AaPort_TitleMenu(unsigned what, unsigned cursor, unsigned count)
{
	if (what != AA_TITLE_MENU_OFF)
		LP_StateCrcFire("title");       /* the title at rest, its menu up */
	LP_StripTitle(what, cursor, count);
}

// **The save** (decision D24, option A): what a section-end save keeps
// -- the part, the progress byte and the 30 places -- in one block of
// the cartridge's SRAM, checked as the DS checks its header (the sum of
// the words after the first, plus 0x927, sub_020282F0). The DS keeps a
// header (the progress, "a save exists") and a slot (a snapshot of the
// whole game, 21,896 bytes); the port's block holds the header's two and
// the slot's part and places, and the DS's writes each fill their half:
// the header's at a section's end and after the question's Yes, the
// slot's after Yes (src/aa_save.c). The port has 8 KB and keeps no
// snapshot, so a save from Start restarts its part (DIFFERENCES.md).
#define SAVE_SUM_SEED 0x927u
#define SAVE_PLACES   0x1Eu
#define SAVE_VERSION  2u                // 1 wrote the slot's half at every section end

typedef struct PortSaveBlock {
	uint32_t sum;
	uint8_t part, progress, version, exists;
	uint8_t place[SAVE_PLACES];
	// sub_020287B4's byte, "it is a suspended game" (decision D24 B):
	// set when a save from Start has written its image beside the
	// slot (platform/lp_game.c). Was padding, so a save made before
	// reads as not suspended.
	uint8_t suspended;
	uint8_t pad1;
} PortSaveBlock;
// The record ends before the suspended image (platform/lp_save.h; the
// image's own end is checked in platform/lp_game.c).
_Static_assert(LP_SAVE_OFF_RECORD + LP_SAVE_BLOCK_HEAD + sizeof(PortSaveBlock)
               <= LP_SAVE_OFF_SUSPEND, "the save record runs into the suspended image");

static uint32_t SaveSum(const PortSaveBlock *b)
{
	const uint8_t *p = (const uint8_t *) b + 4;
	uint32_t sum = SAVE_SUM_SEED;
	unsigned i;

	for (i = 0; i + 4 <= sizeof *b - 4; i += 4)
		sum += (uint32_t) p[i] | (uint32_t) p[i + 1] << 8
		       | (uint32_t) p[i + 2] << 16 | (uint32_t) p[i + 3] << 24;
	return sum;
}

static int SaveLoad(PortSaveBlock *b)
{
	if (!LP_SaveRead(LP_SAVE_OFF_RECORD, b, (uint16_t) sizeof *b))
		return 0;
	return b->version == SAVE_VERSION && b->sum == SaveSum(b);
}

// The block as it stands, or a fresh one; and written back.
static void SaveBase(PortSaveBlock *b)
{
	if (!SaveLoad(b))
		memset(b, 0, sizeof *b);
}

static void SaveStore(PortSaveBlock *b)
{
	b->version = SAVE_VERSION;
	b->sum = SaveSum(b);
	LP_SaveWrite(LP_SAVE_OFF_RECORD, b, (uint16_t) sizeof *b);
}

// sub_02028634: the header -- the progress byte, raised to the game's and
// never lowered (0x02028670, `strblo`).
int AaPort_SaveWriteHeader(const AaGlobals *g)
{
	PortSaveBlock b;

	SaveBase(&b);
	if (b.progress < g->progress)
		b.progress = g->progress;
	SaveStore(&b);
	return 1;
}

// sub_0202859C and sub_020287FC(1): the slot -- the part the player
// continues from, the places as the section's end left them (its copy
// at +0x2AA, the half state3_sub2 filled) -- and "a save exists"; and
// from Start (sub_020287B4(1)) the suspended game's image beside it,
// the flag set only once the image is whole (decision D24 B).
int AaPort_SaveWriteSlot(const AaGlobals *g, unsigned suspended)
{
	PortSaveBlock b;
	unsigned i;

	SaveBase(&b);
	// The flag down first, so an image torn by a power cut is never
	// taken for the one the flag was set for.
	if (b.suspended) {
		b.suspended = 0;
		SaveStore(&b);
	}
	b.suspended = (uint8_t) (suspended ? SUSPEND_WRITE() : 0);
	b.exists = 1;
	b.part = g->section;
	for (i = 0; i < SAVE_PLACES && SAVE_PLACES + i < AA_PLACES; ++i)
		b.place[i] = g->place[SAVE_PLACES + i];
	SaveStore(&b);
	return 1;
}

// sub_02028748, the header zeroed: the checksum fails and the cartridge
// reads as fresh, as the DS's does. The slots (sub_020286EC) are in the
// same block, so the header's zeroing has taken them too.
int AaPort_SaveEraseHeader(void)
{
	PortSaveBlock b;

	memset(&b, 0, sizeof b);
	LP_SaveWrite(LP_SAVE_OFF_RECORD, &b, (uint16_t) sizeof b);
	return 1;
}

int AaPort_SaveEraseSlot(unsigned n)
{
	(void) n;
	return 1;
}

// **The port's settings** (the title's Settings, src/aa_settings.h): one
// byte of its own block, as AaSettings_Byte packs them. Apart from the
// DS's record, so the erase prompt, which clears that, leaves them.
void AaPort_SettingsSave(void)
{
	uint8_t s = (uint8_t) AaSettings_Byte();

	LP_SaveWrite(LP_SAVE_OFF_SETTINGS, &s, 1);
}

void LP_SettingsLoad(void)
{
	uint8_t s;

	if (LP_SaveRead(LP_SAVE_OFF_SETTINGS, &s, 1))
		AaSettings_FromByte(s);
}

int AaPort_SaveHeader(uint8_t *progress)
{
	PortSaveBlock b;

	if (!SaveLoad(&b))
		return 0;
	*progress = b.progress;
	return 1;
}

int AaPort_SaveExists(void)
{
	PortSaveBlock b;

	return SaveLoad(&b) && b.exists;
}

int AaPort_SaveRead(unsigned *part, uint8_t *progress)
{
	PortSaveBlock b;

	if (!SaveLoad(&b) || !b.exists)
		return -1;
	*part = b.part;
	*progress = b.progress;
	return 1;
}

void AaPort_SavePlaces(AaGlobals *g)
{
	PortSaveBlock b;
	unsigned i;

	if (!SaveLoad(&b) || !b.exists)
		return;
	// 0x022738AA, the section end's copy, to both halves (+0x28C and
	// +0x2AA), as the DS's Continue does.
	for (i = 0; i < SAVE_PLACES && SAVE_PLACES + i < AA_PLACES; ++i) {
		g->place[i] = b.place[i];
		g->place[SAVE_PLACES + i] = b.place[i];
	}
}

// sub_02028798: the slot holds a suspended game this build can read back.
int AaPort_SaveSuspended(void)
{
	PortSaveBlock b;

	return SaveLoad(&b) && b.exists && b.suspended && SUSPEND_VALID();
}

// State 13's sub-state 8: the records back from the suspended game.
int AaPort_SuspendRead(AaCtx *ctx, AaGlobals *g)
{
	(void) ctx;
	(void) g;
	return AaPort_SaveSuspended() && SUSPEND_READ();
}
