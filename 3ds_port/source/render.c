#include "render.h"
#include "render_spaceship.h"
#include "game_loop.h"
#include "fc3ds_server.h"
#include "menu_scene.h"
#include "minimap_frame.h"
#include "options.h"
#include "map_anim.h"
#include "render_anim.h"
#include "render_iso.h"
#include "sprites.h"
#include "ui.h"
#include "ui_anim.h"
#include "view.h"
#include <citro2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <string.h>

C2D_SpriteSheet g_spriteSheet;
static C2D_TextBuf g_textBuf;
static C2D_TextBuf s_bannerBuf;
static char s_banner_cached[64] = "";
static C2D_Text s_banner_txt;
static float s_banner_w = 0.0f;

static float s_slide_x = 0.0f;
static float s_panel_z = 0.0f;

void render_set_slide(float dx, float z_base)
{
    s_slide_x = dx;
    s_panel_z = z_base;
}

float render_slide_x(void)
{
    return s_slide_x;
}

static C2D_TextBuf s_staticTextBuf;
static C2D_Text s_txt_title;
static C2D_Text s_txt_tap_map_hint;
static C2D_Text s_txt_selected_dpad_move;
static C2D_Text s_txt_selected_tap_next;
static C2D_Text s_txt_selected_actions_hint;
static C2D_Text s_txt_goto_button_hint;
static C2D_Text s_txt_goto_destination_hint;
static C2D_Text s_txt_goto_cancel_hint;
static C2D_Text s_txt_paradrop_hint;
static C2D_Text s_txt_controls_hint_1;
static C2D_Text s_txt_controls_hint_2;
static C2D_Text s_txt_close;
static C2D_Text s_txt_research_title;
static C2D_Text s_txt_tax_science_title;
static C2D_Text s_txt_gov_title;
static C2D_Text s_txt_diplo_title;
static C2D_Text s_txt_choose_research_header;
static C2D_Text s_txt_tax_science_rates_header;
static C2D_Text s_txt_choose_government_header;
static C2D_Text s_txt_tech_tree_header;
static C2D_Text s_txt_gov_revolt_hint;
static C2D_Text s_txt_y_tree_view;
static C2D_Text s_txt_y_flat_list;
static C2D_Text s_txt_tap_choose;
static C2D_Text s_txt_strip_loading;
static C2D_Text s_txt_strip_opening;
static C2D_Text s_txt_strip_saving;
static C2D_Text s_txt_strip_turn;
static C2D_Text s_txt_bar[ACTIONBAR_COUNT];
static float s_bar_scale[ACTIONBAR_COUNT], s_bar_w[ACTIONBAR_COUNT];

typedef struct {
    const char *normalized_name;
    int sprite_idx;
} UnitSpriteMap;

static const UnitSpriteMap g_unit_sprites[] = {
    { "armor", sprites_unit_armor_idx },
    { "howitzer", sprites_unit_howitzer_idx },
    { "battleship", sprites_unit_battleship_idx },
    { "bomber", sprites_unit_bomber_idx },
    { "cannon", sprites_unit_cannon_idx },
    { "caravan", sprites_unit_caravan_idx },
    { "carrier", sprites_unit_carrier_idx },
    { "catapult", sprites_unit_catapult_idx },
    { "horsemen", sprites_unit_horsemen_idx },
    { "chariot", sprites_unit_chariot_idx },
    { "cruiser", sprites_unit_cruiser_idx },
    { "diplomat", sprites_unit_diplomat_idx },
    { "fighter", sprites_unit_fighter_idx },
    { "frigate", sprites_unit_frigate_idx },
    { "ironclad", sprites_unit_ironclad_idx },
    { "knights", sprites_unit_knights_idx },
    { "legion", sprites_unit_legion_idx },
    { "mech_inf", sprites_unit_mech_inf_idx },
    { "warriors", sprites_unit_warriors_idx },
    { "musketeers", sprites_unit_musketeers_idx },
    { "nuclear", sprites_unit_nuclear_idx },
    { "phalanx", sprites_unit_phalanx_idx },
    { "riflemen", sprites_unit_riflemen_idx },
    { "caravel", sprites_unit_caravel_idx },
    { "settlers", sprites_unit_settlers_idx },
    { "submarine", sprites_unit_submarine_idx },
    { "transport", sprites_unit_transport_idx },
    { "trireme", sprites_unit_trireme_idx },
    { "archers", sprites_unit_archers_idx },
    { "cavalry", sprites_unit_cavalry_idx },
    { "cruise_missile", sprites_unit_cruise_missile_idx },
    { "destroyer", sprites_unit_destroyer_idx },
    { "dragoons", sprites_unit_dragoons_idx },
    { "explorer", sprites_unit_explorer_idx },
    { "freight", sprites_unit_freight_idx },
    { "galleon", sprites_unit_galleon_idx },
    { "partisan", sprites_unit_partisan_idx },
    { "pikemen", sprites_unit_pikemen_idx },
    { "storm", sprites_unit_storm_idx },
    { "marines", sprites_unit_marines_idx },
    { "spy", sprites_unit_spy_idx },
    { "engineers", sprites_unit_engineers_idx },
    { "artillery", sprites_unit_artillery_idx },
    { "helicopter", sprites_unit_helicopter_idx },
    { "alpine_troops", sprites_unit_alpine_troops_idx },
    { "stealth_bomber", sprites_unit_stealth_bomber_idx },
    { "stealth_fighter", sprites_unit_stealth_fighter_idx },
    { "aegis_cruiser", sprites_unit_aegis_cruiser_idx },
    { "paratroopers", sprites_unit_paratroopers_idx },
    { "elephants", sprites_unit_elephants_idx },
    { "crusaders", sprites_unit_crusaders_idx },
    { "fanatics", sprites_unit_fanatics_idx },
    { "awacs", sprites_unit_awacs_idx },
    { "worker", sprites_unit_worker_idx },
    { "leader", sprites_unit_leader_idx },
    { "migrants", sprites_unit_migrants_idx },
    { "barbarian_leader", sprites_unit_barbarian_leader_idx },
};
static const int g_num_unit_sprites = 57;

static int get_unit_sprite(const char *rule_name)
{
    if (!rule_name || !rule_name[0]) return sprites_unit_idx;

    char norm[64] = {0};
    int j = 0;
    bool last_was_underscore = false;
    for (int i = 0; rule_name[i] && j < (int)sizeof(norm) - 1; i++) {
        char c = tolower((unsigned char)rule_name[i]);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            norm[j++] = c;
            last_was_underscore = false;
        } else {
            if (!last_was_underscore && j > 0) {
                norm[j++] = '_';
                last_was_underscore = true;
            }
        }
    }
    if (j > 0 && norm[j-1] == '_') {
        norm[j-1] = '\0';
    }

    for (int i = 0; i < g_num_unit_sprites; i++) {
        if (strcmp(norm, g_unit_sprites[i].normalized_name) == 0) {
            return g_unit_sprites[i].sprite_idx;
        }
    }

    // Fallback: try stripping trailing 's'
    int len = strlen(norm);
    if (len > 0 && norm[len-1] == 's') {
        norm[len-1] = '\0';
        for (int i = 0; i < g_num_unit_sprites; i++) {
            if (strcmp(norm, g_unit_sprites[i].normalized_name) == 0) {
                return g_unit_sprites[i].sprite_idx;
            }
        }
        norm[len-1] = 's'; // restore
    } else if (len < (int)sizeof(norm) - 2) {
        // Fallback: try adding trailing 's'
        norm[len] = 's';
        norm[len+1] = '\0';
        for (int i = 0; i < g_num_unit_sprites; i++) {
            if (strcmp(norm, g_unit_sprites[i].normalized_name) == 0) {
                return g_unit_sprites[i].sprite_idx;
            }
        }
    }
    return sprites_unit_idx; // fallback
}

#define TILE_PX   30   // tile size in pixels (overhead square grid)

void render_init(void)
{
    g_textBuf = C2D_TextBufNew(4096);
    s_bannerBuf = C2D_TextBufNew(96);
    s_banner_cached[0] = '\0';

    s_staticTextBuf = C2D_TextBufNew(4096);
    C2D_TextParse(&s_txt_title, s_staticTextBuf, "Freeciv 3DS");
    C2D_TextParse(&s_txt_tap_map_hint, s_staticTextBuf, "Tap the map to select a tile.");
    C2D_TextParse(&s_txt_selected_dpad_move, s_staticTextBuf, "Selected - D-Pad: move");
    C2D_TextParse(&s_txt_selected_tap_next, s_staticTextBuf, "Tap again: next unit");
    C2D_TextParse(&s_txt_selected_actions_hint, s_staticTextBuf, "B: Fortify/Sentry  X: Actions");
    C2D_TextParse(&s_txt_goto_button_hint, s_staticTextBuf, "Y: Disband  GOTO: multi-turn");
    C2D_TextParse(&s_txt_goto_destination_hint, s_staticTextBuf, "Goto: tap the destination tile");
    C2D_TextParse(&s_txt_goto_cancel_hint, s_staticTextBuf, "B, or tap the unit again: cancel");
    C2D_TextParse(&s_txt_paradrop_hint, s_staticTextBuf, "Paradrop: tap the tile to land on");
    C2D_TextParse(&s_txt_controls_hint_1, s_staticTextBuf, "Pan: D-Pad/Circle   SELECT: find units");
    C2D_TextParse(&s_txt_controls_hint_2, s_staticTextBuf, "A: End Turn  L: Research  R: Rates");
    C2D_TextParse(&s_txt_close, s_staticTextBuf, "Close");
    C2D_TextParse(&s_txt_research_title, s_staticTextBuf, "Research");
    C2D_TextParse(&s_txt_tax_science_title, s_staticTextBuf, "Tax & Science");
    C2D_TextParse(&s_txt_gov_title, s_staticTextBuf, "Government");
    C2D_TextParse(&s_txt_diplo_title, s_staticTextBuf, "Diplomacy");
    C2D_TextParse(&s_txt_choose_research_header, s_staticTextBuf, "Choose research");
    C2D_TextParse(&s_txt_tax_science_rates_header, s_staticTextBuf, "Tax / Science Rates");
    C2D_TextParse(&s_txt_choose_government_header, s_staticTextBuf, "Choose government");
    C2D_TextParse(&s_txt_tech_tree_header, s_staticTextBuf, "Tech tree (by tier)");
    C2D_TextParse(&s_txt_gov_revolt_hint, s_staticTextBuf, "Tap a government to revolt");
    C2D_TextParse(&s_txt_y_tree_view, s_staticTextBuf, "Y: Tree View");
    C2D_TextParse(&s_txt_y_flat_list, s_staticTextBuf, "Y: Flat List");
    C2D_TextParse(&s_txt_tap_choose, s_staticTextBuf, "Tap to choose");
    C2D_TextParse(&s_txt_strip_loading, s_staticTextBuf, "Generating world...");
    C2D_TextParse(&s_txt_strip_opening, s_staticTextBuf, "Loading the game...");
    C2D_TextParse(&s_txt_strip_saving, s_staticTextBuf, "Saving...");
    C2D_TextParse(&s_txt_strip_turn, s_staticTextBuf, "Other players move...");

    C2D_TextOptimize(&s_txt_title);
    C2D_TextOptimize(&s_txt_tap_map_hint);
    C2D_TextOptimize(&s_txt_selected_dpad_move);
    C2D_TextOptimize(&s_txt_selected_tap_next);
    C2D_TextOptimize(&s_txt_selected_actions_hint);
    C2D_TextOptimize(&s_txt_goto_button_hint);
    C2D_TextOptimize(&s_txt_goto_destination_hint);
    C2D_TextOptimize(&s_txt_goto_cancel_hint);
    C2D_TextOptimize(&s_txt_paradrop_hint);
    C2D_TextOptimize(&s_txt_controls_hint_1);
    C2D_TextOptimize(&s_txt_controls_hint_2);
    C2D_TextOptimize(&s_txt_close);
    C2D_TextOptimize(&s_txt_research_title);
    C2D_TextOptimize(&s_txt_tax_science_title);
    C2D_TextOptimize(&s_txt_gov_title);
    C2D_TextOptimize(&s_txt_diplo_title);
    C2D_TextOptimize(&s_txt_choose_research_header);
    C2D_TextOptimize(&s_txt_tax_science_rates_header);
    C2D_TextOptimize(&s_txt_choose_government_header);
    C2D_TextOptimize(&s_txt_tech_tree_header);
    C2D_TextOptimize(&s_txt_gov_revolt_hint);
    C2D_TextOptimize(&s_txt_y_tree_view);
    C2D_TextOptimize(&s_txt_y_flat_list);
    C2D_TextOptimize(&s_txt_tap_choose);
    C2D_TextOptimize(&s_txt_strip_loading);
    C2D_TextOptimize(&s_txt_strip_opening);
    C2D_TextOptimize(&s_txt_strip_saving);
    C2D_TextOptimize(&s_txt_strip_turn);

    // Measured, because the font of the console is wider than the emulator's.
    static const char *const BAR_LABELS[ACTIONBAR_COUNT] = {
        "RES", "TAX", "GOV", "DIP", "MSG", "SAV", "OPT", "GOTO"
    };
    for (int i = 0; i < ACTIONBAR_COUNT; i++) {
        const float max_w = ACTIONBAR_BTN_W - 4;
        float w = 0.0f;
        C2D_TextParse(&s_txt_bar[i], s_staticTextBuf, BAR_LABELS[i]);
        C2D_TextOptimize(&s_txt_bar[i]);
        C2D_TextGetDimensions(&s_txt_bar[i], 1.0f, 1.0f, &w, NULL);
        s_bar_scale[i] = w * 0.45f > max_w ? max_w / w : 0.45f;
        s_bar_w[i] = w * s_bar_scale[i];
    }
}

// Distinct per-player colors (index 0..). -1 -> neutral gray.
u32 owner_color(int idx)
{
    static const u32 pal[] = {
        0xFFF08040, // blue-ish (ABGR)
        0xFF3030E0, // red
        0xFF40C040, // green
        0xFF30D0F0, // yellow
        0xFFF0D030, // cyan
        0xFFC040C0, // magenta
        0xFF2080F0, // orange
        0xFFF0F0F0, // white
    };
    if (idx < 0) {
        return C2D_Color32(0x90, 0x90, 0x90, 0xFF);
    }
    return pal[idx % (int)(sizeof(pal) / sizeof(pal[0]))];
}

// z defaults to 0.0f via draw_text() below for every panel/HUD caller, which
// never has to compete with anything else - the one exception is
// render_toast(), which overlays the *actively-rendered* UI_MAP map (the
// only place in this file something is drawn on top of, rather than instead
// of, the map's own z~0.49-0.7 terrain/overlay/unit stack) and needs a z
// above that stack or the PICA200 depth test hides it, same failure mode as
// the panel-rect z-order bug this file already fixed once (see
// render_busy_indicator()'s comment).
static void draw_text_z(float x, float y, float z, float scale, u32 color, const char *str)
{
    C2D_Text txt;
    C2D_TextParse(&txt, g_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_DrawText(&txt, C2D_WithColor, x, y, z, scale, scale, color);
}

static void draw_text(float x, float y, float scale, u32 color, const char *str)
{
    draw_text_z(x, y, 0.0f, scale, color, str);
}

// Slide-aware panel helpers: shift horizontally by s_slide_x and lift depth
// by s_panel_z so sliding menu sub-screens draw cleanly over the landscape.
static inline void p_rect(float x, float y, float z, float w, float h, u32 color)
{
    C2D_DrawRectSolid(x + s_slide_x, y, z + s_panel_z, w, h, color);
}

static inline void p_text(float x, float y, float scale, u32 color, const char *str)
{
    draw_text_z(x + s_slide_x, y, s_panel_z, scale, color, str);
}

static inline void p_c2d_text(const C2D_Text *txt, float x, float y, float scale, u32 color)
{
    C2D_DrawText(txt, C2D_WithColor, x + s_slide_x, y, s_panel_z, scale, scale, color);
}

static void draw_text_fit_zx(float x, float y, float z, float scale, float max_w, u32 color, const char *str)
{
    C2D_Text txt;
    float w = 0.0f;
    C2D_TextParse(&txt, g_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
    if (w > max_w) {
        scale *= max_w / w;
    }
    C2D_DrawText(&txt, C2D_WithColor, x, y, z, scale, scale, color);
}

static inline void p_text_fit(float x, float y, float scale, float max_w, u32 color, const char *str)
{
    draw_text_fit_zx(x + s_slide_x, y, s_panel_z, scale, max_w, color, str);
}

// --- Minimap Globals ---
//
// Drawn as rects, one per run of same-coloured tiles in a row, not as a texture:
// real hardware sampled our dynamically built RGBA8 texture rotated by 90 degrees
// and stretched, and Azahar showed it differently again. A Large map has about
// 5000 tiles, see C2D_Init() in main.c.
static u32 *s_minimap_colors = NULL;   // [s_map_w * s_map_h], row-major C2D_Color32
static int s_map_w = 0, s_map_h = 0;
static bool s_minimap_initialized = false;
static int s_current_scan_y = 0;

static inline u32 dim_color(u32 color)
{
    u32 r = (color & 0xFF) >> 1;
    u32 g = ((color >> 8) & 0xFF) >> 1;
    u32 b = ((color >> 16) & 0xFF) >> 1;
    u32 a = (color >> 24) & 0xFF;
    return r | (g << 8) | (b << 16) | (a << 24);
}

static u32 get_minimap_tile_color(const MinimapTileInfo *info)
{
    if (info->visibility == 0) {
        return C2D_Color32(0, 0, 0, 255);
    }

    u32 color = C2D_Color32(0, 0, 0, 255);
    switch (info->terrain) {
    case TERRAIN_OCEAN:
        color = C2D_Color32(0x00, 0x33, 0x66, 0xFF);
        break;
    case TERRAIN_GRASSLAND:
        color = C2D_Color32(0x3B, 0x7A, 0x3B, 0xFF);
        break;
    case TERRAIN_PLAINS:
        color = C2D_Color32(0x8B, 0x9B, 0x4F, 0xFF);
        break;
    case TERRAIN_DESERT:
        color = C2D_Color32(0xD2, 0xB4, 0x8C, 0xFF);
        break;
    case TERRAIN_TUNDRA:
        color = C2D_Color32(0x80, 0x9A, 0x90, 0xFF);
        break;
    case TERRAIN_SWAMP:
        color = C2D_Color32(0x20, 0x40, 0x30, 0xFF);
        break;
    case TERRAIN_JUNGLE:
        color = C2D_Color32(0x1B, 0x4D, 0x1B, 0xFF);
        break;
    case TERRAIN_HILLS:
        color = C2D_Color32(0x5E, 0x6D, 0x3B, 0xFF);
        break;
    case TERRAIN_FOREST:
        color = C2D_Color32(0x22, 0x55, 0x22, 0xFF);
        break;
    case TERRAIN_MOUNTAINS:
        color = C2D_Color32(0x60, 0x60, 0x60, 0xFF);
        break;
    case TERRAIN_ARCTIC:
        color = C2D_Color32(0xE0, 0xF0, 0xFF, 0xFF);
        break;
    default:
        color = C2D_Color32(0, 0, 0, 255);
        break;
    }

    if (info->visibility == 2) {
        if (info->unit_owner >= 0) {
            color = owner_color(info->unit_owner);
        }
        if (info->city_owner >= 0) {
            color = owner_color(info->city_owner);
        }
    } else if (info->visibility == 1) {
        if (info->city_owner >= 0) {
            color = owner_color(info->city_owner);
        }
        color = dim_color(color);
    }

    return color;
}

static void init_minimap_if_needed(void)
{
    if (s_minimap_initialized) return;
    int turn = get_game_turn();
    if (turn <= 0) return;

    // Defer until the Freeciv world-gen is complete – game_map_is_empty() wraps
    // the internal map_is_empty() check (see game_loop.c / game_loop.h).
    // Without this guard, the minimap gets sized at the fallback 40x40 before the
    // server finishes generating the real map, causing a squashed layout on New Game.
    if (game_map_is_empty()) return;

    get_map_dimensions(&s_map_w, &s_map_h);
    if (s_map_w <= 0 || s_map_h <= 0) return;

    s_minimap_colors = (u32*)malloc(s_map_w * s_map_h * sizeof(u32));
    if (!s_minimap_colors) return;

    // Start every tile as opaque "unknown" black so the panel reads as a solid
    // radar screen until the progressive scan fills in real terrain.
    for (int i = 0; i < s_map_w * s_map_h; i++) {
        s_minimap_colors[i] = C2D_Color32(0, 0, 0, 0xFF);
    }

    s_current_scan_y = 0;
    s_minimap_initialized = true;
}

static void update_minimap_slice(int rows_per_frame)
{
    if (get_game_turn() <= 0) {
        render_forget_map();
        return;
    }

    if (!s_minimap_initialized) {
        init_minimap_if_needed();
        if (!s_minimap_initialized) return;
    }

    if (fc3ds_server_is_busy()) return;

    int start_y = s_current_scan_y;
    int end_y = start_y + rows_per_frame;
    if (end_y > s_map_h) {
        end_y = s_map_h;
    }

    for (int y = start_y; y < end_y; y++) {
        for (int x = 0; x < s_map_w; x++) {
            MinimapTileInfo info;
            get_minimap_tile_info(x, y, &info);
            s_minimap_colors[y * s_map_w + x] = get_minimap_tile_color(&info);
        }
    }

    s_current_scan_y = end_y;
    if (s_current_scan_y >= s_map_h) {
        s_current_scan_y = 0;
    }
}

// Cached snapshots for busy-frame redraws so nothing reads Freeciv state.
#define OH_MAX_TILES (14 * 11)
typedef struct {
    int x, y; // the map tile, for the edits of map_anim.c
    int draw_x, draw_y;
    bool is_sel, is_goto;
    TileInfo info;
    u8 mask_land;   // bits: N,S,E,W,NW,NE,SW,SE
    u8 mask_same;   // N | E<<1 | S<<2 | W<<3
    u8 mask_river;
    u8 mask_road;
    u8 mask_rail;
    u8 mask_maglev;
} OverheadCachedTile;

typedef struct {
    bool valid;
    int count;
    OverheadCachedTile tiles[OH_MAX_TILES];
} OverheadCache;

typedef struct {
    bool valid;
    bool has_sel;
    TileInfo sel;
    HudInfo hud;
    int sel_x, sel_y, armed_unit_id, cam_x, cam_y, turn;
    int tap;
    bool wraps_x, wraps_y;
} TopCache;

static OverheadCache s_oh_cache;
static int s_oh_cam_x, s_oh_cam_y; // of the cached frame
static TopCache s_top_cache;

void render_forget_map(void)
{
    free(s_minimap_colors);
    s_minimap_colors = NULL;
    s_minimap_initialized = false;
    s_oh_cache.valid = false;
    s_oh_cache.count = 0;
    s_top_cache.valid = false;
    render_iso_forget_cache();
}

void render_deinit(void)
{
    render_forget_map();
    if (s_staticTextBuf) {
        C2D_TextBufDelete(s_staticTextBuf);
        s_staticTextBuf = NULL;
    }
    if (s_bannerBuf) {
        C2D_TextBufDelete(s_bannerBuf);
        s_bannerBuf = NULL;
        s_banner_cached[0] = '\0';
    }
}

// Like draw_text(), but shrinks the text if it would be wider than max_w.
static void draw_text_fit(float x, float y, float scale, float max_w, u32 color, const char *str)
{
    C2D_Text txt;
    float w = 0.0f;
    C2D_TextParse(&txt, g_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
    if (w > max_w) {
        scale *= max_w / w;
    }
    C2D_DrawText(&txt, C2D_WithColor, x, y, 0.0f, scale, scale, color);
}

static void draw_hollow_rect(float x, float y, float w, float h, float thickness, u32 color)
{
    C2D_DrawRectSolid(x, y, 0.5f, w, thickness, color);
    C2D_DrawRectSolid(x, y + h - thickness, 0.5f, w, thickness, color);
    C2D_DrawRectSolid(x, y, 0.5f, thickness, h, color);
    C2D_DrawRectSolid(x + w - thickness, y, 0.5f, thickness, h, color);
}

// The overhead view: the bottom screen is a rectangle on the square minimap.
// On a side that doesn't wrap, the rectangle is kept inside the map.
static void draw_overhead_frame(float dest_x, float dest_y, float S, int cam_x, int cam_y,
                                bool wraps_x, bool wraps_y)
{
    // Draw camera frustum
    float viewport_w_tiles = 320.0f / 30.0f;
    float viewport_h_tiles = 240.0f / 30.0f;

    float tile_cam_x = (float)cam_x / 30.0f;
    float tile_cam_y = (float)cam_y / 30.0f;

    if (wraps_x) {
        tile_cam_x = fmodf(tile_cam_x, (float)s_map_w);
        if (tile_cam_x < 0.0f) tile_cam_x += s_map_w;
    } else {
        if (tile_cam_x < 0.0f) tile_cam_x = 0.0f;
        if (tile_cam_x + viewport_w_tiles > s_map_w) tile_cam_x = s_map_w - viewport_w_tiles;
    }

    if (wraps_y) {
        tile_cam_y = fmodf(tile_cam_y, (float)s_map_h);
        if (tile_cam_y < 0.0f) tile_cam_y += s_map_h;
    } else {
        if (tile_cam_y < 0.0f) tile_cam_y = 0.0f;
        if (tile_cam_y + viewport_h_tiles > s_map_h) tile_cam_y = s_map_h - viewport_h_tiles;
    }

    u32 frustum_color = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);

    if (wraps_x && (tile_cam_x + viewport_w_tiles > s_map_w)) {
        float first_w_tiles = (float)s_map_w - tile_cam_x;
        float second_w_tiles = viewport_w_tiles - first_w_tiles;

        draw_hollow_rect(dest_x + tile_cam_x * S, dest_y + tile_cam_y * S,
                         first_w_tiles * S, viewport_h_tiles * S, 1.5f, frustum_color);
        draw_hollow_rect(dest_x, dest_y + tile_cam_y * S,
                         second_w_tiles * S, viewport_h_tiles * S, 1.5f, frustum_color);
    } else {
        draw_hollow_rect(dest_x + tile_cam_x * S, dest_y + tile_cam_y * S,
                         viewport_w_tiles * S, viewport_h_tiles * S, 1.5f, frustum_color);
    }
}

// The isometric view: the bottom screen is a diamond on the square minimap. Its
// corners are the corners of the screen, in tile coordinates, as floats.
static void draw_iso_frame(float dest_x, float dest_y, float S, int cam_x, int cam_y,
                           bool wraps_x, bool wraps_y)
{
    // Top left, top right, bottom right, bottom left, in world pixels.
    const float wx[4] = { cam_x, cam_x + 320.0f, cam_x + 320.0f, cam_x };
    const float wy[4] = { cam_y, cam_y, cam_y + 240.0f, cam_y + 240.0f };
    float corner[4][2];
    for (int i = 0; i < 4; i++) {
        minimap_iso_tile(wx[i], wy[i], &corner[i][0], &corner[i][1]);
    }

    FrameLine lines[FRAME_MAX_LINES];
    int n = minimap_frame(corner, (float)s_map_w, (float)s_map_h, wraps_x, wraps_y,
                          lines, FRAME_MAX_LINES);
    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    for (int i = 0; i < n; i++) {
        C2D_DrawLine(dest_x + lines[i].x1 * S, dest_y + lines[i].y1 * S, white,
                     dest_x + lines[i].x2 * S, dest_y + lines[i].y2 * S, white, 1.5f, 0.5f);
    }
}

static void render_top_screen_impl(const TileInfo *sel, const HudInfo *hud, int sel_x, int sel_y,
                                   int armed_unit_id, int tap, int cam_x, int cam_y,
                                   int turn, bool wraps_x, bool wraps_y)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 label = C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF);

    char line[96];

    // --- Title bar ---
    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2,  C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    if (hud && hud->person[0]) {
        draw_text_fit(8, 5, 0.8f, 290.0f, white, hud->person);
    } else {
        C2D_DrawText(&s_txt_title, C2D_WithColor, 8, 5, 0.0f, 0.85f, 0.85f, white);
    }
    if (turn > 0) {
        snprintf(line, sizeof(line), "Turn %d", turn);
        draw_text(310, 8, 0.6f, white, line);
    }

    // Everything in the left column ends before the minimap panel at x=228.
    const float COL_W = 214.0f;

    // --- Treasury and research ---
    if (turn > 0) {
        const CivInfo *civ = &hud->civ;
        snprintf(line, sizeof(line), "Gold %d (%+d)", civ->gold, civ->gold_per_turn);
        draw_text_fit(8, 36, 0.55f, COL_W, C2D_Color32(0xFF, 0xE0, 0x60, 0xFF), line);
        if (civ->research_turns >= 0) {
            snprintf(line, sizeof(line), "%s: %d turn%s", civ->research_name,
                     civ->research_turns, civ->research_turns == 1 ? "" : "s");
        } else {
            snprintf(line, sizeof(line), "%s: no science yet", civ->research_name);
        }
        draw_text_fit(8, 51, 0.5f, COL_W, C2D_Color32(0x90, 0xD0, 0xFF, 0xFF), line);
    } else {
        draw_text(8, 40, 0.7f, white, "Generating world...");
    }

    // --- Selected tile panel ---
    if (sel && sel_x >= 0) {
        const TileDetails *tile = &hud->tile;
        snprintf(line, sizeof(line), "(%d, %d) %s", sel_x, sel_y,
                 tile->explored ? tile->terrain : "Unexplored");
        draw_text_fit(8, 70, 0.6f, COL_W, white, line);
        if (tile->explored) {
            snprintf(line, sizeof(line), "Food %d  Shields %d  Trade %d",
                     tile->food, tile->shields, tile->trade);
            draw_text_fit(8, 87, 0.5f, COL_W, dim, line);
            draw_text_fit(8, 101, 0.45f, COL_W, label, tile->extras);
        }

        float y = 116;
        if (tile->explored && sel->city_owner >= 0) {
            snprintf(line, sizeof(line), "City: %s  (size %d, P%d)",
                     sel->city_name[0] ? sel->city_name : "?",
                     sel->city_size, sel->city_owner);
            draw_text_fit(8, y, 0.55f, COL_W, owner_color(sel->city_owner), line);
            y += 17;
        }
        // The map hides units under fog of war, so don't name them here.
        if (sel->visibility == 2 && sel->unit_owner >= 0) {
            snprintf(line, sizeof(line), "Unit: %s  x%d (P%d)",
                     sel->unit_name[0] ? sel->unit_name : "?",
                     sel->num_units, sel->unit_owner);
            draw_text_fit(8, y, 0.55f, COL_W, owner_color(sel->unit_owner), line);
            y += 17;

            if (armed_unit_id >= 0) {
                u32 selected = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
                if (sel->unit_carry[0]) {
                    // Shares the line: there is no room for another one in a city.
                    const char *more = sel->unit_activity[0] ? sel->unit_activity
                                       : sel->num_units > 1 ? "tap for next" : "D-Pad to move";
                    snprintf(line, sizeof(line), "%s - %s", sel->unit_carry, more);
                    draw_text_fit(8, y, 0.5f, COL_W, selected, line);
                } else if (sel->unit_activity[0]) {
                    snprintf(line, sizeof(line), "Now: %s", sel->unit_activity);
                    draw_text_fit(8, y, 0.5f, COL_W, selected, line);
                } else {
                    C2D_DrawText(sel->num_units > 1 ? &s_txt_selected_tap_next : &s_txt_selected_dpad_move,
                                 C2D_WithColor, 8, y, 0.0f, 0.5f, 0.5f, selected);
                }
                y += 15;
                C2D_DrawText(&s_txt_selected_actions_hint, C2D_WithColor, 8, y, 0.0f, 0.5f, 0.5f, selected);
                y += 15;
                C2D_DrawText(&s_txt_goto_button_hint, C2D_WithColor, 8, y, 0.0f, 0.5f, 0.5f, selected);
            }
        }
    } else {
        C2D_DrawText(&s_txt_tap_map_hint, C2D_WithColor, 8, 76, 0.0f, 0.55f, 0.55f, label);
    }

    // --- Bottom strip: goto or paradrop prompt, else messages, else the controls ---
    C2D_DrawRectSolid(0, 198, 0.0f, 400, 1, C2D_Color32(0x40, 0x58, 0x74, 0xFF));
    if (tap != TAP_SELECTS) {
        // Overrides the strip entirely while armed -
        // this is the only input that matters until the next map tap lands.
        u32 warn = C2D_Color32(0xFF, 0xD0, 0x40, 0xFF);
        C2D_DrawText(tap == TAP_GOTO ? &s_txt_goto_destination_hint : &s_txt_paradrop_hint, C2D_WithColor, 8, 202, 0.0f, 0.55f, 0.55f, warn);
        C2D_DrawText(&s_txt_goto_cancel_hint, C2D_WithColor, 8, 220, 0.0f, 0.5f, 0.5f, warn);
    } else if (hud->message_count > 0) {
        for (int i = 0; i < hud->message_count; i++) {
            const MessageLine *msg = &hud->messages[i];
            // Most messages come from ending the previous turn, before the
            // turn number goes up.
            draw_text_fit(8, 200 + 13 * i, 0.43f, 384.0f,
                          msg->turn >= turn - 1 ? white : label, msg->text);
        }
    } else {
        C2D_DrawText(&s_txt_controls_hint_1, C2D_WithColor, 8, 202, 0.0f, 0.5f, 0.5f, label);
        C2D_DrawText(&s_txt_controls_hint_2, C2D_WithColor, 8, 220, 0.0f, 0.5f, 0.5f, label);
    }

    // --- Minimap drawing ---
    if (s_minimap_initialized) {
        // Minimap panel box, right of the left column (COL_W) and above the
        // bottom strip. Map is scaled uniformly to fit and centered in the box.
        const float PANEL_X = 228.0f, PANEL_Y = 38.0f, PANEL_W = 168.0f, PANEL_H = 156.0f;
        float scale_x = PANEL_W / s_map_w;
        float scale_y = PANEL_H / s_map_h;
        float S = scale_x < scale_y ? scale_x : scale_y;
        if (S < 1.0f) S = 1.0f;

        float dest_x = PANEL_X + (PANEL_W - s_map_w * S) / 2.0f;
        float dest_y = PANEL_Y + (PANEL_H - s_map_h * S) / 2.0f;

        // Draw solid background to clearly show map edges
        C2D_DrawRectSolid(dest_x, dest_y, 0.0f, s_map_w * S, s_map_h * S, C2D_Color32(20, 30, 40, 255));

        // Draw the map as per-tile rects, run-length-encoded per row: merge a run of
        // consecutive same-colour tiles into one wide rect (a mostly-uniform row -
        // ocean, or unexplored - collapses to a handful of rects). Same coordinate
        // system as the viewfinder below, so they align by construction. A tile rect
        // is drawn 1px oversized (ceilf) to avoid seams from fractional S.
        float tile_px = ceilf(S);
        for (int ty = 0; ty < s_map_h; ty++) {
            int rx = 0;
            while (rx < s_map_w) {
                u32 c = s_minimap_colors[ty * s_map_w + rx];
                int run = 1;
                while (rx + run < s_map_w &&
                       s_minimap_colors[ty * s_map_w + rx + run] == c) {
                    run++;
                }
                C2D_DrawRectSolid(dest_x + rx * S, dest_y + ty * S, 0.1f,
                                  run * S + (tile_px - S), tile_px, c);
                rx += run;
            }
        }

        if (g_view == VIEW_ISO) {
            draw_iso_frame(dest_x, dest_y, S, cam_x, cam_y, wraps_x, wraps_y);
        } else {
            draw_overhead_frame(dest_x, dest_y, S, cam_x, cam_y, wraps_x, wraps_y);
        }
    }
}

void render_top_screen(const TileInfo *sel, const HudInfo *hud, int sel_x, int sel_y, int armed_unit_id,
                       int touch_px, int touch_py, int tap, int cam_x, int cam_y)
{
    int turn = get_game_turn();
    bool wraps_x = map_wraps_x();
    bool wraps_y = map_wraps_y();
    update_minimap_slice(5);

    s_top_cache.valid = true;
    s_top_cache.has_sel = (sel != NULL);
    if (sel) s_top_cache.sel = *sel;
    if (hud) s_top_cache.hud = *hud;
    s_top_cache.sel_x = sel_x;
    s_top_cache.sel_y = sel_y;
    s_top_cache.armed_unit_id = armed_unit_id;
    s_top_cache.tap = tap;
    s_top_cache.cam_x = cam_x;
    s_top_cache.cam_y = cam_y;
    s_top_cache.turn = turn;
    s_top_cache.wraps_x = wraps_x;
    s_top_cache.wraps_y = wraps_y;

    render_top_screen_impl(sel, hud, sel_x, sel_y, armed_unit_id,
                           tap, cam_x, cam_y, turn, wraps_x, wraps_y);
    (void)touch_px; (void)touch_py;
}

void render_top_screen_cached(void)
{
    if (!s_top_cache.valid) {
        return;
    }
    render_top_screen_impl(s_top_cache.has_sel ? &s_top_cache.sel : NULL,
                           &s_top_cache.hud, s_top_cache.sel_x, s_top_cache.sel_y,
                           s_top_cache.armed_unit_id, s_top_cache.tap,
                           s_top_cache.cam_x, s_top_cache.cam_y,
                           s_top_cache.turn, s_top_cache.wraps_x, s_top_cache.wraps_y);
}
// Neighbour lookups for coastline / terrain-edge matching. Coordinates are
// native; on a wrapping axis an out-of-range x/y is a real neighbour across the
// seam (get_tile_type wraps it), so only a *non-wrapping* edge is "off the map".
static bool is_land(int x, int y, int map_w, int map_h)
{
    if ((x < 0 || x >= map_w) && !map_wraps_x()) return false;
    if ((y < 0 || y >= map_h) && !map_wraps_y()) return false;
    return get_tile_type(x, y) != TERRAIN_OCEAN;
}

static bool is_same_terrain(int x, int y, int map_w, int map_h, TerrainType center_type)
{
    // Off a non-wrapping edge: treat as "same" so no coastline frame is drawn
    // against the true map boundary (matches the pre-wrap behaviour there).
    if ((x < 0 || x >= map_w) && !map_wraps_x()) return true;
    if ((y < 0 || y >= map_h) && !map_wraps_y()) return true;
    return get_tile_type(x, y) == center_type;
}

static const int plains_sprites[16] = {
    sprites_plains_n0e0s0w0_idx, sprites_plains_n1e0s0w0_idx, sprites_plains_n0e1s0w0_idx, sprites_plains_n1e1s0w0_idx,
    sprites_plains_n0e0s1w0_idx, sprites_plains_n1e0s1w0_idx, sprites_plains_n0e1s1w0_idx, sprites_plains_n1e1s1w0_idx,
    sprites_plains_n0e0s0w1_idx, sprites_plains_n1e0s0w1_idx, sprites_plains_n0e1s0w1_idx, sprites_plains_n1e1s0w1_idx,
    sprites_plains_n0e0s1w1_idx, sprites_plains_n1e0s1w1_idx, sprites_plains_n0e1s1w1_idx, sprites_plains_n1e1s1w1_idx
};
static const int desert_sprites[16] = {
    sprites_desert_n0e0s0w0_idx, sprites_desert_n1e0s0w0_idx, sprites_desert_n0e1s0w0_idx, sprites_desert_n1e1s0w0_idx,
    sprites_desert_n0e0s1w0_idx, sprites_desert_n1e0s1w0_idx, sprites_desert_n0e1s1w0_idx, sprites_desert_n1e1s1w0_idx,
    sprites_desert_n0e0s0w1_idx, sprites_desert_n1e0s0w1_idx, sprites_desert_n0e1s0w1_idx, sprites_desert_n1e1s0w1_idx,
    sprites_desert_n0e0s1w1_idx, sprites_desert_n1e0s1w1_idx, sprites_desert_n0e1s1w1_idx, sprites_desert_n1e1s1w1_idx
};
static const int tundra_sprites[16] = {
    sprites_tundra_n0e0s0w0_idx, sprites_tundra_n1e0s0w0_idx, sprites_tundra_n0e1s0w0_idx, sprites_tundra_n1e1s0w0_idx,
    sprites_tundra_n0e0s1w0_idx, sprites_tundra_n1e0s1w0_idx, sprites_tundra_n0e1s1w0_idx, sprites_tundra_n1e1s1w0_idx,
    sprites_tundra_n0e0s0w1_idx, sprites_tundra_n1e0s0w1_idx, sprites_tundra_n0e1s0w1_idx, sprites_tundra_n1e1s0w1_idx,
    sprites_tundra_n0e0s1w1_idx, sprites_tundra_n1e0s1w1_idx, sprites_tundra_n0e1s1w1_idx, sprites_tundra_n1e1s1w1_idx
};
static const int swamp_sprites[16] = {
    sprites_swamp_n0e0s0w0_idx, sprites_swamp_n1e0s0w0_idx, sprites_swamp_n0e1s0w0_idx, sprites_swamp_n1e1s0w0_idx,
    sprites_swamp_n0e0s1w0_idx, sprites_swamp_n1e0s1w0_idx, sprites_swamp_n0e1s1w0_idx, sprites_swamp_n1e1s1w0_idx,
    sprites_swamp_n0e0s0w1_idx, sprites_swamp_n1e0s0w1_idx, sprites_swamp_n0e1s0w1_idx, sprites_swamp_n1e1s0w1_idx,
    sprites_swamp_n0e0s1w1_idx, sprites_swamp_n1e0s1w1_idx, sprites_swamp_n0e1s1w1_idx, sprites_swamp_n1e1s1w1_idx
};
static const int jungle_sprites[16] = {
    sprites_jungle_n0e0s0w0_idx, sprites_jungle_n1e0s0w0_idx, sprites_jungle_n0e1s0w0_idx, sprites_jungle_n1e1s0w0_idx,
    sprites_jungle_n0e0s1w0_idx, sprites_jungle_n1e0s1w0_idx, sprites_jungle_n0e1s1w0_idx, sprites_jungle_n1e1s1w0_idx,
    sprites_jungle_n0e0s0w1_idx, sprites_jungle_n1e0s0w1_idx, sprites_jungle_n0e1s0w1_idx, sprites_jungle_n1e1s0w1_idx,
    sprites_jungle_n0e0s1w1_idx, sprites_jungle_n1e0s1w1_idx, sprites_jungle_n0e1s1w1_idx, sprites_jungle_n1e1s1w1_idx
};
static const int hills_sprites[16] = {
    sprites_hills_n0e0s0w0_idx, sprites_hills_n1e0s0w0_idx, sprites_hills_n0e1s0w0_idx, sprites_hills_n1e1s0w0_idx,
    sprites_hills_n0e0s1w0_idx, sprites_hills_n1e0s1w0_idx, sprites_hills_n0e1s1w0_idx, sprites_hills_n1e1s1w0_idx,
    sprites_hills_n0e0s0w1_idx, sprites_hills_n1e0s0w1_idx, sprites_hills_n0e1s0w1_idx, sprites_hills_n1e1s0w1_idx,
    sprites_hills_n0e0s1w1_idx, sprites_hills_n1e0s1w1_idx, sprites_hills_n0e1s1w1_idx, sprites_hills_n1e1s1w1_idx
};
static const int forest_sprites[16] = {
    sprites_forest_n0e0s0w0_idx, sprites_forest_n1e0s0w0_idx, sprites_forest_n0e1s0w0_idx, sprites_forest_n1e1s0w0_idx,
    sprites_forest_n0e0s1w0_idx, sprites_forest_n1e0s1w0_idx, sprites_forest_n0e1s1w0_idx, sprites_forest_n1e1s1w0_idx,
    sprites_forest_n0e0s0w1_idx, sprites_forest_n1e0s0w1_idx, sprites_forest_n0e1s0w1_idx, sprites_forest_n1e1s0w1_idx,
    sprites_forest_n0e0s1w1_idx, sprites_forest_n1e0s1w1_idx, sprites_forest_n0e1s1w1_idx, sprites_forest_n1e1s1w1_idx
};
static const int mountains_sprites[16] = {
    sprites_mountains_n0e0s0w0_idx, sprites_mountains_n1e0s0w0_idx, sprites_mountains_n0e1s0w0_idx, sprites_mountains_n1e1s0w0_idx,
    sprites_mountains_n0e0s1w0_idx, sprites_mountains_n1e0s1w0_idx, sprites_mountains_n0e1s1w0_idx, sprites_mountains_n1e1s1w0_idx,
    sprites_mountains_n0e0s0w1_idx, sprites_mountains_n1e0s0w1_idx, sprites_mountains_n0e1s0w1_idx, sprites_mountains_n1e1s0w1_idx,
    sprites_mountains_n0e0s1w1_idx, sprites_mountains_n1e0s1w1_idx, sprites_mountains_n0e1s1w1_idx, sprites_mountains_n1e1s1w1_idx
};
static const int arctic_sprites[16] = {
    sprites_arctic_n0e0s0w0_idx, sprites_arctic_n1e0s0w0_idx, sprites_arctic_n0e1s0w0_idx, sprites_arctic_n1e1s0w0_idx,
    sprites_arctic_n0e0s1w0_idx, sprites_arctic_n1e0s1w0_idx, sprites_arctic_n0e1s1w0_idx, sprites_arctic_n1e1s1w0_idx,
    sprites_arctic_n0e0s0w1_idx, sprites_arctic_n1e0s0w1_idx, sprites_arctic_n0e1s0w1_idx, sprites_arctic_n1e1s0w1_idx,
    sprites_arctic_n0e0s1w1_idx, sprites_arctic_n1e0s1w1_idx, sprites_arctic_n0e1s1w1_idx, sprites_arctic_n1e1s1w1_idx
};

static const int *terrain_match_sprites[] = {
    NULL, // TERRAIN_OCEAN
    NULL, // TERRAIN_GRASSLAND
    plains_sprites,
    desert_sprites,
    tundra_sprites,
    swamp_sprites,
    jungle_sprites,
    hills_sprites,
    forest_sprites,
    mountains_sprites,
    arctic_sprites
};

static const int road_sprites[16] = {
    sprites_road_isolated_idx,
    sprites_road_n1e0s0w0_idx, sprites_road_n0e1s0w0_idx, sprites_road_n1e1s0w0_idx,
    sprites_road_n0e0s1w0_idx, sprites_road_n1e0s1w0_idx, sprites_road_n0e1s1w0_idx, sprites_road_n1e1s1w0_idx,
    sprites_road_n0e0s0w1_idx, sprites_road_n1e0s0w1_idx, sprites_road_n0e1s0w1_idx, sprites_road_n1e1s0w1_idx,
    sprites_road_n0e0s1w1_idx, sprites_road_n1e0s1w1_idx, sprites_road_n0e1s1w1_idx, sprites_road_n1e1s1w1_idx
};

static const int rail_sprites[16] = {
    sprites_rail_isolated_idx,
    sprites_rail_n1e0s0w0_idx, sprites_rail_n0e1s0w0_idx, sprites_rail_n1e1s0w0_idx,
    sprites_rail_n0e0s1w0_idx, sprites_rail_n1e0s1w0_idx, sprites_rail_n0e1s1w0_idx, sprites_rail_n1e1s1w0_idx,
    sprites_rail_n0e0s0w1_idx, sprites_rail_n1e0s0w1_idx, sprites_rail_n0e1s0w1_idx, sprites_rail_n1e1s0w1_idx,
    sprites_rail_n0e0s1w1_idx, sprites_rail_n1e0s1w1_idx, sprites_rail_n0e1s1w1_idx, sprites_rail_n1e1s1w1_idx
};

static const int maglev_sprites[16] = {
    sprites_maglev_isolated_idx,
    sprites_maglev_n1e0s0w0_idx, sprites_maglev_n0e1s0w0_idx, sprites_maglev_n1e1s0w0_idx,
    sprites_maglev_n0e0s1w0_idx, sprites_maglev_n1e0s1w0_idx, sprites_maglev_n0e1s1w0_idx, sprites_maglev_n1e1s1w0_idx,
    sprites_maglev_n0e0s0w1_idx, sprites_maglev_n1e0s0w1_idx, sprites_maglev_n0e1s0w1_idx, sprites_maglev_n1e1s0w1_idx,
    sprites_maglev_n0e0s1w1_idx, sprites_maglev_n1e0s1w1_idx, sprites_maglev_n0e1s1w1_idx, sprites_maglev_n1e1s1w1_idx
};

static const int river_sprites[16] = {
    sprites_river_n0e0s0w0_idx,
    sprites_river_n1e0s0w0_idx, sprites_river_n0e1s0w0_idx, sprites_river_n1e1s0w0_idx,
    sprites_river_n0e0s1w0_idx, sprites_river_n1e0s1w0_idx, sprites_river_n0e1s1w0_idx, sprites_river_n1e1s1w0_idx,
    sprites_river_n0e0s0w1_idx, sprites_river_n1e0s0w1_idx, sprites_river_n0e1s0w1_idx, sprites_river_n1e1s0w1_idx,
    sprites_river_n0e0s1w1_idx, sprites_river_n1e0s1w1_idx, sprites_river_n0e1s1w1_idx, sprites_river_n1e1s1w1_idx
};

static const int darkness_sprites[16] = {
    0,
    sprites_tx_darkness_n1e0s0w0_idx, sprites_tx_darkness_n0e1s0w0_idx, sprites_tx_darkness_n1e1s0w0_idx,
    sprites_tx_darkness_n0e0s1w0_idx, sprites_tx_darkness_n1e0s1w0_idx, sprites_tx_darkness_n0e1s1w0_idx, sprites_tx_darkness_n1e1s1w0_idx,
    sprites_tx_darkness_n0e0s0w1_idx, sprites_tx_darkness_n1e0s0w1_idx, sprites_tx_darkness_n0e1s0w1_idx, sprites_tx_darkness_n1e1s0w1_idx,
    sprites_tx_darkness_n0e0s1w1_idx, sprites_tx_darkness_n1e0s1w1_idx, sprites_tx_darkness_n0e1s1w1_idx, sprites_tx_darkness_n1e1s1w1_idx
};

typedef struct {
    const char *graphic_str;
    int sprite_idx;
} ResourceSpriteMap;

static const ResourceSpriteMap g_resource_sprites[] = {
    { "ts.spice", sprites_ts_spice_idx },
    { "ts.furs", sprites_ts_furs_idx },
    { "ts.peat", sprites_ts_peat_idx },
    { "ts.arctic_ivory", sprites_ts_arctic_ivory_idx },
    { "ts.fruit", sprites_ts_fruit_idx },
    { "ts.iron", sprites_ts_iron_idx },
    { "ts.whales", sprites_ts_whales_idx },
    { "ts.wheat", sprites_ts_wheat_idx },
    { "ts.pheasant", sprites_ts_pheasant_idx },
    { "ts.buffalo", sprites_ts_buffalo_idx },
    { "ts.silk", sprites_ts_silk_idx },
    { "ts.wine", sprites_ts_wine_idx },
    { "ts.seals", sprites_ts_seals_idx },
    { "ts.oasis", sprites_ts_oasis_idx },
    { "ts.forest_game", sprites_ts_forest_game_idx },
    { "ts.grassland_resources", sprites_ts_grassland_resources_idx },
    { "ts.coal", sprites_ts_coal_idx },
    { "ts.gems", sprites_ts_gems_idx },
    { "ts.gold", sprites_ts_gold_idx },
    { "ts.fish", sprites_ts_fish_idx },
    { "ts.horses", sprites_ts_horses_idx },
    { "ts.river_resources", sprites_ts_river_resources_idx },
    { "ts.oil", sprites_ts_oil_idx },
    { "ts.tundra_game", sprites_ts_tundra_game_idx },
    { "ts.aluminum", sprites_ts_aluminum_idx },
    { "ts.uranium", sprites_ts_uranium_idx },
    { "ts.saltpeter", sprites_ts_saltpeter_idx },
    { "ts.elephant", sprites_ts_elephant_idx }
};
static const int g_num_resource_sprites = sizeof(g_resource_sprites) / sizeof(g_resource_sprites[0]);

static int get_resource_sprite(const char *graphic_str)
{
    if (!graphic_str || !graphic_str[0]) return -1;
    for (int i = 0; i < g_num_resource_sprites; i++) {
        if (strcasecmp(graphic_str, g_resource_sprites[i].graphic_str) == 0) {
            return g_resource_sprites[i].sprite_idx;
        }
    }
    return -1;
}

static void draw_ocean_cell(int draw_x, int draw_y, int dx, int dy, int b0, int b1, int b2, const int* sprites)
{
    int idx = (b2 << 2) | (b1 << 1) | b0;
    C2D_Image img = C2D_SpriteSheetGetImage(g_spriteSheet, sprites[idx]);
    C2D_DrawImageAt(img, draw_x + dx, draw_y + dy, 0.49f, NULL, 1.0f, 1.0f);
}

static void draw_tile_entities(const TileInfo *info, int draw_x, int draw_y)
{
    // City takes visual priority over a stacked unit.
    if (info->city_owner >= 0) {
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_city_idx),
                        draw_x, draw_y, 0.6f, NULL, 1.0f, 1.0f);
        C2D_DrawRectSolid(draw_x + 11, draw_y - 3, 0.65f, 8, 5,
                          owner_color(info->city_owner));
    } else if (info->unit_owner >= 0 && !(map_anim_active() && map_anim_hides(info->unit_id))) {
        int sprite_idx = get_unit_sprite(info->unit_name);
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprite_idx),
                        draw_x, draw_y, 0.6f, NULL, 1.0f, 1.0f);
        C2D_DrawRectSolid(draw_x + 11, draw_y - 3, 0.65f, 8, 5,
                          owner_color(info->unit_owner));
    }
}

static void draw_selection(int draw_x, int draw_y)
{
    u32 hi = C2D_Color32(0xFF, 0xF0, 0x30, 0xFF); // yellow border
    float z = 0.7f;
    C2D_DrawRectSolid(draw_x,              draw_y,              z, TILE_PX, 2, hi); // top
    C2D_DrawRectSolid(draw_x,              draw_y + TILE_PX-2,  z, TILE_PX, 2, hi); // bottom
    C2D_DrawRectSolid(draw_x,              draw_y,              z, 2, TILE_PX, hi); // left
    C2D_DrawRectSolid(draw_x + TILE_PX-2,  draw_y,              z, 2, TILE_PX, hi); // right
}

// Goto target marker, a small diamond on the destination tile. z=0.75 is above
// everything else the tile loop draws (units and the selection are at 0.6-0.7).
static void draw_goto_marker(int draw_x, int draw_y)
{
    u32 c = C2D_Color32(0xFF, 0xA0, 0x20, 0xFF); // orange
    float z = 0.75f;
    int cx = draw_x + TILE_PX / 2, cy = draw_y + TILE_PX / 2;
    C2D_DrawRectSolid(cx - 5, cy - 2, z, 10, 4, c);
    C2D_DrawRectSolid(cx - 2, cy - 5, z, 4, 10, c);
}

static const int s_coast_u_sprites[8] = {
    sprites_coast_cell_u000_idx, sprites_coast_cell_u100_idx, sprites_coast_cell_u010_idx, sprites_coast_cell_u110_idx,
    sprites_coast_cell_u001_idx, sprites_coast_cell_u101_idx, sprites_coast_cell_u011_idx, sprites_coast_cell_u111_idx
};
static const int s_coast_r_sprites[8] = {
    sprites_coast_cell_r000_idx, sprites_coast_cell_r100_idx, sprites_coast_cell_r010_idx, sprites_coast_cell_r110_idx,
    sprites_coast_cell_r001_idx, sprites_coast_cell_r101_idx, sprites_coast_cell_r011_idx, sprites_coast_cell_r111_idx
};
static const int s_coast_l_sprites[8] = {
    sprites_coast_cell_l000_idx, sprites_coast_cell_l100_idx, sprites_coast_cell_l010_idx, sprites_coast_cell_l110_idx,
    sprites_coast_cell_l001_idx, sprites_coast_cell_l101_idx, sprites_coast_cell_l011_idx, sprites_coast_cell_l111_idx
};
static const int s_coast_d_sprites[8] = {
    sprites_coast_cell_d000_idx, sprites_coast_cell_d100_idx, sprites_coast_cell_d010_idx, sprites_coast_cell_d110_idx,
    sprites_coast_cell_d001_idx, sprites_coast_cell_d101_idx, sprites_coast_cell_d011_idx, sprites_coast_cell_d111_idx
};
// Whole-tile coast "frame" sprite: the main coastline curve, drawn on top of the
// corner texture fill. Indexed by N|E<<1|S<<2|W<<3, where a bit is 1 if that
// neighbour is water too (opposite polarity from the corner cells above).
// Trident also has a "sea foam" layer over this, but its opaque white
// highlights read as a solid white block at this tile size, so it is skipped.
static const int s_coast_l1_sprites[16] = {
    sprites_coast_l1_n0e0s0w0_idx, sprites_coast_l1_n1e0s0w0_idx, sprites_coast_l1_n0e1s0w0_idx, sprites_coast_l1_n1e1s0w0_idx,
    sprites_coast_l1_n0e0s1w0_idx, sprites_coast_l1_n1e0s1w0_idx, sprites_coast_l1_n0e1s1w0_idx, sprites_coast_l1_n1e1s1w0_idx,
    sprites_coast_l1_n0e0s0w1_idx, sprites_coast_l1_n1e0s0w1_idx, sprites_coast_l1_n0e1s0w1_idx, sprites_coast_l1_n1e1s0w1_idx,
    sprites_coast_l1_n0e0s1w1_idx, sprites_coast_l1_n1e0s1w1_idx, sprites_coast_l1_n0e1s1w1_idx, sprites_coast_l1_n1e1s1w1_idx
};

static void draw_overhead_cached_tile(const OverheadCachedTile *t)
{
    int draw_x = t->draw_x, draw_y = t->draw_y;
    const TileInfo *info = &t->info;
    if (info->visibility == 0) {
        return;
    }

    if (info->terrain == TERRAIN_OCEAN) {
        int N  = (t->mask_land >> 0) & 1;
        int S  = (t->mask_land >> 1) & 1;
        int E  = (t->mask_land >> 2) & 1;
        int W  = (t->mask_land >> 3) & 1;
        int NW = (t->mask_land >> 4) & 1;
        int NE = (t->mask_land >> 5) & 1;
        int SW = (t->mask_land >> 6) & 1;
        int SE = (t->mask_land >> 7) & 1;

        draw_ocean_cell(draw_x, draw_y, 0,  0,  W, NW, N, s_coast_u_sprites);
        draw_ocean_cell(draw_x, draw_y, 15, 0,  N, NE, E, s_coast_r_sprites);
        draw_ocean_cell(draw_x, draw_y, 0,  15, S, SW, W, s_coast_l_sprites);
        draw_ocean_cell(draw_x, draw_y, 15, 15, E, SE, S, s_coast_d_sprites);

        int whole_idx = (!N) | ((!E) << 1) | ((!S) << 2) | ((!W) << 3);
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, s_coast_l1_sprites[whole_idx]),
                        draw_x, draw_y, 0.493f, NULL, 1.0f, 1.0f);
    } else if (info->terrain == TERRAIN_GRASSLAND) {
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_grassland_idx), draw_x, draw_y, 0.5f, NULL, 1.0f, 1.0f);
    } else {
        int sprite_idx = terrain_match_sprites[info->terrain][t->mask_same];
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprite_idx), draw_x, draw_y, 0.5f, NULL, 1.0f, 1.0f);
    }

    if (info->terrain != TERRAIN_OCEAN) {
        if (info->has_farmland) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_tx_farmland_idx), draw_x, draw_y, 0.51f, NULL, 1.0f, 1.0f);
        } else if (info->has_irrigation) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_tx_irrigation_idx), draw_x, draw_y, 0.51f, NULL, 1.0f, 1.0f);
        }
        if (info->has_river) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, river_sprites[t->mask_river]), draw_x, draw_y, 0.52f, NULL, 1.0f, 1.0f);
        }
        if (info->has_maglev) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, maglev_sprites[t->mask_maglev]), draw_x, draw_y, 0.53f, NULL, 1.0f, 1.0f);
        } else if (info->has_rail) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, rail_sprites[t->mask_rail]), draw_x, draw_y, 0.53f, NULL, 1.0f, 1.0f);
        } else if (info->has_road) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, road_sprites[t->mask_road]), draw_x, draw_y, 0.53f, NULL, 1.0f, 1.0f);
        }
        if (info->has_mine) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_tx_mine_idx), draw_x, draw_y, 0.54f, NULL, 1.0f, 1.0f);
        }
        if (info->resource_tag[0]) {
            int res_sprite = get_resource_sprite(info->resource_tag);
            if (res_sprite >= 0) {
                C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, res_sprite), draw_x, draw_y, 0.55f, NULL, 1.0f, 1.0f);
            }
        }
        if (info->has_village) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_tx_village_idx), draw_x, draw_y, 0.56f, NULL, 1.0f, 1.0f);
        }
        if (info->has_pollution) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_tx_pollution_idx), draw_x, draw_y, 0.57f, NULL, 1.0f, 1.0f);
        } else if (info->has_fallout) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_tx_fallout_idx), draw_x, draw_y, 0.57f, NULL, 1.0f, 1.0f);
        }
    }

    if (info->visibility == 1) {
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_tx_fog_idx), draw_x, draw_y, 0.58f, NULL, 1.0f, 1.0f);
    }
    if (info->darkness_idx > 0) {
        int darkness_sprite = darkness_sprites[info->darkness_idx];
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, darkness_sprite), draw_x, draw_y, 0.59f, NULL, 1.0f, 1.0f);
    }
    if (info->tile_owner != -1) {
        C2D_ImageTint tint;
        C2D_PlainImageTint(&tint, owner_color(info->tile_owner), 1.0f);
        if (info->border_n) C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_grid_borders_n_idx), draw_x, draw_y, 0.6f, &tint, 1.0f, 1.0f);
        if (info->border_s) C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_grid_borders_s_idx), draw_x, draw_y, 0.6f, &tint, 1.0f, 1.0f);
        if (info->border_e) C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_grid_borders_e_idx), draw_x, draw_y, 0.6f, &tint, 1.0f, 1.0f);
        if (info->border_w) C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_grid_borders_w_idx), draw_x, draw_y, 0.6f, &tint, 1.0f, 1.0f);
    }
    if (info->visibility == 2) {
        draw_tile_entities(info, draw_x, draw_y);
    } else if (info->city_owner != -1) {
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_city_idx), draw_x, draw_y, 0.7f, NULL, 1.0f, 1.0f);
    }
    if (t->is_sel)  draw_selection(draw_x, draw_y);
    if (t->is_goto) draw_goto_marker(draw_x, draw_y);
}

bool render_bottom_has_cache(void)
{
    return s_oh_cache.valid;
}

// What map_anim.c draws in the overhead view: the unit sprite of d.
static void draw_anim_unit(const MapDraw *d)
{
    float x = (float)(int)(d->x + 0.5f), y = (float)(int)(d->y + 0.5f);
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, d->alpha);
    float z = d->front ? ANIM_Z_FRONT : ANIM_Z_UNIT;
    float zf = d->front ? ANIM_Z_FRONT_FLAG : ANIM_Z_FLAG;
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, get_unit_sprite(d->name)),
                    x, y, z, d->alpha < 1.0f ? &tint : NULL, 1.0f, 1.0f);
    C2D_DrawRectSolid(x + 11, y - 3, zf, 8, 5, render_anim_alpha(owner_color(d->owner), d->alpha));
}

int render_bottom_probe(int x, int y)
{
    for (int i = 0; i < s_oh_cache.count; i++) {
        if (s_oh_cache.tiles[i].x == x && s_oh_cache.tiles[i].y == y) {
            return s_oh_cache.tiles[i].info.visibility;
        }
    }
    return 0;
}

void render_bottom_cache_edit(const MapEdit *e)
{
    for (int i = 0; i < s_oh_cache.count; i++) {
        if (s_oh_cache.tiles[i].x == e->x && s_oh_cache.tiles[i].y == e->y) {
            map_edit_apply(&s_oh_cache.tiles[i].info, e);
            return;
        }
    }
}

void render_bottom_screen_cached(void)
{
    if (!g_spriteSheet || !s_oh_cache.valid) return;
    for (int i = 0; i < s_oh_cache.count; i++) {
        draw_overhead_cached_tile(&s_oh_cache.tiles[i]);
    }
    render_anim_draw(s_oh_cam_x, s_oh_cam_y, draw_anim_unit);
}

void render_bottom_screen(int cam_x, int cam_y, int sel_x, int sel_y, int armed_unit_id,
                          int touch_px, int touch_py, int goto_x, int goto_y)
{
    if (!g_spriteSheet) return;

    // While the server is still generating the map, show a status message
    // instead of the empty mock grid (which looked like a broken all-ocean map).
    if (get_game_turn() <= 0) {
        draw_text(70, 105, 0.7f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF),
                  "Generating world...");
        return;
    }

    int map_w = 40, map_h = 40;
    get_map_dimensions(&map_w, &map_h);

    // WRAPX: a column can be visible directly or one wrap over, so draw_x is
    // mapped into [0, world_w) and pulled to the negative side when that copy is
    // the one on screen. Without this, a unit or city at the seam looked boxed in
    // by a false hard border.
    const bool wrapx = map_wraps_x();
    const int world_w = map_w * TILE_PX;
    s_oh_cache.count = 0;
    s_oh_cache.valid = true;

    for (int y = 0; y < map_h; y++) {
        for (int x = 0; x < map_w; x++) {
            int draw_x = x * TILE_PX - cam_x;
            int draw_y = y * TILE_PX - cam_y;

            if (wrapx) {
                draw_x = ((draw_x % world_w) + world_w) % world_w;
                if (draw_x >= 320) draw_x -= world_w;
            }
            if (draw_x <= -TILE_PX || draw_x >= 320 || draw_y <= -TILE_PX || draw_y >= 240) {
                continue;
            }

            OverheadCachedTile slot;
            memset(&slot, 0, sizeof(slot));
            slot.x = x;
            slot.y = y;
            slot.draw_x = draw_x;
            slot.draw_y = draw_y;
            slot.is_sel = (x == sel_x && y == sel_y);
            slot.is_goto = (x == goto_x && y == goto_y);

            get_tile_info(x, y, &slot.info);
            if (slot.is_sel) {
                tile_info_show_unit(&slot.info, x, y, armed_unit_id);
            }
            if (slot.info.visibility == 0) {
                continue;
            }

            if (slot.info.terrain == TERRAIN_OCEAN) {
                int N  = is_land(x, y - 1, map_w, map_h);
                int S  = is_land(x, y + 1, map_w, map_h);
                int E  = is_land(x + 1, y, map_w, map_h);
                int W  = is_land(x - 1, y, map_w, map_h);
                int NW = is_land(x - 1, y - 1, map_w, map_h);
                int NE = is_land(x + 1, y - 1, map_w, map_h);
                int SW = is_land(x - 1, y + 1, map_w, map_h);
                int SE = is_land(x + 1, y + 1, map_w, map_h);
                slot.mask_land = (u8)(N | (S << 1) | (E << 2) | (W << 3)
                                      | (NW << 4) | (NE << 5) | (SW << 6) | (SE << 7));
            } else if (slot.info.terrain != TERRAIN_GRASSLAND) {
                int N = is_same_terrain(x, y - 1, map_w, map_h, slot.info.terrain);
                int S = is_same_terrain(x, y + 1, map_w, map_h, slot.info.terrain);
                int E = is_same_terrain(x + 1, y, map_w, map_h, slot.info.terrain);
                int W = is_same_terrain(x - 1, y, map_w, map_h, slot.info.terrain);
                slot.mask_same = (u8)(N | (E << 1) | (S << 2) | (W << 3));
            }

            if (slot.info.terrain != TERRAIN_OCEAN) {
                if (slot.info.has_river) {
                    int rN = has_river_at(x, y - 1);
                    int rS = has_river_at(x, y + 1);
                    int rE = has_river_at(x + 1, y);
                    int rW = has_river_at(x - 1, y);
                    slot.mask_river = (u8)(rN | (rE << 1) | (rS << 2) | (rW << 3));
                }
                if (slot.info.has_maglev) {
                    int mN = has_maglev_at(x, y - 1);
                    int mS = has_maglev_at(x, y + 1);
                    int mE = has_maglev_at(x + 1, y);
                    int mW = has_maglev_at(x - 1, y);
                    slot.mask_maglev = (u8)(mN | (mE << 1) | (mS << 2) | (mW << 3));
                } else if (slot.info.has_rail) {
                    int rN = has_rail_at(x, y - 1);
                    int rS = has_rail_at(x, y + 1);
                    int rE = has_rail_at(x + 1, y);
                    int rW = has_rail_at(x - 1, y);
                    slot.mask_rail = (u8)(rN | (rE << 1) | (rS << 2) | (rW << 3));
                } else if (slot.info.has_road) {
                    int rN = has_road_at(x, y - 1);
                    int rS = has_road_at(x, y + 1);
                    int rE = has_road_at(x + 1, y);
                    int rW = has_road_at(x - 1, y);
                    slot.mask_road = (u8)(rN | (rE << 1) | (rS << 2) | (rW << 3));
                }
            }

            if (s_oh_cache.count < OH_MAX_TILES) {
                s_oh_cache.tiles[s_oh_cache.count++] = slot;
            }
            draw_overhead_cached_tile(&slot);
        }
    }
    s_oh_cam_x = cam_x;
    s_oh_cam_y = cam_y;
    render_anim_draw(cam_x, cam_y, draw_anim_unit);

    (void)touch_px; (void)touch_py;
}

// Garrison rows visible at once on the top-screen readout before falling
// back to a "+N more" tail - the panel isn't scrollable (it's a non-touch,
// D-Pad-free readout; L/R already drive garrison_sel, see ui_panels.c), so a
// selection past this window scrolls the *window*, not the list.
void render_clear_text(void)
{
    C2D_TextBufClear(g_textBuf);
}

void render_draw_text(float x, float y, float scale, u32 color, const char *str)
{
    draw_text(x, y, scale, color, str);
}

void render_draw_text_z(float x, float y, float z, float scale, u32 color, const char *str)
{
    draw_text_z(x, y, z, scale, color, str);
}

void render_draw_text_fit(float x, float y, float scale, float max_w, u32 color, const char *str)
{
    draw_text_fit(x, y, scale, max_w, color, str);
}

void render_draw_hollow_rect(float x, float y, float w, float h, float thickness, u32 color)
{
    draw_hollow_rect(x, y, w, h, thickness, color);
}

void render_draw_overhead_terrain(TerrainType t, int draw_x, int draw_y, float z,
                                  const C2D_ImageTint *tint)
{
    if (!g_spriteSheet) {
        return;
    }
    if (t == TERRAIN_OCEAN) {
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_coast_cell_u000_idx),
                        draw_x, draw_y, z, tint, 1.0f, 1.0f);
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_coast_cell_r000_idx),
                        draw_x + 15, draw_y, z, tint, 1.0f, 1.0f);
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_coast_cell_l000_idx),
                        draw_x, draw_y + 15, z, tint, 1.0f, 1.0f);
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_coast_cell_d000_idx),
                        draw_x + 15, draw_y + 15, z, tint, 1.0f, 1.0f);
    } else if (t == TERRAIN_GRASSLAND) {
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprites_grassland_idx),
                        draw_x, draw_y, z, tint, 1.0f, 1.0f);
    } else if (t > TERRAIN_GRASSLAND && t <= TERRAIN_ARCTIC) {
        int sprite_idx = terrain_match_sprites[t][0];
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, sprite_idx),
                        draw_x, draw_y, z, tint, 1.0f, 1.0f);
    }
}

void draw_scroll_list(int x, const ScrollRow *rows, int count)
{
    for (int i = 0; i < count; i++) {
        float y = PANEL_LIST_Y + i * PANEL_ROW_H;
        p_text(x, y + 2, 0.45f, rows[i].color, rows[i].text);
    }
}

void render_civ_top(const CivInfo *civ, const char *title)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 label = C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF);
    char line[96];

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    C2D_Text *title_txt = &s_txt_research_title;
    if (strcmp(title, "Tax & Science") == 0) title_txt = &s_txt_tax_science_title;
    else if (strcmp(title, "Government") == 0) title_txt = &s_txt_gov_title;
    else if (strcmp(title, "Diplomacy") == 0) title_txt = &s_txt_diplo_title;
    C2D_DrawText(title_txt, C2D_WithColor, 8, 5, 0.0f, 0.85f, 0.85f, white);

    snprintf(line, sizeof(line), "Gold: %d", civ->gold);
    draw_text(8, 44, 0.65f, white, line);
    snprintf(line, sizeof(line), "Tax %d%%  Lux %d%%  Sci %d%%  (max %d%%)",
             civ->tax, civ->lux, civ->sci, civ->max_rate);
    draw_text(8, 70, 0.55f, dim, line);

    snprintf(line, sizeof(line), "Researching: %s", civ->research_name[0] ? civ->research_name : "?");
    draw_text(8, 100, 0.6f, white, line);
    if (civ->research_turns >= 0) {
        snprintf(line, sizeof(line), "%d/%d bulbs (%d turns)", civ->bulbs, civ->bulbs_needed, civ->research_turns);
    } else {
        snprintf(line, sizeof(line), "%d/%d bulbs", civ->bulbs, civ->bulbs_needed);
    }
    draw_text(8, 124, 0.55f, dim, line);

    snprintf(line, sizeof(line), "Government: %s", civ->government_name[0] ? civ->government_name : "?");
    draw_text(8, 150, 0.6f, white, line);
    if (civ->target_government_id >= 0) {
        snprintf(line, sizeof(line), "Revolution: %d turn%s left",
                 civ->revolution_turns, civ->revolution_turns == 1 ? "" : "s");
        draw_text(8, 174, 0.55f, dim, line);
    }

    draw_text(8, 218, 0.5f, label, "B: Close");
}

void render_research_panel(const TechOption *opts, int n, int scroll)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    p_c2d_text(&s_txt_choose_research_header, 8, 5, 0.6f, white);

    ScrollRow rows[PANEL_ROWS_VISIBLE];
    int visible = 0;
    for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= n) break;
        snprintf(rows[visible].text, sizeof(rows[visible].text), "%s", opts[idx].name);
        rows[visible].color = white;
        visible++;
    }
    draw_scroll_list(8, rows, visible);

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_c2d_text(&s_txt_y_tree_view, 12, PANEL_FOOTER_Y + 8, 0.42f, dim);
    p_c2d_text(&s_txt_close, 200, PANEL_FOOTER_Y + 6, 0.55f, white);
}

// Shared row-walk for the tiered tech-tree view, used
// identically by render_tech_tree_panel() (draws) and techtree_hit_test()
// (hit-tests) so they can never drift apart. nodes must be tier-sorted
// (get_tech_tree()'s contract). Starting at *idx, finds the run of entries
// sharing one tier - that run is exactly one displayable row - and reports
// its [start, end) range plus the tier value; advances *idx past it.
static void tech_tier_row_range(const TechNode *nodes, int n, int *idx, int *start, int *end, int *tier)
{
    *start = *idx;
    *tier = nodes[*idx].tier;
    int i = *idx;
    while (i < n && nodes[i].tier == *tier) {
        i++;
    }
    *end = i;
    *idx = i;
}

void render_tech_tree_panel(const TechNode *nodes, int n, int scroll)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 bright = C2D_Color32(0x60, 0xE0, 0x60, 0xFF); // PREREQS_KNOWN - tappable
    u32 known  = C2D_Color32(0x50, 0x80, 0x60, 0xFF); // KNOWN - dim green, non-tappable
    u32 locked = C2D_Color32(0x60, 0x60, 0x60, 0xFF); // UNKNOWN - grey, non-tappable
    char label[8];

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    p_c2d_text(&s_txt_tech_tree_header, 8, 5, 0.6f, white);

    int idx = 0, tier_row = 0, display_row = 0;
    while (idx < n && display_row < PANEL_ROWS_VISIBLE) {
        int start, end, tier;
        tech_tier_row_range(nodes, n, &idx, &start, &end, &tier);
        if (tier_row++ < scroll) {
            continue;
        }
        float y = PANEL_LIST_Y + display_row * PANEL_ROW_H;

        snprintf(label, sizeof(label), "T%d", tier);
        p_text(2, y + 2, 0.4f, dim, label);

        int shown = end - start;
        if (shown > TECHTREE_MAX_BOXES_PER_ROW) {
            shown = TECHTREE_MAX_BOXES_PER_ROW;
        }
        for (int i = 0; i < shown; i++) {
            const TechNode *node = &nodes[start + i];
            float bx = TECHTREE_TIER_LABEL_W + i * (TECHTREE_BOX_W + TECHTREE_BOX_GAP);
            // TechNode.state is a plain int (see its comment for the
            // TECH_UNKNOWN/PREREQS_KNOWN/KNOWN = 0/1/2 mapping) - render.c
            // doesn't include freeciv's research.h, same as BuildOption.kind
            // staying a plain int here instead of pulling in VUT_* enums.
            u32 color = (node->state == 2) ? known
                      : (node->state == 1) ? bright : locked;
            p_rect(bx, y, 0.0f, TECHTREE_BOX_W, PANEL_ROW_H - 2, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
            char nm[10];
            snprintf(nm, sizeof(nm), "%.8s", node->name);
            p_text(bx + 2, y + 2, 0.35f, color, nm);
        }
        if (end - start > shown) {
            float bx = TECHTREE_TIER_LABEL_W + shown * (TECHTREE_BOX_W + TECHTREE_BOX_GAP);
            char more[16];
            snprintf(more, sizeof(more), "+%d", end - start - shown);
            p_text(bx + 2, y + 2, 0.35f, dim, more);
        }

        display_row++;
    }

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_c2d_text(&s_txt_y_flat_list, 12, PANEL_FOOTER_Y + 8, 0.42f, dim);
    p_c2d_text(&s_txt_close, 200, PANEL_FOOTER_Y + 6, 0.55f, white);
}

int techtree_hit_test(const TechNode *nodes, int n, int scroll, int px, int py)
{
    int rel_y = py - PANEL_LIST_Y;
    if (rel_y < 0 || rel_y >= PANEL_ROW_H * PANEL_ROWS_VISIBLE) {
        return -1;
    }
    if (px < TECHTREE_TIER_LABEL_W) {
        return -1; // over the "T<n>" label, not a box - and guards the % below against a negative numerator
    }
    int target_display_row = rel_y / PANEL_ROW_H;

    int idx = 0, tier_row = 0, display_row = 0;
    while (idx < n) {
        int start, end, tier;
        tech_tier_row_range(nodes, n, &idx, &start, &end, &tier);
        if (tier_row++ < scroll) {
            continue;
        }
        if (display_row == target_display_row) {
            int shown = end - start;
            if (shown > TECHTREE_MAX_BOXES_PER_ROW) {
                shown = TECHTREE_MAX_BOXES_PER_ROW;
            }
            int box = (px - TECHTREE_TIER_LABEL_W) / (TECHTREE_BOX_W + TECHTREE_BOX_GAP);
            int box_x_rel = (px - TECHTREE_TIER_LABEL_W) % (TECHTREE_BOX_W + TECHTREE_BOX_GAP);
            if (box >= 0 && box < shown && box_x_rel < TECHTREE_BOX_W) {
                return start + box;
            }
            return -1;
        }
        display_row++;
    }
    return -1;
}

void render_rates_panel(const CivInfo *civ)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    char line[48];

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    p_c2d_text(&s_txt_tax_science_rates_header, 8, 5, 0.6f, white);

    snprintf(line, sizeof(line), "Tax:      %d%%", civ->tax);
    p_text(8, RATES_TAX_Y, 0.6f, white, line);
    p_text(RATES_BTN_MINUS_X, RATES_TAX_Y, 0.6f, white, "-");
    p_text(RATES_BTN_PLUS_X, RATES_TAX_Y, 0.6f, white, "+");

    snprintf(line, sizeof(line), "Luxury:   %d%%", civ->lux);
    p_text(8, RATES_LUX_Y, 0.6f, white, line);
    p_text(RATES_BTN_MINUS_X, RATES_LUX_Y, 0.6f, white, "-");
    p_text(RATES_BTN_PLUS_X, RATES_LUX_Y, 0.6f, white, "+");

    snprintf(line, sizeof(line), "Science:  %d%%  (auto)", civ->sci);
    p_text(8, RATES_SCI_Y, 0.6f, dim, line);
    snprintf(line, sizeof(line), "Max rate: %d%%", civ->max_rate);
    p_text(8, RATES_SCI_Y + 30, 0.5f, dim, line);

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_c2d_text(&s_txt_close, 200, PANEL_FOOTER_Y + 6, 0.55f, white);
}

void render_government_panel(const GovOption *opts, int n, int scroll, int current_gov_id)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 grey  = C2D_Color32(0x60, 0x60, 0x60, 0xFF);
    u32 cur   = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    p_c2d_text(&s_txt_choose_government_header, 8, 5, 0.6f, white);

    ScrollRow rows[PANEL_ROWS_VISIBLE];
    int visible = 0;
    for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= n) break;
        const GovOption *opt = &opts[idx];
        bool is_current = opt->gov_id == current_gov_id;
        snprintf(rows[visible].text, sizeof(rows[visible].text), "%s%s", is_current ? "> " : "  ", opt->name);
        rows[visible].color = is_current ? cur : (opt->available ? white : grey);
        visible++;
    }
    draw_scroll_list(8, rows, visible);

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_c2d_text(&s_txt_gov_revolt_hint, 12, PANEL_FOOTER_Y + 8, 0.38f, dim);
    p_c2d_text(&s_txt_close, 200, PANEL_FOOTER_Y + 6, 0.55f, white);
}

// Calm atlas hourglass drawn with two triangles and rotated around its centre.
static void draw_hourglass(float cx, float cy, float z, float angle, float sand_frac, u32 gold, u32 rim)
{
    float ca = cosf(angle), sa = sinf(angle);
    float rx[4], ry[4];
    const float hx = 6.0f, hy = 7.5f;
    const float px[4] = { -hx,  hx, -hx,  hx };
    const float py[4] = { -hy, -hy,  hy,  hy };
    for (int i = 0; i < 4; i++) {
        rx[i] = cx + px[i] * ca - py[i] * sa;
        ry[i] = cy + px[i] * sa + py[i] * ca;
    }
    // Glass bulbs.
    u32 glass = C2D_Color32(0x28, 0x3A, 0x52, 0xE0);
    C2D_DrawTriangle(rx[0], ry[0], glass, rx[1], ry[1], glass, cx, cy, glass, z);
    C2D_DrawTriangle(rx[2], ry[2], glass, rx[3], ry[3], glass, cx, cy, glass, z);

    // Sand draining gently from top bulb to bottom bulb.
    float top_s = sand_frac;
    float bot_s = 1.0f - sand_frac;
    if (top_s > 0.05f) {
        float t = top_s;
        float tx0 = cx + (-hx * t) * ca - (-hy * t) * sa;
        float ty0 = cy + (-hx * t) * sa + (-hy * t) * ca;
        float tx1 = cx + ( hx * t) * ca - (-hy * t) * sa;
        float ty1 = cy + ( hx * t) * sa + (-hy * t) * ca;
        C2D_DrawTriangle(tx0, ty0, gold, tx1, ty1, gold, cx, cy, gold, z);
    }
    if (bot_s > 0.05f) {
        float bh = hy * (1.0f - bot_s * 0.85f);
        float bx0 = cx + (-hx * 0.9f) * ca - hy * sa;
        float by0 = cy + (-hx * 0.9f) * sa + hy * ca;
        float bx1 = cx + ( hx * 0.9f) * ca - hy * sa;
        float by1 = cy + ( hx * 0.9f) * sa + hy * ca;
        float bpx = cx + 0.0f * ca - bh * sa;
        float bpy = cy + 0.0f * sa + bh * ca;
        C2D_DrawTriangle(bx0, by0, gold, bx1, by1, gold, bpx, bpy, gold, z);
    }

    // End caps.
    C2D_DrawLine(rx[0], ry[0], rim, rx[1], ry[1], rim, 2.0f, z + 0.01f);
    C2D_DrawLine(rx[2], ry[2], rim, rx[3], ry[3], rim, 2.0f, z + 0.01f);
    // Side walls.
    C2D_DrawLine(rx[0], ry[0], rim, rx[3], ry[3], rim, 1.25f, z + 0.01f);
    C2D_DrawLine(rx[1], ry[1], rim, rx[2], ry[2], rim, 1.25f, z + 0.01f);
}

void render_busy_strip(int screen_w, int screen_h, ProcessingReason reason,
                       uint32_t busy_start, bool animate)
{
    uint32_t now = ui_anim_frame();
    int32_t elapsed = (int32_t)(now - busy_start);
    if (elapsed < 0) elapsed = 0;

    // Short steps do not flash when animations are on.
    const bool delay = reason != PROC_LOADING && reason != PROC_OPENING && animate;
    if (delay && elapsed < UI_ANIM_STRIP_DELAY) {
        return;
    }

    const float strip_h = 28.0f;
    float slide = 1.0f;
    if (animate) {
        uint32_t slide_start = delay ? (busy_start + UI_ANIM_STRIP_DELAY) : busy_start;
        slide = ui_anim_eased(slide_start, UI_ANIM_STRIP_SLIDE);
    }
    float y = (float)screen_h - strip_h * slide;
    const float Z = 0.92f;

    u32 bg     = C2D_Color32(0x14, 0x1C, 0x28, 0xF2);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);

    C2D_DrawRectSolid(0, y, Z, screen_w, strip_h, bg);
    C2D_DrawRectSolid(0, y, Z, screen_w, 2, border);

    const C2D_Text *label = reason == PROC_LOADING ? &s_txt_strip_loading
                          : reason == PROC_OPENING ? &s_txt_strip_opening
                          : reason == PROC_SAVING  ? &s_txt_strip_saving
                                                   : &s_txt_strip_turn;
    C2D_DrawText(label, C2D_WithColor, 12, y + 6, Z, 0.58f, 0.58f, white);

    // Hourglass drains for 72 frames, then turns gently for 18 frames.
    float angle = 0.0f;
    float sand = 0.55f;
    if (animate) {
        int cycle = elapsed % 90;
        if (cycle < 72) {
            sand = 1.0f - (float)cycle / 72.0f;
            angle = 0.0f;
        } else {
            float t = ui_anim_ease_in_out((float)(cycle - 72) / 18.0f);
            angle = t * 3.14159265f;
            sand = 0.0f;
        }
    }
    draw_hourglass((float)screen_w - 24.0f, y + strip_h * 0.5f + 1.0f, Z, angle, sand, gold, border);
}

void render_turn_banner(const char *text, uint32_t start_frame, bool animate)
{
    if (!text || !text[0] || !s_bannerBuf) {
        return;
    }
    uint32_t now = ui_anim_frame();
    int32_t elapsed = (int32_t)(now - start_frame);
    if (elapsed < 0 || elapsed >= (animate ? UI_ANIM_BANNER_TOTAL : 60)) {
        return;
    }

    if (strcmp(s_banner_cached, text) != 0) {
        C2D_TextBufClear(s_bannerBuf);
        snprintf(s_banner_cached, sizeof(s_banner_cached), "%s", text);
        C2D_TextParse(&s_banner_txt, s_bannerBuf, s_banner_cached);
        C2D_TextOptimize(&s_banner_txt);
        C2D_TextGetDimensions(&s_banner_txt, 0.65f, 0.65f, &s_banner_w, NULL);
    }

    const float bh = 28.0f;
    const float target_y = 240.0f - bh;
    const float hidden_y = 240.0f;
    float y = target_y;
    if (animate) {
        if (elapsed < UI_ANIM_BANNER_IN) {
            float t = ui_anim_ease_out((float)elapsed / (float)UI_ANIM_BANNER_IN);
            y = ui_anim_lerp(hidden_y, target_y, t);
        } else if (elapsed >= UI_ANIM_BANNER_IN + UI_ANIM_BANNER_HOLD) {
            int out_e = elapsed - (UI_ANIM_BANNER_IN + UI_ANIM_BANNER_HOLD);
            float t = ui_anim_ease_in((float)out_e / (float)UI_ANIM_BANNER_OUT);
            y = ui_anim_lerp(target_y, hidden_y, t);
        }
    }

    const float bw = ACTIONBAR_X; // beside the buttons
    const float Z = 0.91f;

    u32 bg   = C2D_Color32(0x14, 0x1C, 0x28, 0xF4);
    u32 gold = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);

    C2D_DrawRectSolid(0, y, Z, bw, bh, bg);
    C2D_DrawRectSolid(0, y, Z, bw, 2, gold);
    C2D_DrawText(&s_banner_txt, C2D_WithColor,
                 (bw - s_banner_w) * 0.5f, y + 5, Z, 0.65f, 0.65f, gold);
}

void render_processing_overlay(int screen_w, int screen_h, ProcessingReason reason)
{
    // Deliberately touches no Freeciv game state (no get_tile_info/
    // get_game_turn/etc) - this is drawn precisely while such reads are
    // unsafe, i.e. while the server coroutine is busy running a step.
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);

    C2D_DrawRectSolid(0, 0, 0.0f, screen_w, screen_h, C2D_Color32(0x14, 0x1C, 0x28, 0xFF));

    const char *headline = reason == PROC_LOADING ? "Generating world..."
                          : reason == PROC_SAVING  ? "Saving..."
                                                    : "Processing turn...";
    draw_text(8, screen_h / 2.0f - 20, 0.75f, white, headline);
    draw_text(8, screen_h / 2.0f + 8, 0.55f, dim, "Please wait");
}

void render_busy_indicator(int screen_w)
{
    // Same "touches no Freeciv game state" rule as render_processing_overlay
    // - drawn on top of a panel that was itself rendered from a cached
    // snapshot, never from a fresh read.
    // z=0.0f (not layered above 0, like the map-tile stack elsewhere in this
    // file) - draw_text() always draws at z=0.0f, so anything above that
    // z-fights in front of and hides the text.
    C2D_DrawRectSolid(screen_w - 30, 4, 0.0f, 26, 14, C2D_Color32(0x30, 0x30, 0x30, 0xC0));
    draw_text(screen_w - 26, 5, 0.45f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), "...");
}

void render_messages_top(const MessageLine *lines, int n, int scroll)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 label = C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF);

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    draw_text(8, 4, 0.7f, white, "Messages");

    if (n == 0) {
        draw_text(8, 40, 0.5f, label, "No messages yet.");
        return;
    }
    for (int i = 0; i < MESSAGES_ROWS_VISIBLE && scroll + i < n; i++) {
        const MessageLine *msg = &lines[scroll + i];
        float y = 36 + 14 * i;
        if (i == 0 || msg->turn != lines[scroll + i - 1].turn) {
            char turn[12];
            snprintf(turn, sizeof(turn), "T%d", msg->turn);
            draw_text_fit(8, y, 0.43f, 32.0f, label, turn);
        }
        draw_text_fit(44, y, 0.43f, 350.0f, white, msg->text);
    }
}

void render_messages_panel(int n, int scroll)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 grey   = C2D_Color32(0x60, 0x60, 0x60, 0xFF);
    u32 bg     = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 bg_off = C2D_Color32(0x28, 0x28, 0x28, 0xFF);
    bool older = scroll > 0;
    bool newer = scroll + MESSAGES_ROWS_VISIBLE < n;

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, bg);
    p_text(8, 5, 0.6f, white, "Messages");

    p_rect(MESSAGES_BTN_X, MESSAGES_OLDER_Y, 0.0f, MESSAGES_BTN_W, MESSAGES_BTN_H, older ? bg : bg_off);
    p_text(MESSAGES_BTN_X + 16, MESSAGES_OLDER_Y + 9, 0.6f, older ? white : grey, "Older");
    p_rect(MESSAGES_BTN_X, MESSAGES_NEWER_Y, 0.0f, MESSAGES_BTN_W, MESSAGES_BTN_H, newer ? bg : bg_off);
    p_text(MESSAGES_BTN_X + 16, MESSAGES_NEWER_Y + 9, 0.6f, newer ? white : grey, "Newer");
    p_rect(MESSAGES_BTN_X, MESSAGES_SCORES_Y, 0.0f, MESSAGES_BTN_W, MESSAGES_BTN_H, bg);
    p_text(MESSAGES_BTN_X + 16, MESSAGES_SCORES_Y + 9, 0.6f, white, "Scores");

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text(8, PANEL_FOOTER_Y + 8, 0.42f, dim, "D-Pad: scroll  L/R: page");
    p_text(200, PANEL_FOOTER_Y + 6, 0.55f, white, "Close");
}

void render_action_bar(void)
{
    u32 bg     = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);

    // z=0.9f because this is drawn over the live map, whose terrain goes up to
    // z=0.7 and would hide the buttons wherever it is explored. The labels need
    // the same z.
    const float Z = 0.9f;
    for (int i = 0; i < ACTIONBAR_COUNT; i++) {
        float y = ACTIONBAR_Y(i);
        C2D_DrawRectSolid(ACTIONBAR_X, y, Z, ACTIONBAR_BTN_W, ACTIONBAR_BTN_H, bg);
        C2D_DrawRectSolid(ACTIONBAR_X, y, Z, ACTIONBAR_BTN_W, 2, border);
        C2D_DrawText(&s_txt_bar[i], C2D_WithColor, ACTIONBAR_X + (ACTIONBAR_BTN_W - s_bar_w[i]) * 0.5f,
                     y + 7, Z, s_bar_scale[i], s_bar_scale[i], white);
    }
}

void render_toast_at(const char *text, float y_offset)
{
    // Draw at z=0.92f so it clears the live map's terrain/unit stack (up to z=0.75f).
    // Parse once to both measure and draw.
    const float TOAST_Z = 0.92f;
    float text_w = 0.0f;
    C2D_Text txt;
    C2D_TextParse(&txt, g_textBuf, text);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, 0.5f, 0.5f, &text_w, NULL);
    float w = text_w + 16.0f < 140.0f ? 140.0f : text_w + 16.0f;
    float y = 8.0f + y_offset;
    C2D_DrawRectSolid(8, y, TOAST_Z, w, 22, C2D_Color32(0x14, 0x1C, 0x28, 0xE8));
    C2D_DrawRectSolid(8, y, TOAST_Z, w, 2, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    C2D_DrawText(&txt, C2D_WithColor, 16, y + 5, TOAST_Z, 0.5f, 0.5f,
                 C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
}

void render_toast(const char *text)
{
    render_toast_at(text, 0.0f);
}

// Shared Yes/No confirmation screen (diplomacy stage 3 and unit menu).
// Uses DIPLO_YESNO_* rectangles so hit-test and drawing stay in sync.
static void draw_yesno_panel(const char *question, const char *detail)
{
    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 red   = C2D_Color32(0xA8, 0x28, 0x28, 0xFF);
    u32 steel = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);

    if (s_panel_z > 0.0f) {
        p_rect(0, 0, 0.0f, 320, 240, C2D_Color32(0x10, 0x16, 0x20, 0xE8));
    }
    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, steel);
    p_text_fit(8, 5, 0.6f, 304.0f, white, question);

    if (detail && detail[0]) {
        p_text_fit(8, 60, 0.6f, 304.0f, dim, detail);
    }

    p_rect(DIPLO_YES_X, DIPLO_YESNO_Y, 0.0f, DIPLO_YESNO_W, DIPLO_YESNO_H, red);
    p_text(DIPLO_YES_X + 50, DIPLO_YESNO_Y + 22, 0.9f, white, "Yes");
    p_rect(DIPLO_NO_X, DIPLO_YESNO_Y, 0.0f, DIPLO_YESNO_W, DIPLO_YESNO_H, steel);
    p_text(DIPLO_NO_X + 52, DIPLO_YESNO_Y + 22, 0.9f, white, "No");

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text(8, PANEL_FOOTER_Y + 6, 0.5f, dim, "B: No");
}

void render_start_menu_anim(uint32_t start_frame, bool animate, int pressed_btn)
{
    C2D_TextBufClear(g_textBuf);
    menu_scene_draw_bottom(animate);

    const float Z = 0.75f;
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 bg     = C2D_Color32(0x2C, 0x50, 0x80, 0xF0);
    u32 bg_hi  = C2D_Color32(0x1E, 0x38, 0x5A, 0xF8);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 shadow = C2D_Color32(0x0A, 0x0E, 0x16, 0xA0);

    // Subtle top header bar echoing the atlas style.
    C2D_DrawRectSolid(0, 0, Z, 320, 34, C2D_Color32(0x14, 0x1C, 0x28, 0xDC));
    C2D_DrawRectSolid(0, 34, Z, 320, 2, border);
    C2D_DrawText(&s_txt_title, C2D_WithColor, 12, 6, Z, 0.72f, 0.72f, white);

    static const int BTN_Y[4] = {
        STARTMENU_NEW_Y, STARTMENU_LOAD_Y, STARTMENU_MP_Y, STARTMENU_OPT_Y
    };
    static const char *const BTN_LABELS[4] = {
        "New Game", "Load Game", "Multiplayer", "Options"
    };
    for (int i = 0; i < 4; i++) {
        uint32_t btn_start = start_frame + (uint32_t)(i * UI_ANIM_MENU_STAGGER);
        float dx = ui_anim_slide_offset(btn_start, UI_ANIM_MENU_BTN_FRAMES,
                                        UI_ANIM_MENU_SLIDE_PX, animate);
        bool pressed = (i == pressed_btn);
        float bx = (float)STARTMENU_BTN_X + dx;
        float by = (float)BTN_Y[i] + (pressed ? 2.0f : 0.0f);

        if (!pressed) {
            C2D_DrawRectSolid(bx + 2, by + 3, Z, STARTMENU_BTN_W, STARTMENU_BTN_H, shadow);
        }
        C2D_DrawRectSolid(bx, by, Z, STARTMENU_BTN_W, STARTMENU_BTN_H, pressed ? bg_hi : bg);
        C2D_DrawRectSolid(bx, by, Z, STARTMENU_BTN_W, 2, pressed ? gold : border);
        C2D_DrawRectSolid(bx, by + STARTMENU_BTN_H - 1, Z, STARTMENU_BTN_W, 1,
                          pressed ? gold : C2D_Color32(0x14, 0x1C, 0x28, 0xFF));
        C2D_DrawRectSolid(bx, by + 2, Z, 3, STARTMENU_BTN_H - 3, pressed ? gold : border);
        C2D_DrawRectSolid(bx + STARTMENU_BTN_W - (pressed ? 2 : 1), by + 2, Z,
                          pressed ? 2 : 1, STARTMENU_BTN_H - 3,
                          pressed ? gold : C2D_Color32(0x14, 0x1C, 0x28, 0xFF));

        C2D_Text lbl;
        float lw = 0.0f, lh = 0.0f;
        C2D_TextParse(&lbl, g_textBuf, BTN_LABELS[i]);
        C2D_TextOptimize(&lbl);
        C2D_TextGetDimensions(&lbl, 0.60f, 0.60f, &lw, &lh);
        C2D_DrawText(&lbl, C2D_WithColor,
                     bx + (STARTMENU_BTN_W - lw) * 0.5f,
                     by + (STARTMENU_BTN_H - lh) * 0.5f, Z, 0.60f, 0.60f,
                     pressed ? gold : white);
    }

    C2D_DrawRectSolid(0, 218, Z, 320, 22, C2D_Color32(0x14, 0x1C, 0x28, 0xC8));
    C2D_DrawText(&s_txt_tap_choose, C2D_WithColor, 12, 222, Z, 0.45f, 0.45f, dim);
}

void render_start_menu(void)
{
    render_start_menu_anim(0, false, -1);
}

void render_start_top(AudioStatus audio)
{
    C2D_TextBufClear(g_textBuf);
    menu_scene_draw_top(g_options.anim_on);

    const float Z = 0.75f;
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 yellow = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 band   = C2D_Color32(0x14, 0x1C, 0x28, 0xF0);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);

    // Title band: slightly higher when the sound hint plate is visible.
    float band_y = (audio == AUDIO_OK) ? 14.0f : 8.0f;
    float band_h = 46.0f;
    C2D_DrawRectSolid(0, band_y, Z, 400, band_h, band);
    C2D_DrawRectSolid(0, band_y, Z, 400, 2, yellow);
    C2D_DrawRectSolid(0, band_y + band_h - 2, Z, 400, 2, yellow);

    float tw = 0.0f;
    C2D_TextGetDimensions(&s_txt_title, 1.05f, 1.05f, &tw, NULL);
    C2D_DrawText(&s_txt_title, C2D_WithColor, (400.0f - tw) * 0.5f, band_y + 6.0f, Z,
                 1.05f, 1.05f, white);

    if (audio == AUDIO_OK) {
        return;
    }

    if (audio == AUDIO_FAILED) {
        C2D_DrawRectSolid(18, 72, Z, 364, 58, C2D_Color32(0x14, 0x1C, 0x28, 0xE8));
        C2D_DrawRectSolid(18, 72, Z, 364, 2, border);
        draw_text_z(28, 82, Z, 0.52f, yellow, "No sound: the 3DS sound system didn't start");
        draw_text_z(28, 104, Z, 0.48f, dim, "Details are in sdmc:/freeciv_out.log");
        return;
    }
    C2D_DrawRectSolid(18, 66, Z, 364, 122, C2D_Color32(0x14, 0x1C, 0x28, 0xE8));
    C2D_DrawRectSolid(18, 66, Z, 364, 2, border);
    draw_text_z(28, 74, Z, 0.52f, yellow, "No sound: sdmc:/3ds/dspfirm.cdc is missing");
    draw_text_z(28, 98, Z, 0.48f, dim, "To create it with Luma3DS:");
    draw_text_z(28, 116, Z, 0.48f, dim, "1. Press L + Down + SELECT");
    draw_text_z(28, 134, Z, 0.48f, dim, "2. Open Miscellaneous options");
    draw_text_z(28, 152, Z, 0.48f, dim, "3. Choose Dump DSP firmware");
    draw_text_z(28, 170, Z, 0.48f, dim, "4. Restart Freeciv");
}

void render_load_picker(const SaveFile *files, int n, int scroll)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);

    if (s_panel_z > 0.0f) {
        p_rect(0, 0, 0.0f, 320, 240, C2D_Color32(0x10, 0x16, 0x20, 0xE8));
    }
    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    p_text(8, 5, 0.6f, white, "Load Game");

    if (n < 0) {
        p_text(8, PANEL_LIST_Y + 2, 0.5f, dim, "Reading the saves...");
    } else if (n == 0) {
        p_text(8, PANEL_LIST_Y + 2, 0.5f, dim, "No saves found.");
    } else {
        ScrollRow rows[PANEL_ROWS_VISIBLE];
        int visible = 0;
        for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
            int idx = scroll + i;
            if (idx >= n) break;
            snprintf(rows[visible].text, sizeof(rows[visible].text), "%s", files[idx].filename);
            rows[visible].color = white;
            visible++;
        }
        draw_scroll_list(8, rows, visible);
    }

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text(200, PANEL_FOOTER_Y + 6, 0.55f, white, "Back");
}

void render_newgame_top(const NewGameConfig *cfg, int row)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, steel);
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, border);
    draw_text(8, 5, 0.85f, white, "New Game");

    char help[96];
    newgame_row_help(cfg, (NewGameRow)row, help, sizeof(help));
    draw_text(10, 44, 0.6f, accent, newgame_row_label((NewGameRow)row));
    draw_text_fit(10, 66, 0.5f, 380.0f, white, help);

    C2D_DrawRectSolid(10, 96, 0.0f, 380, 1, C2D_Color32(0x40, 0x54, 0x68, 0xFF));
    for (int i = 0; i < NEWGAME_ROW_START; i++) {
        char val[64];
        newgame_row_value(cfg, (NewGameRow)i, val, sizeof(val));
        float y = 108.0f + i * 20.0f;
        draw_text(10, y, 0.48f, i == row ? accent : dim, newgame_row_label((NewGameRow)i));
        draw_text_fit(130, y, 0.48f, 260.0f, i == row ? white : dim, val);
    }
}

void render_newgame_setup(const NewGameConfig *cfg, int selected_row)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 row_bg = C2D_Color32(0x20, 0x30, 0x44, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);

    if (s_panel_z > 0.0f) {
        p_rect(0, 0, 0.0f, 320, 240, C2D_Color32(0x10, 0x16, 0x20, 0xE8));
    }
    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, steel);
    p_text(8, 5, 0.6f, white, "New Game");

    for (int i = 0; i < NEWGAME_ROW_START; i++) {
        float y = NEWGAME_LIST_Y + i * NEWGAME_ROW_H;
        bool is_sel = (i == selected_row);
        p_rect(6, y, 0.0f, 308, NEWGAME_ROW_H - 2, is_sel ? steel : row_bg);
        if (is_sel) {
            p_rect(6, y, 0.0f, 3, NEWGAME_ROW_H - 2, accent);
        }
        p_text(14, y + 3, 0.48f, is_sel ? accent : white, newgame_row_label((NewGameRow)i));

        char val[64];
        newgame_row_value(cfg, (NewGameRow)i, val, sizeof(val));
        C2D_Text txt;
        float w = 0.0f;
        float scale = 0.48f;
        C2D_TextParse(&txt, g_textBuf, val);
        C2D_TextOptimize(&txt);
        C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
        if (w > 170.0f) {
            scale *= 170.0f / w;
            w = 170.0f;
        }
        p_c2d_text(&txt, 306.0f - w, y + 3, scale, is_sel ? accent : dim);
    }

    bool start_sel = (selected_row == NEWGAME_ROW_START);
    p_rect(NEWGAME_START_X, NEWGAME_START_Y, 0.0f,
           NEWGAME_START_W, NEWGAME_START_H,
           start_sel ? C2D_Color32(0x36, 0x6E, 0xA8, 0xFF) : steel);
    p_rect(NEWGAME_START_X, NEWGAME_START_Y, 0.0f,
           NEWGAME_START_W, 2, start_sel ? accent : border);
    if (start_sel) {
        p_rect(NEWGAME_START_X, NEWGAME_START_Y + NEWGAME_START_H - 2, 0.0f,
               NEWGAME_START_W, 2, accent);
    }
    C2D_Text stxt;
    float sw = 0.0f;
    C2D_TextParse(&stxt, g_textBuf, "Start");
    C2D_TextOptimize(&stxt);
    C2D_TextGetDimensions(&stxt, 0.65f, 0.65f, &sw, NULL);
    p_c2d_text(&stxt, NEWGAME_START_X + (NEWGAME_START_W - sw) * 0.5f,
               NEWGAME_START_Y + 7, 0.65f, start_sel ? accent : white);

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text(10, PANEL_FOOTER_Y + 8, 0.40f, dim, "D-Pad/tap, A: Start, B: Back");
    p_text(250, PANEL_FOOTER_Y + 6, 0.55f, white, "Back");
}

void render_handoff_top(const HumanInfo *next, int turn, const char *fallen)
{
    C2D_TextBufClear(g_textBuf);
    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 gold  = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    char line[96];

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    snprintf(line, sizeof(line), "Turn %d", turn);
    draw_text(8, 5, 0.85f, white, line);

    draw_text_fit(20, 62, 0.6f, 360.0f, dim, "Pass the console to");
    draw_text_fit(20, 84, 1.1f, 360.0f, gold, next->name);
    draw_text_fit(20, 122, 0.7f, 360.0f, white, next->nation);
    if (next->offer) {
        draw_text_fit(20, 158, 0.55f, 360.0f, white, "A treaty offer waits for you, see DIP.");
    }
    if (fallen && fallen[0]) {
        snprintf(line, sizeof(line), "Out of the game: %s", fallen);
        draw_text_fit(20, 206, 0.5f, 360.0f, dim, line);
    }
}

void render_handoff_panel(const HumanInfo *next, bool enabled)
{
    C2D_TextBufClear(g_textBuf);
    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    char line[80];
    snprintf(line, sizeof(line), "%s, are you ready?", next->name);
    p_text_fit(8, 5, 0.6f, 304.0f, white, line);

    p_rect(HANDOFF_BTN_X, HANDOFF_BTN_Y, 0.0f, HANDOFF_BTN_W, HANDOFF_BTN_H,
           enabled ? C2D_Color32(0x28, 0x70, 0x38, 0xFF) : C2D_Color32(0x38, 0x40, 0x48, 0xFF));
    C2D_Text txt;
    float w = 0.0f, h = 0.0f;
    C2D_TextParse(&txt, g_textBuf, "Ready");
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, 1.0f, 1.0f, &w, &h);
    p_c2d_text(&txt, HANDOFF_BTN_X + (HANDOFF_BTN_W - w) * 0.5f,
               HANDOFF_BTN_Y + (HANDOFF_BTN_H - h) * 0.5f, 1.0f, enabled ? white : dim);
    p_text_fit(8, PANEL_FOOTER_Y + 6, 0.5f, 304.0f, dim, "A or tap: show my map");
}

typedef struct {
    const NewGameConfig *cfg;
    int who;
} NewGameTakenCtx;

static bool newgame_is_nation_taken(int nation, void *ctx)
{
    const NewGameTakenCtx *t = ctx;
    return newgame_nation_taken_by(t->cfg, t->who, nation) >= 0;
}

void render_nation_picker_ex(const char *title, bool (*is_taken)(int nation, void *ctx),
                             void *ctx, int selected, int scroll, int total)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);

    if (s_panel_z > 0.0f) {
        p_rect(0, 0, 0.0f, 320, 240, C2D_Color32(0x10, 0x16, 0x20, 0xE8));
    }
    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, steel);
    p_text_fit(8, 5, 0.6f, 304.0f, white, title && title[0] ? title : "Choose Nation");
    p_text(8, 42, 0.45f, dim, "Tap a nation, or D-Pad + A. L/R: page");

    if (total > PANEL_ROWS_VISIBLE) {
        int last = scroll + PANEL_ROWS_VISIBLE;
        if (last > total) last = total;
        char range[48];
        snprintf(range, sizeof(range), "Rows %d-%d of %d", scroll + 1, last, total);
        p_text(8, 68, 0.42f, dim, range);
    }

    bool has_bar = total > PANEL_ROWS_VISIBLE;
    float row_w = has_bar ? 302.0f : 312.0f;
    for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= total) break;
        float y = PANEL_LIST_Y + i * PANEL_ROW_H;
        bool is_sel = (idx == selected);
        if (is_sel) {
            p_rect(4, y, 0.0f, row_w, PANEL_ROW_H - 2, steel);
            p_rect(4, y, 0.0f, 3, PANEL_ROW_H - 2, accent);
        }
        bool taken = is_taken && is_taken(idx, ctx);
        p_text_fit(12, y + 2, 0.48f, row_w - 16.0f, taken ? dim : is_sel ? accent : white,
                   newgame_nation_name(idx));
    }

    if (has_bar) {
        float track_h = PANEL_ROW_H * PANEL_ROWS_VISIBLE - 2;
        float thumb_h = track_h * PANEL_ROWS_VISIBLE / total;
        if (thumb_h < 12.0f) thumb_h = 12.0f;
        float max_scroll = total - PANEL_ROWS_VISIBLE;
        float thumb_y = PANEL_LIST_Y + (track_h - thumb_h) * (scroll / max_scroll);
        p_rect(312, PANEL_LIST_Y, 0.0f, 4, track_h, C2D_Color32(0x28, 0x28, 0x28, 0xFF));
        p_rect(312, thumb_y, 0.0f, 4, thumb_h, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    }

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text(12, PANEL_FOOTER_Y + 8, 0.42f, dim, "B: Back");
    p_text(250, PANEL_FOOTER_Y + 6, 0.55f, white, "Back");
}

void render_nation_picker(const NewGameConfig *cfg, int who, int selected, int scroll, int total)
{
    char title[40] = "Choose Nation";
    if (cfg->humans > 1) {
        snprintf(title, sizeof(title), "Nation of Player %d", who + 1);
    }
    NewGameTakenCtx ctx = { .cfg = cfg, .who = who };
    render_nation_picker_ex(title, newgame_is_nation_taken, &ctx, selected, scroll, total);
}

// A text of up to two lines.
static float draw_help(float x, float y, u32 color, const char *text)
{
    char line[80];
    while (*text) {
        size_t n = strcspn(text, "\n");
        snprintf(line, sizeof(line), "%.*s", (int)n, text);
        draw_text_fit(x, y, 0.55f, 392.0f - x, color, line);
        y += 18.0f;
        text += n + (text[n] == '\n');
    }
    return y;
}

void render_options_top(const OptionLine *line)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0x98, 0xA4, 0xB4, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    draw_text(8, 5, 0.85f, white, "Options");
    draw_text(12, 42, 0.75f, white, line->name);

    float y = 74.0f;
    if (!line->choice[0]) {
        draw_help(12, y, white, line->help[0]);
    }
    for (int i = 0; i < 2 && line->choice[0]; i++) {
        bool on = i == line->current;
        float top = y;
        draw_text(20, y, 0.6f, on ? accent : dim, line->choice[i]);
        y = draw_help(20, y + 20.0f, on ? white : dim, line->help[i]);
        if (on) {
            C2D_DrawRectSolid(10, top + 2, 0.0f, 3, y - top - 2, accent);
        }
        y += 10.0f;
    }
    if (line->blocked) {
        draw_text_fit(12, 196, 0.5f, 380.0f, C2D_Color32(0xF0, 0xA8, 0xA0, 0xFF), line->blocked);
    }
    draw_text_fit(12, 218, 0.45f, 380.0f, dim, line->choice[0] ? "D-Pad: select and change   B: Back"
                                                               : "A: Main menu   B: Back");
}

// One of two choices side by side.
static void draw_choice(float x, float y, bool on, bool blocked, const char *text)
{
    const float w = OPTIONS_CHOICE_W - 3, h = OPTIONS_ROW_H - 12;
    u32 bg = on ? C2D_Color32(0x36, 0x6E, 0xA8, 0xFF) : C2D_Color32(0x14, 0x1C, 0x28, 0xFF);
    u32 fg = on ? C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF) : C2D_Color32(0xA0, 0xAC, 0xBC, 0xFF);
    if (blocked) {
        bg = on ? C2D_Color32(0x38, 0x40, 0x4A, 0xFF) : C2D_Color32(0x18, 0x1E, 0x28, 0xFF);
        fg = C2D_Color32(0x70, 0x78, 0x84, 0xFF);
    }
    p_rect(x, y, 0.0f, w, h, bg);
    if (on && !blocked) {
        p_rect(x, y + h - 3, 0.0f, w, 3, C2D_Color32(0xFF, 0xE0, 0x60, 0xFF));
    }

    C2D_Text txt;
    float scale = 0.5f, tw = 0.0f;
    C2D_TextParse(&txt, g_textBuf, text);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &tw, NULL);
    if (tw > w - 8) {
        scale *= (w - 8) / tw;
        tw = w - 8;
    }
    p_c2d_text(&txt, x + (w - tw) * 0.5f, y + 7, scale, fg);
}

void render_options_panel(const OptionLine *lines, int n, int selected, bool in_game)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 grey   = C2D_Color32(0x70, 0x78, 0x84, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 footer = C2D_Color32(0x20, 0x20, 0x20, 0xFF);

    if (s_panel_z > 0.0f) {
        p_rect(0, 0, 0.0f, 320, 240, C2D_Color32(0x10, 0x16, 0x20, 0xE8));
    }
    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, steel);
    p_text(8, 5, 0.6f, white, "Options");

    for (int i = 0; i < n; i++) {
        const OptionLine *l = &lines[i];
        float y = OPTIONS_LIST_Y + i * OPTIONS_ROW_H;
        p_rect(4, y, 0.0f, 312, OPTIONS_ROW_H - 4,
               i == selected ? C2D_Color32(0x2A, 0x40, 0x5C, 0xFF) : C2D_Color32(0x20, 0x2C, 0x3C, 0xFF));
        if (i == selected) {
            p_rect(4, y, 0.0f, 3, OPTIONS_ROW_H - 4, accent);
        }
        p_text_fit(14, y + 10, 0.55f, OPTIONS_CHOICE_X - 20.0f, l->blocked ? grey : white, l->name);
        for (int c = 0; c < 2; c++) {
            draw_choice(OPTIONS_CHOICE_X + c * OPTIONS_CHOICE_W, y + 4, c == l->current,
                        l->blocked != NULL, l->choice[c]);
        }
    }

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, footer);
    if (in_game) {
        p_rect(4, PANEL_FOOTER_Y + 3, 0.0f, OPTIONS_MENU_W - 8, 24, steel);
        if (selected == n) {
            p_rect(4, PANEL_FOOTER_Y + 3, 0.0f, 3, 24, accent);
        }
        p_text_fit(16, PANEL_FOOTER_Y + 7, 0.5f, OPTIONS_MENU_W - 28.0f, white, "Main menu");
    }
    p_text_fit(250, PANEL_FOOTER_Y + 6, 0.55f, 64.0f, white, "Back");
}

void render_unit_menu_panel(const char *header, const UnitMenuItem *items, int n,
                            int scroll, int selected, bool is_sublist)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 hi_dim = C2D_Color32(0xD0, 0xD8, 0xE0, 0xFF);
    u32 warn   = C2D_Color32(0xF0, 0xA8, 0xA0, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, steel);
    p_text_fit(8, 5, 0.6f, 304.0f, white, header && header[0] ? header : "Actions");

    p_text(8, 42, 0.45f, dim, "Tap a row, or D-Pad + X/A");
    if (n > PANEL_ROWS_VISIBLE) {
        int last = scroll + PANEL_ROWS_VISIBLE;
        if (last > n) last = n;
        char range[48];
        snprintf(range, sizeof(range), "Rows %d-%d of %d", scroll + 1, last, n);
        p_text(8, 68, 0.42f, dim, range);
    }

    bool has_bar = n > PANEL_ROWS_VISIBLE;
    float right_x = has_bar ? 306.0f : 312.0f;
    float left_x  = 10.0f;

    for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= n) break;
        const UnitMenuItem *item = &items[idx];
        float y = PANEL_LIST_Y + i * PANEL_ROW_H;
        bool is_sel = (idx == selected);

        if (is_sel) {
            p_rect(4, y, 0.0f, right_x, PANEL_ROW_H - 2, steel);
            p_rect(4, y, 0.0f, 3, PANEL_ROW_H - 2, accent);
        }

        u32 text_color = item->confirm ? warn : (is_sel ? accent : white);
        u32 note_color = is_sel ? hi_dim : dim;
        float text_max_w = right_x - left_x;

        if (item->note[0]) {
            C2D_Text note_txt;
            float note_w = 0.0f;
            float note_scale = 0.40f;
            const float NOTE_MAX_W = 112.0f;
            C2D_TextParse(&note_txt, g_textBuf, item->note);
            C2D_TextOptimize(&note_txt);
            C2D_TextGetDimensions(&note_txt, note_scale, note_scale, &note_w, NULL);
            if (note_w > NOTE_MAX_W) {
                note_scale *= NOTE_MAX_W / note_w;
                note_w = NOTE_MAX_W;
            }
            float note_x = right_x - note_w;
            text_max_w = note_x - 8.0f - left_x;
            p_c2d_text(&note_txt, note_x, y + 3, note_scale, note_color);
        }
        p_text_fit(left_x, y + 2, 0.45f, text_max_w, text_color, item->text);
    }

    if (has_bar) {
        float track_h = PANEL_ROW_H * PANEL_ROWS_VISIBLE - 2;
        float thumb_h = track_h * PANEL_ROWS_VISIBLE / n;
        if (thumb_h < 12.0f) thumb_h = 12.0f;
        float max_scroll = n - PANEL_ROWS_VISIBLE;
        float thumb_y = PANEL_LIST_Y + (track_h - thumb_h) * (scroll / max_scroll);
        p_rect(313, PANEL_LIST_Y, 0.0f, 4, track_h, C2D_Color32(0x28, 0x28, 0x28, 0xFF));
        p_rect(313, thumb_y, 0.0f, 4, thumb_h, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    }

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text(12, PANEL_FOOTER_Y + 8, 0.42f, dim, is_sublist ? "B: Back" : "B: Close");
    if (is_sublist) {
        p_text_fit(200, PANEL_FOOTER_Y + 6, 0.55f, 112.0f, white, "Back");
    } else {
        p_c2d_text(&s_txt_close, 200, PANEL_FOOTER_Y + 6, 0.55f, white);
    }
}

void render_unit_menu_ask(const char *question, const char *note)
{
    C2D_TextBufClear(g_textBuf);
    draw_yesno_panel(question, note);
}

void render_scores_top(const GameResult *res)
{
    C2D_TextBufClear(g_textBuf);

    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0xB0, 0xB8, 0xC4, 0xFF);
    u32 gold  = C2D_Color32(0xFF, 0xD8, 0x58, 0xFF);
    u32 red   = C2D_Color32(0xE8, 0x70, 0x70, 0xFF);

    const char *title = "Scores";
    u32 hdr = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 bar = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 title_col = white;
    if (res->state == GAME_WON) {
        title = "Victory!";
        hdr = C2D_Color32(0x24, 0x58, 0x34, 0xFF);
        bar = gold;
        title_col = gold;
    } else if (res->state == GAME_LOST) {
        title = "The game is over";
        hdr = C2D_Color32(0x68, 0x24, 0x24, 0xFF);
        bar = red;
    } else if (res->state == GAME_DEFEATED) {
        title = "You are defeated";
        hdr = C2D_Color32(0x68, 0x24, 0x24, 0xFF);
        bar = red;
    }

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 34, hdr);
    C2D_DrawRectSolid(0, 34, 0.0f, 400, 2, bar);
    draw_text_fit(12, 6, 0.72f, 376.0f, title_col, title);

    float y = 52.0f;
    if (res->reason[0]) {
        draw_text_fit(12, y, 0.65f, 376.0f, white, res->reason);
        y += 36.0f;
    }
    if (res->turn > 0) {
        char line[64];
        if (res->year[0]) {
            snprintf(line, sizeof(line), "Turn %d  (%s)", res->turn, res->year);
        } else {
            snprintf(line, sizeof(line), "Turn %d", res->turn);
        }
        draw_text_fit(12, y, 0.55f, 376.0f, dim, line);
        y += 34.0f;
    }

    if (res->state == GAME_WON || res->state == GAME_LOST) {
        char winners[160] = "";
        int nwin = 0;
        for (int i = 0; i < res->player_count; i++) {
            if (!res->players[i].winner) continue;
            size_t len = strlen(winners);
            snprintf(winners + len, sizeof(winners) - len, "%s%s",
                     nwin ? ", " : "", res->players[i].name);
            nwin++;
        }
        char line[192];
        if (nwin == 0) {
            snprintf(line, sizeof(line), "No winner");
        } else if (nwin == 1) {
            snprintf(line, sizeof(line), "Winner: %s", winners);
        } else {
            snprintf(line, sizeof(line), "Winners: %s", winners);
        }
        draw_text_fit(12, y, 0.50f, 376.0f, nwin ? gold : dim, line);
        y += 32.0f;
    } else if (res->state == GAME_RUNNING) {
        draw_text_fit(12, y, 0.44f, 376.0f, dim,
                      "Opponent scores show only with an embassy.");
        y += 30.0f;
    }

    for (int i = 0; i < res->player_count; i++) {
        if (res->players[i].is_human && res->players[i].score_known) {
            char line[64];
            snprintf(line, sizeof(line), "Your score: %d", res->players[i].score);
            draw_text_fit(12, y + 6.0f, 0.55f, 376.0f, white, line);
            break;
        }
    }
}

void render_scores_panel(const GameResult *res)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 grey   = C2D_Color32(0x70, 0x74, 0x7C, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xD8, 0x58, 0xFF);
    u32 cyan   = C2D_Color32(0x70, 0xD0, 0xFF, 0xFF);
    u32 row_me = C2D_Color32(0x20, 0x38, 0x58, 0xFF);
    u32 row_bg = C2D_Color32(0x18, 0x1C, 0x24, 0xFF);

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    p_text(8, 5, 0.6f, white, "Scores");
    p_rect(SCORES_SHIP_BTN_X, 3, 0.0f, SCORES_SHIP_BTN_W, PANEL_HEADER_H - 6,
           C2D_Color32(0x1C, 0x36, 0x5C, 0xFF));
    p_text_fit(SCORES_SHIP_BTN_X + 14, 6, 0.44f, SCORES_SHIP_BTN_W - 22, white, "Spaceship");

    p_text(12, 33, 0.36f, dim, "Player / Nation");
    p_text(210, 33, 0.36f, dim, "Score");
    p_text(258, 33, 0.36f, dim, "Status");

    int count = res->player_count;
    if (count > GAME_RESULT_MAX_PLAYERS) count = GAME_RESULT_MAX_PLAYERS;
    for (int i = 0; i < count; i++) {
        const ScoreLine *p = &res->players[i];
        float ry = 48.0f + i * 26.0f;
        p_rect(2, ry, 0.0f, 316, 24, p->is_human ? row_me : row_bg);
        p_rect(4, ry + 3, 0.0f, 4, 18, owner_color(p->player_id));

        u32 name_col = p->winner ? gold : (p->alive ? white : grey);
        p_text_fit(12, ry + 1, 0.42f, 188.0f, name_col, p->name);
        p_text_fit(12, ry + 13, 0.34f, 188.0f, p->alive ? dim : grey, p->nation);

        char score_buf[24];
        if (p->score_known) {
            snprintf(score_buf, sizeof(score_buf), "%d", p->score);
        } else {
            snprintf(score_buf, sizeof(score_buf), "?");
        }
        u32 score_col = !p->score_known ? grey : (p->winner ? gold : (p->alive ? white : grey));
        p_text_fit(210, ry + 5, 0.46f, 44.0f, score_col, score_buf);

        if (p->winner) {
            p_text_fit(258, ry + 1, 0.38f, 56.0f, gold, "WIN");
            if (!p->alive) {
                p_text_fit(258, ry + 12, 0.32f, 56.0f, grey, "DEAD");
            } else if (p->is_human) {
                p_text_fit(258, ry + 12, 0.32f, 56.0f, cyan, "YOU");
            }
        } else if (!p->alive) {
            p_text_fit(258, ry + 1, 0.38f, 56.0f, grey, "DEAD");
            if (p->is_human) {
                p_text_fit(258, ry + 12, 0.32f, 56.0f, cyan, "YOU");
            }
        } else if (p->is_human) {
            p_text_fit(258, ry + 6, 0.36f, 56.0f, cyan, "YOU");
        }
    }

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    if (res->state == GAME_WON || res->state == GAME_LOST) {
        p_text(12, PANEL_FOOTER_Y + 6, 0.55f, gold, "Main menu");
    } else {
        p_text(12, PANEL_FOOTER_Y + 8, 0.42f, dim, "B: Close");
    }
    p_c2d_text(&s_txt_close, 200, PANEL_FOOTER_Y + 6, 0.55f, white);
}

// ---- Advisor badge and panel (ui_advice.c) ----

static float draw_text_wrap(float x, float y, float scale, float max_w, float line_h,
                            u32 color, const char *str)
{
    if (!str || !str[0]) {
        return y;
    }
    char line[128];
    const char *p = str;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;

        size_t best = 0;
        size_t pos = 0;
        while (p[pos]) {
            size_t end = pos;
            while (p[end] && p[end] != ' ') end++;
            if (end >= sizeof(line)) break;
            memcpy(line, p, end);
            line[end] = '\0';

            C2D_Text txt;
            float w = 0.0f;
            C2D_TextParse(&txt, g_textBuf, line);
            C2D_TextOptimize(&txt);
            C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
            if (w <= max_w || best == 0) {
                best = end;
                pos = end;
                while (p[pos] == ' ') pos++;
                if (w > max_w) break;
            } else {
                break;
            }
        }
        if (best == 0) break;
        memcpy(line, p, best);
        line[best] = '\0';
        draw_text_fit(x, y, scale, max_w, color, line);
        y += line_h;
        p += best;
    }
    return y;
}

void render_advice_badge(int count, bool urgent)
{
    if (count <= 0) {
        return;
    }
    const float Z = 0.9f;
    u32 bg     = urgent ? C2D_Color32(0x9C, 0x28, 0x28, 0xF0) : C2D_Color32(0x2C, 0x50, 0x80, 0xF0);
    u32 border = urgent ? C2D_Color32(0xF0, 0x88, 0x78, 0xFF) : C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);

    C2D_DrawRectSolid(ADVICE_BADGE_X, ADVICE_BADGE_Y, Z, ADVICE_BADGE_W, ADVICE_BADGE_H, bg);
    C2D_DrawRectSolid(ADVICE_BADGE_X, ADVICE_BADGE_Y, Z, ADVICE_BADGE_W, 2, border);

    char label[16];
    snprintf(label, sizeof(label), "! %d", count);
    C2D_Text txt;
    float scale = 0.55f, w = 0.0f, h = 0.0f;
    C2D_TextParse(&txt, g_textBuf, label);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &w, &h);
    if (w > ADVICE_BADGE_W - 8.0f) {
        scale *= (ADVICE_BADGE_W - 8.0f) / w;
        C2D_TextGetDimensions(&txt, scale, scale, &w, &h);
    }
    C2D_DrawText(&txt, C2D_WithColor,
                 ADVICE_BADGE_X + (ADVICE_BADGE_W - w) * 0.5f,
                 ADVICE_BADGE_Y + (ADVICE_BADGE_H - h) * 0.5f + 1.0f,
                 Z, scale, scale, white);
}

void render_advice_top(const Advice *sel, int index, int count)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 label  = C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 red    = C2D_Color32(0xF0, 0x88, 0x78, 0xFF);
    u32 blue   = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, blue);
    draw_text(8, 5, 0.85f, white, "Advisor");

    if (count > 0) {
        char counter[32];
        snprintf(counter, sizeof(counter), "%d / %d", index + 1, count);
        C2D_Text txt;
        float cw = 0.0f;
        C2D_TextParse(&txt, g_textBuf, counter);
        C2D_TextOptimize(&txt);
        C2D_TextGetDimensions(&txt, 0.55f, 0.55f, &cw, NULL);
        C2D_DrawText(&txt, C2D_WithColor, 392.0f - cw, 8.0f, 0.0f, 0.55f, 0.55f, dim);
    }

    if (!sel || count <= 0) {
        draw_text(16, 70, 0.55f, dim, "Nothing needs attention right now.");
        draw_text(16, 218, 0.45f, label, "B: Close");
        return;
    }

    bool urgent = sel->kind <= ADVICE_STARVING;
    draw_text(16, 46, 0.48f, urgent ? red : blue, urgent ? "URGENT" : "NOTE");

    float y = draw_text_wrap(16, 68, 0.68f, 344.0f, 22.0f, white, sel->text);
    draw_text_wrap(16, y + 10.0f, 0.52f, 344.0f, 18.0f, dim, sel->hint);

    const char *action = "A: Go";
    switch (sel->target) {
    case ADVICE_GO_CITY:       action = "A: Open city"; break;
    case ADVICE_GO_UNIT:       action = "A: Go to unit"; break;
    case ADVICE_GO_RATES:      action = "A: Open Tax & Science"; break;
    case ADVICE_GO_RESEARCH:   action = "A: Open Research"; break;
    case ADVICE_GO_GOVERNMENT: action = "A: Open Government"; break;
    }
    draw_text_fit(16, 186, 0.55f, 344.0f, gold, action);
    draw_text_fit(16, 218, 0.45f, 344.0f, label, "D-Pad: select   A: go   B: Close");
}

void render_advice_panel(const Advice *items, int n, int scroll, int selected)
{
    C2D_TextBufClear(g_textBuf);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 warn   = C2D_Color32(0xF0, 0xA8, 0xA0, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 red    = C2D_Color32(0xE0, 0x48, 0x40, 0xFF);
    u32 blue   = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);

    p_rect(0, 0, 0.0f, 320, PANEL_HEADER_H, steel);
    p_text(8, 5, 0.6f, white, "Advisor");
    if (n > 0) {
        char total[24];
        snprintf(total, sizeof(total), "%d item%s", n, n == 1 ? "" : "s");
        C2D_Text txt;
        float tw = 0.0f;
        C2D_TextParse(&txt, g_textBuf, total);
        C2D_TextOptimize(&txt);
        C2D_TextGetDimensions(&txt, 0.44f, 0.44f, &tw, NULL);
        p_c2d_text(&txt, 312.0f - tw, 8.0f, 0.44f, dim);
        p_text(8, 42, 0.45f, dim, "Tap a row, or D-Pad + A");
    }
    if (n > PANEL_ROWS_VISIBLE) {
        int last = scroll + PANEL_ROWS_VISIBLE;
        if (last > n) last = n;
        char range[48];
        snprintf(range, sizeof(range), "Rows %d-%d of %d", scroll + 1, last, n);
        p_text(8, 68, 0.42f, dim, range);
    }

    if (n <= 0) {
        p_text_fit(12, PANEL_LIST_Y + 20, 0.5f, 290.0f, dim, "Nothing needs attention.");
    } else {
        bool has_bar = n > PANEL_ROWS_VISIBLE;
        float right_x = has_bar ? 306.0f : 312.0f;
        float text_max_w = (right_x - 19.0f - 6.0f) * 0.9f;

        for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
            int idx = scroll + i;
            if (idx >= n) break;
            const Advice *a = &items[idx];
            float y = PANEL_LIST_Y + i * PANEL_ROW_H;
            bool is_sel = (idx == selected);
            bool urgent = a->kind <= ADVICE_STARVING;

            if (is_sel) {
                p_rect(4, y, 0.0f, right_x, PANEL_ROW_H - 2, steel);
                p_rect(4, y, 0.0f, 3, PANEL_ROW_H - 2, accent);
            }
            p_rect(10, y + 3, 0.0f, 4, PANEL_ROW_H - 8, urgent ? red : blue);
            u32 color = is_sel ? accent : (urgent ? warn : white);
            p_text_fit(19, y + 2, 0.45f, text_max_w, color, a->text);
        }

        if (has_bar) {
            float track_h = PANEL_ROW_H * PANEL_ROWS_VISIBLE - 2;
            float thumb_h = track_h * PANEL_ROWS_VISIBLE / n;
            if (thumb_h < 12.0f) thumb_h = 12.0f;
            float max_scroll = n - PANEL_ROWS_VISIBLE;
            float thumb_y = PANEL_LIST_Y + (track_h - thumb_h) * (scroll / max_scroll);
            p_rect(313, PANEL_LIST_Y, 0.0f, 4, track_h, C2D_Color32(0x28, 0x28, 0x28, 0xFF));
            p_rect(313, thumb_y, 0.0f, 4, thumb_h, blue);
        }
    }

    p_rect(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text(12, PANEL_FOOTER_Y + 8, 0.42f, dim, "B: Close");
    p_c2d_text(&s_txt_close, 200, PANEL_FOOTER_Y + 6, 0.55f, white);
}
