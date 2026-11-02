// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// LOADTRACE=1 (platform/lp_trace.h). Lines on the serial port:
//
//   I <ms> <frame> <took> <out> <src> <packed> 0
//                                        an unpack: its duration, the bytes
//                                        it produced, where it read from and
//                                        how much
//   F <ms> <frame> <total<<16|clear> <scene> <strip> <text> <present>
//                                        a frame of 34 ms or more: the
//                                        clear, the game's step, the strip
//                                        and pointer, the rest to the text
//                                        blit, the blit and the wait
//   S <ms> <frame> <core> <characters> <window> <fade> 0
//                                        the same frame's step, split
//                                        (platform/lp_game.c)
//   V <ms> <frame> <restored> <blitted> <touched> <bands> <dmas>
//                                        the same frame's video counters
//   M <ms> <frame> <kind> <a> <b> 0 0   a mark ('B': a picture loaded, its
//                                        number and its milliseconds)
//   H <ms> <frame> <n0> <n1> <n2> <n3> <n4<<16|n5>
//                                        every frame since the last picture
//                                        load, by its work before the
//                                        present (the total less the blit
//                                        and the wait, which would round
//                                        every frame to its fields): under
//                                        8, 13, 17, 21 and 25 ms, and the
//                                        rest -- written just before each
//                                        'B' mark, so the frames are the
//                                        last picture's. The console is
//                                        about twice LoopyMSE's cost and the
//                                        game's catch-up stops at four
//                                        fields, so past about 25 here the
//                                        console loses time
//   L <lost>                            events the buffer had no room for
//
// <ms> is LP_ClockMS() (2 ms resolution) when the event ended.

#include "lp_trace.h"

#ifdef LP_LOADTRACE

#include <stdio.h>

#include "aa_inflate.h"
#include "lp_clock.h"
#include "lp_video.h"

// (128: work RAM has filled since 192 fitted; a trace that runs out
// between flushes says so -- the events after are dropped, not wrong.)
#ifndef TRACE_EVENTS
#define TRACE_EVENTS 128
#endif
// (Fewer for a run through a long stretch of slow frames, which fills
// the buffer in about forty.)
#ifndef TRACE_FLUSH_FRAMES
#define TRACE_FLUSH_FRAMES 300
#endif

typedef struct {
	uint32_t ms;
	uint16_t frame;
	char kind;
	uint32_t a, b, c, d, e;
} TraceEvent;

static TraceEvent events[TRACE_EVENTS];
static unsigned nevents, lost;
static uint16_t frame_no;
static int after_flush;

static void Add(char kind, uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                uint32_t e5)
{
	TraceEvent *e;

	if (nevents >= TRACE_EVENTS) {
		++lost;
		return;
	}
	e = &events[nevents++];
	e->ms = LP_ClockMS();
	e->frame = frame_no;
	e->kind = kind;
	e->a = a;
	e->b = b;
	e->c = c;
	e->d = d;
	e->e = e5;
}

static void Flush(void)
{
	unsigned i;

	for (i = 0; i < nevents; ++i) {
		const TraceEvent *e = &events[i];

		printf("%c %lu %u %lu %lu %lu %lu %lu\n", e->kind,
		       (unsigned long) e->ms, (unsigned) e->frame,
		       (unsigned long) e->a, (unsigned long) e->b,
		       (unsigned long) e->c, (unsigned long) e->d,
		       (unsigned long) e->e);
	}
	if (lost)
		printf("L %u\n", lost);
	nevents = 0;
	lost = 0;
}

int __real_aa_inflate(const uint8_t *src, unsigned src_len, uint8_t *dst,
                      unsigned dst_cap);

int __wrap_aa_inflate(const uint8_t *src, unsigned src_len, uint8_t *dst,
                      unsigned dst_cap)
{
	uint32_t began = LP_ClockMS();
	int n = __real_aa_inflate(src, src_len, dst, dst_cap);

	Add('I', LP_ClockMS() - began, (uint32_t) n, (uint32_t) (uintptr_t) src,
	    src_len, 0);
	return n;
}

// Frames by cost since the last picture load (the H line).
static uint16_t hist[6];

void LP_TraceMark(char kind, uint32_t a, uint32_t b)
{
	if (kind == 'B') {
		Add('H', hist[0], hist[1], hist[2], hist[3],
		    (uint32_t) hist[4] << 16 | hist[5]);
		hist[0] = hist[1] = hist[2] = hist[3] = hist[4] = hist[5] = 0;
	}
	Add('M', (uint32_t) (unsigned char) kind, a, b, 0, 0);
	// A DIRTYTEST fault ('D' a writer, 'W' a widened pixel) is the
	// last thing a run is kept for: out at once, not with the batch.
	if (kind == 'D' || kind == 'W') {
		Flush();
		after_flush = 1;
	}
}

static uint32_t split[5];

void LP_TraceSplit(unsigned point)
{
	if (point < 5u)
		split[point] = LP_ClockMS();
}

void LP_TraceFrame(uint32_t clear_ms, uint32_t scene_ms, uint32_t strip_ms,
                   uint32_t text_ms, uint32_t present_ms)
{
	uint32_t total = clear_ms + scene_ms + strip_ms + text_ms + present_ms;

	++frame_no;
	if (!after_flush) {
		uint32_t work = total - present_ms;
		unsigned k = work < 8u ? 0u : work < 13u ? 1u : work < 17u ? 2u
		           : work < 21u ? 3u : work < 25u ? 4u : 5u;

		if (hist[k] < 0xFFFFu)
			hist[k]++;
	}
	// The frame after a flush carries the flush's own printing. The
	// total is packed with the clear (total << 16 | clear) to keep the
	// line at five numbers.
	if (total >= 34u && !after_flush) {
		Add('F', total << 16 | clear_ms, scene_ms, strip_ms, text_ms,
		    present_ms);
		Add('S', split[1] - split[0], split[2] - split[1],
		    split[3] - split[2], split[4] - split[3], 0);
	}
	{
		// The video's own counters since the last frame: bytes the
		// clear restored, bytes the blit sent, area touched, dirty
		// bands, DMA transfers (they reset when read).
		uint32_t v[5];

		LP_VideoStats(v);
		if (total >= 34u && !after_flush)
			Add('V', v[0], v[1], v[2], v[3], v[4]);
	}
	split[0] = split[1] = split[2] = split[3] = split[4] = 0;
	after_flush = 0;
	if (frame_no % TRACE_FLUSH_FRAMES == 0 && nevents) {
		Flush();
		after_flush = 1;
	}
}

#endif
