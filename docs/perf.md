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
| DEFLATE (`src/aa_inflate.c`) | about 175 KB/s |
| LZSS (`platform/lp_lz.c`) | about 510 KB/s |
| a copy | about 2.3 MB/s |

An 8-bit background picture decodes in about 283 ms on the console. The
game hides that behind the fades the original already has between scenes.
Where a scene changes with no fade, the load is a pause;
[DIFFERENCES.md](../DIFFERENCES.md), "Loading pauses", is where their
lengths on the console are listed.

Timings from the emulator are fine for comparing two versions of the same
code. They are not a budget: a frame that fits under LoopyMSE may not fit
on the console.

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
  every frame it moves, a row at a time by DMA: the steps are even, so
  every row qualifies, where the CPU's longword copy would fall to bytes
  on every other step (the source two bytes off the framebuffer's
  longwords);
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
