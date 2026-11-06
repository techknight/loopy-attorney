// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The text canvas (platform/lp_text.c). AaPort_Glyph, AaPort_TextClear
// and AaPort_TextPlace are declared with the rest of the port interface
// in src/aa_vm.h; what is here is the Loopy's own half -- showing the
// canvas, and the pen advance the caller needs to walk a line.

#ifndef __LP_TEXT_H__
#define __LP_TEXT_H__

// How many times AaPort_Glyph has been called.
unsigned LP_TextGlyphs(void);
// How many times the canvas has been cleared.
unsigned LP_TextClears(void);
// Glyphs refused for being off the canvas, and where the canvas sits.
unsigned LP_TextDropped(void);
unsigned LP_TextPainted(void);
unsigned LP_TextLastGlyph(void);
unsigned LP_TextLastInk(void);

// Sample the counters at the end of a VM step.
void LP_TextMark(void);
// Bracket a VM step: calls and ink inside it, by difference.
void LP_TextStepBegin(void);
void LP_TextStepEnd(void);
unsigned LP_TextVmCalls(void);
unsigned LP_TextVmInk(void);
unsigned LP_TextVmSeen(void);
unsigned LP_TextVmPainted(void);
unsigned LP_TextVmGlyphs(void);
unsigned LP_TextVmLast(void);
unsigned LP_TextWhereY(void);

// Clear one 16-pixel line of the canvas.
void LP_TextClearLine(unsigned line);

// Composite the canvas into the frame, index 0 transparent. Between
// LP_FbClear() and LP_VideoPresent(), like any other writer.
void LP_TextBlit(void);
// The canvas put by and put back (the save question from Start).
void LP_TextKeep(void);
void LP_TextRestore(void);
// The kept text for a suspended game: the packed canvas (writable, to
// read a saved one back into) and where it sat.
uint8_t *LP_TextKeptBuffer(unsigned *size);
// Its size, a constant (the 256 x 48 canvas at four bits a pixel), for the
// suspended image's sum (platform/lp_game.c).
#define LP_TEXT_KEPT_BYTES (256u * 48u / 2u)
void LP_TextKeptWhere(unsigned *x, unsigned *y, int *dy);
void LP_TextKeptPut(unsigned x, unsigned y, int dy);

// The text layer's scroll, in screen rows: the window's slide moves the
// box and the text together on the DS, because there they are one layer.
void LP_TextScroll(int dy);

// The original's pen advance for a glyph (docs\text.md).
unsigned LP_TextAdvance(unsigned glyph);

#endif
