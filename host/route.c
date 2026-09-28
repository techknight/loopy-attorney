// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// aahost route RESIDENT SECTION CASE [FILE]: play a baked route (the
// steps tools/aa_route_gen.py wrote for case CASE, 1-4, to
// build/route/case<CASE>.route -- the same rows it bakes into
// src/aa_gen/aa_route_gen.h) through the walker's frame with the route
// player (src/aa_route.c) on the pad, and report where it got to: the
// case's closing card, or where it parked. SECTION is the case's first
// part's dump (00, 01, 05 or 11). Every step taken, skipped or noted is
// a `route:` line; the walker's own report follows.
//
// A route file's line is `K sec room a key b x y` with K one of
// C X T M P L R Q E (host/walk_route.c's letters); `#` starts a comment.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aa_route.h"
#include "walk.h"

static int Kind(int c)
{
	switch (c) {
	case 'C': return AA_RT_CHOICE;
	case 'X': return AA_RT_EXAMINE;
	case 'T': return AA_RT_TALK;
	case 'M': return AA_RT_MOVE;
	case 'P': return AA_RT_PRESENT;
	case 'L': return AA_RT_PRESS;
	case 'R': return AA_RT_XPRESENT;
	case 'Q': return AA_RT_PROMPT;
	case 'E': return AA_RT_XEXAM;
	default: return 0;
	}
}

static AaRouteStep *LoadRoute(const char *path, unsigned *count)
{
	FILE *fh = fopen(path, "r");
	AaRouteStep *steps;
	unsigned n = 0, cap = 256;
	char line[256];

	if (!fh) {
		fprintf(stderr, "route: cannot open %s\n", path);
		return 0;
	}
	steps = malloc(cap * sizeof *steps);
	while (steps && fgets(line, sizeof line, fh)) {
		unsigned sec, room, a, key, b;
		int x, y, kind;
		char k;

		if (line[0] == '#' || line[0] == '\n' || line[0] == 0)
			continue;
		if (sscanf(line, " %c %u %u %u %u %u %d %d", &k, &sec, &room, &a, &key, &b, &x, &y) != 8
		    || (kind = Kind(k)) == 0) {
			fprintf(stderr, "route: %s: line %u is not a step: %s", path, n + 1, line);
			continue;
		}
		if (n >= cap) {
			AaRouteStep *more = realloc(steps, cap * 2u * sizeof *steps);

			if (!more)
				break;
			steps = more;
			cap *= 2u;
		}
		if (n >= AA_ROUTE_MAX_STEPS) {
			fprintf(stderr, "route: %s: more than %u steps; the rest dropped\n",
			        path, (unsigned) AA_ROUTE_MAX_STEPS);
			break;
		}
		steps[n].kind = (uint8_t) kind;
		steps[n].section = (uint8_t) sec;
		steps[n].room = (uint8_t) room;
		steps[n].a = (uint8_t) a;
		steps[n].key = (uint16_t) key;
		steps[n].b = (uint16_t) b;
		steps[n].x = (int16_t) x;
		steps[n].y = (int16_t) y;
		n++;
	}
	fclose(fh);
	*count = n;
	return steps;
}

int Route(const char *resident_path, const char *section_path, unsigned case_number,
          const char *route_path)
{
	char path[256];
	AaRouteStep *steps;
	unsigned count, section = 0;
	const char *name;
	int rc;

	if (case_number < 1u || case_number > 4u) {
		fprintf(stderr, "route: the case is 1 to 4\n");
		return 2;
	}
	if (!route_path) {
		snprintf(path, sizeof path, "build/route/case%u.route", case_number);
		route_path = path;
	}
	steps = LoadRoute(route_path, &count);
	if (!steps)
		return 1;
	// The section number from the file's name, as Walk() reads it: an
	// odd one is an investigation, walked for real from game state 4.
	name = strrchr(section_path, '/');
	{
		const char *b = strrchr(section_path, '\\');

		if (b > name)
			name = b;
	}
	name = name ? name + 1 : section_path;
	if (name[0] >= '0' && name[0] <= '9' && name[1] >= '0' && name[1] <= '9')
		section = (unsigned) ((name[0] - '0') * 10 + (name[1] - '0'));
	printf("route: case %u from %s: %u steps\n", case_number, route_path, count);
	Walk_UseRoute(steps, count, case_number - 1u);
	rc = Walk(resident_path, section_path, 0x80u, (section & 1u) ? section : 0u);
	free(steps);
	return rc;
}
