// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The harness's side of the AaPort_ calls (src/aa_vm.h): nothing is drawn or
// played, everything is recorded, so a test or a trace can look at it.

#ifndef __HOST_PORT_H__
#define __HOST_PORT_H__

#define PORT_TRACE_MAX 256

typedef struct PortGlyph {
	unsigned glyph, pen_x, line, colour, centre_mode;
} PortGlyph;

typedef struct PortTrace {
	unsigned glyphs;                        // calls, even past the log's end
	PortGlyph glyph[PORT_TRACE_MAX];
	unsigned effects;
	unsigned effect[PORT_TRACE_MAX];
	unsigned text_clears;
	unsigned text_places, text_margin, text_y;
	unsigned sprites_hidden, sprite_hidden;
	unsigned sprite_arts, sprite_art_size;
	uint32_t sprite_art_offset, sprite_art_dest;
	unsigned sprite_oams, sprite_oam_slot, sprite_oam_attr[3];
	unsigned controls, control_which, control_arts, control_art;
	unsigned pictures_now, picture_now, picture_shows, picture_show;
	unsigned picture_blocks;
	unsigned overlays, overlay, banner_arts, banner_readys;
	unsigned state_saves, penalty_frames, penalty_frame, penalty_spins;
	unsigned save_locks, save_unlocks, save_headers;   // the section ending's three
	unsigned save_missing, save_suspended;  // what the part's start is told (0: loaded, none)
	unsigned suspend_reads;                 // state 13's sub-state 8 asking for the records
	unsigned closing_cards;         // game state 11's picture
	unsigned logo_levels, logo_level;       // AaPort_LogoLevel: how often, and the last
	// Game state 9: each letter the verdict drew this frame, and the
	// scale it drew it at -- which is the whole of what the zoom is.
	unsigned verdict_letters, verdict_clears;
	uint8_t verdict_piece[16];
	uint16_t verdict_scale[16];
	// The screen (aa_render.h): the last of each call, and how many.
	unsigned transfers, transfer_len, transfer_slot, transfer_dest;
	uint32_t transfer_source;
	unsigned transfer_rams, transfer_ram_len, transfer_ram_slot;
	unsigned tilemap_clears, tilemap_clear_buffer;
	unsigned tilemap_scrolls, tilemap_scroll_buffer;
	int tilemap_scroll_rows;
	unsigned tilemap_rows, tilemap_row_buffer, tilemap_row_row;
	uint32_t tilemap_row_source;
	unsigned game_over_doors, game_over_columns;
	unsigned backgrounds, background;
	unsigned fades, fade_kind, fade_layers;
	unsigned display_presets, display_preset;
	unsigned oam_clears, text_layers;
	unsigned scene_texts, scene_text_part;
	unsigned packed_transfers, packed_len, packed_unpacked;
	uint32_t packed_source;
	int banner_english;
	int control_x, control_y, control_on;
	unsigned layer2_clears, slide_graphics;
	unsigned objects_shown; int object_shown;
	// Music: the last of each call, and how many.
	unsigned music_starts, music_number;
	unsigned volume_calls, volume_target, volume_frames;
	unsigned pause_calls; int paused;
	unsigned music_stops, effect_stops, effect_stopped, effects_stopped_all;
	unsigned name_tags, tag_speaker; int tag_right;
	unsigned window_clears, window_shows;
	unsigned shake_begins;
	unsigned shake_ends;
	unsigned arrows;
	unsigned arrow_x, arrow_y;
	unsigned gavel_loads, box_clears, gavel_clears;
	// The dim is stepped every frame the banner rises, so the last call
	// says little: the deepest level and the union of the `what` bits
	// are what a walk wants to report.
	unsigned dims, dim_level, dim_what;
	unsigned dim_level_max, dim_what_seen;
	unsigned icon_loads, icon_item, icon_style;
	unsigned item_arts, item_art;
	unsigned marks, mark_shown[2], mark_x[2], mark_y[2];
	unsigned icon_boxes, icon_level, icon_box_style;
	unsigned icon_box_clears, icon_corners;
	unsigned icon_shows; int icon_shown;
	unsigned second_pictures, second_picture;
	unsigned sprite_places, sprite_place_slot, sprite_place_attr[2];
	unsigned scene_pastes, scene_paste, scene_paste_mode;
	unsigned global_saves;
	// The touch machine's (src/aa_touch.h).
	unsigned touch_layouts, touch_layout, touch_vrams, touch_vram;
	unsigned touch_arts, touch_art, touch_buttons, touch_button_set;
	unsigned choice_shapes;         // AaPort_ChoiceShape calls
	unsigned highlights, highlight_kind; int highlight_x, highlight_y;
	unsigned examine_cursors; int examine_x, examine_y, examinable, examine_shown;
	unsigned command_menus, command_cursor, command_count; int command_on;
	unsigned piece_draws, piece_n, piece_kind; int piece_x, piece_y, piece_pressed;
	unsigned title_art, title_menu, title_cursor, title_count, title_resets;
} PortTrace;

extern PortTrace port_trace;
// Where the walker is, for the music log (AAHOST_MUSIC set: every music
// call printed with the message and frame it came in).
extern unsigned port_message, port_frame;

// The host's backup, for the title's and the save's tests: `valid` is
// "a save exists" (the slot), `header` a written header (its progress);
// both 0 is a fresh cartridge (src/aa_title.h, src/aa_save.h). `fail`
// makes that many of the next writes answer -1.
typedef struct PortSave {
	int valid, header, suspended;
	unsigned part;
	uint8_t progress;
	uint8_t place[0x1E];
	unsigned fail;
	unsigned slot_writes, header_writes, erases;
	unsigned menu_screen, restores;
	unsigned settings_writes;       // AaPort_SettingsSave
	int settings_skip;              // the fast-forward setting it wrote (AA_FF_*)
	unsigned settings_byte;         // and the whole byte (AaSettings_Byte)
} PortSave;
extern PortSave port_save;

void Port_Reset(void);
extern unsigned port_view_picture;     // the picture last loaded
extern int port_view_pasted;           // and whether a detail went on it
void Port_CensusReport(void);   // the distinct asks of the trapped hooks, then cleared

// Point the harness's script hooks at a section it has read whole.
// `current` is 0 for the resident section, 1 for the part being played.
void Port_SetSection(int current, const uint8_t *bytes);

// What AaPort_PairAnimations hands out: a test sets it. Port_Reset leaves it.
extern const unsigned char *port_pair_animations;

#endif
