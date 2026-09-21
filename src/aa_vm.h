// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The script interpreter's state, shared by aa_vm.c (the opcodes) and
// aa_text.c (the glyph path). The fields are the ones the original keeps in
// its script context; each is commented with its offset there so a handler
// can be checked against the routine it was transcribed from. Addresses are
// in the USA ROM's ARM9.
//
// Nothing here touches hardware. What the interpreter asks of the outside
// (draw a glyph, play an effect) goes through the AaPort_ functions at the
// bottom, which the Loopy platform and the host harness each implement.

#ifndef __AA_VM_H__
#define __AA_VM_H__

#include <stdint.h>

// Context flags (the word at +0x00).
#define AA_CF_FIXED_SPEED  0x00000004u  // fast-forward has no effect on this text
#define AA_CF_HALTED       0x00000008u  // set by the halt opcodes on their first frame
#define AA_CF_SKIP_OK      0x00000800u  // fast-forward allowed: the message was read before
#define AA_CF_SKIPPING     0x00002000u  // fast-forward is being held
#define AA_CF_GLYPH_SEEN   0x00008000u  // a glyph has been handled since the last opcode change
#define AA_CF_RUN_IN_FADE  0x00010000u  // the script runs on while a screen fade does
#define AA_CF_NO_MARK      0x00040000u  // do not mark the message being left as read

// The pad as the original keeps it at 0x020CDEDC: held, then newly pressed.
#define AA_KEY_A 0x0001u
#define AA_KEY_B 0x0002u

typedef struct AaPad {
	uint16_t held;
	uint16_t pressed;
} AaPad;

#define AA_LINE_GLYPHS 32               // sub_020245B8 draws nothing past this column
#define AA_GLYPH_SPACE 0xFFu            // drawn, but never blips

typedef struct AaCtx {
	uint32_t flags;                 // +0x00
	const uint16_t *pc;             // +0x0C  the script pointer
	const uint16_t *msg;            // +0x10  start of the current message
	uint16_t token;                 // +0x14  current token; the glyph number once 0x80 is taken off
	uint16_t last_op;               // +0x16  the opcode sub_020249B0 last saw
	uint16_t prev_token;            // +0x18
	uint16_t scratch;               // +0x1C  per-opcode counter, zeroed when the opcode changes
	uint16_t scratch_saved;         // +0x1E
	uint16_t column;                // +0x20  glyphs on this line so far
	uint16_t pen_x;                 // +0x24
	uint16_t line;                  // +0x26
	uint8_t second_screen;          // +0x2C  non-zero in the touch screen's context (not ported)
	uint8_t window_shown;           // +0x2D
	uint8_t blip_hold;              // +0x32
	uint8_t voice;                  // +0x33  0, 1, 2
	int16_t margin;                 // +0x44  the centring look-ahead's margin
	uint16_t message;               // +0x4A
	uint16_t next_message;          // +0x4C  where the go-to-next opcode goes
	uint8_t colour;                 // +0x50  0..3
	uint8_t speed;                  // +0x51  frames per glyph, before the English table
	uint8_t wait;                   // +0x53  frames waited for the current glyph
	uint8_t centre;                 // +0x5B  low nibble: 0 off, 1 each line, 2 one centred line
	uint8_t dirty_lines;            // +0x5D
	uint8_t speaker;                // +0x60
	uint8_t mode_hi;                // +0x72  high nibble 1: fast-forward input ignored
	uint32_t flags2;                // +0x390 bit 2: no blips
} AaCtx;

#define AA_CF2_NO_BLIPS 0x00000004u

// The few globals (0x020CEB08) the glyph path reads.
typedef struct AaGlobals {
	uint16_t fade_kind;             // +0x46  non-zero while a screen fade runs
	uint8_t section;                // +0x69
} AaGlobals;

// aa_text.c ----------------------------------------------------------------

// The glyph branch of sub_020249E8 for the token at ctx->pc (>= 0x80).
// Returns 1 when this frame's run is over (waiting, or a glyph was typed at a
// non-zero delay), 0 when the interpreter should go on to the next token.
int AaText_Glyph(AaCtx *ctx, const AaGlobals *g, const AaPad *pad);

// sub_02024874: set pen_x so the line starting at ctx->pc is centred.
void AaText_CentreLine(AaCtx *ctx);

// The delay in frames the glyph path would use now (after the English table
// and fast-forward), without changing anything. For tests and traces.
unsigned AaText_Delay(const AaCtx *ctx);

// What the core asks of its host -------------------------------------------

// sub_020245B8: draw glyph at (pen_x, line) in colour 0..3.
void AaPort_Glyph(unsigned glyph, unsigned pen_x, unsigned line, unsigned colour,
                  unsigned centre_mode);
// sub_020258F4: play a sound effect by the game's number.
void AaPort_Effect(unsigned id);

#endif
