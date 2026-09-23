// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sound backend: thin glue over the sound library (lps_*).
//
// The library owns the synth (channel plan, MIDI queue, sequencer, effects);
// this file only brings it up and feeds it time. The clock is ours, not the
// library's: LP_ClockISR already runs at 500 Hz for input sampling, so the
// library is configured with use_internal_clock = 0 and LP_SoundTick() hands
// it the elapsed 2 ms from there.
//
// The music and effects are the game's own, baked from the user's ROM at
// build time (tools/aa_audio.py -> src/aa_gen/aa_audio.h): a song a track
// number, a gesture an effect id. Without that header (a bench build)
// the plan is the library's default and the hooks below only count.
//
// The game's six hooks (src/aa_sound.h) sit at the bottom of this file.
// What the DS's sequence player does that the synth cannot -- a volume
// ramp, a pause that keeps its place, stopping one effect by id -- is
// stood in for the way DIFFERENCES.md's Sound section says.
//

#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_port.h"
#include "aa_sound.h"

#include "lps.h"
#if __has_include("aa_audio.h")
#include "aa_audio.h"
#endif

static uint8_t sound_up;
#ifdef AA_HAVE_AUDIO
static const lps_song_t *music_now;     // the song playing, for a bring-back
#endif
static unsigned effect_last = 0xFFFFu;  // the effect id last started

void LP_SoundInit(void)
{
	lps_config_t cfg = LPS_CONFIG_DEFAULT;

	cfg.use_internal_clock = 0;
#ifdef AA_HAVE_AUDIO
	// The bake's plan: music on the channels its mask names, effects on
	// theirs.
	cfg.plan = LPS_PLAN_CUSTOM;
	cfg.music_chmask = AA_AUDIO_MUSIC_MASK;
	cfg.sfx_chmask = AA_AUDIO_SFX_MASK;
#endif

	if (LPS_Init(&cfg) == LPS_OK)
		sound_up = 1;
#ifdef AA_HAVE_AUDIO
	if (sound_up)
		LPS_SfxSetBank(&aa_sfx_bank);
#endif
}

// Called from LP_ClockISR every 2 ms tick. Must stay O(1); the library's
// tick drains at most one MIDI byte and steps the sequencer.
void LP_SoundTick(void)
{
	if (sound_up)
		LPS_Tick(LP_CLOCK_TICK_MS);
}

int LP_SoundUp(void)
{
	return sound_up;
}

// -- the game's hooks (src/aa_sound.h) --------------------------------------

// sub_02060BB8 on the music handle: start the track's song. A track the
// bake carries no song for (none of cases 1-4's 28 are missing) counts.
void AaPort_MusicStart(unsigned number)
{
#ifdef AA_HAVE_AUDIO
	if (sound_up && number < AA_TRACK_SLOTS && aa_song_of[number] != 0xFFu) {
		music_now = &aa_song[aa_song_of[number]];
		LPS_MusicPlay(music_now);
		return;
	}
#endif
	(void) number;
	LP_PortTrap(LP_TRAP_MUSIC);
}

// sub_0205EBF8: the player's volume to `target` (0..0x7F) over `frames`.
// The synth has no channel volume. A ramp to 0 **over frames** is the
// library's fade (the notes thinned over the same time, then a stop). A
// ramp to 0 **over no frames** is not a stop: sub_020254E4 starts every
// track that way -- silence at once, then 0x7F over the script's fade --
// and the synth cannot fade in, so the song plays from its first note
// at full strength and the ramp up that follows finds it playing. A
// ramp up over a song still playing is nothing; a ramp up from silence
// (music faded out, then brought back) starts the song again from its
// beginning, since a stopped sequence keeps no place (DIFFERENCES.md,
// Sound).
void AaPort_MusicVolume(unsigned target, unsigned frames)
{
#ifdef AA_HAVE_AUDIO
	if (!sound_up)
		return;
	if (target == 0) {
		if (frames)
			LPS_MusicFadeOut((uint16_t) (frames * 1000u / 60u));
		return;
	}
	if (music_now && !LPS_MusicPlaying())
		LPS_MusicPlay(music_now);
#else
	(void) target;
	(void) frames;
#endif
}

// sub_0205EC84: the player paused (every note released) or resumed from
// the same event.
void AaPort_MusicPause(int on)
{
	if (sound_up)
		LPS_MusicPause(on);
}

// sub_0205ED40: the music stopped; the track field goes to 0xFF with it,
// so there is nothing to bring back afterwards.
void AaPort_MusicStop(void)
{
	if (sound_up)
		LPS_MusicStop();
#ifdef AA_HAVE_AUDIO
	music_now = 0;
#endif
}

// sub_02060BB8 on the effect handle: the effect's gesture. An id with no
// design (assets/audio/sfx.toml; 0x6F, which has no sequence either)
// counts and stays silent.
void AaPort_EffectStart(unsigned number)
{
#ifdef AA_HAVE_AUDIO
	if (sound_up && number < (unsigned) (sizeof aa_sfx_index / sizeof aa_sfx_index[0])
	    && aa_sfx_index[number] != 0xFFu) {
		effect_last = number;
		(void) LPS_SfxPlay(aa_sfx_index[number]);
		return;
	}
#endif
	(void) number;
	LP_PortTrap(LP_TRAP_SOUND);
}

// sub_0205ECD8(id, 0): stop the effect `id` if it is sounding. The engine
// plays one gesture at a time on its channel, so silencing the channel
// is stopping that effect -- when it is the one last started; any other
// id is not sounding and nothing is done, as on the DS.
void AaPort_EffectStop(unsigned number)
{
	if (sound_up && number == effect_last) {
		LPS_SfxSilence();
		effect_last = 0xFFFFu;
	}
}

// For the audition ROM (SCENE=audio): whether the bake carries a song
// for a track number, and a design for an effect id.
int LP_SoundHasTrack(unsigned number)
{
#ifdef AA_HAVE_AUDIO
	return number < AA_TRACK_SLOTS && aa_song_of[number] != 0xFFu;
#else
	(void) number;
	return 0;
#endif
}

int LP_SoundHasEffect(unsigned number)
{
#ifdef AA_HAVE_AUDIO
	return number < (unsigned) (sizeof aa_sfx_index / sizeof aa_sfx_index[0])
	       && aa_sfx_index[number] != 0xFFu;
#else
	(void) number;
	return 0;
#endif
}
