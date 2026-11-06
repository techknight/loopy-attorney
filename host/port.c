// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// AaPort_ for the host harness: see port.h.

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "aa_vm.h"
#include "aa_sound.h"
#include "aa_anim.h"
#include "aa_render.h"
#include "aa_script_data.h"
#include "port.h"
#include "aa_touch.h"
#include "aa_element.h"
#include "aa_title.h"
#include "aa_settings.h"
#include "aa_save.h"

PortSave port_save;

// -- the script (aa_vm.h, AaPort_Script*) ------------------------------
//
// The harness reads whole sections out of build/sections/NN.bin, so its
// answer to all three is arithmetic on one pointer. The cartridge's is a
// two-chunk window over ROM (src/aa_script_data.c); the VM cannot tell,
// which is the point of the calls existing.
//
// The files are the ROM's own little-endian dump and the host is
// little-endian, so AaScript_Read32's native read is right here for the
// same reason it is right on the big-endian cartridge over byte-swapped
// data.

static const uint8_t *host_section[2];

void Port_SetSection(int current, const uint8_t *bytes)
{
	host_section[current & 1] = bytes;
}

unsigned AaPort_ScriptCount(int current)
{
	const uint8_t *s = host_section[current & 1];

	return s ? (unsigned) AaScript_Read32(s) : 0u;
}

uint32_t AaPort_ScriptWord(int current, unsigned index)
{
	const uint8_t *s = host_section[current & 1];

	return s ? AaScript_TableWord(s, index) : 0u;
}

const uint8_t *AaPort_ScriptBody(int current, uint32_t at)
{
	const uint8_t *s = host_section[current & 1];

	return s ? s + at : 0;
}

PortTrace port_trace;

// -- the census ---------------------------------------------------------
//
// Every distinct (kind, a, b) the game asked of a hook the Loopy backend
// still traps (platform/lp_port.c), with a count: what the pack and the
// port have to supply for the part walked, listed at the walk's end.
#define CENSUS_MAX 1024

static struct {
	const char *kind;
	uint32_t a, b;
	unsigned n;
} census[CENSUS_MAX];
static unsigned census_n, census_lost;

static void Census(const char *kind, uint32_t a, uint32_t b)
{
	unsigned i;

	for (i = 0; i < census_n; ++i)
		if (census[i].kind == kind && census[i].a == a && census[i].b == b) {
			census[i].n++;
			return;
		}
	if (census_n >= CENSUS_MAX) {
		census_lost++;
		return;
	}
	census[census_n].kind = kind;
	census[census_n].a = a;
	census[census_n].b = b;
	census[census_n].n = 1;
	census_n++;
}

void Port_CensusReport(void)
{
	unsigned i, j;

	if (census_n == 0)
		return;
	printf("walk: the port's census (kind a:b xcount):\n");
	for (i = 0; i < census_n; ++i) {
		if (census[i].n == 0)
			continue;
		printf("walk:   %s", census[i].kind);
		for (j = i; j < census_n; ++j)
			if (census[j].kind == census[i].kind && census[j].n) {
				printf(" %lX:%lX", (unsigned long) census[j].a,
				       (unsigned long) census[j].b);
				if (census[j].n > 1)
					printf("x%u", census[j].n);
				census[j].n = 0;
			}
		printf("\n");
	}
	if (census_lost)
		printf("walk:   (%u asks past the census's %u entries)\n", census_lost, CENSUS_MAX);
	census_n = 0;
}

void Port_Reset(void)
{
	census_n = 0;
	census_lost = 0;
	memset(&port_trace, 0, sizeof port_trace);
}

void AaPort_Glyph(unsigned glyph, unsigned pen_x, unsigned line, unsigned colour,
                  unsigned centre_mode)
{
	if (port_trace.glyphs < PORT_TRACE_MAX) {
		PortGlyph *g = &port_trace.glyph[port_trace.glyphs];

		g->glyph = glyph;
		g->pen_x = pen_x;
		g->line = line;
		g->colour = colour;
		g->centre_mode = centre_mode;
	}
	port_trace.glyphs++;
}

extern unsigned port_message, port_frame;

void AaPort_EffectStart(unsigned id)
{
	if (getenv("AAHOST_EFFECTS"))
		printf("effect: frame %u message 0x%X: %u\n", port_frame, port_message, id);
	Census("effect", id, 0);
	if (port_trace.effects < PORT_TRACE_MAX)
		port_trace.effect[port_trace.effects] = id;
	port_trace.effects++;
}

void AaPort_TextClear(void)
{
	port_trace.text_clears++;
}

void AaPort_Arrow(unsigned x, unsigned y)
{
	port_trace.arrows++;
	port_trace.arrow_x = x;
	port_trace.arrow_y = y;
}

unsigned port_message, port_frame;

static void MusicLog(const char *what, unsigned a, unsigned b)
{
	if (getenv("AAHOST_MUSIC"))
		printf("music: frame %u message 0x%X: %s %u %u\n", port_frame,
		       port_message, what, a, b);
}

void AaPort_MusicStart(unsigned number)
{
	MusicLog("start", number, 0);
	Census("music", number, 0);
	port_trace.music_starts++;
	port_trace.music_number = number;
}

void AaPort_MusicVolume(unsigned target, unsigned frames)
{
	MusicLog("volume", target, frames);
	port_trace.volume_calls++;
	port_trace.volume_target = target;
	port_trace.volume_frames = frames;
}

void AaPort_MusicPause(int on)
{
	MusicLog("pause", (unsigned) on, 0);
	port_trace.pause_calls++;
	port_trace.paused = on;
}

void AaPort_MusicStop(void)
{
	MusicLog("stop", 0, 0);
	port_trace.music_stops++;
}

void AaPort_EffectStop(unsigned number)
{
	port_trace.effect_stops++;
	port_trace.effect_stopped = number;
}

void AaPort_EffectsStop(void)
{
	port_trace.effects_stopped_all++;
}

void AaPort_NameTag(unsigned speaker, int right)
{
	port_trace.name_tags++;
	port_trace.tag_speaker = speaker;
	port_trace.tag_right = right;
}

void AaPort_ShakeBegin(void)
{
	port_trace.shake_begins++;
}

void AaPort_ShakeEnd(void)
{
	port_trace.shake_ends++;
}

const unsigned char *port_pair_animations;

const uint8_t *AaPort_PairAnimations(unsigned pair)
{
	(void) pair;
	return port_pair_animations;
}

void AaPort_WindowClear(void)
{
	port_trace.window_clears++;
}

void AaPort_WindowShow(void)
{
	port_trace.window_shows++;
}

void AaPort_GavelLoad(void)
{
	Census("gavel-load", 0, 0);
	port_trace.gavel_loads++;
}

void AaPort_ObjectShown(struct AaObject *obj, int shown)
{
	Census("object-shown", (uint32_t) shown, 0);
	(void) obj;
	port_trace.objects_shown++;
	port_trace.object_shown = shown;
}

void AaPort_SlideGraphics(void)
{
	Census("slide-graphics", 0, 0);
	port_trace.slide_graphics++;
}

void AaPort_Layer2Clear(void)
{
	port_trace.layer2_clears++;
}

void AaPort_SaveState(void)
{
	port_trace.state_saves++;
}

void AaPort_SaveLock(void) { port_trace.save_locks++; }
void AaPort_SaveUnlock(void) { port_trace.save_unlocks++; }
// The host's backup keeps what the port's does: the header the
// progress, the slot the part, the places' section-end copy and "a save
// exists".
static int SaveFails(void)
{
	if (port_save.fail == 0)
		return 0;
	port_save.fail--;
	return 1;
}

int AaPort_SaveWriteHeader(const AaGlobals *g)
{
	port_trace.save_headers++;
	port_save.header_writes++;
	if (SaveFails())
		return -1;
	if (!port_save.header)
		port_save.progress = 0;
	port_save.header = 1;
	if (port_save.progress < g->progress)   /* 0x02028670: never lowered */
		port_save.progress = g->progress;
	return 1;
}

int AaPort_SaveWriteSlot(const AaGlobals *g, unsigned suspended)
{
	unsigned i;

	port_save.slot_writes++;
	if (SaveFails()) {
		port_save.valid = 0;
		return -1;
	}
	port_save.valid = 1;
	port_save.suspended = (int) suspended;
	port_save.part = g->section;
	for (i = 0; i < sizeof port_save.place && 0x1Eu + i < AA_PLACES; ++i)
		port_save.place[i] = g->place[0x1Eu + i];
	return 1;
}

int AaPort_SaveEraseHeader(void)
{
	if (SaveFails())
		return -1;
	port_save.header = 0;
	port_save.progress = 0;
	port_save.erases++;
	return 1;
}

int AaPort_SaveEraseSlot(unsigned n)
{
	(void) n;
	if (SaveFails())
		return -1;
	port_save.valid = 0;
	port_save.suspended = 0;
	port_save.part = 0;
	return 1;
}

void AaPort_MenuScreen(unsigned on) { port_save.menu_screen = on; }
void AaPort_RestoreState(void) { port_save.restores++; }
int AaPort_SaveLoaded(void) { return !port_trace.save_missing; }
void AaPort_ClosingCard(void) { Census("closing-card", 0, 0); port_trace.closing_cards++; }
void AaPort_LogoLevel(unsigned level)
{
	port_trace.logo_levels++;
	port_trace.logo_level = level;
}
int AaPort_SaveSuspended(void) { return port_trace.save_suspended != 0; }
// The host keeps no records to read back: a suspended game starts its
// part over here (state 13's sub-state 8 falls back to 5).
int AaPort_SuspendRead(AaCtx *ctx, AaGlobals *g)
{
	(void) ctx;
	(void) g;
	port_trace.suspend_reads++;
	return 0;
}

void AaPort_SaveGlobals(void)
{
	port_trace.global_saves++;
}

void AaPort_TouchLayout(unsigned layout)
{
	port_trace.touch_layouts++;
	port_trace.touch_layout = layout;
}

void AaPort_TouchVram(unsigned mode)
{
	port_trace.touch_vrams++;
	port_trace.touch_vram = mode;
}

void AaPort_TouchArt(unsigned set)
{
	port_trace.touch_arts++;
	port_trace.touch_art = set;
}

// The harness has no pack, so no choice records: it takes the answer
// count from the opcode that asked (08 two, 09 three), which is what the
// records say for every choice cases 1-4 reach (tools/aa_pack_gen.py
// builds the cartridge's copy and checks each record's count).
unsigned AaPort_ChoiceShape(const AaCtx *ctx, const AaGlobals *g)
{
	(void) g;
	port_trace.choice_shapes++;
	return ctx->token == 0x09u ? 1u : 0u;
}

void AaPort_TouchButtons(unsigned set)
{
	port_trace.touch_buttons++;
	port_trace.touch_button_set = set;
}

void AaPort_Highlight(int x, int y, int w, int h, unsigned kind)
{
	(void) w; (void) h;
	port_trace.highlights++;
	port_trace.highlight_x = x;
	port_trace.highlight_y = y;
	port_trace.highlight_kind = kind;
}

void AaPort_ExamineCursor(int x, int y, int examinable, int shown)
{
	port_trace.examine_cursors++;
	port_trace.examine_x = x;
	port_trace.examine_y = y;
	port_trace.examinable = examinable;
	port_trace.examine_shown = shown;
}

void AaPort_Piece(unsigned n, unsigned kind, int x, int y, int pressed)
{
	port_trace.piece_draws++;
	port_trace.piece_n = n;
	port_trace.piece_kind = kind;
	port_trace.piece_x = x;
	port_trace.piece_y = y;
	port_trace.piece_pressed = pressed;
}

void AaPort_CommandMenu(unsigned cursor, unsigned count, int on)
{
	port_trace.command_menus++;
	port_trace.command_cursor = cursor;
	port_trace.command_count = count;
	port_trace.command_on = on;
}

void AaPort_PenaltyFrame(unsigned frame)
{
	Census("penalty-frame", frame, 0);
	port_trace.penalty_frames++;
	port_trace.penalty_frame = frame;
}

void AaPort_VerdictLetter(unsigned piece, int x, int y, unsigned scale)
{
	Census("verdict-letter", piece, 0);
	if (port_trace.verdict_letters < 16) {
		port_trace.verdict_piece[port_trace.verdict_letters] =
		        (uint8_t) piece;
		port_trace.verdict_scale[port_trace.verdict_letters] =
		        (uint16_t) scale;
	}
	port_trace.verdict_letters++;
	(void) x;
	(void) y;
}

void AaPort_VerdictClear(void)
{
	Census("verdict-clear", 0, 0);
	port_trace.verdict_clears++;
	port_trace.verdict_letters = 0;
}

void AaPort_PenaltySpin(void)
{
	Census("penalty-spin", 0, 0);
	port_trace.penalty_spins++;
}

void AaPort_DriftLayer(void)
{
	Census("drift-layer", 0, 0);
}

void AaPort_Overlay(unsigned which)
{
	Census("overlay", which, 0);
	port_trace.overlays++;
	port_trace.overlay = which;
}

void AaPort_BannerArt(int english)
{
	Census("banner-art", 0, 0);
	port_trace.banner_arts++;
	port_trace.banner_english = english;
}

void AaPort_BannerReady(unsigned a, unsigned b)
{
	(void) a;
	(void) b;
	port_trace.banner_readys++;
}

// What the view holds, for the detail census (host/walk.c): the
// picture last loaded, and whether a detail has been pasted on it.
unsigned port_view_picture = 0xFFFFu;
int port_view_pasted;

void AaPort_PictureNow(unsigned picture)
{
	port_view_picture = picture & 0x7FFFu;
	port_view_pasted = 0;
	Census("picture-now", picture, 0);
	port_trace.pictures_now++;
	port_trace.picture_now = picture;
}

// The host has no screen to keep: the load is counted as one.
void AaPort_PictureLater(unsigned picture)
{
	AaPort_PictureNow(picture);
}

void AaPort_PictureShow(unsigned word)
{
	port_trace.picture_shows++;
	port_trace.picture_show = word;
}

void AaPort_PictureBlock(void)
{
	port_trace.picture_blocks++;
}

void AaPort_ScenePaste(unsigned overlay, unsigned mode)
{
	port_view_pasted = 1;
	Census("scene-paste", overlay, 0);
	port_trace.scene_pastes++;
	port_trace.scene_paste = overlay;
	port_trace.scene_paste_mode = mode;
}

void AaPort_SpritePlace(unsigned slot, unsigned attr0, unsigned attr1)
{
	Census("sprite-place", slot, 0);
	port_trace.sprite_places++;
	port_trace.sprite_place_slot = slot;
	port_trace.sprite_place_attr[0] = attr0;
	port_trace.sprite_place_attr[1] = attr1;
}

void AaPort_Control(unsigned which, int x, int y, int on)
{
	Census("control", which, (uint32_t) on);
	port_trace.controls++;
	port_trace.control_which = which;
	port_trace.control_x = x;
	port_trace.control_y = y;
	port_trace.control_on = on;
}

void AaPort_ControlArt(unsigned which)
{
	Census("control-art", which, 0);
	port_trace.control_arts++;
	port_trace.control_art = which;
}

void AaPort_SpriteArt(uint32_t offset, unsigned size, uint32_t dest)
{
	Census("sprite-art", offset, size);
	port_trace.sprite_arts++;
	port_trace.sprite_art_offset = offset;
	port_trace.sprite_art_size = size;
	port_trace.sprite_art_dest = dest;
}

void AaPort_SpriteOam(unsigned slot, unsigned attr0, unsigned attr1, unsigned attr2)
{
	Census("sprite-oam", slot, 0);
	port_trace.sprite_oams++;
	port_trace.sprite_oam_slot = slot;
	port_trace.sprite_oam_attr[0] = attr0;
	port_trace.sprite_oam_attr[1] = attr1;
	port_trace.sprite_oam_attr[2] = attr2;
}

void AaPort_HideSprite(unsigned slot)
{
	Census("hide-sprite", slot, 0);
	port_trace.sprites_hidden++;
	port_trace.sprite_hidden = slot;
}

// The script's own sprites: the same trace, the platform's split
// (aa_vm.h) being nothing to the host.
void AaPort_ScriptSprite(unsigned slot, unsigned attr0, unsigned attr1, unsigned attr2)
{
	AaPort_SpriteOam(slot, attr0, attr1, attr2);
}

void AaPort_ScriptSpriteHide(unsigned slot)
{
	AaPort_HideSprite(slot);
}

void AaPort_TextPlace(unsigned margin, unsigned y)
{
	port_trace.text_places++;
	port_trace.text_margin = margin;
	port_trace.text_y = y;
}

void AaPort_ItemArt(unsigned item)
{
	Census("item-art", item, 0);
	port_trace.item_arts++;
	port_trace.item_art = item;
}

void AaPort_ScreenMark(unsigned which, int shown, int x, int y)
{
	port_trace.marks++;
	if (which < 2) {
		port_trace.mark_shown[which] = (unsigned) shown;
		port_trace.mark_x[which] = (unsigned) x;
		port_trace.mark_y[which] = (unsigned) y;
	}
}

void AaPort_IconLoad(unsigned item, unsigned style)
{
	Census("icon-load", item, style);
	port_trace.icon_loads++;
	port_trace.icon_item = item;
	port_trace.icon_style = style;
}

void AaPort_IconBox(unsigned level, unsigned style)
{
	Census("icon-box", level, style);
	port_trace.icon_boxes++;
	port_trace.icon_level = level;
	port_trace.icon_box_style = style;
}

void AaPort_IconBoxClear(void)
{
	Census("icon-box-clear", 0, 0);
	port_trace.icon_box_clears++;
}

void AaPort_IconShown(int shown)
{
	Census("icon-shown", (uint32_t) shown, 0);
	port_trace.icon_shows++;
	port_trace.icon_shown = shown;
}

void AaPort_IconCorners(void)
{
	Census("icon-corners", 0, 0);
	port_trace.icon_corners++;
}

void AaPort_Dim(unsigned level, unsigned what)
{
	// AAHOST_DIM: each change of the dim, where it happened.
	if (getenv("AAHOST_DIM") && (level != port_trace.dim_level
	                             || what != port_trace.dim_what))
		printf("dim: frame %u message 0x%X: level %u what %u\n", port_frame,
		       port_message, level, what);
	port_trace.dims++;
	port_trace.dim_level = level;
	port_trace.dim_what = what;
	if (level > port_trace.dim_level_max)
		port_trace.dim_level_max = level;
	port_trace.dim_what_seen |= what;
}

void AaPort_GavelClear(void)
{
	Census("gavel-clear", 0, 0);
	port_trace.gavel_clears++;
}

void AaPort_BoxClear(void)
{
	port_trace.box_clears++;
}

void AaPort_SecondPicture(unsigned picture)
{
	Census("second-picture", picture, 0);
	port_trace.second_pictures++;
	port_trace.second_picture = picture;
}

// The screen (aa_render.h). The harness records rather than draws, as it
// does for the sprites and the text above; a Loopy build answers these
// for real.

void AaPort_Transfer(uint32_t source, unsigned dest, unsigned len,
                     unsigned slot)
{
	Census("transfer", slot | (len << 8), source);
	port_trace.transfers++;
	port_trace.transfer_source = source;
	port_trace.transfer_dest = dest;
	port_trace.transfer_len = len;
	port_trace.transfer_slot = slot;
}

void AaPort_TransferRam(const void *src, unsigned dest, unsigned len,
                        unsigned slot)
{
	Census("transfer-ram", slot | (len << 8), dest);
	(void) src;
	port_trace.transfer_rams++;
	port_trace.transfer_dest = dest;
	port_trace.transfer_ram_len = len;
	port_trace.transfer_ram_slot = slot;
}

void AaPort_TilemapClear(unsigned buffer)
{
	Census("tilemap-clear", buffer, 0);
	port_trace.tilemap_clears++;
	port_trace.tilemap_clear_buffer = buffer;
}

void AaPort_TilemapScroll(unsigned buffer, int rows)
{
	Census("tilemap-scroll", buffer, 0);
	port_trace.tilemap_scrolls++;
	port_trace.tilemap_scroll_buffer = buffer;
	port_trace.tilemap_scroll_rows = rows;
}

void AaPort_TilemapRow(unsigned buffer, unsigned row, uint32_t source)
{
	Census("tilemap-row", buffer, source);
	port_trace.tilemap_rows++;
	port_trace.tilemap_row_buffer = buffer;
	port_trace.tilemap_row_row = row;
	port_trace.tilemap_row_source = source;
}

void AaPort_GameOverDoors(unsigned columns)
{
	Census("game-over-doors", columns, 0);
	port_trace.game_over_doors++;
	port_trace.game_over_columns = columns;
}

void AaPort_Background(unsigned picture)
{
	port_view_picture = picture & 0x7FFFu;
	port_view_pasted = 0;
	Census("background", picture, 0);
	port_trace.backgrounds++;
	port_trace.background = picture;
}

void AaPort_Fade(unsigned kind, unsigned layers)
{
	port_trace.fades++;
	port_trace.fade_kind = kind;
	port_trace.fade_layers = layers;
}


void AaPort_DisplayPreset(unsigned n)
{
	port_trace.display_presets++;
	port_trace.display_preset = n;
}

void AaPort_TransferPacked(uint32_t source, unsigned packed_len,
                           unsigned dest, unsigned unpacked_len,
                           unsigned slot)
{
	Census("transfer-packed", slot | (unpacked_len << 8), source);
	(void) dest;
	(void) slot;
	port_trace.packed_transfers++;
	port_trace.packed_source = source;
	port_trace.packed_len = packed_len;
	port_trace.packed_unpacked = unpacked_len;
}

void AaPort_ClearOam(void)
{
	port_trace.oam_clears++;
}

void AaPort_TextLayer(void)
{
	port_trace.text_layers++;
}

void AaPort_SceneText(unsigned part)
{
	port_trace.scene_texts++;
	port_trace.scene_text_part = part;
}

// The title (src/aa_title.h): no save on the host, the art and the
// menu only counted.
void AaPort_TitleArt(unsigned art)
{
	port_trace.title_art = art;
}

void AaPort_TitleReset(void)
{
	port_trace.title_resets++;
}

void AaPort_TitleMenu(unsigned what, unsigned cursor, unsigned count)
{
	port_trace.title_menu = what;
	port_trace.title_cursor = cursor;
	port_trace.title_count = count;
}

int AaPort_SaveHeader(uint8_t *progress)
{
	if (port_save.valid || port_save.header) {
		*progress = port_save.progress;
		return 1;
	}
	return 0;
}

int AaPort_SaveExists(void)
{
	return port_save.valid;
}

int AaPort_SaveRead(unsigned *part, uint8_t *progress)
{
	if (!port_save.valid)
		return -1;
	*part = port_save.part;
	*progress = port_save.progress;
	return 1;
}

void AaPort_SettingsSave(void)
{
	port_save.settings_writes++;
	port_save.settings_skip = (int) AaVm_FastForward();
	port_save.settings_byte = AaSettings_Byte();
}

void AaPort_SavePlaces(AaGlobals *g)
{
	unsigned i;

	for (i = 0; i < AA_PLACES && i < sizeof port_save.place; ++i)
		g->place[i] = port_save.place[i];
}
