# Loopy Attorney
#
# A port of the first Ace Attorney game (Capcom; English script from the
# Nintendo DS release, cases 1-4) to the Casio Loopy. Game data, art, script
# and music are extracted at build time from a user-supplied ROM image;
# nothing from the game lives in this repository.
#
# Produces:
#   LoopyAttorney.bin               - native big-endian (LoopyMSE, Floopy Drive)
#   LoopyAttorney-little-endian.bin - little-endian 16-bit words (MAME)
#   obj/LoopyAttorney.elf           - the same with its debug info
#
# Layout follows Kasami's loopy-homebrew-template: boot/ is the SH-1
# startup and vector table, platform/ is the Casio Loopy backend, and src/
# is the game core -- kept free of any hardware dependency so host/ can build
# the same sources natively for debugging and regression testing
# (Makefile.host).

# Cart battery-backed save RAM, as the header declares it: 32 KB, what the
# port's blocks need (platform/lp_save.h, which a game build checks every
# block's end against), of the Floopy Drive's 128 KB. The 8K this line once
# carried came with the template, not from any cartridge.
SRAMSIZE  = 32K
STACKSIZE = 8K
# The SH7021's cartridge window. The whole game has to fit it.
ROMSIZE   = 4M

# SuperH cross-compiler, from the Wonderful Toolchain:
#   make WONDERFUL_TOOLCHAIN=$HOME/wonderful
# Also required: python3 (ROM checksum fixer, extractor) and dd.
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
TOOLBIN ?= $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-sh-elf/bin/
PREFIX  ?= sh-elf-
CC  = $(TOOLBIN)$(PREFIX)gcc
OBJ = $(TOOLBIN)$(PREFIX)objcopy

FIXROM = /usr/bin/env python3 ./tools/fixrom.py

OBJDIR = ./obj
ROM    = ./LoopyAttorney.bin
ROMSWP = ./LoopyAttorney-little-endian.bin
# Carries the DWARF info for debugging; kept in obj/, out of players' way.
ELF    = $(OBJDIR)/LoopyAttorney.elf

LDSCRIPT = ./tools/loopy.ld

# boot/ is the SH-1 startup; src/aa_gen/aa_pack.s is the asset pack, named
# explicitly rather than by wildcard because it does not exist until the
# generator has run (a wildcard is expanded when the makefile is read, so a
# clean tree would silently leave the pack out of the link).
SRCS_S = $(wildcard boot/*.s) $(wildcard platform/*.s) src/aa_gen/aa_pack.s

# platform/ holds the Loopy backend; platform/lps/ the sound library (the
# MIDI driver, sequencer and effect engine).
SRCS_C = $(wildcard boot/*.c) $(wildcard platform/*.c) \
         $(wildcard platform/lps/*.c) $(wildcard src/*.c)

OBJS = $(patsubst %.s,$(OBJDIR)/%.o,$(SRCS_S)) \
       $(patsubst %.c,$(OBJDIR)/%.o,$(SRCS_C))

OPTIMIZE = -O2

INCLUDES = -Iinclude -Iplatform -Iplatform/lps -Isrc -Isrc/aa_gen

CFLAGS  = $(OPTIMIZE) -g -gdwarf-4
# The save RAM's size for the code's own checks (platform/lp_save.h):
# SRAMSIZE as bytes, "32K" becoming (32*1024).
CFLAGS += '-DLP_SRAM_BYTES=($(subst K,*1024,$(SRAMSIZE)))'
# Extra flags from the command line, for a diagnostic build.
CFLAGS += $(CFLAGS_EXTRA)
# -m1 selects the SH-1 ISA. -mrenesas is not optional: without it,
# __attribute__((interrupt_handler)) generates the wrong prologue, and the
# calling convention stops matching the BIOS.
CFLAGS += -m1 -mrenesas
CFLAGS += -MMD -MP
CFLAGS += -ffreestanding
CFLAGS += -falign-functions=4 -ffunction-sections -fdata-sections
CFLAGS += -fomit-frame-pointer -fno-asynchronous-unwind-tables -fno-unwind-tables
CFLAGS += $(INCLUDES)
CFLAGS += -DCASIO_LOOPY
# The effect engine's queue: a sting across all four channels (the
# big effects, platform/lp_sound.c) queues up to twenty notes, and a
# blip or a retriggered blow must still fit beside it
# (tools/aa_audio.py checks the bank against the same number).
CFLAGS += -DLPS_SFX_MAX_PENDING=40

# The display: the 256x192 game view over a 32-line status strip
# (src/aa_screen.h) is exactly the VDP's 224-line mode.
VRES = 224
CFLAGS += -DLP_VRES=$(VRES)

# ---- Test and debug builds. None of these is a build to ship.
#
# TRACE=1: boot checkpoint trace via a scratch VDP register (lp_platform.h).
TRACE ?= 0
ifeq ($(TRACE),1)
CFLAGS += -DLP_TRACE_BOOT
endif
# PROFILE=1: the strip's instruments on the game ROM (platform/lp_main.c,
# LP_INSTRUMENTS): the frame-cost ruler -- a pixel a millisecond, a tick
# at one 60 Hz field, the worst frame behind -- the pair cache's fill, the
# fade, the objects drawn, and the tally of what the port could not do.
# For a console reading; the shipping strip is the interface alone.
PROFILE ?= 0
ifeq ($(PROFILE),1)
CFLAGS += -DLP_INSTRUMENTS=1 -DLP_TRACE_BOOT
endif
# ROUTE=<case 1-4>: the route player (platform/lp_route.c): the case
# plays itself from its first card to its closing card on the walker's
# baked decisions (src/aa_gen/aa_route_gen.h, `make route`, which needs
# aahost), with B held through the text and each new screen held still
# for a timed screenshot; the strip carries the readout. For a capture
# of the whole game; nothing of it is in a shipping build.
ROUTE ?= 0
# ROUTE_INSTRUMENTS=0 leaves the strip's bars off, for a run whose shots
# read the readout (LP_ROUTE_MARK).
ROUTE_INSTRUMENTS ?= 1
ifneq ($(ROUTE),0)
CFLAGS += -DLP_GAME_ROUTE=1 -DLP_ROUTE_CASE=$(ROUTE) -DLP_INSTRUMENTS=$(ROUTE_INSTRUMENTS)
GEN_ROUTE = src/aa_gen/aa_route_gen.h
endif
# FOOTAGE=<case 1-4>: the same route played as a player plays it, for
# recording the console: from the title through New Game and the episode
# select, each line typed at the script's speed and left up to be read,
# no fast-forward, no readout, nothing on the serial port; it stops at
# the case's closing card (platform/lp_route.c).
FOOTAGE ?= 0
ifneq ($(FOOTAGE),0)
ifneq ($(ROUTE),0)
$(error FOOTAGE= and ROUTE= are separate builds)
endif
CFLAGS += -DLP_GAME_ROUTE=1 -DLP_ROUTE_CASE=$(FOOTAGE) -DLP_ROUTE_FROM_TITLE=1 \
          -DLP_ROUTE_FOOTAGE=1 -DLP_INSTRUMENTS=0
GEN_ROUTE = src/aa_gen/aa_route_gen.h
endif
# DIRTYTEST=1: after every LP_FbClear() the framebuffer must equal the
# backdrop; a writer that did not declare its touch reddens the top rows.
DIRTYTEST ?= 0
ifeq ($(DIRTYTEST),1)
CFLAGS += -DLP_DIRTYTEST
endif
# PAGETEST=1 reads the VRAM page back after every blit; =2 withholds a
# band on purpose to prove the test can fail. BLITALL=1 sends every band.
PAGETEST ?= 0
ifeq ($(PAGETEST),1)
CFLAGS += -DLP_PAGETEST
endif
ifeq ($(PAGETEST),2)
CFLAGS += -DLP_PAGETEST -DLP_PAGETEST_FAULT
endif
BLITALL ?= 0
ifeq ($(BLITALL),1)
CFLAGS += -DLP_BLIT_ALL
endif
# LOADTRACE=1: every unpack and every frame that misses a field, timed and
# sent to the serial port in batches (platform/lp_trace.c); the decoder
# is wrapped at link time, so the core is untouched. LoopyMSE logs the
# port under --verbose; tools/aa_serial.py reads it back.
LOADTRACE ?= 0
ifeq ($(LOADTRACE),1)
CFLAGS += -DLP_LOADTRACE
LDFLAGS_TRACE = -Wl,--wrap=aa_inflate
endif
# BENCH=inflate: the decoder's timing ROM (platform/lp_bench.c). It unpacks
# one real picture, taken from the user's ROM into src/aa_gen/aa_bench.h by
# tools/aa_bench_gen.py, shows it, and times the unpacking. For the console:
# the emulator charges nothing for memory access.
BENCH ?=
ifeq ($(BENCH),inflate)
CFLAGS += -DLP_BENCH_INFLATE
endif
# BENCH=mem: the memory timing ROM (platform/lp_bench_mem.c, its probes in
# platform/lp_bench_probes.s, a different name for a different object): the
# cycles of each kind of access, the DMA rates, and the VDP's fast bitmap
# mode, read off the screen. For the console, as BENCH=inflate.
ifeq ($(BENCH),mem)
CFLAGS += -DLP_BENCH_MEM
endif
# SCENE=game (the default) is the game, booting into the part's card
# (platform/lp_game.c). The bring-up ROMs are still here: SCENE=message
# runs one section from one message (platform/lp_message.c, with its
# LP_MESSAGE_* knobs through CFLAGS_EXTRA), SCENE=text the font,
# SCENE=picture the backgrounds, SCENE=testcard the test card, SCENE=audio
# the audition (every track and effect from the pad). FROM= is a
# scene-specific starting point.
SCENE ?= game
FROM ?= 0
CFLAGS += -DLP_SCENE_FROM=$(FROM)
ifneq ($(SCENE),testcard)
CFLAGS += -DLP_SCENE_$(SCENE)
endif

# make cannot see changes to CFLAGS, so the active flag set is stamped into
# a sentinel every object depends on; its mtime bumps only when the set
# changes. (Pattern from LoopyDOOM.)
.DEFAULT_GOAL := all
FLAGSIG := SRAMSIZE=$(SRAMSIZE) BENCH=$(BENCH) TRACE=$(TRACE) PROFILE=$(PROFILE) DIRTYTEST=$(DIRTYTEST) PAGETEST=$(PAGETEST) BLITALL=$(BLITALL) LOADTRACE=$(LOADTRACE) OPTIMIZE=$(OPTIMIZE) SCENE=$(SCENE) FROM=$(FROM) ROUTE=$(ROUTE) FOOTAGE=$(FOOTAGE) EXTRA=$(CFLAGS_EXTRA)
.PHONY: force
force:
$(OBJDIR)/.flags: force
	@mkdir -p $(OBJDIR)
	@printf '%s\n' '$(FLAGSIG)' | cmp -s - $@ 2>/dev/null || printf '%s\n' '$(FLAGSIG)' > $@

SIZEDEFS  = -Wl,--defsym=SRAMSIZE=$(SRAMSIZE)
SIZEDEFS += -Wl,--defsym=STACKSIZE=$(STACKSIZE)

LDFLAGS  = -nostartfiles -Wl,--gc-sections -Wl,--no-warn-rwx-segment
# A stray section silently vanishing is a very expensive bug on a machine
# with no MMU; make it a link error instead.
LDFLAGS += -Wl,--orphan-handling=error -Wl,--print-memory-usage
LDFLAGS += $(SIZEDEFS) -Wl,-T $(LDSCRIPT)
LDFLAGS += $(LDFLAGS_TRACE)

# picolibc supplies string/memory routines and malloc. The printf family
# comes from platform/lp_printf.c, not picolibc.
LIBS = -lc

# Assets extracted from the user's ROM at build time go in src/aa_gen/. The
# ROM is not in this repository and never may be, so those files are
# generated, never committed -- tools/aa_rom.py verifies the image by SHA-1
# before anything reads it (set ATTORNEY_ROM_DIR to the directory holding
# it; default ../resources). The timing ROM also takes one picture.
GEN_HEADERS = src/aa_gen/aa_text_gen.h src/aa_gen/aa_anim_gen.h \
              src/aa_gen/aa_picture_gen.h src/aa_gen/aa_ops_gen.h \
              src/aa_gen/aa_over_gen.h src/aa_gen/aa_slide_gen.h \
              src/aa_gen/aa_verdict_gen.h src/aa_gen/aa_room_gen.h \
              src/aa_gen/aa_spot_gen.h src/aa_gen/aa_section_gen.h \
              src/aa_gen/aa_piece_gen.h \
              src/aa_gen/aa_sprite_gen.h src/aa_gen/aa_item_gen.h \
              src/aa_gen/aa_scene_gen.h \
              src/aa_gen/aa_record_gen.h \
              src/aa_gen/aa_present_gen.h src/aa_gen/aa_xexam_gen.h \
              src/aa_gen/aa_iface_gen.h \
              src/aa_gen/aa_record_art_gen.h \
              src/aa_gen/aa_desc_gen.h \
              src/aa_gen/aa_arrow_gen.h \
              src/aa_gen/aa_menu_ends_gen.h \
              src/aa_gen/aa_talk_mark_gen.h \
              src/aa_gen/aa_game_over_gen.h \
              src/aa_gen/aa_conti_gen.h \
              src/aa_gen/aa_static_gen.h \
              src/aa_gen/aa_cursor_gen.h \
              src/aa_gen/aa_font_gen.h \
              src/aa_gen/aa_script_gen.h \
              src/aa_gen/aa_window_gen.h \
              src/aa_gen/aa_audio.h \
              src/aa_gen/aa_title_gen.h \
              src/aa_gen/aa_pack_gen.h
ifeq ($(BENCH),inflate)
GEN_HEADERS += src/aa_gen/aa_bench.h
endif

src/aa_gen/aa_text_gen.h: tools/aa_text_gen.py tools/aa_rom.py
	python3 tools/aa_text_gen.py

src/aa_gen/aa_anim_gen.h: tools/aa_anim_gen.py tools/aa_anim.py tools/aa_census.py tools/aa_rom.py
	python3 tools/aa_anim_gen.py

src/aa_gen/aa_picture_gen.h: tools/aa_picture_gen.py tools/aa_gfx.py tools/aa_rom.py
	python3 tools/aa_picture_gen.py

src/aa_gen/aa_item_gen.h: tools/aa_item_gen.py tools/aa_rom.py tools/aa_facts.py
	python3 tools/aa_item_gen.py

src/aa_gen/aa_scene_gen.h: tools/aa_scene_gen.py tools/aa_codec.py tools/aa_rom.py
	python3 tools/aa_scene_gen.py

src/aa_gen/aa_record_gen.h: tools/aa_record_gen.py tools/aa_facts.py tools/aa_rom.py
	python3 tools/aa_record_gen.py

src/aa_gen/aa_present_gen.h: tools/aa_present_gen.py tools/aa_facts.py tools/aa_rom.py
	python3 tools/aa_present_gen.py

src/aa_gen/aa_xexam_gen.h: tools/aa_xexam_gen.py tools/aa_facts.py tools/aa_rom.py
	python3 tools/aa_xexam_gen.py

src/aa_gen/aa_iface_gen.h: tools/aa_iface_gen.py tools/aa_facts.py tools/aa_rom.py
	python3 tools/aa_iface_gen.py

src/aa_gen/aa_record_art_gen.h: tools/aa_deflate.py tools/aa_record_art_gen.py tools/aa_record_art.py tools/aa_census.py tools/aa_codec.py tools/aa_rom.py
	python3 tools/aa_record_art_gen.py

src/aa_gen/aa_desc_gen.h: tools/aa_deflate.py tools/aa_desc_gen.py tools/aa_font_gen.py tools/aa_census.py tools/aa_record_gen.py tools/aa_script.py tools/aa_mes.py tools/aa_facts.py tools/aa_rom.py
	python3 tools/aa_desc_gen.py

src/aa_gen/aa_arrow_gen.h: tools/aa_arrow_gen.py tools/aa_rom.py
	python3 tools/aa_arrow_gen.py

src/aa_gen/aa_menu_ends_gen.h: tools/aa_menu_ends_gen.py tools/aa_census.py tools/aa_rom.py
	python3 tools/aa_menu_ends_gen.py
src/aa_gen/aa_talk_mark_gen.h: tools/aa_talk_mark_gen.py tools/aa_record_art.py tools/aa_rom.py
	python3 tools/aa_talk_mark_gen.py

src/aa_gen/aa_game_over_gen.h: tools/aa_game_over_gen.py tools/aa_facts.py tools/aa_pack_util.py tools/aa_rom.py
	python3 tools/aa_game_over_gen.py

src/aa_gen/aa_conti_gen.h: tools/aa_conti_gen.py tools/aa_census.py tools/aa_rom.py
	python3 tools/aa_conti_gen.py

src/aa_gen/aa_static_gen.h: tools/aa_static_gen.py tools/aa_census.py tools/aa_rom.py
	python3 tools/aa_static_gen.py

src/aa_gen/aa_cursor_gen.h: tools/aa_cursor_gen.py tools/aa_rom.py
	python3 tools/aa_cursor_gen.py

src/aa_gen/aa_font_gen.h: tools/aa_font_gen.py tools/aa_facts.py tools/aa_rom.py
	python3 tools/aa_font_gen.py

src/aa_gen/aa_script_gen.h: tools/aa_deflate.py tools/aa_script_gen.py tools/aa_script.py tools/aa_rom.py
	python3 tools/aa_script_gen.py

src/aa_gen/aa_window_gen.h: tools/aa_deflate.py tools/aa_window_gen.py tools/aa_facts.py tools/aa_rom.py
	python3 tools/aa_window_gen.py

src/aa_gen/aa_title_gen.h: tools/aa_title_gen.py tools/aa_script.py tools/aa_mes.py tools/aa_rom.py
	python3 tools/aa_title_gen.py

# The music and the effects, baked for the sound library from the SDAT
# and the two hand-made maps (tools/aa_audio.py; the wave features are
# cached under build/).
src/aa_gen/aa_audio.h: tools/aa_audio.py tools/aa_seq.py tools/aa_sbnk.py tools/aa_wave.py \
                       tools/aa_sseq.py tools/aa_sdat.py tools/aa_census.py tools/aa_rom.py \
                       assets/audio/instruments.toml assets/audio/sfx.toml
	python3 tools/aa_audio.py

# The asset pack: three outputs from one run (make 4.3's grouped target).
# The .bin is included by the .s with .incbin, so the object depends on it
# as well as on its source.
src/aa_gen/aa_pack_gen.h src/aa_gen/aa_pack.s src/aa_gen/aa_pack.bin &: \
		tools/aa_deflate.py tools/aa_pack_gen.py tools/aa_pack_menus.py tools/aa_pack_util.py \
		tools/aa_pack_paste.py tools/aa_pack_screens.py \
		tools/aa_gfx.py tools/aa_census.py tools/aa_room_gen.py \
		tools/aa_codec.py tools/aa_arc.py tools/aa_facts.py \
		tools/aa_anim.py tools/aa_mes.py tools/aa_rom.py
	python3 tools/aa_pack_gen.py

$(OBJDIR)/src/aa_gen/aa_pack.o: src/aa_gen/aa_pack.bin

# The route player's table (src/aa_route.c; the ROM reads it only under
# LP_GAME_ROUTE): the host walker's decisions, baked by
# tools/aa_route_gen.py, so it needs aahost (Makefile.host) and is not
# in GEN_HEADERS. `make route` makes it.
.PHONY: route
route src/aa_gen/aa_route_gen.h:
	$(MAKE) -f Makefile.host route

src/aa_gen/aa_ops_gen.h: tools/aa_ops_gen.py tools/aa_script.py
	python3 tools/aa_ops_gen.py

src/aa_gen/aa_over_gen.h: tools/aa_over_gen.py tools/aa_rom.py
	python3 tools/aa_over_gen.py

src/aa_gen/aa_verdict_gen.h: tools/aa_verdict_gen.py tools/aa_rom.py
	python3 tools/aa_verdict_gen.py

src/aa_gen/aa_room_gen.h: tools/aa_room_gen.py tools/aa_rom.py
	python3 tools/aa_room_gen.py

src/aa_gen/aa_spot_gen.h: tools/aa_spot_gen.py tools/aa_spot_report.py \
		tools/aa_rom.py
	python3 tools/aa_spot_gen.py

src/aa_gen/aa_section_gen.h: tools/aa_section_gen.py tools/aa_spot_gen.py \
		tools/aa_room_gen.py tools/aa_spot_report.py tools/aa_rom.py
	python3 tools/aa_section_gen.py

src/aa_gen/aa_piece_gen.h: tools/aa_piece_gen.py tools/aa_rom.py
	python3 tools/aa_piece_gen.py

src/aa_gen/aa_slide_gen.h: tools/aa_slide_gen.py tools/aa_rom.py
	python3 tools/aa_slide_gen.py

src/aa_gen/aa_sprite_gen.h: tools/aa_sprite_gen.py tools/aa_rom.py
	python3 tools/aa_sprite_gen.py

src/aa_gen/aa_bench.h: tools/aa_bench_gen.py tools/aa_rom.py tools/aa_arc.py tools/aa_codec.py tools/aa_gfx.py tools/aa_census.py tools/aa_lz.py $(OBJDIR)/.flags
	python3 tools/aa_bench_gen.py

.PHONY: all clean distclean rom dump gen version

all: rom

# The version the splash shows (platform/lp_splash.c): the newest v* tag in
# the git history, by tools/aa_version.py, which rewrites the header only
# when it changes. Taken in gen, in the source tree: the work copy
# scripts/build.sh builds in has no .git, and there the header already
# exists, so the rule below (for a tree that never ran gen) does not run.
GEN_VERSION = src/aa_gen/aa_version.h
version:
	python3 tools/aa_version.py $(GEN_VERSION)
$(GEN_VERSION):
	python3 tools/aa_version.py $@
GEN_HEADERS += $(GEN_VERSION)

gen: version $(GEN_HEADERS) $(GEN_ROUTE)

rom: $(ROM) $(ROMSWP)

$(OBJS): $(GEN_HEADERS)

$(ELF): $(OBJS)
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

$(ROM): $(ELF)
	$(OBJ) -O binary $< $@
	$(FIXROM) $@

# The little-endian image MAME takes: each 16-bit word's two bytes
# swapped (the cartridge bus is 16 bits wide).
$(ROMSWP): $(ROM)
	dd if=$< of=$@ conv=swab 2>/dev/null

$(OBJDIR)/%.o: %.s $(OBJDIR)/.flags
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJDIR)/%.o: %.c $(OBJDIR)/.flags
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

dump:
	@echo "size: $$(stat -c%s $(ROM)) bytes"
	@od -Ax -tx1 $(ROM) | head -2

clean:
	rm -rf $(OBJDIR) $(ELF) $(ROM) $(ROMSWP)

# The generated assets too (they are rebuilt from the ROM by `make gen`).
distclean: clean
	rm -rf src/aa_gen

-include $(OBJS:.o=.d)
