// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The investigation's per-section code (aa_section.h): the baked trees
// run, and the A routines' copies.

#include <string.h>

#include "aa_section.h"
#include "aa_anim.h"
#include "aa_sound.h"
#include "aa_spot.h"
#include "aa_gen/aa_room_gen.h"
#include "aa_gen/aa_section_gen.h"

#define ROOM_PAD 0xFFu                  // bytes 1..3 of every real record

int AaSection_Enter(AaGlobals *g, unsigned section)
{
	const AaRoomSection *s;
	const AaTalkSection *t;
	unsigned i;

	if (section >= AA_ROOM_SECTIONS)
		return 0;
	s = &aa_room_sections[section];
	t = &aa_talk_sections[section];
	if (s->count == 0 || s->count > AA_ROOM_RECORDS
	    || t->count > AA_TALK_RECORDS)
		return 0;
	// sub_02007498(<rooms>, globals + 0x108, count * 8): the record is
	// the scene, 0xFF thrice, and the four exits. An empty slot is
	// all zero in the ROM and is left all zero here.
	memset(g->room, 0, sizeof g->room);
	for (i = 0; i < s->count; ++i) {
		const AaRoom *r = &aa_rooms[s->first + i];

		if (r->scene == AA_ROOM_NONE)
			continue;
		g->room[i][0] = r->scene;
		g->room[i][1] = ROOM_PAD;
		g->room[i][2] = ROOM_PAD;
		g->room[i][3] = ROOM_PAD;
		memcpy(&g->room[i][4], r->exit, 4);
	}
	// sub_02007498(<talk>, scene + 0x5A8, count * 0x14).
	memset(g->scene->talk, 0, sizeof g->scene->talk);
	for (i = 0; i < t->count; ++i)
		memcpy(g->scene->talk[i], aa_talk_recs[t->first + i], AA_TALK_SIZE);
	// globals[0x68] = the start room.
	g->room_index = s->start;
	return 1;
}

static const AaSectionRoom *Find(unsigned section, unsigned room)
{
	unsigned i;

	for (i = 0; i < AA_SECTION_ROOMS; ++i)
		if (aa_section_room[i].section == section
		    && aa_section_room[i].room == room)
			return &aa_section_room[i];
	return 0;
}

// sub_02028878 (and sub_0202884C, which leaves the music alone): set
// the flag that says this message has played, go to it, slide the text
// window in, and stop the music.
static void Message(AaCtx *ctx, AaGlobals *g, unsigned message, unsigned flag,
                    int stop_music)
{
	AaGlobals_FlagSet(g, 0, flag, 1);
	AaVm_GoTo(ctx, g, message);
	AaFrame_WindowStart(ctx, g, 3);
	if (stop_music)
		AaSound_MusicStop(g->sound);
}

// sub_020288A8: the character standing in the room. It writes the two
// animation words, calls sub_0202252C(who, 0, talk, 0), marks the
// character shown, and calls sub_0203640C -- which is `bx lr`.
static void Character(AaGlobals *g, unsigned who, unsigned talk, unsigned idle)
{
	g->anim_idle = (uint16_t) idle;
	g->anim_talk = (uint16_t) talk;
	AaAnim_Character(g->character, g, who, talk);
	g->character_shown = 1;
}

int AaSection_Run(AaCtx *ctx, AaGlobals *g, const uint8_t *p)
{
	for (;;) {
		switch (*p) {
		case AA_SEC_END:
			return 1;
		case AA_SEC_TEST: {
			unsigned len = p[3] | (unsigned) p[4] << 8;

			// sub_0201A144(group, bit): the then-branch is next,
			// and ends with its own END; the else-branch is `len`
			// bytes on.
			if (AaGlobals_Flag(g, p[1], p[2]))
				p += 5;
			else
				p += 5 + len;
			break;
		}
		case AA_SEC_CLEAR:
			// sub_0200744C(-1, 0x020CE888, 0x280): no table.
			g->spot_table = AA_SPOT_NONE;
			p += 1;
			break;
		case AA_SEC_SPOTS:
			// sub_02007498(<table>, 0x020CE888, n).
			g->spot_table = (uint16_t) (p[1] | (unsigned) p[2] << 8);
			p += 3;
			break;
		case AA_SEC_MSG:
		case AA_SEC_MSGQ:
			Message(ctx, g, p[1] | (unsigned) p[2] << 8, p[3],
			        *p == AA_SEC_MSG);
			p += 4;
			break;
		case AA_SEC_MUSIC:
			AaSound_MusicStart(g->sound, p[1]);     // sub_02025874
			p += 2;
			break;
		case AA_SEC_CHAR:
			Character(g, p[1] | (unsigned) p[2] << 8,
			          p[3] | (unsigned) p[4] << 8,
			          p[5] | (unsigned) p[6] << 8);
			p += 7;
			break;
		case AA_SEC_OBJECT:
			AaAnim_Object(g, p[1], 0);              // sub_02022328
			p += 2;
			break;
		case AA_SEC_SETFLAG:
			AaGlobals_FlagSet(g, p[1], p[2], p[3]); // sub_0201A170
			p += 4;
			break;
		default:
			return 0;
		}
	}
}

int AaSection_Room(AaCtx *ctx, AaGlobals *g, unsigned section, unsigned room)
{
	const AaSectionRoom *r = Find(section, room);

	if (!r || r->enter == AA_SECTION_NONE)
		return 0;
	return AaSection_Run(ctx, g, &aa_section_code[r->enter]);
}

unsigned AaSection_PartState(unsigned part)
{
	return part < AA_PARTS ? aa_part_state[part] : 0u;
}

int AaSection_Frame(AaCtx *ctx, AaGlobals *g, unsigned section, unsigned room)
{
	const AaSectionRoom *r = Find(section, room);

	if (!r)
		return 0;
	if (r->frame == AA_SECTION_NONE)
		return 1;                       // the shared `bx lr`
	return AaSection_Run(ctx, g, &aa_section_code[r->frame]);
}
