// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// AaPort_ for the host harness: see port.h.

#include <string.h>

#include "aa_vm.h"
#include "port.h"

PortTrace port_trace;

void Port_Reset(void)
{
	memset(&port_trace, 0, sizeof port_trace);
}

void AaPort_Glyph(unsigned glyph, unsigned pen_x, unsigned line, unsigned colour,
                  unsigned centre_mode)
{
	if (port_trace.glyphs < PORT_TRACE_MAX) {
		PortGlyph *g = &port_trace.glyph[port_trace.glyphs];

		g->glyph = glyph;
		g->pen_x = pen_x;
		g->line = line;
		g->colour = colour;
		g->centre_mode = centre_mode;
	}
	port_trace.glyphs++;
}

void AaPort_Effect(unsigned id)
{
	if (port_trace.effects < PORT_TRACE_MAX)
		port_trace.effect[port_trace.effects] = id;
	port_trace.effects++;
}

void AaPort_TextClear(void)
{
	port_trace.text_clears++;
}

void AaPort_CharacterAnimation(unsigned slot)
{
	port_trace.animations++;
	port_trace.last_animation = slot;
}

void AaPort_Arrow(unsigned x, unsigned y)
{
	port_trace.arrows++;
	port_trace.arrow_x = x;
	port_trace.arrow_y = y;
}
