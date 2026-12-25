// Tests ui_anim.c, menu_scene.c, input during menu slides, and verifies that
// busy-frame redraws and the start menu read zero game state in both views.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <citro2d.h>

#include "fc3ds_server.h"
#include "game_loop.h"
#include "iso_sprites.h"
#include "map_anim.h"
#include "menu_scene.h"
#include "newgame.h"
#include "options.h"
#include "render.h"
#include "render_anim.h"
#include "render_iso.h"
#include "render_spaceship.h"
#include "ui.h"
#include "ui_anim.h"
#include "view.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

// --- Minimal no-op citro2d stubs so we can run render*.c in milliseconds -----
struct C2D_SpriteSheet_s {
    C3D_Tex tex;
    Tex3DS_SubTexture sub;
};
struct C2D_TextBuf_s {
    int dummy;
};
static struct C2D_SpriteSheet_s s_dummy_sheet = { .tex = { 64, 32, NULL }, .sub = { 64, 32 } };
static int s_drawn_rects, s_drawn_images, s_drawn_texts;
static float s_min_rect_x = 1e9f;

bool C3D_FrameBegin(u8 flags) { return true; }
C3D_RenderTarget *C2D_CreateScreenTarget(gfxScreen_t screen, gfx3dSide_t side) { return NULL; }
void C2D_TargetClear(C3D_RenderTarget *target, u32 color) {}
void C2D_SceneBegin(C3D_RenderTarget *target) {}
C2D_SpriteSheet C2D_SpriteSheetLoad(const char *filename) { return &s_dummy_sheet; }
void C2D_SpriteSheetFree(C2D_SpriteSheet sheet) {}
size_t C2D_SpriteSheetCount(C2D_SpriteSheet sheet) { return 300; }
C2D_Image C2D_SpriteSheetGetImage(C2D_SpriteSheet sheet, size_t index)
{
    return (C2D_Image){ &sheet->tex, &sheet->sub };
}
bool C2D_DrawImageAt(C2D_Image img, float x, float y, float depth,
                     const C2D_ImageTint *tint, float scaleX, float scaleY)
{
    s_drawn_images++;
    return true;
}
static float s_min_rect_y, s_max_rect_x;       // reset by the tests that use them
static float s_text_w = 40.0f;                 // width of every text at scale 1
static float s_min_text_x, s_max_text_x;
static u32 s_probe_rgb;       // counts the rects of this colour: a unit's flag
static int s_probe_hits;
bool C2D_DrawRectSolid(float x, float y, float z, float w, float h, u32 color)
{
    s_drawn_rects++;
    if (s_probe_rgb && (color & 0xFFFFFF) == s_probe_rgb) s_probe_hits++;
    if (x < s_min_rect_x) s_min_rect_x = x;
    if (y < s_min_rect_y) s_min_rect_y = y;
    if (x + w > s_max_rect_x) s_max_rect_x = x + w;
    return true;
}
bool C2D_DrawTriangle(float x0, float y0, u32 clr0, float x1, float y1, u32 clr1,
                      float x2, float y2, u32 clr2, float depth)
{
    s_drawn_rects++;
    return true;
}
bool C2D_DrawLine(float x0, float y0, u32 clr0, float x1, float y1, u32 clr1,
                  float thickness, float depth)
{
    s_drawn_rects++;
    return true;
}
C2D_TextBuf C2D_TextBufNew(size_t maxGlyphs) { return calloc(1, sizeof(struct C2D_TextBuf_s)); }
void C2D_TextBufDelete(C2D_TextBuf buf) { free(buf); }
void C2D_TextBufClear(C2D_TextBuf buf) {}
const char *C2D_TextParse(C2D_Text *text, C2D_TextBuf buf, const char *str)
{
    memset(text, 0, sizeof(*text));
    return str + strlen(str);
}
void C2D_TextGetDimensions(const C2D_Text *text, float scaleX, float scaleY,
                           float *outWidth, float *outHeight)
{
    if (outWidth) *outWidth = s_text_w * scaleX;
    if (outHeight) *outHeight = 20.0f * scaleY;
}
void C2D_DrawText(const C2D_Text *text, u32 flags, float x, float y, float z,
                  float scaleX, float scaleY, ...)
{
    s_drawn_texts++;
    if (x < s_min_text_x) s_min_text_x = x;
    if (x + s_text_w * scaleX > s_max_text_x) s_max_text_x = x + s_text_w * scaleX;
}

// --- Client/server/game stubs with strict busy-read detection ----------------
UiState ui = { .mode = UI_MAP, .sel_x = 1, .sel_y = 1, .unit_id = -1 };
static bool s_busy = false;
static int s_busy_reads = 0;
static const char *s_first_bad_fn = NULL;
static touchPosition s_touch;
static int s_begin_new_n = 0;

static void note_game_read(const char *fn)
{
    if (s_busy) {
        if (!s_first_bad_fn) s_first_bad_fn = fn;
        s_busy_reads++;
    }
}

void hidTouchRead(touchPosition *t) { *t = s_touch; }
bool fc3ds_server_is_busy(void) { return s_busy; }
void fc3ds_server_begin_new_game(bool dev, const NewGameConfig *cfg) { s_begin_new_n++; }
void fc3ds_server_begin_load_game(const char *filename) {}
void save_list_start(void) {}
void save_list_wait(void) {}
const SaveFile *save_list_get(int *count) { *count = 0; return NULL; }
void panel_open_options(bool in_game) { ui.mode = UI_OPTIONS; }
void panel_touch(void) {}
void panel_keys(u32 kDown) {}
void panel_draw_top(void) {}
void panel_draw_bottom(void) {}
int clamp_scroll(int scroll, int n, int visible)
{
    int max = n > visible ? n - visible : 0;
    return scroll < 0 ? 0 : scroll > max ? max : scroll;
}
int hit_test_scroll_list(int py, int scroll, int n)
{
    int rel_y = py - PANEL_LIST_Y;
    if (rel_y < 0 || rel_y >= PANEL_ROW_H * PANEL_ROWS_VISIBLE) return -1;
    int row = scroll + rel_y / PANEL_ROW_H;
    return row < n ? row : -1;
}

// Game read stubs: fail the test if called while s_busy is true.
void get_map_dimensions(int *w, int *h) { note_game_read("get_map_dimensions"); *w = 16; *h = 16; }
bool game_map_is_empty(void) { note_game_read("game_map_is_empty"); return false; }
bool map_wraps_x(void) { note_game_read("map_wraps_x"); return true; }
bool map_wraps_y(void) { note_game_read("map_wraps_y"); return true; }
int get_game_turn(void) { note_game_read("get_game_turn"); return 27; }
WaterDepth get_tile_water(int x, int y)
{
    note_game_read("get_tile_water");
    x = ((x % 16) + 16) % 16;
    y = ((y % 16) + 16) % 16;
    return (x < 4 || y < 4) ? WATER_SHALLOW : WATER_NONE;
}
TerrainType get_tile_type(int x, int y)
{
    note_game_read("get_tile_type");
    x = ((x % 16) + 16) % 16;
    y = ((y % 16) + 16) % 16;
    if (x < 4 || y < 4) return TERRAIN_OCEAN;
    if (x == 6 && y == 6) return TERRAIN_HILLS;
    if (x == 7 && y == 6) return TERRAIN_MOUNTAINS;
    if (x == 8 && y == 6) return TERRAIN_FOREST;
    return TERRAIN_GRASSLAND;
}
bool has_river_at(int x, int y)
{
    note_game_read("has_river_at");
    x = ((x % 16) + 16) % 16;
    return x == 9;
}
bool has_road_at(int x, int y)
{
    note_game_read("has_road_at");
    y = ((y % 16) + 16) % 16;
    return y == 8;
}
bool has_rail_at(int x, int y) { note_game_read("has_rail_at"); return false; }
bool has_maglev_at(int x, int y) { note_game_read("has_maglev_at"); return false; }
// The units of the animation tests. The game state, as the server leaves it.
static struct { int id, owner, x, y; } s_units[2];
// What the server tells about moves and fights.
static UnitEvent s_events[8];
static int s_ev_head, s_ev_tail;
bool freeciv_take_unit_event(UnitEvent *out)
{
    if (s_ev_tail == s_ev_head) return false;
    *out = s_events[s_ev_tail++];
    return true;
}

void get_tile_info(int x, int y, TileInfo *out)
{
    note_game_read("get_tile_info");
    memset(out, 0, sizeof(*out));
    x = ((x % 16) + 16) % 16;
    y = ((y % 16) + 16) % 16;
    out->terrain = get_tile_type(x, y);
    out->visibility = 2;
    out->unit_owner = -1;
    out->city_owner = -1;
    out->tile_owner = (x >= 5 && x <= 10 && y >= 5 && y <= 10) ? 0 : -1;
    out->has_river = has_river_at(x, y);
    out->has_road = has_road_at(x, y);
    if (x == 7 && y == 8) {
        out->city_owner = 0;
        out->city_size = 4;
        out->city_walls = true;
        strcpy(out->city_name, "Testopolis");
        strcpy(out->city_style, "city.classical");
    } else if (x == 5 && y == 8) {
        out->unit_owner = 0;
        out->num_units = 1;
        strcpy(out->unit_name, "Warriors");
    }
    for (int i = 0; i < 2; i++) {
        if (s_units[i].id && s_units[i].x == x && s_units[i].y == y) {
            out->unit_owner = s_units[i].owner;
            out->unit_id = s_units[i].id;
            out->num_units = 1;
            strcpy(out->unit_name, "Warriors");
        }
    }
}
void get_minimap_tile_info(int x, int y, MinimapTileInfo *out)
{
    note_game_read("get_minimap_tile_info");
    x = ((x % 16) + 16) % 16;
    y = ((y % 16) + 16) % 16;
    out->terrain = get_tile_type(x, y);
    out->visibility = 2;
    out->unit_owner = -1;
    out->city_owner = (x == 7 && y == 8) ? 0 : -1;
}
void tile_info_show_unit(TileInfo *info, int x, int y, int unit_id)
{
    note_game_read("tile_info_show_unit");
}

// --- Tests -------------------------------------------------------------------

static bool nearf(float a, float b) { return fabsf(a - b) < 1e-4f; }

static void test_easing(void)
{
    ui_anim_set_frame(100);
    CHECK(ui_anim_frame() == 100, "set_frame failed");
    ui_anim_tick();
    CHECK(ui_anim_frame() == 101, "tick failed");

    CHECK(nearf(ui_anim_progress(101, 0), 1.0f), "duration 0 must return 1");
    CHECK(nearf(ui_anim_progress(101, 10), 0.0f), "at start must be 0");
    CHECK(nearf(ui_anim_progress(110, 10), 0.0f), "before start must be 0");
    ui_anim_set_frame(106);
    CHECK(nearf(ui_anim_progress(101, 10), 0.5f), "midpoint linear progress != 0.5");
    ui_anim_set_frame(111);
    CHECK(nearf(ui_anim_progress(101, 10), 1.0f), "at end must be 1");
    ui_anim_set_frame(200);
    CHECK(nearf(ui_anim_progress(101, 10), 1.0f), "past end must clamp to 1");

    // Ease-out starts fast and finishes slow.
    CHECK(nearf(ui_anim_ease_out(0.0f), 0.0f), "ease_out(0) != 0");
    CHECK(nearf(ui_anim_ease_out(1.0f), 1.0f), "ease_out(1) != 1");
    CHECK(ui_anim_ease_out(0.5f) > 0.8f, "ease_out(0.5) not front-loaded: %f", ui_anim_ease_out(0.5f));
    CHECK(nearf(ui_anim_ease_in(0.0f), 0.0f), "ease_in(0) != 0");
    CHECK(nearf(ui_anim_ease_in(1.0f), 1.0f), "ease_in(1) != 1");
    CHECK(ui_anim_ease_in(0.5f) < 0.2f, "ease_in(0.5) not back-loaded: %f", ui_anim_ease_in(0.5f));

    // Slide offset respects enabled=false.
    ui_anim_set_frame(0);
    CHECK(nearf(ui_anim_slide_offset(0, 10, 180.0f, false), 0.0f), "disabled slide must be 0");
    CHECK(nearf(ui_anim_slide_offset(0, 10, 180.0f, true), 180.0f), "enabled slide start != 180");
    ui_anim_set_frame(10);
    CHECK(nearf(ui_anim_slide_offset(0, 10, 180.0f, true), 0.0f), "enabled slide end != 0");

    // uint32_t wrap-around.
    ui_anim_set_frame(3);
    CHECK(nearf(ui_anim_progress(0xFFFFFFFEu, 10), 0.5f), "wrap-around progress failed");
}

static bool valid_city_style(const char *tag)
{
    for (size_t i = 0; i < sizeof(g_iso_city_styles) / sizeof(g_iso_city_styles[0]); i++) {
        if (!strcmp(tag, g_iso_city_styles[i].tag)) return true;
    }
    return false;
}

static bool valid_unit_name(const char *rule)
{
    for (size_t i = 0; i < sizeof(g_iso_units) / sizeof(g_iso_units[0]); i++) {
        if (!strcmp(rule, g_iso_units[i].rule)) return true;
    }
    return false;
}

static bool valid_resource(const char *tag)
{
    for (size_t i = 0; i < sizeof(g_iso_resources) / sizeof(g_iso_resources[0]); i++) {
        if (!strcmp(tag, g_iso_resources[i].tag)) return true;
    }
    return false;
}

static void test_menu_scene(void)
{
    const IsoSource *src = menu_scene_source();
    int w, h;
    src->get_map_dimensions(&w, &h);
    CHECK(w == MENU_SCENE_W && h == MENU_SCENE_H, "unexpected scene size %dx%d", w, h);
    CHECK(src->map_wraps_x() && src->map_wraps_y(), "scene must wrap on both axes");

    bool has_deep = false, has_shallow = false, has_hills = false, has_forest = false;
    bool has_river = false, has_road = false, has_city = false, has_walled = false;
    bool has_ship = false, has_land_unit = false;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            TileInfo a, wx, wy;
            src->get_tile_info(x, y, &a);
            src->get_tile_info(x + w, y, &wx);
            src->get_tile_info(x, y + h, &wy);
            CHECK(memcmp(&a, &wx, sizeof(a)) == 0, "X seam mismatch at (%d,%d)", x, y);
            CHECK(memcmp(&a, &wy, sizeof(a)) == 0, "Y seam mismatch at (%d,%d)", x, y);
            CHECK(a.visibility == 2 && a.darkness_idx == 0, "tile (%d,%d) not fully visible", x, y);
            CHECK(a.terrain >= TERRAIN_OCEAN && a.terrain <= TERRAIN_ARCTIC,
                  "invalid terrain %d at (%d,%d)", a.terrain, x, y);

            WaterDepth wd = src->get_tile_water(x, y);
            CHECK(wd == src->get_tile_water(x - w, y - h), "water seam mismatch at (%d,%d)", x, y);
            if (a.terrain == TERRAIN_OCEAN) {
                CHECK(wd == WATER_SHALLOW || wd == WATER_DEEP, "invalid ocean water at (%d,%d)", x, y);
                if (wd == WATER_DEEP) has_deep = true;
                if (wd == WATER_SHALLOW) has_shallow = true;
            } else {
                CHECK(wd == WATER_NONE, "land tile has water depth at (%d,%d)", x, y);
            }
            if (a.terrain == TERRAIN_HILLS) has_hills = true;
            if (a.terrain == TERRAIN_FOREST) has_forest = true;
            if (a.has_river) has_river = true;
            if (a.has_road) has_road = true;
            if (a.city_owner >= 0) {
                has_city = true;
                if (a.city_walls) has_walled = true;
                CHECK(valid_city_style(a.city_style), "unknown city style %s", a.city_style);
            }
            if (a.unit_owner >= 0) {
                CHECK(valid_unit_name(a.unit_name), "unknown unit %s", a.unit_name);
                if (a.terrain == TERRAIN_OCEAN) has_ship = true;
                else has_land_unit = true;
            }
            if (a.resource_tag[0]) {
                CHECK(valid_resource(a.resource_tag), "unknown resource %s", a.resource_tag);
            }
            CHECK(a.has_river == src->has_river_at(x + w, y - h), "river seam mismatch at (%d,%d)", x, y);
            CHECK(a.has_road == src->has_road_at(x - w, y + h), "road seam mismatch at (%d,%d)", x, y);
        }
    }
    CHECK(has_deep && has_shallow, "missing ocean depth variety (deep=%d shallow=%d)", has_deep, has_shallow);
    CHECK(has_hills && has_forest, "missing hills/forest");
    CHECK(has_river && has_road, "missing river/road");
    CHECK(has_city && has_walled, "missing city/walled city");
    CHECK(has_ship && has_land_unit, "missing ship/land unit");

    // Camera returns to exact start after one period.
    int x0, y0, x1, y1, xm, ym;
    menu_scene_camera(0, true, &x0, &y0);
    menu_scene_camera(MENU_SCENE_PERIOD_FRAMES / 2, true, &xm, &ym);
    menu_scene_camera(MENU_SCENE_PERIOD_FRAMES, true, &x1, &y1);
    CHECK(xm != x0 || ym != y0, "camera did not move at half period");
    CHECK(x1 == x0 && y1 == y0, "camera did not return to start: (%d,%d) != (%d,%d)", x1, y1, x0, y0);
}

static void test_input_during_slide(void)
{
    g_options.anim_on = true;
    menu_reset();
    ui.mode = UI_MAP;
    ui_anim_set_frame(0);

    // Frame 0 of the start menu slide: buttons are still displaced right,
    // yet tapping the final rect of New Game must work immediately.
    s_touch = (touchPosition){ STARTMENU_BTN_X + 10, STARTMENU_NEW_Y + 10 };
    s_begin_new_n = 0;
    bool started = menu_input(KEY_TOUCH, KEY_TOUCH | KEY_L | KEY_R);
    CHECK(started && s_begin_new_n == 1, "tap during start button slide did not register");

    // Open New Game setup screen (starts sliding at frame 0), tap Start at final rect
    // on frame 1 (still mid-slide) -> must start at once.
    menu_reset();
    s_begin_new_n = 0;
    s_touch = (touchPosition){ STARTMENU_BTN_X + 10, STARTMENU_NEW_Y + 10 };
    menu_input(KEY_TOUCH, KEY_TOUCH);
    ui_anim_set_frame(1);
    s_touch = (touchPosition){ NEWGAME_START_X + 10, NEWGAME_START_Y + 10 };
    started = menu_input(KEY_TOUCH, KEY_TOUCH);
    CHECK(started && s_begin_new_n == 1, "tap during setup slide did not register");
}

static void test_busy_reads_nothing(void)
{
    render_init();
    g_spriteSheet = &s_dummy_sheet;
    g_isoTerrain = &s_dummy_sheet;
    g_isoObjects = &s_dummy_sheet;
    g_options.anim_on = true;
    ui_anim_set_frame(50);

    TileInfo sel;
    HudInfo hud;
    memset(&sel, 0, sizeof(sel));
    memset(&hud, 0, sizeof(hud));
    sel.visibility = 2;
    sel.city_owner = -1;
    sel.unit_owner = -1;

    // 1. Start menu reads nothing from the game.
    s_busy = true;
    s_busy_reads = 0;
    s_first_bad_fn = NULL;
    menu_scene_draw_top(true);
    menu_scene_draw_bottom(true);
    render_start_top(AUDIO_NO_FIRMWARE);
    render_start_menu_anim(40, true, 0);
    render_busy_strip(400, 240, PROC_LOADING, 40, true);
    render_busy_strip(320, 240, PROC_LOADING, 40, true);
    CHECK(s_busy_reads == 0, "menu/loading read game state (%d calls, first=%s)",
          s_busy_reads, s_first_bad_fn ? s_first_bad_fn : "?");

    // 2. Isometric view: live draw populates cache, then busy redraw reads nothing.
    s_busy = false;
    g_view = VIEW_ISO;
    render_top_screen(&sel, &hud, 7, 8, -1, -1, -1, false, 0, 0);
    render_iso_map(0, 0, 7, 8, -1, -1, -1);

    s_busy = true;
    s_busy_reads = 0;
    s_first_bad_fn = NULL;
    s_drawn_images = s_drawn_rects = 0;
    render_top_screen_cached();
    render_iso_draw_cached();
    render_busy_strip(400, 240, PROC_TURN, 30, true);
    render_busy_strip(320, 240, PROC_SAVING, 30, true);
    render_turn_banner("Turn 27 - 2700 BC", 40, true);
    render_toast_at("Saved", -4.0f);
    CHECK(s_busy_reads == 0, "iso busy read game state (%d calls, first=%s)",
          s_busy_reads, s_first_bad_fn ? s_first_bad_fn : "?");
    CHECK(s_drawn_images > 0 && s_drawn_rects > 0, "iso busy drew nothing");

    // 3. Overhead view: live draw populates cache, then busy redraw reads nothing.
    s_busy = false;
    g_view = VIEW_OVERHEAD;
    render_top_screen(&sel, &hud, 7, 8, -1, -1, -1, false, 0, 0);
    render_bottom_screen(0, 0, 7, 8, -1, -1, -1, -1, -1);

    s_busy = true;
    s_busy_reads = 0;
    s_first_bad_fn = NULL;
    s_drawn_images = s_drawn_rects = 0;
    render_top_screen_cached();
    render_bottom_screen_cached();
    render_busy_strip(400, 240, PROC_TURN, 30, true);
    render_busy_strip(320, 240, PROC_TURN, 30, true);
    CHECK(s_busy_reads == 0, "overhead busy read game state (%d calls, first=%s)",
          s_busy_reads, s_first_bad_fn ? s_first_bad_fn : "?");
    CHECK(s_drawn_images > 0 && s_drawn_rects > 0, "overhead busy drew nothing");

    // 4. Switching into menu_scene during busy must not corrupt the iso map cache.
    menu_scene_draw_top(true);
    s_busy_reads = 0;
    s_first_bad_fn = NULL;
    render_iso_draw_cached();
    CHECK(s_busy_reads == 0, "iso cache after menu_scene read game state (%d, first=%s)",
          s_busy_reads, s_first_bad_fn ? s_first_bad_fn : "?");

    // 5. City pages (Build, Citizens iso/overhead, Buildings) and Spaceship panel
    //    slide cleanly and read zero game state while busy.
    CityInfo city;
    BuildOption bopt;
    WorklistEntry wl;
    CityTilesInfo ctiles;
    CitySpecialist cspec;
    CityBuilding cbld;
    SpaceshipInfo ship;
    memset(&city, 0, sizeof(city));
    memset(&bopt, 0, sizeof(bopt));
    memset(&wl, 0, sizeof(wl));
    memset(&ctiles, 0, sizeof(ctiles));
    memset(&cspec, 0, sizeof(cspec));
    memset(&cbld, 0, sizeof(cbld));
    memset(&ship, 0, sizeof(ship));
    strcpy(city.name, "Roma");
    city.size = 3;
    strcpy(bopt.name, "Warriors");
    bopt.cost = 10;
    strcpy(wl.name, "Granary");
    ctiles.valid = true;
    ctiles.count = 1;
    strcpy(ctiles.city_style, "city.classical");
    ctiles.tiles[0].terrain = TERRAIN_GRASSLAND;
    ctiles.tiles[0].status = CITY_TILE_CENTER;
    strcpy(cspec.name, "Elvis");
    cspec.allowed = true;
    strcpy(cbld.name, "Temple");
    cbld.can_sell = true;
    cbld.sell_gold = 40;
    ship.state = SPACESHIP_BUILDING;
    ship.is_self = true;
    ship.can_launch = true;
    ship.structurals = 4;
    ship.max_structurals = 32;
    ship.structure_mask = 0x0Fu;

    s_busy = true;
    s_busy_reads = 0;
    s_first_bad_fn = NULL;

    render_set_slide(90.0f, 0.0f);
    s_min_rect_x = 1e9f;
    render_city_panel(&city, &bopt, 1, 0, &wl, 1, false);
    CHECK(s_min_rect_x >= 90.0f, "city build panel did not slide (min_x=%f)", s_min_rect_x);

    s_min_rect_x = 1e9f;
    g_view = VIEW_ISO;
    render_city_citizens_panel(&city, &ctiles, &cspec, 1);
    CHECK(s_min_rect_x >= 90.0f, "city citizens iso did not slide (min_x=%f)", s_min_rect_x);

    s_min_rect_x = 1e9f;
    g_view = VIEW_OVERHEAD;
    render_city_citizens_panel(&city, &ctiles, &cspec, 1);
    CHECK(s_min_rect_x >= 90.0f, "city citizens overhead did not slide (min_x=%f)", s_min_rect_x);

    s_min_rect_x = 1e9f;
    render_city_buildings_panel(&city, &cbld, 1, 0);
    CHECK(s_min_rect_x >= 90.0f, "city buildings panel did not slide (min_x=%f)", s_min_rect_x);

    s_min_rect_x = 1e9f;
    render_spaceship_panel(&ship, 0, 2, false);
    CHECK(s_min_rect_x >= 90.0f, "spaceship panel did not slide (min_x=%f)", s_min_rect_x);

    s_min_rect_x = 1e9f;
    render_spaceship_panel(&ship, 0, 2, true);
    CHECK(s_min_rect_x >= 90.0f, "spaceship launch dialog did not slide (min_x=%f)", s_min_rect_x);

    render_set_slide(0.0f, 0.0f);
    render_city_top(&city, 0);
    render_spaceship_top(&ship, 0, 2);
    render_busy_indicator(400);
    render_busy_indicator(320);
    CHECK(s_busy_reads == 0, "city/spaceship busy read game state (%d calls, first=%s)",
          s_busy_reads, s_first_bad_fn ? s_first_bad_fn : "?");

    render_deinit();
    g_isoTerrain = g_isoObjects = g_spriteSheet = NULL;
}

// The system font of the console is wider than the one in the emulator, where
// "GOTO" just fitted. On the console it ran over the edge of the screen.
static void test_action_bar_labels_fit(void)
{
    static const float WIDTHS[] = { 20.0f, 72.0f, 110.0f };
    for (size_t i = 0; i < sizeof(WIDTHS) / sizeof(WIDTHS[0]); i++) {
        s_text_w = WIDTHS[i];
        render_init();
        s_min_text_x = 1e9f;
        s_max_text_x = -1e9f;
        render_action_bar();
        CHECK(s_min_text_x >= ACTIONBAR_X + 1, "width %.0f: a label starts at %.1f", s_text_w, s_min_text_x);
        CHECK(s_max_text_x <= 319.0f, "width %.0f: a label ends at %.1f", s_text_w, s_max_text_x);
        float left = s_min_text_x - ACTIONBAR_X, right = 320.0f - s_max_text_x;
        CHECK(fabsf(left - right) < 1.0f, "width %.0f: not centred, %.1f and %.1f", s_text_w, left, right);
        render_deinit();
    }
    s_text_w = 40.0f;
}

// The font of the console is wider than the one in the emulator.
static void test_options_labels_fit(void)
{
    static const OptionLine line = { "Name", { "One", "Two" }, { "Help", "Help" }, NULL, 1 };
    s_text_w = 130.0f;
    render_init();
    s_min_text_x = 1e9f;
    s_max_text_x = -1e9f;
    render_options_panel(&line, 1, 0, true);
    CHECK(s_min_text_x >= 0.0f && s_max_text_x <= 320.0f, "the options go from %.1f to %.1f",
          s_min_text_x, s_max_text_x);
    render_deinit();
    s_text_w = 40.0f;
}

// At the bottom of the map, where the strip of the turn was, beside the buttons.
static void test_turn_banner_place(void)
{
    render_init();
    ui_anim_set_frame(1000 + UI_ANIM_BANNER_IN);
    s_min_rect_x = s_min_rect_y = 1e9f;
    s_max_rect_x = -1e9f;
    render_turn_banner("Turn 27 - 2700 BCE", 1000, true);
    CHECK(s_min_rect_y >= 200.0f && s_min_rect_y < 240.0f, "the banner is at y=%.1f", s_min_rect_y);
    CHECK(s_min_rect_x >= 0.0f && s_max_rect_x <= ACTIONBAR_X, "the banner covers %.1f to %.1f",
          s_min_rect_x, s_max_rect_x);
    ui_anim_set_frame(1000);
    s_min_rect_y = 1e9f;
    render_turn_banner("Turn 27 - 2700 BCE", 1000, true);
    CHECK(s_min_rect_y >= 240.0f, "the banner starts on the screen, at y=%.1f", s_min_rect_y);
    render_deinit();
}

// --- Units that glide and fights, in the busy frames and the live ones --------

static void draw_bottom(bool live)
{
    s_drawn_images = s_drawn_rects = s_drawn_texts = 0;
    int cx, cy;
    view_center_camera(9, 9, &cx, &cy);
    if (live) {
        if (g_view == VIEW_ISO) render_iso_map(cx, cy, -1, -1, -1, -1, -1);
        else render_bottom_screen(cx, cy, -1, -1, -1, -1, -1, -1, -1);
    } else {
        if (g_view == VIEW_ISO) render_iso_draw_cached();
        else render_bottom_screen_cached();
    }
}

static int flags_of(int owner)
{
    s_probe_rgb = owner_color(owner) & 0xFFFFFF;
    s_probe_hits = 0;
    return 0;
}

static void anim_frame(bool anim_on, bool busy)
{
    s_busy = busy;
    s_busy_reads = 0;
    s_first_bad_fn = NULL;
    ui_anim_tick();
    map_anim_tick(anim_on, true, render_anim_hooks());
}

static void test_map_anim_views(ViewMode view)
{
    const char *name = view == VIEW_ISO ? "iso" : "overhead";
    g_view = view;
    g_options.anim_on = true;
    const int mine = 3, theirs = 4;

    // A move of the player's unit, with the server busy for the first frames.
    for (int busy_frames = 0; busy_frames <= 40; busy_frames += 4) {
        map_anim_reset();
        map_anim_set_world(16, 16, true, true, mine);
        ui_anim_set_frame(5000);
        s_ev_head = s_ev_tail = 0;
        s_units[0].id = 42; s_units[0].owner = mine; s_units[0].x = 8; s_units[0].y = 9;
        s_units[1].id = 0;
        s_busy = false;
        draw_bottom(true);
        flags_of(mine);
        draw_bottom(true);
        CHECK(s_probe_hits == 1, "%s: the unit is drawn once at rest (%d)", name, s_probe_hits);
        draw_bottom(true); // for the cache of the busy frames

        s_units[0].x = 9; // the game has moved it
        s_events[s_ev_head++] = (UnitEvent){ .type = UNIT_EVENT_MOVE, .to_x = 9, .to_y = 9,
            .unit = { .id = 42, .owner = mine, .x = 8, .y = 9, .hp = 10, .name = "Warriors" } };
        int bad = 0, reads = 0;
        for (int f = 0; f < 16; f++) {
            bool busy = f < busy_frames;
            anim_frame(true, busy);
            flags_of(mine);
            if (!busy) {
                s_busy = false;
                draw_bottom(true);
            } else {
                draw_bottom(false);
            }
            if (s_probe_hits != 1) bad++;
            reads += s_busy_reads;
        }
        CHECK(bad == 0, "%s: busy %d frames: the unit is drawn once in each frame (wrong in %d)", name, busy_frames, bad);
        CHECK(reads == 0, "%s: busy frames with animations read the game (%d)", name, reads);
        CHECK(!map_anim_active(), "%s: the move is over", name);
    }

    // A fight that the player wins, while the server is busy.
    map_anim_reset();
    map_anim_set_world(16, 16, true, true, mine);
    ui_anim_set_frame(6000);
    s_units[0].id = 42; s_units[0].owner = mine; s_units[0].x = 8; s_units[0].y = 9;
    s_units[1].id = 43; s_units[1].owner = theirs; s_units[1].x = 9; s_units[1].y = 9;
    s_ev_head = s_ev_tail = 0;
    s_busy = false;
    draw_bottom(true);
    draw_bottom(true);
    int baseline = s_drawn_images + s_drawn_rects + s_drawn_texts;
    int baseline_texts = s_drawn_texts;
    s_events[s_ev_head++] = (UnitEvent){ .type = UNIT_EVENT_COMBAT,
        .unit = { .id = 42, .owner = mine, .x = 8, .y = 9, .hp = 7, .name = "Legion" },
        .defender = { .id = 43, .owner = theirs, .x = 9, .y = 9, .hp = 0, .name = "Phalanx" } };
    int attacker_bad = 0, loser_bad = 0, max_extra = 0, label_frames = 0, reads = 0;
    for (int f = 0; f < 60; f++) {
        anim_frame(true, true);
        flags_of(mine);
        draw_bottom(false);
        if (s_probe_hits != 1) attacker_bad++;
        int total = s_drawn_images + s_drawn_rects + s_drawn_texts;
        flags_of(theirs);
        draw_bottom(false);
        int expect = f < MAP_ANIM_HIT_FRAME + MAP_ANIM_FADE_FRAMES ? 1 : 0;
        if (s_probe_hits != expect) loser_bad++;
        if (total - baseline > max_extra) max_extra = total - baseline;
        if (s_drawn_texts > baseline_texts) label_frames++;
        reads += s_busy_reads;
    }
    CHECK(attacker_bad == 0, "%s: the winner is drawn once in each frame (%d wrong)", name, attacker_bad);
    CHECK(loser_bad == 0, "%s: the loser is drawn until it has faded and not again (%d wrong)", name, loser_bad);
    CHECK(max_extra <= ANIM_MAX_OBJECTS, "%s: a fight draws %d more than the map alone", name, max_extra);
    CHECK(label_frames >= 38 && label_frames <= 46, "%s: the label shows for %d frames", name, label_frames);
    CHECK(reads == 0, "%s: a fight in the busy frames reads the game (%d)", name, reads);

    // Animations off: the unit is where it is, and the label shows.
    map_anim_reset();
    map_anim_set_world(16, 16, true, true, mine);
    s_units[0].id = 42; s_units[0].owner = mine; s_units[0].x = 8; s_units[0].y = 9;
    s_units[1].id = 43; s_units[1].owner = theirs; s_units[1].x = 9; s_units[1].y = 9;
    s_busy = false;
    draw_bottom(true);
    draw_bottom(true);
    s_events[s_ev_head++] = (UnitEvent){ .type = UNIT_EVENT_COMBAT,
        .unit = { .id = 42, .owner = mine, .x = 8, .y = 9, .hp = 7, .name = "Legion" },
        .defender = { .id = 43, .owner = theirs, .x = 9, .y = 9, .hp = 0, .name = "Phalanx" } };
    anim_frame(false, true);
    flags_of(theirs);
    draw_bottom(false);
    CHECK(s_probe_hits == 0, "%s: with animations off the loser is gone at once", name);
    CHECK(s_drawn_texts > baseline_texts, "%s: and the label shows", name);
    s_units[0].id = s_units[1].id = 0;
}

static void test_map_anim(void)
{
    render_init();
    g_spriteSheet = &s_dummy_sheet;
    g_isoTerrain = &s_dummy_sheet;
    g_isoObjects = &s_dummy_sheet;
    test_map_anim_views(VIEW_ISO);
    test_map_anim_views(VIEW_OVERHEAD);
    s_probe_rgb = 0;
    render_deinit();
}

int main(void)
{
    test_easing();
    test_menu_scene();
    test_input_during_slide();
    test_busy_reads_nothing();
    test_map_anim();
    test_action_bar_labels_fit();
    test_options_labels_fit();
    test_turn_banner_place();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
