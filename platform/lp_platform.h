// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Shared declarations internal to the Casio Loopy platform backend.
//

#ifndef __LP_PLATFORM_H__
#define __LP_PLATFORM_H__

// Pixel loops that run from work RAM. The BIOS
// leaves the cartridge area at two wait states (WCR3 = A800, A6LW = 01),
// so an opcode fetched from ROM costs three bus cycles to work RAM's
// one; the linker script carries .ramfunc inside .data and crt0 copies
// it up with the initialised data. Put it on the leaf loops only: a
// function that is mostly its own inner loop.
#define LP_RAMFUNC __attribute__((section(".ramfunc")))
// The same for a helper whose callers stay in ROM: without noinline the
// compiler folds it into them and the loop is back in the cartridge.
#define LP_RAMLEAF __attribute__((section(".ramfunc"), noinline))
// The hottest leaves, in the CPU's own 1 KB instead (tools/loopy.ld,
// .onchip; docs/perf.md), whose room the build's ONCHIP line shows.
// Choose by tools/lp_cost.py's `frame`, which can try a routine there
// before it is moved.
#define LP_ONCHIP __attribute__((section(".onchip.text"), noinline))

// The main line's breadcrumb, for the clock's watchdog (platform/
// lp_clock.c) and the exception reporter (platform/lp_sys.c): a small
// number saying what the frame was doing, set at the frame's stages
// and round every sound call, so a hang or a crash names its place.
// 0x01-0x0F the frame (lp_main.c), 0x10-0x1F the game's step
// (lp_game.c), 0x20-0x2F its drawing, 0x40-0x4F a sound call.
extern volatile unsigned char lp_where;
#define LP_WHERE(n) (lp_where = (unsigned char) (n))

// Block interrupts round a read-modify-write of something an interrupt
// handler also writes: the pad's edge set (the 100 Hz sampler), the
// sound library's MIDI queue and effect list (the 500 Hz tick). Returns
// the status register to give LP_IrqRestore. A few microseconds at most.
static inline uint32_t LP_IrqBlock(void)
{
	uint32_t sr, masked;

	__asm__ __volatile__ ("stc sr,%0" : "=r" (sr));
	masked = sr | 0x000000F0u;
	__asm__ __volatile__ ("ldc %0,sr" : : "r" (masked));
	return sr;
}

static inline void LP_IrqRestore(uint32_t sr)
{
	__asm__ __volatile__ ("ldc %0,sr" : : "r" (sr));
}



// Called by whichever backend code actually waited on vblank, so that the
// timer's field counter keeps advancing. See lp_timer.c.

// Write a string to the debug serial port (no-op on real hardware with
// nothing attached). Used by the printf shims in lp_sys.c.
void LP_DebugPrint(const char *s);

// Sample the gamepad. Called from the timer interrupt so that presses are
// still seen while the main loop is busy drawing; see lp_video.c.
void LP_PadSample(void);

// Drive the MIDI transmitter. Called from the timer interrupt every 2ms,
// which is both the time base for the engine pulse train and the byte clock
// for SCI1; see lp_sound.c.
void LP_SoundTick(void);

// Boot-time checkpoint trace.
//
// The serial port is not a reliable early-boot channel (nothing may be
// listening, and emulators need not model the SCI at all). BM0's buffer
// control register is a harmless scratch register that emulators log on
// write, so writing marker values to it gives a trace that survives even a
// hard hang. Compiled out unless LP_TRACE_BOOT is defined.
#ifdef LP_TRACE_BOOT
#include "loopy.h"
#define LP_TRACE(n) (VDP.BM_COL_LATCH[0] = 0x100 + (n))
// Emit an arbitrary 16-bit value on the same channel.
#define LP_TRACE_RAW(v) (VDP.BM_COL_LATCH[0] = (uint16_t) (v))
#else
#define LP_TRACE(n) ((void) 0)
#define LP_TRACE_RAW(v) ((void) 0)
#endif

#endif
