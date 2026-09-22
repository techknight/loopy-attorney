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

// Clear one 16-pixel line of the canvas.
void LP_TextClearLine(unsigned line);

// Composite the canvas into the frame, index 0 transparent. Between
// LP_FbClear() and LP_VideoPresent(), like any other writer.
void LP_TextBlit(void);

// The original's pen advance for a glyph (docs\text.md).
unsigned LP_TextAdvance(unsigned glyph);

#endif
