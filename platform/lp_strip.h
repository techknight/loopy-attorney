// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The status strip (platform/lp_strip.c): lines 192-223, which the DS
// does not have. It shows only what the touch screen's functions expose
// in the current mode, and decision D12 settles the layout.

#ifndef __LP_STRIP_H__
#define __LP_STRIP_H__

struct AaCtx;
struct AaGlobals;

// Draw this frame's strip. After the strip's background is laid down and
// before LP_VideoPresent(), like any other writer.
void LP_StripDraw(const struct AaCtx *ctx, const struct AaGlobals *g);

unsigned LP_StripDraws(void);
// A word on the second row's right half (a bring-up readout).
void LP_StripDebug(const char *s);
// The title's Settings screen, its list in the view (when it is up).
void LP_SettingsDraw(const struct AaGlobals *g);

// The title's plates as words (AaPort_TitleMenu, src/aa_title.h).
void LP_StripTitle(unsigned what, unsigned cursor, unsigned count);
// The title menu on show (AA_TITLE_MENU_*, without the blink bit).
unsigned LP_StripTitleWhat(void);

// One of the font's glyphs at (x, y) in one palette entry, clipped; the
// caller declares what it touched. The court record's descriptions use it
// (platform/lp_record.c).
void LP_StripGlyph(unsigned glyph, int x, int y, unsigned ink);
// LP_LOADING_HINT's word (platform/lp_scene.c): "Loading..." on the
// strip's second row, over its own background, for the present before a
// long unpack. The next frame's strip paints over it.
void LP_StripLoading(void);

#endif
