// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Steering the game's screens from the pad (src/aa_drive.h). Moved out
// of host/walk_inv.c on 2026-09-28 so the route player (src/aa_route.c)
// steers exactly as the walker does; the walker calls these now.

#include <string.h>

#include "aa_drive.h"
#include "aa_gen/aa_xexam_gen.h"

int AaDrive_SpotPoint(const AaGlobals *g, const AaSpot *s, int *sx_out, int *sy_out)
{
	int cx = (s->x[0] + s->x[1] + s->x[2] + s->x[3]) / 4;
	int cy = (s->y[0] + s->y[1] + s->y[2] + s->y[3]) / 4;
	// The view's scroll both ways, as sub_020353D8 adds it.
	int scroll = g->scene->scroll_x, scroll_y = g->scene->scroll_y;
	int seen_on_screen = 0;
	unsigned k;

	for (k = 0; k < 5u; ++k) {
		int px = k == 0 ? cx : cx + (s->x[k - 1] - cx) / 2;
		int py = k == 0 ? cy : cy + (s->y[k - 1] - cy) / 2;
		int sx = px - scroll, sy = py - scroll_y;

		if (sx < AA_DRIVE_CUR_MIN_X || sx > AA_DRIVE_CUR_MAX_X
		    || sy < AA_DRIVE_CUR_MIN_Y || sy > AA_DRIVE_CUR_MAX_Y)
			continue;
		seen_on_screen = 1;
		// Judged by the message an examine there would play, which
		// is what the player gets: the conditional records (kind
		// 0xFD) win over the plain ones whatever the table order,
		// so a small hotspot inside a large one is reachable when
		// its condition holds (sub_020353D8's two passes).
		if (AaSpot_Message(g, scroll, scroll_y, sx, sy) == s->message) {
			*sx_out = sx;
			*sy_out = sy;
			return 1;
		}
	}
	return seen_on_screen ? 0 : -1;
}

int AaDrive_EvidenceIndex(const AaGlobals *g, unsigned item)
{
	unsigned k;

	for (k = 0; k < g->screen->evidence_count && k < AA_RECORD_SLOTS; ++k)
		if (g->screen->evidence[k] == item)
			return (int) k;
	return -1;
}

unsigned AaDrive_RecordKey(unsigned cur, unsigned want)
{
	unsigned cp = cur % 8u, wp = want % 8u;

	if (want / 8u > cur / 8u)
		return AA_KEY_RIGHT;
	if (want / 8u < cur / 8u)
		return AA_KEY_LEFT;
	if ((wp & 3u) != (cp & 3u))
		return (wp & 3u) > (cp & 3u) ? AA_KEY_RIGHT : AA_KEY_LEFT;
	return (wp >> 2) > (cp >> 2) ? AA_KEY_DOWN : AA_KEY_UP;
}

int AaDrive_XexamHit(const AaGlobals *g, const int16_t *qx, const int16_t *qy,
                     int px, int py)
{
	AaSpot quad;
	int x = g->scene->scroll_x + px - 8, y = g->scene->scroll_y + py - 8;
	int w = 0x10, h = 0x10, i;

	memset(&quad, 0, sizeof quad);
	for (i = 0; i < 4; ++i) {
		quad.x[i] = qx[i];
		quad.y[i] = qy[i];
	}
	if (x < 0) {
		w = 8 - x;
		x = 0;
	}
	if (y < 0) {
		h = 8 - y;
		y = 0;
	}
	return AaSpot_BoxIn(&quad, x, y, w, h);
}

int AaDrive_XexamSpot(const AaGlobals *g, unsigned row, unsigned k, int *x, int *y)
{
	const AaXexamRow *r = &aa_xexam_rows[row < AA_XEXAM_ROWS ? row : 0u];
	const int16_t *qx = k == 0 ? r->ax : r->bx, *qy = k == 0 ? r->ay : r->by;
	int gx, gy;

	if (k < 2) {
		*x = (qx[0] + qx[1] + qx[2] + qx[3]) / 4 - g->scene->scroll_x;
		*y = (qy[0] + qy[1] + qy[2] + qy[3]) / 4 - g->scene->scroll_y;
		return 0;
	}
	for (gy = 0x28; gy < 0xA8; gy += 0x20)
		for (gx = 0x10; gx < 0xF8; gx += 0x20)
			if (!AaDrive_XexamHit(g, r->ax, r->ay, gx, gy)
			    && !AaDrive_XexamHit(g, r->bx, r->by, gx, gy)) {
				*x = gx;
				*y = gy;
				return 0;
			}
	return -1;
}

unsigned AaDrive_Steer(int cx, int cy, int tx, int ty)
{
	unsigned key = 0;

	if (cx < tx - 2)
		key |= AA_KEY_RIGHT;
	else if (cx > tx + 2)
		key |= AA_KEY_LEFT;
	if (cy < ty - 2)
		key |= AA_KEY_DOWN;
	else if (cy > ty + 2)
		key |= AA_KEY_UP;
	return key;
}
