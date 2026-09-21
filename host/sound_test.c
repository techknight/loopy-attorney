// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Selftest of the sound commands (src/aa_sound.c): the music's state byte
// through every branch, and the effects' English numbers.

#include <string.h>

#include "aa_sound.h"

#include "check.h"
#include "port.h"

static void Fresh(AaSound *s)
{
	memset(s, 0, sizeof *s);
	s->state = AA_MUS_STOP_PENDING;         // as sub_02025788 leaves it
	s->track = AA_NO_TRACK;
	Port_Reset();
}

static void test_start(void)
{
	AaSound s;

	// A start with no fade: the sequence, the volume set at once, status 3.
	Fresh(&s);
	AaSound_Music(&s, 0, 5);
	CHECK(port_trace.music_starts == 1 && port_trace.music_number == 5);
	CHECK(s.track == 5 && s.state == AA_MUS_PLAYING && s.volume == 0x7F);
	CHECK(port_trace.volume_calls == 1 && port_trace.volume_target == 0x7F &&
	      port_trace.volume_frames == 0);
	CHECK(s.status == 3 && s.status_fade == 0 && s.status_track == 5);

	// With a fade: the volume is dropped to 0 and ramped again (three calls).
	Fresh(&s);
	AaSound_Music(&s, 60, 5);
	CHECK(port_trace.volume_calls == 3 && port_trace.volume_target == 0x7F &&
	      port_trace.volume_frames == 60);
	CHECK(s.status == 3 && s.status_fade == 60);

	// The same track again while it plays: nothing at all.
	Port_Reset();
	AaSound_Music(&s, 30, 5);
	CHECK(port_trace.music_starts == 0 && port_trace.volume_calls == 0 && s.status_fade == 60);

	// Another track: a fresh start.
	AaSound_Music(&s, 0, 6);
	CHECK(port_trace.music_starts == 1 && s.track == 6);
}

static void test_fade_and_back(void)
{
	AaSound s;

	Fresh(&s);
	AaSound_MusicFadeOut(&s, 40);           // nothing playing: nothing happens
	CHECK(port_trace.volume_calls == 0 && s.state == AA_MUS_STOP_PENDING);

	AaSound_Music(&s, 0, 5);
	Port_Reset();
	AaSound_MusicFadeOut(&s, 40);
	CHECK(port_trace.volume_target == 0 && port_trace.volume_frames == 40);
	CHECK(s.state == (AA_MUS_PLAYING | AA_MUS_FADING) && s.status == 4 && s.status_fade == 40);

	// "No track" brings faded music back over the frames given; so does
	// asking for the track that is fading. Neither restarts the sequence.
	Port_Reset();
	AaSound_Music(&s, 90, AA_NO_TRACK);
	CHECK(port_trace.music_starts == 0 && port_trace.volume_calls == 2);
	CHECK(port_trace.volume_target == 0x7F && port_trace.volume_frames == 90);
	CHECK(s.state == AA_MUS_PLAYING && s.track == 5);

	AaSound_MusicFadeOut(&s, 40);
	Port_Reset();
	AaSound_Music(&s, 20, 5);
	CHECK(port_trace.music_starts == 0 && port_trace.volume_frames == 20 &&
	      s.state == AA_MUS_PLAYING);
}

static void test_pause(void)
{
	AaSound s;

	Fresh(&s);
	AaSound_Music(&s, 0, 5);
	Port_Reset();
	AaSound_MusicPause(&s);
	CHECK(port_trace.pause_calls == 1 && port_trace.paused == 1);
	CHECK(s.state == AA_MUS_PAUSED);
	AaSound_MusicResume(&s);
	CHECK(port_trace.pause_calls == 2 && port_trace.paused == 0);
	CHECK(s.state == AA_MUS_PLAYING && s.status == 1);
	AaSound_MusicResume(&s);                // not paused: nothing
	CHECK(port_trace.pause_calls == 2);

	// Paused while fading: the volume goes to 0 at once and a stop is
	// pending, so the first resume only clears that and stays paused.
	AaSound_MusicFadeOut(&s, 40);
	Port_Reset();
	AaSound_MusicPause(&s);
	CHECK(port_trace.volume_target == 0 && port_trace.volume_frames == 0);
	CHECK(s.state == (AA_MUS_PAUSED | AA_MUS_FADING | AA_MUS_STOP_PENDING));
	AaSound_MusicResume(&s);
	CHECK(s.state == (AA_MUS_PAUSED | AA_MUS_FADING) && port_trace.pause_calls == 1);

	// The same track asked for in that paused, stop-pending state: the
	// sequence is restarted silent and held paused.
	Fresh(&s);
	AaSound_Music(&s, 0, 5);
	AaSound_MusicFadeOut(&s, 40);
	AaSound_MusicPause(&s);
	Port_Reset();
	AaSound_Music(&s, 0, 5);
	CHECK(port_trace.music_starts == 1 && port_trace.paused == 1 &&
	      port_trace.volume_target == 0);
	CHECK(s.state == AA_MUS_PAUSED);

	// A pause with nothing playing is only remembered.
	Fresh(&s);
	s.state = 0;
	AaSound_MusicPause(&s);
	CHECK(s.state == AA_MUS_STOP_PENDING && port_trace.pause_calls == 0);
}

static void test_stop(void)
{
	AaSound s;

	Fresh(&s);
	AaSound_Music(&s, 0, 5);
	Port_Reset();
	AaSound_MusicStop(&s);
	CHECK(port_trace.music_stops == 1 && port_trace.paused == 1);
	CHECK(s.state == AA_MUS_STOP_PENDING && s.track == AA_NO_TRACK && s.status == 0);
	AaSound_MusicStop(&s);                  // already stopped: nothing
	CHECK(port_trace.music_stops == 1);
}

static void test_effects(void)
{
	static const unsigned english[][2] = {
		{ 0x37, 405 }, { 0x38, 403 }, { 0x39, 402 }, { 0x41, 404 }, { 0x47, 401 },
		{ 0x51, 400 },
	};
	unsigned i;

	Port_Reset();
	for (i = 0; i < sizeof english / sizeof english[0]; ++i) {
		AaSound_Effect(english[i][0]);
		CHECK(port_trace.effect[i] == english[i][1]);
	}
	Port_Reset();
	AaSound_Effect(0x2F);
	AaSound_Effect(0x36);
	CHECK(port_trace.effect[0] == 0x2F && port_trace.effect[1] == 0x36);
	AaSound_EffectStop(0x36);
	CHECK(port_trace.effect_stops == 1 && port_trace.effect_stopped == 0x36);
}

void test_sound(void)
{
	test_start();
	test_fade_and_back();
	test_pause();
	test_stop();
	test_effects();
}
