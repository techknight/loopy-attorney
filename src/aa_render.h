// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the game asks of the screen (M4). Every call here answers something
// the original does, and the reading behind each is in notes/docs/render.md
// with its routine; nothing here is a design the port invented.
//
// These are the eight that stand between the states already traced and
// their transcription: state 3's sub-states 0 and 2, state 7, state 8 and
// state 2 all wait on this header and nothing else.

#ifndef __AA_RENDER_H__
#define __AA_RENDER_H__

#include <stdint.h>

// sub_02019878(source, destination, length, slot): the one call that moves
// nearly all of the game's art.
//
// **`source` is an offset into /data.bin**, not into the ROM image. Worth
// the emphasis: reading it as a ROM offset renders convincing noise, which
// is how the first attempt at game state 9's verdict art went.
//
// The slots the original uses, and what it puts in them:
//
//   0x0E  sprite palettes (0x20 bytes)      0x12  tiles at a scene's start
//   0x0F  sprite tiles (0x80 .. 0x1000)     0x14  tiles (0x2E0, 0x460)
//   0x11  a palette
//
// Which VRAM each slot becomes is the port's to choose; nothing in the
// game needs to know.
void AaPort_Transfer(uint32_t source, unsigned dest, unsigned len,
                     unsigned slot);

// sub_020197F0: the same, from data already in RAM. Game state 8's pop-up
// sends its decompressed picture this way.
void AaPort_TransferRam(const void *src, unsigned dest, unsigned len,
                        unsigned slot);

// A /data.bin block that is **compressed**, unpacked on the way in. The
// original does it in two steps -- copy the packed block out, hand it to
// sub_020076B8 with a buffer, upload the result -- and the buffer is the
// host's business, not the game's. An item's picture is the one caller:
// 107 of them, each unpacking to exactly 0x1000 (tools/aa_item_gen.py
// checks every one).
void AaPort_TransferPacked(uint32_t source, unsigned packed_len,
                           unsigned dest, unsigned unpacked_len,
                           unsigned slot);

// The tilemap surface. Three buffers in the original -- 0x020D5580,
// 0x020D5680, 0x020D6580 -- and three states want them: the court record
// (7), the "added to the court record" pop-up (8) and state 2. They share
// the buffers and two of the slots, so this is bought once for all three.
//
// The original scrolls because the DS has a tilemap; a blit may suit the
// Loopy better. Either answers these three, and the choice is a
// performance question for the console rather than a correctness one.
void AaPort_TilemapClear(unsigned buffer);
// `rows` counts **eight-pixel shifts**, not tilemap rows: +1 is one
// shift, -1 one the other way. Each shift moves a twelve-row window,
// in rows of 0x44 and 0x42 bytes, with a row index wrapping over 0x21 --
// all of which is the host's business, not the caller's.
void AaPort_TilemapScroll(unsigned buffer, int rows);
// A fresh row from the ARM9's own tables (0x020A6D38, 0x020A7068).
void AaPort_TilemapRow(unsigned buffer, unsigned row, uint32_t source);
// Game state 2's sub-state 1 (state_02, 0x02036410): the game over's two
// doors, `columns` tile columns of each in from the screen's edges
// (0 .. 16), written into the cleared map of the first buffer from the
// ARM9's twelve-by-sixteen door map (tools/aa_game_over_gen.py): the
// left door's last `columns` columns at the left edge, the right door
// its mirror at the right, the twelve rows twice down the screen. At 16
// they meet.
void AaPort_GameOverDoors(unsigned columns);

// sub_0201EC30 / sub_0201E164 on the scene record: the background a scene
// is set up with (state3_sub0).
void AaPort_Background(unsigned picture);

// sub_02017E54(kind, ...): the screen fade. **Kind 1 fades in, kind 2
// out** (state 3 sub-state 0 against state 12).
//
// The second screen's fade (sub_02017AA8, counter globals + 0x4E) is NOT
// here, because the port has one screen. **Game state 12 waits on both
// counters before it goes on**, so its transcription must wait on this one
// alone or hang for ever, and DIFFERENCES.md carries the entry.
void AaPort_Fade(unsigned kind, unsigned layers);

// sub_02018708(n): one of 37 display-register presets, each writing one or
// two constants into the shadow at 0x020CE23C. The dispatch is a jump
// table (`cmp r0, #0x24`, `addls pc, pc, r0 lsl #2`), not a switch the
// decompiler might have grouped wrongly.
//
// **Read in full** (notes\docs\render.md): every one of the 37 writes a
// BGxCNT and nothing else -- +0, +2, +4, +6 are the main engine's
// BG0..BG3 control registers and +0x54..+0x5A the sub engine's. None of
// them touches a field `AaDisplay` carries, because `AaDisplay` holds the
// scroll, blend and brightness registers and these are the layer
// configuration.
void AaPort_DisplayPreset(unsigned n);

// sub_020251E8: the font and **the part's own text**, which state3_sub0
// loads through descriptors keyed by language. Both are the host's: the
// font is baked into the cartridge (tools/aa_font_gen.py) and "the part's
// text" is the script section, whose two buffers are cut to the very
// sizes tools/aa_scene_gen.py reads out of those descriptors. Where a
// section lives, and whether it is already unpacked, is the host's
// business and no part of the game's.
void AaPort_SceneText(unsigned part);

// sub_02018694(0x020D0054): every one of the **128** OAM entries hidden,
// which is how a scene starts -- with a clean shadow, putting back only
// what it wants.
void AaPort_ClearOam(void);

// sub_02020878's tilemap: 32 x 24 cells, each holding `(row * 0x20 + col)
// | 0x2000`, so cell n shows tile n. That is what lets a tile layer
// behave like a bitmap, and it is what the glyph drawing in docs/text.md
// writes into. The two blank uploads around it are the layer's tiles
// being cleared.
void AaPort_TextLayer(void);

#endif
