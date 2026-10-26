// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// BENCH=mem: what each kind of memory access costs on the machine in front
// of you, in CPU cycles. Not a build to ship.
//
// LoopyMSE charges nothing for a data access or a DMA, so it cannot say
// where a cycle goes; the console can. The numbers are the inputs to a
// cost model of the hot code, checked against the Casio Loopy Hardware
// Megadoc's access table (cartridge ROM 3 cycles, work RAM 1 in a row and
// 3 across, the VDP 2 plus its wait), and they answer one question
// outright: does the VDP's fast bitmap mode (0x0C05E000 bit 0, which the
// BIOS sets for some of its DMAs and the port never has) make the bitmap
// copies cheaper, and keep the data right?
//
// Each probe (platform/lp_bench_probes.s) is one instruction sixteen times in
// a loop, run from where the line says, doubled until it takes 200 ms of
// the 2 ms clock; a line shows the cycles each instruction took, to a
// hundredth, with the loop's share (5 cycles in 16 on on-chip RAM) still
// in it -- line 3 is that baseline. DMA lines are kilobytes a second. The
// screen is two columns of sixteen, numbered, and repeats for ever (line
// 32 counts the passes); a photograph of it after the first pass, about
// half a minute, is the whole result. A box after lines 18 and 20 is
// solid when data written and read back in the fast mode matched, hollow
// when not.
//
//   1  nop, code in cartridge ROM        17 bitmap VRAM read, normal
//   2  nop, code in work RAM             18 bitmap VRAM read, fast (+ box)
//   3  nop, code in on-chip RAM          19 bitmap VRAM write, normal
//   4  work RAM read, code in ROM        20 bitmap VRAM write, fast (+ box)
//   5  work RAM read, code in work RAM   21 bitmap VRAM write, BIOS's 3
//   6  work RAM read, code on-chip       22 tile VRAM read
//   7  work RAM read, two rows           23 tile VRAM write
//   8  work RAM write                    24 palette write
//   9  work RAM write, two rows          25 OAM write
//  10  work RAM read, 32-bit             26 DMA work RAM -> work RAM, KB/s
//  11  ROM read                          27 DMA ROM -> work RAM, KB/s
//  12  ROM read, 32-bit                  28 DMA work RAM -> bitmap, normal
//  13  ROM read, code in ROM             29 DMA work RAM -> bitmap, fast
//  14  on-chip RAM read                  30 CPU copy -> bitmap, normal, KB/s
//  15  SRAM read, 8-bit                  31 CPU copy -> bitmap, fast, KB/s
//  16  VDP register read (raster)        32 passes
//
// Lines 4-31 run from on-chip RAM unless they say otherwise, so their own
// fetches stay off the bus. Every write goes where nothing shown lives:
// the bitmap probes to the VRAM past both of the port's pages, tile VRAM's
// last word, palette entry 255, OAM's last entry with the value it holds.
// The tile and palette writes may snow while they run (the Megadoc,
// "Tile VRAM"); the end state is right.

#ifdef LP_BENCH_MEM

#include <stdint.h>
#include <string.h>

#include "loopy.h"

#include "lp_clock.h"
#include "lp_video.h"

typedef void (*Probe)(volatile void *a, uint32_t iterations, volatile void *b,
                      uint32_t value);

#define PROBE_DECL(n) extern const char lp_bm_##n[], lp_bm_##n##_end[]
PROBE_DECL(nop);
PROBE_DECL(rd16);
PROBE_DECL(rd32);
PROBE_DECL(rd8);
PROBE_DECL(wr16);
PROBE_DECL(rd16x2);
PROBE_DECL(wr16x2);
#define PROBE(n) lp_bm_##n, lp_bm_##n##_end

#define AT_ROM      0
#define AT_DRAM     1
#define AT_ONCHIP   2
// Past the game's own on-chip code (tools/loopy.ld, .onchip), which the
// screen's restores may call.
extern char __onchip_link_end[] __asm("__onchip_link_end");
#define ONCHIP_CODE ((void *) (((uintptr_t) __onchip_link_end + 15u) & ~(uintptr_t) 15u))
#define ONCHIP_DATA ((volatile void *) ((uintptr_t) ONCHIP_CODE + 0x100u))
#define CART_ROM    ((const volatile void *) 0x0E100000u)
#define CART_SRAM   ((volatile void *) 0x02000000u)
#define BM_MEM_CTRL (*(volatile uint16_t *) 0x0C05E000u)
#define BM_FAST     1u
#define BM_BIOS     3u      // what the BIOS writes in some bios_dma set-ups

#define TARGET_MS   200u
#define MAX_ITER    (1u << 22)
#define DRAM_ROW    1024u
#define DMA_BYTES   8192u

#define SCALE   2               // a 3x5 digit drawn 6x10
#define CELL    (4 * SCALE)
#define PITCH   12
#define PANEL_Y 24
#define COL_X0  16              // well in from the sides (a CRT hides ~8 px)
#define COL_X1  144
#define LINES   32

static const uint16_t digit[10] = {
	075557, 026227, 071747, 071717, 055711,
	074717, 074757, 071111, 075757, 075717
};

static uint16_t code_dram[64];  // a probe copied into work RAM
static uint32_t value[LINES];
static uint8_t is_rate[LINES];
static uint8_t ok_read, ok_write;
static const uint8_t ink = 1, paper = 2;

static void Box(int x, int y, int w, int h, uint8_t c)
{
	uint8_t *fb = LP_Fb();
	int r;

	for (r = 0; r < h; ++r)
		memset(fb + (y + r) * LP_FB_W + x, c, (size_t) w);
}

static int Digit(int x, int y, unsigned d)
{
	unsigned row, col;

	for (row = 0; row < 5; ++row)
		for (col = 0; col < 3; ++col)
			if (digit[d] & (1u << ((4 - row) * 3 + (2 - col))))
				Box(x + (int) col * SCALE, y + (int) row * SCALE, SCALE, SCALE, ink);
	return x + CELL;
}

// v in decimal, right-aligned in `width` cells, a point before the last
// `decimals` digits.
static void Number(int x, int y, uint32_t v, unsigned decimals, unsigned width)
{
	char buf[12];
	unsigned n = 0, i;

	do {
		buf[n++] = (char) (v % 10);
		v /= 10;
	} while (v || n <= decimals);
	if (n < width)
		x += (int) (width - n) * CELL;
	for (i = n; i-- > 0;) {
		x = Digit(x, y, (unsigned) buf[i]);
		if (decimals && i == decimals) {
			Box(x - 1, y + 4 * SCALE, SCALE, SCALE, ink);
			x += SCALE + 1;
		}
	}
}

static Probe Place(const char *start, const char *end, int where)
{
	size_t n = (size_t) (end - start);

	if (where == AT_DRAM) {
		memcpy(code_dram, start, n);
		return (Probe) (void *) code_dram;
	}
	if (where == AT_ONCHIP) {
		memcpy(ONCHIP_CODE, start, n);
		return (Probe) ONCHIP_CODE;
	}
	return (Probe) (const void *) start;
}

// Cycles a probe instruction took, times 100: ms * 16000 * 100 / (n * 16).
static uint32_t Time(const char *start, const char *end, int where,
                     volatile void *a, volatile void *b, uint32_t v)
{
	Probe p = Place(start, end, where);
	uint32_t n = 1024, ms;

	for (;;) {
		uint32_t t0 = LP_ClockMS();

		p(a, n, b, v);
		ms = LP_ClockMS() - t0;
		if (ms >= TARGET_MS || n >= MAX_ITER)
			break;
		n *= 2;
	}
	return ms * 100000u / n;
}

// Kilobytes a second of copies of DMA_BYTES, by DMA or by the CPU.
static uint32_t Rate(uint8_t *d, const uint8_t *s, int dma)
{
	uint32_t reps = 1, ms, i;

	for (;;) {
		uint32_t t0 = LP_ClockMS();

		for (i = 0; i < reps; ++i) {
			if (dma)
				LP_DmaCopy(d, s, DMA_BYTES);
			else
				memcpy(d, s, DMA_BYTES);
		}
		ms = LP_ClockMS() - t0;
		if (ms >= TARGET_MS || reps >= 4096u)
			break;
		reps *= 2;
	}
	if (ms == 0)
		ms = 1;
	return DMA_BYTES * reps / 1024u * 1000u / ms;
}

// Data written in one mode and read in another, over 256 words.
static int Same(volatile uint16_t *w, unsigned write_mode, unsigned read_mode)
{
	unsigned i;
	int ok = 1;

	BM_MEM_CTRL = (uint16_t) write_mode;
	for (i = 0; i < 256; ++i)
		w[i] = (uint16_t) (i * 0x9E37u + write_mode);
	BM_MEM_CTRL = (uint16_t) read_mode;
	for (i = 0; i < 256; ++i)
		if (w[i] != (uint16_t) (i * 0x9E37u + write_mode))
			ok = 0;
	BM_MEM_CTRL = 0;
	return ok;
}

static void Pass(uint32_t passes)
{
	uint8_t *fb = LP_Fb();
	volatile uint8_t *spare8 = VDP.BITMAP_VRAM_8BIT + 2u * LP_FB_W * LP_FB_H;
	volatile uint16_t *spare = (volatile uint16_t *) (void *) spare8;
	volatile uint16_t *dram = (volatile uint16_t *) (void *) (fb + 0x4000u);
	volatile uint16_t *dram2 = (volatile uint16_t *) (void *) (fb + 0x4000u + DRAM_ROW);
	volatile uint16_t *tile = &VDP.TILE_VRAM[0x7FFF];
	volatile uint16_t *pal = &VDP.PALETTE[255];
	volatile uint32_t *oam = &VDP.OAM[0x7F];
	unsigned k = 0;

	value[k++] = Time(PROBE(nop), AT_ROM, 0, 0, 0);
	value[k++] = Time(PROBE(nop), AT_DRAM, 0, 0, 0);
	value[k++] = Time(PROBE(nop), AT_ONCHIP, 0, 0, 0);
	value[k++] = Time(PROBE(rd16), AT_ROM, dram, 0, 0);
	value[k++] = Time(PROBE(rd16), AT_DRAM, dram, 0, 0);
	value[k++] = Time(PROBE(rd16), AT_ONCHIP, dram, 0, 0);
	value[k++] = Time(PROBE(rd16x2), AT_ONCHIP, dram, dram2, 0);
	value[k++] = Time(PROBE(wr16), AT_ONCHIP, dram, 0, 0);
	value[k++] = Time(PROBE(wr16x2), AT_ONCHIP, dram, dram2, 0);
	value[k++] = Time(PROBE(rd32), AT_ONCHIP, dram, 0, 0);
	value[k++] = Time(PROBE(rd16), AT_ONCHIP, (volatile void *) CART_ROM, 0, 0);
	value[k++] = Time(PROBE(rd32), AT_ONCHIP, (volatile void *) CART_ROM, 0, 0);
	value[k++] = Time(PROBE(rd16), AT_ROM, (volatile void *) CART_ROM, 0, 0);
	value[k++] = Time(PROBE(rd16), AT_ONCHIP, ONCHIP_DATA, 0, 0);
	value[k++] = Time(PROBE(rd8), AT_ONCHIP, CART_SRAM, 0, 0);
	value[k++] = Time(PROBE(rd16), AT_ONCHIP, &VDP.VCOUNT, 0, 0);

	value[k++] = Time(PROBE(rd16), AT_ONCHIP, spare, 0, 0);
	BM_MEM_CTRL = BM_FAST;
	value[k++] = Time(PROBE(rd16), AT_ONCHIP, spare, 0, 0);
	BM_MEM_CTRL = 0;
	value[k++] = Time(PROBE(wr16), AT_ONCHIP, spare, 0, 0x1234u);
	BM_MEM_CTRL = BM_FAST;
	value[k++] = Time(PROBE(wr16), AT_ONCHIP, spare, 0, 0x1234u);
	BM_MEM_CTRL = BM_BIOS;
	value[k++] = Time(PROBE(wr16), AT_ONCHIP, spare, 0, 0x1234u);
	BM_MEM_CTRL = 0;
	ok_read = (uint8_t) Same(spare, 0, BM_FAST);
	ok_write = (uint8_t) (Same(spare, BM_FAST, 0) && Same(spare, BM_FAST, BM_FAST));
	value[k++] = Time(PROBE(rd16), AT_ONCHIP, tile, 0, 0);
	value[k++] = Time(PROBE(wr16), AT_ONCHIP, tile, 0, *tile);
	value[k++] = Time(PROBE(wr16), AT_ONCHIP, pal, 0, *pal);
	// OAM entries are 32 bits; the probe writes the low half as stored.
	value[k++] = Time(PROBE(wr16), AT_ONCHIP, (volatile uint16_t *) (void *) oam + 1, 0,
	                  (uint16_t) *oam);

	is_rate[k] = 1;
	value[k++] = Rate(fb + 0x8000u, fb, 1);
	is_rate[k] = 1;
	value[k++] = Rate(fb, (const uint8_t *) (const void *) CART_ROM, 1);
	is_rate[k] = 1;
	value[k++] = Rate((uint8_t *) (void *) spare8, fb, 1);
	BM_MEM_CTRL = BM_FAST;
	is_rate[k] = 1;
	value[k++] = Rate((uint8_t *) (void *) spare8, fb, 1);
	BM_MEM_CTRL = 0;
	is_rate[k] = 1;
	value[k++] = Rate((uint8_t *) (void *) spare8, fb, 0);
	BM_MEM_CTRL = BM_FAST;
	is_rate[k] = 1;
	value[k++] = Rate((uint8_t *) (void *) spare8, fb, 0);
	BM_MEM_CTRL = 0;
	is_rate[k] = 1;
	value[k++] = passes;
}

static void Show(void)
{
	unsigned i;

	Box(0, 0, LP_FB_W, LP_FB_H, paper);
	for (i = 0; i < LINES; ++i) {
		int x = i < 16 ? COL_X0 : COL_X1;
		int y = PANEL_Y + (int) (i % 16) * PITCH;

		Number(x, y, i + 1, 0, 2);
		Number(x + 3 * CELL, y, value[i], is_rate[i] ? 0 : 2, 6);
		if (i == 17 || i == 19) {
			int ok = i == 17 ? ok_read : ok_write;

			Box(x + 11 * CELL, y, 10, 10, ink);
			if (!ok)
				Box(x + 11 * CELL + 2, y + 2, 6, 6, paper);
		}
	}
	LP_FbTouchAll();
	LP_VideoPresent();
	LP_FbTouchAll();
	LP_VideoPresent();
}

void LP_BenchMem(void)
{
	uint32_t passes = 0;

	LP_PalSet(ink, RGB555(31, 31, 31));
	LP_PalSet(paper, RGB555(2, 4, 10));
	LP_BackdropSet(RGB555(2, 4, 10));
	Show();
	for (;;) {
		Pass(++passes);
		Show();
	}
}

#endif
