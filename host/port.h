// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The harness's side of the AaPort_ calls (src/aa_vm.h): nothing is drawn or
// played, everything is recorded, so a test or a trace can look at it.

#ifndef __HOST_PORT_H__
#define __HOST_PORT_H__

#define PORT_TRACE_MAX 256

typedef struct PortGlyph {
	unsigned glyph, pen_x, line, colour, centre_mode;
} PortGlyph;

typedef struct PortTrace {
	unsigned glyphs;                        // calls, even past the log's end
	PortGlyph glyph[PORT_TRACE_MAX];
	unsigned effects;
	unsigned effect[PORT_TRACE_MAX];
	unsigned text_clears;
	unsigned animations;
	unsigned last_animation;
	unsigned arrows;
	unsigned arrow_x, arrow_y;
} PortTrace;

extern PortTrace port_trace;

void Port_Reset(void);

#endif
