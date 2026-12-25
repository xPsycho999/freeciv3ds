// Tests the map's buttons and touch (3ds_port/source/ui_map.c) with stubs in
// place of the game and the renderer. scripts/check.sh builds and runs it.

#include <stdio.h>
#include <string.h>

#include "fc3ds_server.h"
#include "game_loop.h"
#include "options.h"
#include "render.h"
#include "render_anim.h"
#include "render_iso.h"
#include "ui.h"
#include "view.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

UiState ui;
Options g_options;

// --- What the stubs saw, and what they answer --------------------------------
static int s_moves, s_last_dir, s_taps;
static touchPosition s_touch;

void freeciv_request_unit_move(int unit_id, MoveDir dir) { s_moves++; s_last_dir = dir; }
int select_pov_unit_on_tile(int x, int y, int current_id, bool advance) { s_taps++; return -1; }
void hidTouchRead(touchPosition *t) { *t = s_touch; }
void hidCircleRead(circlePosition *p) { memset(p, 0, sizeof(*p)); }
void get_map_dimensions(int *w, int *h) { *w = 40; *h = 40; }
bool map_wraps_x(void) { return true; }
bool map_wraps_y(void) { return true; }
void get_tile_info(int x, int y, TileInfo *out) { memset(out, 0, sizeof(*out)); out->city_owner = -1; }

bool fc3ds_server_is_busy(void) { return false; }
void fc3ds_server_request_end_turn(void) {}
bool find_pov_unit_tile(int *x, int *y) { return false; }
bool find_unit_tile_by_id(int unit_id, int *x, int *y) { return false; }
void freeciv_request_save_game(const char *name) {}
void freeciv_request_unit_action(int unit_id, UnitActionKind kind) {}
void freeciv_request_unit_goto(int unit_id, int x, int y) {}
bool freeciv_take_action_notice(char *buf, size_t n) { return false; }
bool freeciv_take_menu_request(int *unit_id, int *x, int *y) { return false; }
void get_person_title(char *buf, size_t n) { buf[0] = 0; }
void get_civ_info(CivInfo *out) { memset(out, 0, sizeof(*out)); }
int get_game_turn(void) { return 1; }
void get_game_result(GameResult *out) { memset(out, 0, sizeof(*out)); }
int get_message_lines(MessageLine *out, int max) { return 0; }
int get_pov_summary(char *name, int n, bool *is_ai, int *index) { return 0; }
void get_tile_details(int x, int y, TileDetails *out) { memset(out, 0, sizeof(*out)); }
bool get_unit_goto_tile(int unit_id, int *x, int *y) { return false; }
bool is_pov_unit_owner(int owner) { return false; }
int select_founder_on_tile(int x, int y) { return -1; }
void tile_info_show_unit(TileInfo *info, int x, int y, int unit_id) {}
void open_city(int city_id) {}
void city_panel_reset(void) {}
void open_panel(UiMode mode) {}
void open_unit_menu(int unit_id, int x, int y, bool from_request) {}
void open_unit_disband(int unit_id, int x, int y) {}
void panel_open_options(bool in_game) {}
void render_action_bar(void) {}
void render_bottom_screen(int cx, int cy, int sx, int sy, int u, int tx, int ty, int gx, int gy) {}
void render_iso_map(int cx, int cy, int sx, int sy, int u, int gx, int gy) {}
void render_iso_draw_cached(void) {}
bool render_iso_has_cache(void) { return false; }
bool render_iso_ready(void) { return true; }
void render_bottom_screen_cached(void) {}
bool render_bottom_has_cache(void) { return false; }
bool freeciv_take_unit_event(UnitEvent *out) { return false; }
const MapAnimHooks *render_anim_hooks(void) { return NULL; }
void render_top_screen_cached(void) {}
void render_turn_banner(const char *text, uint32_t start, bool animate) {}
void render_toast(const char *text) {}
void render_toast_at(const char *text, float y_offset) { render_toast(text); }
void freeciv_request_unit_menu(int unit_id, const UnitMenuItem *item) {}
bool get_paradrop_row(int unit_id, int x, int y, UnitMenuItem *out, char *why, size_t whysz) { return false; }
void open_unit_paradrop(int unit_id, const UnitMenuItem *row) {}
void render_top_screen(const TileInfo *sel, const HudInfo *hud, int sx, int sy, int u,
                       int tx, int ty, int armed, int cx, int cy) {}

// The map's part of a frame, in the order of run_game_frame() in main.c.
static void frame(u32 down, u32 held, bool busy)
{
    map_keys(down, held);
    if (!busy && (held & KEY_TOUCH)) map_touch(down);
}

static void test_touch_after_close(void)
{
    s_touch = (touchPosition){ .px = 100, .py = 100 };
    ui.unit_id = -1;
    s_taps = 0;
    map_ignore_touch(); // a tap closed a panel, and the stylus is still down
    frame(0, KEY_TOUCH, false);
    CHECK(s_taps == 0, "the tap that closed a panel also selected a tile");
    frame(0, 0, false);
    // The next tap starts while the server is busy.
    frame(KEY_TOUCH, KEY_TOUCH, true);
    frame(0, KEY_TOUCH, false);
    CHECK(s_taps == 1, "a tap that starts while the server is busy is lost");
}

// One press on the D-Pad, held until the wait for a second direction is over.
static int press(u32 key)
{
    s_moves = 0;
    s_last_dir = -1;
    frame(key, key, false);
    for (int i = 0; i < 20; i++) frame(0, key, false);
    CHECK(s_moves == 1, "one press gives %d moves", s_moves);
    return s_last_dir;
}

static void test_dpad(void)
{
    ui.unit_id = 7;
    for (int v = VIEW_OVERHEAD; v <= VIEW_ISO; v++) {
        g_view = (ViewMode)v;
        g_options.dpad_by_map = true;
        CHECK(press(KEY_DUP) == MOVE_DIR_NORTH, "view %d, by map: up isn't north", v);
        CHECK(press(KEY_DRIGHT) == MOVE_DIR_EAST, "view %d, by map: right isn't east", v);
        CHECK(press(KEY_DDOWN | KEY_DLEFT) == MOVE_DIR_SOUTHWEST, "view %d, by map: corner", v);
    }
    g_options.dpad_by_map = false;
    CHECK(press(KEY_DUP) == MOVE_DIR_NORTHWEST, "isometric, by screen: up isn't north-west");
    CHECK(press(KEY_DUP | KEY_DRIGHT) == MOVE_DIR_NORTH, "isometric, by screen: corner");
    g_view = VIEW_OVERHEAD;
    CHECK(press(KEY_DUP) == MOVE_DIR_NORTH, "overhead, by screen: up isn't north");
    ui.unit_id = -1;
}

// Each order makes the server busy for some frames, with the map from the cache.
static void test_badge_does_not_flicker(void)
{
    extern int g_badge_draws;
    g_badge_draws = 0;
    map_draw_bottom();
    map_draw_bottom_cached();
    CHECK(g_badge_draws == 2, "the badge is drawn in %d of 2 frames", g_badge_draws);
}

int main(void)
{
    test_badge_does_not_flicker();
    test_dpad();
    test_touch_after_close();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
