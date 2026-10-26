// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// LP_STATE_CRC=1: a fingerprint of everything the game keeps, sent to
// the serial port at named moments, so two runs can be compared state
// for state. Work RAM's data and bss go as one hash per 256 bytes (the
// PC maps a differing chunk back to its symbol with the ELF), and the
// VDP as a hash per 4 KB of bitmap and tile VRAM, the OAM, the palette
// and the display registers -- state a .bss hash never sees (case 2's
// grey box lived in the palette).
//
// LP_STATE_CRC=2 hashes each object of work RAM instead of each 256
// bytes, from the table `tools/aa_statecrc.py --gen` writes from a first
// (=1) build's symbols into src/aa_gen/lp_statecrc_syms.h; the table goes
// in ROM, so work RAM stays as the first build laid it out.
//
// The moments: "title" when the title's menu is first up after its
// reset (at rest, not on the reset's own frame), "part" at a part's start, "susp" as a suspend is
// written, "resume" at the end of the frame a suspend is read back in.
// The title after a quit must match the title after power-on; a part
// reached from the title must match the part booted directly; a resume
// must match its suspend. tools/aa_statecrc.py reads the log and does the
// comparing. Diagnostic only: a build without the switch has none of
// this, and the calls compile to nothing.

#ifndef LP_STATECRC_H
#define LP_STATECRC_H

#ifdef LP_STATE_CRC
// Dump now, under the tag.
void LP_StateCrcDump(const char *tag);
// Dump at the end of this frame (LP_StateCrcFrame), under the tag.
void LP_StateCrcLater(const char *tag);
// The frame's end: a dump asked for with LP_StateCrcLater.
void LP_StateCrcFrame(void);
// A dump at a later, steadier moment: armed by one event (the title's
// reset), it goes at the end of the frame the next one names (the
// title's menu first up), so that both runs are compared at rest and
// not on the frame of the reset itself.
void LP_StateCrcArm(const char *tag);
void LP_StateCrcFire(const char *tag);
#else
#define LP_StateCrcDump(tag)  ((void) 0)
#define LP_StateCrcLater(tag) ((void) 0)
#define LP_StateCrcFrame()    ((void) 0)
#define LP_StateCrcArm(tag)   ((void) 0)
#define LP_StateCrcFire(tag)  ((void) 0)
#endif

#endif
