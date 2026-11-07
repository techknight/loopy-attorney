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
// The game's six hooks (src/aa_sound.h) sit at the bottom of this file,
// after the big effects (decision D28), which play one effect across
// the music's channels too, with the music paused under it.
// What the DS's sequence player does that the synth cannot -- a volume
// ramp, a pause that keeps its place, stopping one effect by id -- is
// stood in for the way DIFFERENCES.md's Sound section says.
//

#include "lp_trace.h"
#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_port.h"
#include "lp_scene.h"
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

// -- the big effects (decision D28) -----------------------------------------
//
// The DS plays the gavel, the shouts and the gallery's murmur as samples
// over the music; here an effect has one channel (2), too thin for them.
// So the bake carries a second design for those ids (assets/audio/
// sfx.toml, [big]) across the music's channels as well, and while one
// plays the song is **paused in place**: its notes cleared, its clock
// stopped, and resumed from the same event when the effect is over, on
// the timbres and bends it had (the lent channels' programs and bends
// are put back). The music calls the game makes meanwhile are kept in
// order and made at the end, so a track started under a shout starts
// after it.
//
// The two held ambiences (0x3F, 0x61, the DS's 106-second sequences)
// play when no music sounds: on the music's idle channels, the murmur
// looped and the low drone left sounding (AA_BIG_DRONE), for the DS's
// length or until the game makes music sound again (a track, a resume,
// a volume back up) or stops the effect. Fired over music they are a
// sting like the rest.
//
// Everything here runs with interrupts off: from the hooks through
// SOUND_CALL, and from the clock's tick (LP_SoundTick), which ends a
// sting or loops a hold on time whatever the game is doing.
#ifdef AA_HAVE_AUDIO
enum { M_START = 1, M_VOLUME, M_PAUSE, M_STOP };

#define BIG_QUEUE 8

static const aa_big_t *big_now;         // the big effect sounding, 0 = none
static uint8_t big_hold;                // looped while no music sounds
static uint8_t big_paused;              // the song paused for it, to resume
static uint16_t big_left_ms;            // until it ends, or loops
static uint16_t big_loops;              // a held one: loops still to play
static uint8_t big_part;                // 1 once a second part has begun
static uint8_t big_prog[LPS_CHANNELS];  // the music's programs before
static uint8_t big_bend[LPS_CHANNELS];  // and its bends
static struct {
	uint8_t op, a;
	uint16_t b;
} big_queue[BIG_QUEUE];                 // the music calls made meanwhile
static uint8_t big_queued;

static const aa_big_t *BigOf(unsigned number)
{
	unsigned i;

	for (i = 0; i < AA_BIG_COUNT; ++i)
		if (aa_big[i].id == number)
			return &aa_big[i];
	return 0;
}

static uint16_t GestureLength(unsigned gesture)
{
	return (uint16_t) (aa_sfx_bank.gestures[gesture].dur8 * LPS_SFX_TICK_MS
	                   + LPS_SFX_TICK_MS);
}

static uint16_t BigLength(const aa_big_t *b)
{
	return GestureLength(b->gesture);
}

// The four music calls as the library takes them.
static void MusicDo(unsigned op, unsigned a, unsigned b)
{
	switch (op) {
	case M_START:
		music_now = &aa_song[aa_song_of[a]];
		LPS_MusicPlay(music_now);
		break;
	case M_VOLUME:
		if (a == 0)
			LPS_MusicFadeToMute((uint16_t) (b * 1000u / 60u));
		else if (a >= 0x40u || !LPS_MusicMuted())
			LPS_MusicMute(0);
		break;
	case M_PAUSE:
		LPS_MusicPause((int) a);
		break;
	case M_STOP:
		LPS_MusicStop();
		music_now = 0;
		break;
	default:
		break;
	}
}

// The big effect over: the lent channels cleared and put back on the
// music's programs, the song resumed, the calls kept meanwhile made.
static void BigEnd(void)
{
	uint8_t ch;
	unsigned i;

	if (!big_now)
		return;
	big_now = 0;
	big_hold = 0;
	LPS_SfxForget(AA_AUDIO_MUSIC_MASK);
	LPS_VoiceSetSfxMask(AA_AUDIO_SFX_MASK);
	for (ch = 0; ch < LPS_CHANNELS; ch++)
		if (AA_AUDIO_MUSIC_MASK & (1u << ch)) {
			LPS_ProgramForce(ch, big_prog[ch] == LPS_PROG_UNKNOWN ? 0x7Fu
			                 : big_prog[ch]);
			if (LPS_CurBend(ch) != big_bend[ch])
				LPS_BendRaw(ch, big_bend[ch]);
		}
	if (big_paused) {
		big_paused = 0;
		LPS_MusicPause(0);
	}
	for (i = 0; i < big_queued; ++i)
		MusicDo(big_queue[i].op, big_queue[i].a, big_queue[i].b);
	big_queued = 0;
}

// A music call while a big effect sounds: kept for its end, except one
// that makes music sound during a hold, which ends the hold first.
static void Music(unsigned op, unsigned a, unsigned b)
{
	if (big_now) {
		int audible = op == M_START || (op == M_PAUSE && a == 0)
		              || (op == M_VOLUME && a >= 0x40u);

		if (!(big_hold && audible) && big_queued < BIG_QUEUE) {
			big_queue[big_queued].op = (uint8_t) op;
			big_queue[big_queued].a = (uint8_t) a;
			big_queue[big_queued].b = (uint16_t) b;
			big_queued++;
			return;
		}
		BigEnd();
	}
	MusicDo(op, a, b);
}

// Start (or strike again) a big effect. 0 if the engine refused it, and
// the effect falls back on its one-channel design.
static int BigStart(const aa_big_t *b)
{
	int fresh = big_now == 0;
	int sounding;
	uint8_t ch;

	if (fresh) {
		for (ch = 0; ch < LPS_CHANNELS; ch++) {
			big_prog[ch] = LPS_CurProgram(ch);
			big_bend[ch] = LPS_CurBend(ch);
		}
		big_paused = 0;
		big_queued = 0;
		sounding = LPS_MusicPlaying() && !LPS_MusicMuted();
		// Paused without its releases: the effect's program changes
		// below empty the channels at once, and two bytes a channel
		// reach the synth sooner than three a note.
		if (LPS_MusicPlaying()) {
			LPS_MusicPauseQuiet();
			big_paused = 1;
		}
		LPS_VoiceSetSfxMask(AA_AUDIO_SFX_MASK | AA_AUDIO_MUSIC_MASK);
	} else {
		sounding = big_paused && !LPS_MusicMuted();
	}
	if (!LPS_SfxPlay(b->gesture)) {
		if (fresh) {
			big_now = b;
			BigEnd();
		}
		return 0;
	}
	if (fresh && big_paused) {
		uint8_t idle = (uint8_t) (AA_AUDIO_MUSIC_MASK
		                          & ~aa_sfx_bank.gestures[b->gesture].chmask);

		for (ch = 0; ch < LPS_CHANNELS; ch++)
			if (idle & (1u << ch))
				LPS_ProgramForce(ch, 0x7Fu);    // the song's notes there
	}
	big_now = b;
	big_hold = b->hold_s && !sounding;
	big_part = 0;
	big_left_ms = BigLength(b);
	big_loops = big_hold ? (uint16_t) ((b->hold_s * 1000u + big_left_ms - 1u) / big_left_ms)
	            : 0;
	return 1;
}

// From the clock's tick.
static void BigTick(unsigned ms)
{
	if (big_left_ms > ms) {
		big_left_ms = (uint16_t) (big_left_ms - ms);
		return;
	}
	if (big_hold && big_loops > 1u
	    && ((big_now->flags & AA_BIG_DRONE) || LPS_SfxPlay(big_now->gesture))) {
		big_loops--;
		big_left_ms = BigLength(big_now);
		return;
	}
	// A sting longer than one gesture: its second part, on the same
	// timbres (the confetti's four seconds).
	if (!big_hold && !big_part && big_now->then != 0xFFu
	    && LPS_SfxPlay(big_now->then)) {
		big_part = 1;
		big_left_ms = GestureLength(big_now->then);
		return;
	}
	BigEnd();
}
#endif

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

// **Silent through a sticker print** (platform/lp_print.c): the synth is
// a chip of its own, and a held note would sound for the seconds the
// print takes. A big effect is ended first (its song resumed and its
// kept calls made), the song then paused where it is, every effect
// stopped; after the print the song goes on if it was sounding.
//
// **And the releases sent before the print starts.** They are only
// queued here; the clock's tick sends the queue a byte at a time, and
// the print stops that timer (lp_print.c), so whatever was still queued
// waited out the whole print with its note sounding (the user, after
// 1.0: a Down+Start print mid-trial). The queue is drained first: at most
// LPS_QUEUE_SIZE ticks, 128 ms, bounded in case the tick is not running.
#define PRINT_DRAIN_MS (LPS_QUEUE_SIZE * LP_CLOCK_TICK_MS * 2u)
static uint8_t print_paused;

void LP_SoundSuspend(void)
{
	uint32_t t0;

	if (!sound_up)
		return;
#ifdef AA_HAVE_AUDIO
	SOUND_CALL(BigEnd());
#endif
	print_paused = (uint8_t) LPS_MusicPlaying();
	if (print_paused)
		SOUND_CALL(LPS_MusicPause(1));
	SOUND_CALL(LPS_SfxSilence());
	effect_last = 0xFFFFu;
	t0 = LP_ClockMS();
	while (LPS_MidiFree() < LPS_QUEUE_SIZE - 1 && LP_ClockMS() - t0 < PRINT_DRAIN_MS)
		;
}

void LP_SoundResume(void)
{
	if (!sound_up)
		return;
	if (print_paused)
		SOUND_CALL(LPS_MusicPause(0));
	print_paused = 0;
}

// Called from LP_ClockISR every 2 ms tick. Must stay O(1); the library's
// tick drains at most one MIDI byte and steps the sequencer.
void LP_SoundTick(void)
{
	if (sound_up) {
		LPS_Tick(LP_CLOCK_TICK_MS);
#ifdef AA_HAVE_AUDIO
		if (big_now)
			BigTick(LP_CLOCK_TICK_MS);
#endif
	}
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
		SOUND_CALL(Music(M_START, number, 0));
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
	if (sound_up)
		SOUND_CALL(Music(M_VOLUME, target, frames));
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
	if (!sound_up)
		return;
#ifdef AA_HAVE_AUDIO
	SOUND_CALL(Music(M_PAUSE, on != 0, 0));
#else
	SOUND_CALL(LPS_MusicPause(on));
#endif
}

// sub_0205ED40: the music stopped; the track field goes to 0xFF with it,
// so there is nothing to bring back afterwards.
void AaPort_MusicStop(void)
{
	MUSIC_MARK(4u << 24, (uint32_t) LPS_MusicPlaying());
	if (!sound_up)
		return;
#ifdef AA_HAVE_AUDIO
	SOUND_CALL(Music(M_STOP, 0, 0));
#else
	SOUND_CALL(LPS_MusicStop());
#endif
}

// **A shout from the court record waits for its picture.** On the DS the
// record is on the touch screen: X there puts "Take That!" (or
// "Objection!") on the top screen and starts its voice in the same frame
// (sub_02031514). The port's record has the whole view and the room's
// picture has to come back before the shout can show (platform/lp_game.c,
// LP_SceneGiveBack), long enough on the console for "Take that!" to have
// finished first (the user, perf52). So a shout (the voice clips, ids
// 400-405) started while the record holds the view is held, and starts on
// the frame the room comes back with the shout drawn over it.
// DIFFERENCES.md, "A shout from the court record".
static unsigned shout_held = 0xFFFFu;

void LP_SoundShoutRelease(void)
{
	unsigned n = shout_held;

	if (n == 0xFFFFu || LP_SceneLent())
		return;
	shout_held = 0xFFFFu;
	AaPort_EffectStart(n);
}

// sub_02060BB8 on the effect handle: the effect's gesture -- its big
// design first, where it has one (above). An id with no design
// (assets/audio/sfx.toml; 0x6F, which has no sequence either) counts and
// stays silent.
void AaPort_EffectStart(unsigned number)
{
	if (number >= 400u && number <= 405u && LP_SceneLent()) {
		shout_held = number;
		return;
	}
	number = EffectId(number);
#ifdef AA_HAVE_AUDIO
	if (sound_up) {
		const aa_big_t *b = BigOf(number);
		int ok = 0;

		if (b)
			SOUND_CALL(ok = BigStart(b));
		if (ok) {
			effect_last = number;
			return;
		}
	}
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
	if (number == shout_held)
		shout_held = 0xFFFFu;
	number = EffectId(number);
	if (sound_up && number == effect_last) {
#ifdef AA_HAVE_AUDIO
		if (big_now && big_now->id == number) {
			SOUND_CALL(BigEnd());
			effect_last = 0xFFFFu;
			return;
		}
#endif
		SOUND_CALL(LPS_SfxSilence());
		effect_last = 0xFFFFu;
	}
}

// sub_0205ED40 on the effects' handle: whatever is sounding, a held
// ambience too, which otherwise played on over the title after a quit
// from Start.
void AaPort_EffectsStop(void)
{
	shout_held = 0xFFFFu;
	if (!sound_up)
		return;
#ifdef AA_HAVE_AUDIO
	SOUND_CALL(BigEnd());
#endif
	SOUND_CALL(LPS_SfxSilence());
	effect_last = 0xFFFFu;
}

// For the audition ROM (SCENE=audio): whether the bake carries a song
// for a track number, and a design for an effect id.
// The sound-test ROM's playlist (tools/aa_audio.py, AA_AUDIO_AUDITION):
// how many items, item i's question, whether it is an effect, its number
// and name; a question's title. 0 items on any other bake.
unsigned LP_SoundPlayCount(void)
{
#ifdef AA_AUDIO_PLAYLIST
	return AA_PLAY_COUNT;
#else
	return 0;
#endif
}

const char *LP_SoundPlayItem(unsigned i, unsigned *question, int *effect, unsigned *id)
{
#ifdef AA_AUDIO_PLAYLIST
	if (i < AA_PLAY_COUNT) {
		*question = aa_playlist[i].question;
		*effect = aa_playlist[i].effect;
		*id = aa_playlist[i].id;
		return aa_playlist[i].name;
	}
#else
	(void) i;
#endif
	*question = 0;
	*effect = 0;
	*id = 0;
	return 0;
}

const char *LP_SoundQuestion(unsigned q)
{
#ifdef AA_AUDIO_PLAYLIST
	return q < AA_QUESTIONS ? aa_question[q] : 0;
#else
	(void) q;
	return 0;
#endif
}

unsigned LP_SoundTrackSlots(void)
{
#ifdef AA_HAVE_AUDIO
	return AA_TRACK_SLOTS;
#else
	return 32;
#endif
}

unsigned LP_SoundEffectIds(void)
{
#ifdef AA_HAVE_AUDIO
	return (unsigned) (sizeof aa_sfx_index / sizeof aa_sfx_index[0]);
#else
	return 128;
#endif
}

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
	// (A big design alone counts: the sound-test ROM's candidates have
	// no one-channel design, tools/aa_audio.py AA_AUDIO_AUDITION.)
	if (BigOf(number))
		return 1;
	return number < (unsigned) (sizeof aa_sfx_index / sizeof aa_sfx_index[0])
	       && aa_sfx_index[number] != 0xFFu;
#else
	(void) number;
	return 0;
#endif
}
