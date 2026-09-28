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

#include "lp_trace.h"
#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_port.h"
#include "aa_sound.h"

// The music calls in a LOADTRACE capture ('u' marks: the call in the top
// byte, its arguments below; the second number, whether a song plays).
#ifdef LP_LOADTRACE
#define MUSIC_MARK(a, b) LP_TraceMark('u', (a), (b))
#else
#define MUSIC_MARK(a, b) ((void) 0)
#endif

#include "lps.h"
#if __has_include("aa_audio.h")
#include "aa_audio.h"
#endif

static uint8_t sound_up;
#ifdef AA_HAVE_AUDIO
static const lps_song_t *music_now;     // the song playing, for a bring-back
#endif
static unsigned effect_last = 0xFFFFu;  // the effect id last started

// The library runs its sequencer and effect engine from the 500 Hz
// clock interrupt (LP_SoundTick), and every call below runs on the main
// line; both write the MIDI queue, the sounding maps and the effect
// list, and the library has no critical section of its own (its
// LPS_CRIT_* hooks are unused). So each call is made with interrupts
// off: a few microseconds, less than one tick. (Found by the sound audit
// of 2026-09-28: a byte lost from the queue leaves a note droning or
// the effect channel on a wrong timbre until the next program change.)
#define SOUND_CALL(call) do { \
		uint32_t sr_ = LP_IrqBlock(); \
		LP_WHERE(0x40 + __LINE__ % 16); \
		call; \
		LP_IrqRestore(sr_); \
		LP_WHERE(0x4F); \
	} while (0)

// sub_020258F4's English branch (AaSound_Effect) hands the port the six
// voice clips as the DS's own sequence numbers, 400-405, where the
// effect table is by effect id: back to the id the design is keyed on.
static unsigned EffectId(unsigned number)
{
	switch (number) {
	case 400: return 0x51u;         // Phoenix's "Objection!"
	case 401: return 0x47u;         // "Hold it!"
	case 402: return 0x39u;         // Payne's "Objection!"
	case 403: return 0x38u;         // Edgeworth's
	case 404: return 0x41u;         // von Karma's
	case 405: return 0x37u;         // "Take that!"
	default: return number;
	}
}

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
	MUSIC_MARK(1u << 24 | number, (uint32_t) LPS_MusicPlaying());
#ifdef AA_HAVE_AUDIO
	if (sound_up && number < AA_TRACK_SLOTS && aa_song_of[number] != 0xFFu) {
		music_now = &aa_song[aa_song_of[number]];
		SOUND_CALL(LPS_MusicPlay(music_now));
		return;
	}
#endif
	(void) number;
	LP_PortTrap(LP_TRAP_MUSIC);
}

// sub_0205EBF8: the player's volume to `target` (0..0x7F) over `frames`.
// The synth has no channel volume, so the port has two levels, sounding
// and muted, and **the song keeps its place under both**, as the DS's
// sequence plays on at any volume:
//
//   * to 0 over frames: the library's fade (the notes thinned over the
//     same time), ending muted; to 0 over none: muted at once;
//   * up to half or more: sounding again, from where the song has got
//     to; up to less than half: sounding if it was, muted if it was
//     (the synth cannot play a third as loud, and a muted song brought
//     up to 0x2A for the frames before the next track is barely heard
//     on the DS).
//
// A fade used to stop the song and a ramp up to start it again from its
// first note: every dip ("0 over 4, then 0x7F over 30") replayed the
// song's opening, and a duck to 0x2A after a fade replayed it at full
// strength for the moment before the next track started -- the stray
// notes under the cross-examinations' new music (the user, perf11;
// DIFFERENCES.md, Sound).
void AaPort_MusicVolume(unsigned target, unsigned frames)
{
	MUSIC_MARK(2u << 24 | target << 12 | frames, (uint32_t) LPS_MusicPlaying());
#ifdef AA_HAVE_AUDIO
	if (!sound_up)
		return;
	if (target == 0) {
		SOUND_CALL(LPS_MusicFadeToMute((uint16_t) (frames * 1000u / 60u)));
		return;
	}
	if (target >= 0x40u || !LPS_MusicMuted())
		SOUND_CALL(LPS_MusicMute(0));
#else
	(void) target;
	(void) frames;
#endif
}

// sub_0205EC84: the player paused (every note released) or resumed from
// the same event.
void AaPort_MusicPause(int on)
{
	MUSIC_MARK(3u << 24 | (unsigned) on, (uint32_t) LPS_MusicPlaying());
	if (sound_up)
		SOUND_CALL(LPS_MusicPause(on));
}

// sub_0205ED40: the music stopped; the track field goes to 0xFF with it,
// so there is nothing to bring back afterwards.
void AaPort_MusicStop(void)
{
	MUSIC_MARK(4u << 24, (uint32_t) LPS_MusicPlaying());
	if (sound_up)
		SOUND_CALL(LPS_MusicStop());
#ifdef AA_HAVE_AUDIO
	music_now = 0;
#endif
}

// sub_02060BB8 on the effect handle: the effect's gesture. An id with no
// design (assets/audio/sfx.toml; 0x6F, which has no sequence either)
// counts and stays silent.
void AaPort_EffectStart(unsigned number)
{
	number = EffectId(number);
#ifdef AA_HAVE_AUDIO
	if (sound_up && number < (unsigned) (sizeof aa_sfx_index / sizeof aa_sfx_index[0])
	    && aa_sfx_index[number] != 0xFFu) {
		effect_last = number;
		SOUND_CALL((void) LPS_SfxPlay(aa_sfx_index[number]));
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
	number = EffectId(number);
	if (sound_up && number == effect_last) {
		SOUND_CALL(LPS_SfxSilence());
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
	number = EffectId(number);
#ifdef AA_HAVE_AUDIO
	return number < (unsigned) (sizeof aa_sfx_index / sizeof aa_sfx_index[0])
	       && aa_sfx_index[number] != 0xFFu;
#else
	(void) number;
	return 0;
#endif
}
