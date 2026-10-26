// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game's sound commands; see aa_sound.h. Each function is the routine
// named above it, branch for branch.

#include "aa_sound.h"

// sub_02025874.
void AaSound_MusicStart(AaSound *s, unsigned track)
{
	AaPort_MusicStart(track);
	s->status = 1;
	s->status_track = (uint8_t) track;
	s->track = (uint16_t) track;
	s->volume = 0x7F;
	s->state = AA_MUS_PLAYING;
}

// The un-fade both branches of sub_020254E4 share.
static void Unfade(AaSound *s, unsigned fade)
{
	AaPort_MusicVolume(0, 0);
	AaPort_MusicVolume(0x7F, fade);
	s->state = AA_MUS_PLAYING;
}

// sub_020254E4.
void AaSound_Music(AaSound *s, unsigned fade, unsigned track)
{
	if (s->track == track && (s->state & AA_MUS_STOP_PENDING)) {
		if (s->state & AA_MUS_PAUSED) {
			s->state &= (uint8_t) ~(AA_MUS_STOP_PENDING | AA_MUS_FADING);
			AaPort_MusicStart(track);
			AaPort_MusicVolume(0, 0);
			AaPort_MusicPause(1);
		}
		return;
	}
	if (track == AA_NO_TRACK) {
		if (s->state & AA_MUS_STOP_PENDING) {
			if (!(s->state & AA_MUS_PAUSED))
				return;
			s->state &= (uint8_t) ~AA_MUS_STOP_PENDING;
			if (s->state & AA_MUS_FADING)
				AaSound_MusicResume(s);
			return;
		}
		if (s->state & AA_MUS_FADING) {
			Unfade(s, fade);
			return;
		}
		AaSound_MusicResume(s);
	} else {
		if (s->track == track && (s->state & AA_MUS_PLAYING)) {
			if (s->state & AA_MUS_FADING)
				Unfade(s, fade);
			return;
		}
		AaSound_MusicStart(s, track);
		AaPort_MusicVolume(0x7F, fade);
	}
	s->status = 3;
	s->status_fade = (uint16_t) fade;
	if (fade != 0) {
		AaSound_MusicResume(s);
		AaPort_MusicVolume(0, 0);
		AaPort_MusicVolume(0x7F, fade);
	}
}

// sub_02025788.
void AaSound_MusicStop(AaSound *s)
{
	if (s->state & AA_MUS_STOP_PENDING)
		return;
	AaPort_MusicPause(1);
	AaPort_MusicStop();
	s->status = 0;
	s->state = AA_MUS_STOP_PENDING;
	s->track = AA_NO_TRACK;
}

// sub_020256B8.
void AaSound_MusicFadeOut(AaSound *s, unsigned frames)
{
	if (!(s->state & AA_MUS_PLAYING))
		return;
	AaPort_MusicVolume(0, frames);
	s->status = 4;
	s->status_fade = (uint16_t) frames;
	s->state = AA_MUS_PLAYING | AA_MUS_FADING;
}

// sub_020257E8.
void AaSound_MusicPause(AaSound *s)
{
	if (!(s->state & AA_MUS_PLAYING)) {
		s->state |= AA_MUS_STOP_PENDING;
		return;
	}
	AaPort_MusicPause(1);
	s->state &= (uint8_t) ~AA_MUS_PLAYING;
	s->state |= AA_MUS_PAUSED;
	if (s->state & AA_MUS_FADING) {
		s->state |= AA_MUS_STOP_PENDING;
		AaPort_MusicVolume(0, 0);
	}
}

// sub_02025714.
void AaSound_MusicResume(AaSound *s)
{
	if (!(s->state & AA_MUS_PAUSED))
		return;
	if (s->state & AA_MUS_STOP_PENDING) {
		s->state &= (uint8_t) ~AA_MUS_STOP_PENDING;
		return;
	}
	AaPort_MusicPause(0);
	s->status = 1;
	s->state &= (uint8_t) ~AA_MUS_PAUSED;
	s->state |= AA_MUS_PLAYING;
}

// sub_020253D4.
//
// **The halving belongs here, not at the call site.** The listing is
// `lsr r0, r0, #1` and only then `cmp r0, #0x7f`, so 0x100 means full and
// 0x40 a quarter. Opcode 47 used to do the shift itself and this did not,
// which was right for that one caller and a trap for the next: game state
// 8's pop-up also ramps (ducking with globals.s16[0x3A] >> 1 over four
// frames, back up with 0x100 over thirty), and it would have arrived
// twice as loud.
//
// Pass what the game passes. Do not pre-scale.
void AaSound_MusicRamp(AaSound *s, unsigned volume, unsigned frames)
{
	if (s->state & (AA_MUS_STOP_PENDING | AA_MUS_PAUSED))
		return;
	volume >>= 1;
	AaPort_MusicVolume(volume > 0x7F ? 0x7F : (volume & 0x7F), frames);
	if (frames != 0)
		s->state |= AA_MUS_RAMPING;
}

// sub_02025438, every frame (the main loop's tail, 0x02000F1C): the end of
// a fade-out or a ramp, counted on +0x9E. Nothing while the music is
// stopping or paused. A fade-out's count run past 0 pauses the sequence
// (sub_0205EC84(.., 1)) and leaves the music paused (state 2), so a ramp
// or a pause asked for afterwards finds it so; a ramp's leaves it plainly
// playing (4). The ramp does not set +0x9E itself (sub_020253D4): it
// counts down whatever the last start or fade left there.
void AaSound_Frame(AaSound *s)
{
	int16_t n;

	if (s->state & (AA_MUS_STOP_PENDING | AA_MUS_PAUSED))
		return;
	if (s->state & AA_MUS_FADING) {
		n = (int16_t) s->status_fade;
		s->status_fade = (uint16_t) (n - 1);
		if (n > 0)
			return;
		AaPort_MusicPause(1);
		s->status = 1;
		s->state = AA_MUS_PAUSED;
		return;
	}
	if (!(s->state & AA_MUS_RAMPING))
		return;
	n = (int16_t) s->status_fade;
	s->status_fade = (uint16_t) (n - 1);
	if (n > 0)
		return;
	s->status = 1;
	s->state = AA_MUS_PLAYING;
}

// sub_020258F4, the English branch: six effects are the voice clips'
// sequences instead.
void AaSound_Effect(unsigned id)
{
	switch (id) {
	case 0x37: id = 405; break;
	case 0x38: id = 403; break;
	case 0x39: id = 402; break;
	case 0x41: id = 404; break;
	case 0x47: id = 401; break;
	case 0x51: id = 400; break;
	default: break;
	}
	AaPort_EffectStart(id);
}

void AaSound_EffectStop(unsigned id)
{
	AaPort_EffectStop(id);
}

// sub_020258DC: a tail call, sub_0205ED40(0x020CE22C, argument). Its
// one caller with 0 is the title's reset (0x02018D44).
void AaSound_EffectsStop(void)
{
	AaPort_EffectsStop();
}

// sub_020259A0. Of the block's five writes the port keeps three: +0x30
// and +0x38 (a level and a counter the player's own volume ramp reads)
// are not modelled, and +0x32 is the track word, set here to 0xFE rather
// than AA_NO_TRACK -- transcribed, not tidied.
void AaSound_Reset(AaSound *s)
{
	s->volume = 0x7F;
	s->state = AA_MUS_STOP_PENDING;
	s->track = 0xFE;
}
