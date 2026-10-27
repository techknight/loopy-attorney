# Performance on the Loopy

The Casio Loopy has a Hitachi SH-1 (SH7021) at 16 MHz, about half a
megabyte of work RAM, and a 4 MB cartridge window. The DS original has a
67 MHz ARM9, a 33 MHz ARM7, and graphics hardware that does most of what
this port does in software. This note is what closing that gap takes,
and the switches for measuring it.

## Measure on the console

**LoopyMSE charges nothing for data access or DMA**, so it reports code
that reads a lot as much faster than it is. Measured against the console
with the same builds:

| work | console against LoopyMSE |
|---|---|
| decoder-like code (DEFLATE, LZSS) | 1.7 to 2.1 times slower |
| a plain memory copy | 1.76 times slower |

and in absolute terms on the console:

| work | rate |
|---|---|
| DEFLATE (`src/aa_inflate.c`) | about 175 KB/s measured; about 190 since 2026-10-26 by `tools/lp_cost.py` |
| LZSS (`platform/lp_lz.c`) | about 510 KB/s |
| a copy | about 2.3 MB/s |

An 8-bit background picture decoded in about 283 ms on the console, and
by the cost model below in about 256 since the long codes, the match
copy and the shifts' range checks were trimmed (2.32 million instructions
to 2.03). The game hides that behind the fades the original already has
between scenes.
Where a scene changes with no fade, the load is a pause;
[DIFFERENCES.md](../DIFFERENCES.md), "Loading pauses", is where their
lengths on the console are listed.

Timings from the emulator are fine for comparing two versions of the same
code. They are not a budget: a frame that fits under LoopyMSE may not fit
on the console.

## What an access costs

`BENCH=mem` (`platform/lp_bench_mem.c`) times each kind of access on the
console. In CPU cycles at 16 MHz, from one console:

| access | cycles |
|---|---|
| instruction fetch, cartridge ROM | 3 |
| instruction fetch, work RAM | 1 in the open row, 3 in another |
| instruction fetch, on-chip RAM | none of the bus's time, two at once |
| read, work RAM | 1 in the open row, 3 in another |
| write, work RAM | 2 in the open row, 3 in another |
| read, cartridge ROM or SRAM | 3 |
| read, on-chip RAM | 1 |
| bitmap VRAM, read / write | 5.2 / 3.7; 4.3 / 2.75 in the fast mode |
| tile VRAM, read / write | 7.1 / 5.5 |
| palette or OAM, write | 3.6 |
| a VDP register, read | 4 |
| DMA, a 16-bit word: work RAM to work RAM | 7.5 |
| DMA: cartridge to work RAM | 5.2 |
| DMA: work RAM to the bitmap | 4.4; 3.4 in the fast mode |

A row of work RAM is 1 KB, and every access to another row reopens it.
That makes **where code runs** as important as what it does: a loop run
from work RAM that also reads or writes work RAM moves the row back and
forth on nearly every instruction (6.65 cycles an instruction in the
bench, against 1.90 for the same loop run from on-chip RAM). The DMA
controller pays the same way, two row changes a word, when both ends are
in work RAM. The bitmap's fast mode (`0x0C05E000` bit 0) is on
(`platform/lp_video.c`).

## Where the cycles go: tools/lp_cost.py

`tools/lp_cost.py` runs routines out of a built ELF in a small SH-1
interpreter that charges every fetch and access by that table and tracks
the open row. It is checked against the console twice:

- `lp_cost.py check <BENCH=mem ELF>`: the bench's own 25 probes, every one
  within 3 % of the console (that is the fit);
- `lp_cost.py decode <ELF> src/aa_gen/aa_bench.h`: the decoders on the
  picture the console timed, which it was not fitted to: DEFLATE 278 ms
  against 283, LZSS 89.5 against 94.8, a copy 21.6 against 20.8.

`lp_cost.py call <ELF> <routine> <args...>` costs any routine, with
`--set` to put values in its statics first, as built and with its code
on-chip, and `--profile` splits the cycles by what they were spent on.

`lp_cost.py frame <ELF> <log>` costs whole frames of the game. A build
with `CFLAGS_EXTRA=-DLP_COST_DUMP=<frame> -DLP_COST_DUMPS=<n>
-DLP_SERIAL_BAUD=500000` sends work RAM and on-chip RAM over the serial
port at the top of those frames (`platform/lp_main.c`); run under
LoopyMSE with `--verbose`, the log holds them, and the model runs each
frame's own calls from them (the clear, the step, the strip, the text,
the blit) and lists every routine's share. `--onchip` tries routines in
on-chip RAM before they are moved. Use the ELF of the build that made the
dump: the RAM's layout is that build's.
It is a cost model, not an emulator: interrupts are a flat 2.9 % and the
VDP is memory.

## Code in on-chip RAM

The CPU's own 1 KB (0x0F000000-0x0F0003EF; the BIOS keeps the last 16
bytes) holds `.onchip` (`tools/loopy.ld`), copied up at boot like
`.data`. An instruction fetched from there leaves the bus, and work RAM's
open row, to the data. It holds `LP_CopyRam` (`platform/lp_onchip.s`): a
copy within work RAM that reads twelve halfwords and then writes twelve,
about 2.5 cycles a byte against the DMA's 3.9 and a plain loop's 4.3. A
pan's restore of the whole view goes from about 15 ms a frame to 9.5.
The same loop run from work RAM is slower than a plain one, which is what
the console found when this was first tried there (`lp_video.h`,
`LP_CopyEq`). It also holds the DEFLATE decoder's small tables and its
distance look-up (`src/aa_inflate.c`, about 330 bytes), so a match's
table reads leave the decoder's own row alone; the literal look-up, 1 KB,
does not fit. And the two hottest pixel loops, marked `LP_ONCHIP`: a
character's 8x8 cell (`CellFast`, `platform/lp_anim.c`) and the box's
(`Cell`, `platform/lp_window.c`). That leaves it all but full; the
build's ONCHIP line says how full, and `tools/aa_ramfunc_check.py`
checks that what is marked is there.

What moved most was not placement but the accesses themselves. Every
access a loop in work RAM makes to another row of it costs two row
changes, its own and the next fetch's, so the pixel loops read a row of
a cell at once (`CellFast` by halfwords, `Cell` by longwords from the
cartridge, which leaves work RAM's row alone), unpack tiles a halfword at
a time, keep their pointers out of the stack (`SpriteCell`), and pass
over what holds nothing (`LP_TextBlit` reads only the canvas's lines
with ink).

## The SH-1 has no barrel shifter

It shifts by 1, 2, 8 or 16 places in one instruction and nothing else, so
every shift by a variable amount (`x >> n`) compiles to a call into
libgcc. Two things follow, and together they took the picture decoder from
435 to 181 ms a picture under LoopyMSE:

- **The shift helpers live in work RAM.** `tools/loopy.ld` moves libgcc's
  `_ashiftlt`, `_lshiftrt`, `_ashiftrt` and `_ashiftrt_n` into `.data`, so
  they are copied to RAM at boot and their many calls do not pay the
  cartridge's slow instruction fetches. Keep them there.
- **Hot loops keep their state in locals.** Reached through a struct
  pointer, every step of a loop is a memory access; the decoders copy what
  they need into locals first.

## Hot code runs from work RAM

Pixel loops and decoders are marked `LP_RAMFUNC` (`platform/lp_platform.h`),
which puts them in `.ramfunc`, copied to work RAM at boot beside the shift
helpers; a loop whose callers stay in the cartridge is marked `LP_RAMLEAF`,
which also stops the compiler folding it back into them.
`tools/aa_ramfunc_check.py`, run by `scripts/check.sh`, reads the
built ELF and fails if a marked routine, or one of the shift helpers, has
ended up in the cartridge.

A `static` table with `const` dropped still lands in ROM when the compiler
sees nothing writes it. Name a `.data.*` section to put one in RAM.

## What is drawn, and how often

The screen is one 8-bit bitmap composited in software
([architecture.md](architecture.md), "The screen"), so the cost of a frame
is mostly pixels:

- the backdrop is put back only where something declared a touch
  (`LP_FbTouch`), not every frame;
- a character alone on screen keeps the rectangle under it and restores
  just that when it moves (the save-under in `platform/lp_anim.c`);
- the dialogue box's flat body is drawn as runs, and the character pieces
  wholly behind it are not unpacked at all;
- a panning room, or a tall picture scrolling, restores the whole view
  every frame it moves, a row at a time by `LP_CopyRam`: the steps are
  even, so every row qualifies, where the CPU's longword copy would fall
  to bytes on every other step (the source two bytes off the
  framebuffer's longwords);
- 4-bit pictures and the courtroom's slide strip are widened to a byte a
  pixel through a 256-entry table of pixel pairs in work RAM, one load
  and one store a source byte; the strip is placed on a longword in the
  pack so a tile row is one read from the cartridge.

## Switches for measuring

`scripts/build.sh` passes these to make:

- `PROFILE=1`: the status strip's instruments on the game ROM -- a
  frame-cost ruler (a pixel a millisecond, a tick at one 60 Hz field, the
  worst frame behind it, and under it how many of the last 64 frames
  took more than a field), the pair cache's fill, the fade's level, the
  objects listed and drawn, and the tally of what the port could not do.
  The ruler times the whole frame, from the clear to the end of the blit:
  the game's step alone can read under a field while a pan runs at half
  rate.
- `LOADTRACE=1`: every unpack, and every frame that misses a field split
  into the clear, the game's step (core, characters, box, fade), the
  strip, the text and the present, with the video's own counters, kept in
  RAM and sent to the serial port in batches (`platform/lp_trace.c`).
  Run it under LoopyMSE's `--verbose` (`scripts/capture.ps1
  -EmuArgs:--verbose`) and read it with `python3 tools/aa_serial.py
  <cap_out.txt> --trace`. It is the tool for the costs that hide: a
  text blit of 25 ms a frame, shifts by a variable amount in per-pixel
  loops, code left running from the cartridge, and black screens
  restoring the whole surface every frame have all shown up in it.
- `DIRTYTEST=1`: after every clear the framebuffer must equal the
  backdrop (through the window, for a picture bigger than the view); a
  writer that did not declare its touch reddens the top rows. The same
  build checks every widened pixel against the plain formula.
- `PAGETEST=1`: reads the VRAM page back after every blit and checks
  it (`PAGETEST=2` withholds a band on purpose, to prove the test can
  fail); `BLITALL=1` sends every band to VRAM, for comparing against
  sending only the changed ones.
