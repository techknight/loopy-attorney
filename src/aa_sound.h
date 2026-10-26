// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game's sound commands: which music is playing, paused or fading, and
// the numbers of the effects. This is the layer the script's opcodes call;
// below it the original has the console's sequence player, which here is
// the host's (the AaPort_ functions at the bottom). Transcribed from the
// USA ROM's ARM9; numbers are the game's sequence numbers.

#ifndef __AA_SOUND_H__
#define __AA_SOUND_H__

#include <stdint.h>

// The music state byte (+0x35 of the sound block).
#define AA_MUS_STOP_PENDING 0x01u       // also: a pause asked for while nothing played
#define AA_MUS_PAUSED       0x02u
#define AA_MUS_PLAYING      0x04u
#define AA_MUS_RAMPING      0x08u       // a volume ramp asked for by opcode 47
#define AA_MUS_FADING       0x10u

#define AA_NO_TRACK 0xFFu

typedef struct AaSound {
	uint16_t track;                 // +0x32  AA_NO_TRACK when stopped
	uint8_t state;                  // +0x35
	uint16_t volume;                // +0x3A
	// The status the original keeps in another block (DAT_020256B4): what
	// the music is doing, for whoever restores it later.
	uint8_t status;                 // +0x9C  0 stopped, 1 playing, 3 started with a fade, 4 fading out
	uint16_t status_fade;           // +0x9E
	uint8_t status_track;           // +0xA0
} AaSound;

// sub_020254E4: start `track`, the volume rising over `fade` frames; track
// AA_NO_TRACK brings faded-out or paused music back instead.
void AaSound_Music(AaSound *s, unsigned fade, unsigned track);
// sub_02025788: stop the music.
void AaSound_MusicStop(AaSound *s);
// sub_02025874: start `track` at full volume, no fade -- the investigation's
// rooms (src/aa_section.c). sub_020254E4 above is the script's way.
void AaSound_MusicStart(AaSound *s, unsigned track);
// sub_020259A0: the block put back to "nothing playing", which game state
// 4's [5] does when it finds the state byte at 1 before loading a room.
void AaSound_Reset(AaSound *s);
// sub_020256B8: fade the music out over `frames`.
void AaSound_MusicFadeOut(AaSound *s, unsigned frames);
// sub_020253D4 (opcode 47): the music's volume to `volume` over `frames`
// frames. Nothing happens while the music is stopping or paused.
//
// `volume` is the original's own argument and is **halved inside**, as
// sub_020253D4 does it: 0x100 is full, 0x40 a quarter. Do not pre-scale
// at a call site -- opcode 47 used to, which was correct for that one
// caller and would have been wrong for the next.
void AaSound_MusicRamp(AaSound *s, unsigned volume, unsigned frames);
// sub_02025438: once a frame, at the frame's end -- a fade-out or a ramp
// finished (aa_sound.c).
void AaSound_Frame(AaSound *s);
// sub_020257E8 / sub_02025714.
void AaSound_MusicPause(AaSound *s);
void AaSound_MusicResume(AaSound *s);

// sub_020258F4: play effect `id`. Six of them are other sequences when the
// language is English: the voice clips.
void AaSound_Effect(unsigned id);
// sub_0205ECD8(id, 0): stop effect `id` if it is sounding.
void AaSound_EffectStop(unsigned id);
// sub_020258DC(0): every effect stopped -- sub_0205ED40 on the effects'
// handle (0x020CE22C), as sub_02025788 stops the music's (0x020CE228).
void AaSound_EffectsStop(void);

// The sequence player, the host's ------------------------------------------

// sub_02060BB8: start sequence `number` on the music player or the effects'.
void AaPort_MusicStart(unsigned number);
void AaPort_EffectStart(unsigned number);
// sub_0205EBF8: move the music's volume to `target` (0..0x7F) over `frames`.
void AaPort_MusicVolume(unsigned target, unsigned frames);
// sub_0205EC84: pause (non-zero) or unpause the music.
void AaPort_MusicPause(int on);
// sub_0205ED40(handle, 0): stop the music.
void AaPort_MusicStop(void);
// sub_0205ECD8(id, 0).
void AaPort_EffectStop(unsigned number);
// sub_0205ED40(effects' handle, 0): whatever effect is sounding, stopped.
void AaPort_EffectsStop(void);

#endif
