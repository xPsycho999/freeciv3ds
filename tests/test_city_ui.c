// Tests the 3-page city panel (ui_city.c) without Freeciv: tab switching,
// keeping the active page across cities, resetting on new game, tile taps in
// both isometric and overhead views, specialist cycling skipping disallowed
// kinds, and the building sell confirmation with double-tap protection.

#include <stdio.h>
#include <string.h>

#include "fc3ds_server.h"
#include "game_loop.h"
#include "options.h"
#include "render.h"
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

// --- Stub state --------------------------------------------------------------
static int            s_last_page = -1;
static bool           s_drew_ask = false;
static char           s_ask_q[80];
static CityTilesInfo  s_stub_tiles;
static CityBuilding   s_stub_buildings[CITY_MAX_BUILDINGS];
static int            s_stub_building_n;
static CitySpecialist s_stub_specs[CITY_MAX_SPECIALISTS];
static int            s_stub_spec_n;

static int s_sell_calls, s_sell_city, s_sell_id;
static int s_toggle_calls, s_toggle_city, s_toggle_tile;
static int s_spec_calls, s_spec_city, s_spec_from, s_spec_to;
static int s_buy_calls, s_prod_calls, s_wl_append_calls, s_wl_remove_calls;
static char s_last_toast[64];

// --- Libctru / server / options stubs ----------------------------------------
static touchPosition s_touch;
void hidTouchRead(touchPosition *t) { *t = s_touch; }
void hidCircleRead(circlePosition *p) { memset(p, 0, sizeof(*p)); }
u32 hidKeysDownRepeat(void) { return 0; }
bool fc3ds_server_is_busy(void) { return false; }
void fc3ds_server_request_end_turn(void) {}
bool options_save(void) { return true; }

// --- Game stubs --------------------------------------------------------------
void get_map_dimensions(int *w, int *h) { *w = 40; *h = 40; }
bool map_wraps_x(void) { return true; }
bool map_wraps_y(void) { return true; }
int get_game_turn(void) { return 1; }
void get_game_result(GameResult *out) { memset(out, 0, sizeof(*out)); }
bool find_pov_unit_tile(int *x, int *y) { return false; }
bool find_unit_tile_by_id(int unit_id, int *x, int *y) { return false; }
void get_tile_info(int x, int y, TileInfo *out) { memset(out, 0, sizeof(*out)); }
void tile_info_show_unit(TileInfo *info, int x, int y, int unit_id) {}
void get_tile_details(int x, int y, TileDetails *out) { memset(out, 0, sizeof(*out)); }
int get_unit_menu(int unit_id, int x, int y, UnitMenuItem *out, int max) { return 0; }
void freeciv_request_unit_menu(int unit_id, const UnitMenuItem *item) {}
bool freeciv_take_menu_request(int *unit_id, int *x, int *y) { return false; }
bool freeciv_take_action_notice(char *buf, size_t n) { return false; }
void freeciv_request_unit_move(int unit_id, MoveDir dir) {}
void freeciv_request_unit_action(int unit_id, UnitActionKind kind) {}
void freeciv_request_unit_goto(int unit_id, int x, int y) {}
void freeciv_request_save_game(const char *name) {}
void get_civ_info(CivInfo *out) { memset(out, 0, sizeof(*out)); }
int get_message_lines(MessageLine *out, int max) { return 0; }
int get_pov_summary(char *name, int n, bool *is_ai, int *index) { return 0; }
bool get_unit_goto_tile(int unit_id, int *x, int *y) { return false; }
bool is_pov_unit_owner(int owner) { return true; }
int select_pov_unit_on_tile(int x, int y, int cur, bool adv) { return -1; }
int select_founder_on_tile(int x, int y) { return -1; }

void get_city_info(int city_id, CityInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->valid = (city_id > 0);
    out->city_id = city_id;
    snprintf(out->name, sizeof(out->name), "City%d", city_id);
    out->can_buy = true;
    out->buy_cost = 40;
}

int get_city_buildables(int city_id, BuildOption *out, int max)
{
    if (max < 2) return 0;
    memset(out, 0, 2 * sizeof(*out));
    snprintf(out[0].name, sizeof(out[0].name), "Warriors");
    out[0].kind = 1;
    out[0].value = 10;
    snprintf(out[1].name, sizeof(out[1].name), "Settlers");
    out[1].kind = 1;
    out[1].value = 11;
    return 2;
}

int get_city_worklist(int city_id, WorklistEntry *out, int max)
{
    if (max < 1) return 0;
    memset(out, 0, sizeof(*out));
    snprintf(out[0].name, sizeof(out[0].name), "Granary");
    return 1;
}

int get_city_buildings(int city_id, CityBuilding *out, int max)
{
    int n = s_stub_building_n < max ? s_stub_building_n : max;
    memcpy(out, s_stub_buildings, (size_t)n * sizeof(*out));
    return n;
}

void get_city_tiles(int city_id, CityTilesInfo *out)
{
    *out = s_stub_tiles;
}

int get_city_specialists(int city_id, CitySpecialist *out, int max)
{
    int n = s_stub_spec_n < max ? s_stub_spec_n : max;
    memcpy(out, s_stub_specs, (size_t)n * sizeof(*out));
    return n;
}

void freeciv_request_city_production(int city_id, int kind, int value) { s_prod_calls++; }
void freeciv_request_city_buy(int city_id) { s_buy_calls++; }
void freeciv_request_city_worklist_append(int city_id, int kind, int value) { s_wl_append_calls++; }
void freeciv_request_city_worklist_remove(int city_id, int index) { s_wl_remove_calls++; }
void freeciv_request_city_sell(int city_id, int building_id)
{
    s_sell_calls++;
    s_sell_city = city_id;
    s_sell_id = building_id;
}
void freeciv_request_city_toggle_tile(int city_id, int tile_id)
{
    s_toggle_calls++;
    s_toggle_city = city_id;
    s_toggle_tile = tile_id;
}
void freeciv_request_city_change_specialist(int city_id, int from, int to)
{
    s_spec_calls++;
    s_spec_city = city_id;
    s_spec_from = from;
    s_spec_to = to;
}

void map_toast(const char *text) { snprintf(s_last_toast, sizeof(s_last_toast), "%s", text); }
void map_draw_toast(void) {}
void panel_mark_opened(void) {}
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

// --- Render stubs ------------------------------------------------------------
bool render_iso_ready(void) { return true; }
void render_city_top(const CityInfo *info, int gs) {}
void render_city_panel(const CityInfo *info, const BuildOption *o, int n, int s,
                       const WorklistEntry *w, int wn, bool q)
{
    s_last_page = CITY_PAGE_BUILD;
    s_drew_ask = false;
}
void render_city_citizens_panel(const CityInfo *info, const CityTilesInfo *t,
                                const CitySpecialist *sp, int spn)
{
    s_last_page = CITY_PAGE_CITIZENS;
    s_drew_ask = false;
}
void render_city_buildings_panel(const CityInfo *info, const CityBuilding *b, int n, int s)
{
    s_last_page = CITY_PAGE_BUILDINGS;
    s_drew_ask = false;
}
void render_unit_menu_ask(const char *q, const char *n)
{
    s_drew_ask = true;
    snprintf(s_ask_q, sizeof(s_ask_q), "%s", q);
}

static void step_frames(int n)
{
    for (int i = 0; i < n; i++) {
        city_panel_refresh();
        city_panel_draw_bottom();
    }
}

static void tap(int px, int py)
{
    city_panel_touch(px, py);
    city_panel_refresh();
    city_panel_draw_bottom();
}

static void fill_stub_tiles(void)
{
    memset(&s_stub_tiles, 0, sizeof(s_stub_tiles));
    s_stub_tiles.valid = true;
    s_stub_tiles.radius_sq = 5;
    int id = 100;
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            if (dx * dx + dy * dy > 5) continue;
            CityTile *t = &s_stub_tiles.tiles[s_stub_tiles.count++];
            t->dx = dx;
            t->dy = dy;
            t->tile_id = id++;
            t->status = (dx == 0 && dy == 0) ? CITY_TILE_CENTER : CITY_TILE_FREE;
        }
    }
}

static int stub_tile_id(int dx, int dy)
{
    for (int i = 0; i < s_stub_tiles.count; i++) {
        if (s_stub_tiles.tiles[i].dx == dx && s_stub_tiles.tiles[i].dy == dy) {
            return s_stub_tiles.tiles[i].tile_id;
        }
    }
    return -1;
}

static void test_tabs_and_persistence(void)
{
    city_panel_reset();
    open_city(1);
    step_frames(1);
    CHECK(s_last_page == CITY_PAGE_BUILD, "initial page should be Build");

    // Existing Build controls still work below the tabs.
    tap(20, PANEL_LIST_Y + 4);
    CHECK(s_prod_calls == 1, "Build row tap didn't change production");
    tap(CITY_TOGGLE_X + 4, CITY_TOGGLE_Y + 4);
    tap(20, PANEL_LIST_Y + 4);
    CHECK(s_wl_append_calls == 1, "QUEUE toggle + Build row didn't append worklist");
    tap(CITY_WORKLIST_COL_X + 10, PANEL_LIST_Y + 4);
    CHECK(s_wl_remove_calls == 1, "Worklist tap didn't remove entry");
    tap(20, PANEL_FOOTER_Y + 4);
    CHECK(s_buy_calls == 1, "Buy footer tap didn't buy");

    // Switch to Citizens, reopen next city -> stays on Citizens.
    tap(CITY_TAB_X(CITY_PAGE_CITIZENS) + 10, CITY_TAB_Y + 10);
    CHECK(s_last_page == CITY_PAGE_CITIZENS, "Citizens tab didn't switch");
    open_city(2);
    step_frames(1);
    CHECK(s_last_page == CITY_PAGE_CITIZENS, "next city didn't keep Citizens tab");

    // Switch to Buildings, reopen next city -> stays on Buildings.
    tap(CITY_TAB_X(CITY_PAGE_BUILDINGS) + 10, CITY_TAB_Y + 10);
    CHECK(s_last_page == CITY_PAGE_BUILDINGS, "Buildings tab didn't switch");
    open_city(3);
    step_frames(1);
    CHECK(s_last_page == CITY_PAGE_BUILDINGS, "next city didn't keep Buildings tab");

    // New game resets back to Build.
    city_panel_reset();
    open_city(4);
    step_frames(1);
    CHECK(s_last_page == CITY_PAGE_BUILD, "city_panel_reset didn't reset to Build");
}

static void test_tile_taps_both_views(void)
{
    fill_stub_tiles();
    city_panel_reset();
    open_city(10);
    tap(CITY_TAB_X(CITY_PAGE_CITIZENS) + 10, CITY_TAB_Y + 10);

    // Overhead view: center (0,0), (+1,0), (-1,+2).
    g_view = VIEW_OVERHEAD;
    s_toggle_calls = 0;
    tap(CITY_MAP_CX, CITY_MAP_CY_OVERHEAD);
    CHECK(s_toggle_calls == 1 && s_toggle_tile == stub_tile_id(0, 0),
          "overhead center tap missed (got tile %d)", s_toggle_tile);
    tap(CITY_MAP_CX + OVERHEAD_TILE_PX, CITY_MAP_CY_OVERHEAD);
    CHECK(s_toggle_calls == 2 && s_toggle_tile == stub_tile_id(1, 0),
          "overhead (+1,0) tap missed (got tile %d)", s_toggle_tile);
    tap(CITY_MAP_CX - OVERHEAD_TILE_PX, CITY_MAP_CY_OVERHEAD + 2 * OVERHEAD_TILE_PX);
    CHECK(s_toggle_calls == 3 && s_toggle_tile == stub_tile_id(-1, 2),
          "overhead (-1,2) tap missed (got tile %d)", s_toggle_tile);

    // Isometric view: center (0,0), (+1,0) = (+32,+16), (0,+1) = (-32,+16), (+2,-1) = (+96,+16).
    g_view = VIEW_ISO;
    s_toggle_calls = 0;
    tap(CITY_MAP_CX, CITY_MAP_CY_ISO);
    CHECK(s_toggle_calls == 1 && s_toggle_tile == stub_tile_id(0, 0),
          "iso center tap missed (got tile %d)", s_toggle_tile);
    tap(CITY_MAP_CX + ISO_TILE_W / 2, CITY_MAP_CY_ISO + ISO_TILE_H / 2);
    CHECK(s_toggle_calls == 2 && s_toggle_tile == stub_tile_id(1, 0),
          "iso (+1,0) tap missed (got tile %d)", s_toggle_tile);
    tap(CITY_MAP_CX - ISO_TILE_W / 2, CITY_MAP_CY_ISO + ISO_TILE_H / 2);
    CHECK(s_toggle_calls == 3 && s_toggle_tile == stub_tile_id(0, 1),
          "iso (0,1) tap missed (got tile %d)", s_toggle_tile);
    tap(CITY_MAP_CX + 3 * (ISO_TILE_W / 2), CITY_MAP_CY_ISO + ISO_TILE_H / 2);
    CHECK(s_toggle_calls == 4 && s_toggle_tile == stub_tile_id(2, -1),
          "iso (2,-1) tap missed (got tile %d)", s_toggle_tile);

    // Specialists: skip disallowed kind 1 and go 0 -> 2.
    s_stub_spec_n = 3;
    memset(s_stub_specs, 0, sizeof(s_stub_specs));
    s_stub_specs[0] = (CitySpecialist){ .id = 0, .name = "Entertainers", .count = 1, .allowed = true };
    s_stub_specs[1] = (CitySpecialist){ .id = 1, .name = "Scientists", .count = 0, .allowed = false };
    s_stub_specs[2] = (CitySpecialist){ .id = 2, .name = "Taxmen", .count = 0, .allowed = true };
    step_frames(1);
    s_spec_calls = 0;
    tap(20, CITY_SPEC_Y + 10);
    CHECK(s_spec_calls == 1 && s_spec_from == 0 && s_spec_to == 2,
          "specialist tap should skip disallowed 1 (got %d -> %d)", s_spec_from, s_spec_to);
}

static void test_sell_question(void)
{
    s_stub_building_n = 2;
    memset(s_stub_buildings, 0, sizeof(s_stub_buildings));
    s_stub_buildings[0] = (CityBuilding){
        .id = 5, .name = "Pyramids", .is_wonder = true, .can_sell = false, .reason = "wonder"
    };
    s_stub_buildings[1] = (CityBuilding){
        .id = 9, .name = "Temple", .upkeep = 1, .sell_gold = 30, .can_sell = true
    };
    city_panel_reset();
    open_city(20);
    tap(CITY_TAB_X(CITY_PAGE_BUILDINGS) + 10, CITY_TAB_Y + 10);

    // Wonder does not open confirmation, gives toast.
    s_last_toast[0] = '\0';
    tap(40, PANEL_LIST_Y + 4);
    CHECK(!s_drew_ask && s_sell_calls == 0 && s_last_toast[0] != '\0',
          "tapping wonder should show toast and not open confirm");

    // Sellable building opens question.
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 4);
    CHECK(s_drew_ask && strcmp(s_ask_q, "Sell Temple for 30 gold?") == 0,
          "unexpected sell question: '%s'", s_ask_q);

    // Immediate Yes (during QUESTION_DELAY) is ignored.
    s_sell_calls = 0;
    tap(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(s_drew_ask && s_sell_calls == 0, "double-tap Yes was not ignored");

    // After delay, No cancels without selling.
    step_frames(20);
    tap(DIPLO_NO_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(!s_drew_ask && s_sell_calls == 0, "No didn't cancel sell question");

    // Reopen, wait delay, make building unsellable before Yes -> refused.
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 4);
    step_frames(20);
    s_stub_buildings[1].can_sell = false;
    tap(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(s_sell_calls == 0, "Yes sold a building that became unsellable");

    // Reopen as sellable, wait delay, Yes sells.
    s_stub_buildings[1].can_sell = true;
    step_frames(1);
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 4);
    step_frames(20);
    tap(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(s_sell_calls == 1 && s_sell_city == 20 && s_sell_id == 9,
          "Yes didn't request selling Temple");
}

int main(void)
{
    test_tabs_and_persistence();
    test_tile_taps_both_views();
    test_sell_question();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
