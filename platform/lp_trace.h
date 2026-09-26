// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// LOADTRACE=1: where the time goes while the game loads. Every unpack
// (aa_inflate, wrapped at link time so the core is untouched) and every
// frame that misses a 60 Hz field is kept in RAM with the clock, and the
// batch goes to the serial port every few seconds -- the port blocks a
// millisecond a character at 9600 baud, so printing as it happens would
// time the printing. LoopyMSE logs the port under --verbose
// (scripts/capture.ps1 -EmuArgs --verbose, then tools/aa_serial.py).
// Diagnostic only: a build without the switch has none of this.

#ifndef LP_TRACE_H
#define LP_TRACE_H

#include <stdint.h>

#ifdef LP_LOADTRACE
// One frame's parts, in milliseconds: the clear, the game's step, the
// strip and pointer, the rest up to and including the text blit, and the
// present (the blit, then the wait for the field).
void LP_TraceFrame(uint32_t clear_ms, uint32_t scene_ms, uint32_t strip_ms,
                   uint32_t text_ms, uint32_t present_ms);
// A named moment ('N' and the like), with two numbers of the caller's.
void LP_TraceMark(char kind, uint32_t a, uint32_t b);
// Points 0-4 inside the game's step (platform/lp_game.c): the start, after
// the core, after the characters, after the window, after the fade. A slow
// frame reports the four stretches between them.
void LP_TraceSplit(unsigned point);
#endif

#endif
