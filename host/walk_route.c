// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// WALK_ROUTE=<file> in the environment: every decision the walker makes
// (host/walk_inv.c) is appended to <file>, one line each, machine
// readable, with a digest of the story's state beside it. It is the raw
// material of the route player: tools/aa_route_gen.py prunes the sweep
// to the actions that moved the story and bakes them for the Loopy
// build (src/aa_route.c). Nothing here changes what the walk does or
// prints, so the golden hashes are untouched.
//
// A line: `K sec room a key b x y | seen digest`
//
//   K     C choice (a the branch, key the message, b the branch count)
//         X examine (a the hotspot's index, key its message, b the
//           table, x y the cursor's point in the picture's coordinates)
//         T talk (a the topic, key its message, b the record)
//         M move (a the exit slot, b the place)
//         P present (key the character, b the item)
//         L press (key the statement)
//         R present at a statement (key the statement, b the item)
//         Q the record opened by opcode 21 (key the message, b the item)
//         E evidence examine (a the spot: 0 quad a, 1 quad b, 2 a miss;
//           b the row)
//         Y a penalty was taken (a the frame)
//         S a section loaded; Z the case's closing card
//   seen  how many distinct messages the walk has entered so far
//   digest  a hash of the record's items, the flag groups, the talk
//         table and the room table: the story's state, as far as a
//         decision could move it

#include <stdio.h>
#include <string.h>

#include "aa_vm.h"
#include "walk.h"

static FILE *route_fh;

void WalkRoute_Open(const char *path)
{
	if (route_fh)
		fclose(route_fh);
	route_fh = 0;
	if (path && *path) {
		route_fh = fopen(path, "w");
		if (!route_fh)
			fprintf(stderr, "walk: cannot write %s\n", path);
	}
}

void WalkRoute_Close(void)
{
	if (route_fh)
		fclose(route_fh);
	route_fh = 0;
}

int WalkRoute_On(void)
{
	return route_fh != 0;
}

static uint32_t Fnv(uint32_t h, const void *p, size_t n)
{
	const uint8_t *b = (const uint8_t *) p;

	while (n--)
		h = (h ^ *b++) * 0x01000193u;
	return h;
}

// The story's state: what an action can change that a later decision
// depends on. Not the read-message bits (every message moves them) and
// not the place marks (every first visit moves them).
static uint32_t Digest(const AaGlobals *g)
{
	uint32_t h = 0x811C9DC5u;

	h = Fnv(h, &g->screen->evidence_count, 1);
	h = Fnv(h, g->screen->evidence, g->screen->evidence_count < AA_RECORD_SLOTS
	                                 ? g->screen->evidence_count : AA_RECORD_SLOTS);
	h = Fnv(h, &g->screen->profile_count, 1);
	h = Fnv(h, g->screen->profile, g->screen->profile_count < AA_RECORD_SLOTS
	                                ? g->screen->profile_count : AA_RECORD_SLOTS);
	h = Fnv(h, g->flags0, sizeof g->flags0);
	h = Fnv(h, &g->flags1, sizeof g->flags1);
	h = Fnv(h, g->flags2, sizeof g->flags2);
	h = Fnv(h, g->flags3, sizeof g->flags3);
	h = Fnv(h, g->scene->talk, sizeof g->scene->talk);
	h = Fnv(h, g->room, sizeof g->room);
	h = Fnv(h, &g->section, 1);
	h = Fnv(h, &g->progress, 1);
	return h;
}

void WalkRoute_Line(const AaGlobals *g, char kind, unsigned room, unsigned a,
                    unsigned key, unsigned b, int x, int y)
{
	if (!route_fh)
		return;
	fprintf(route_fh, "%c %u %u %u %u %u %d %d | %u %08lX\n", kind,
	        (unsigned) g->section, room, a, key, b, x, y, Walk_MessagesSeen(),
	        (unsigned long) Digest(g));
}
