// Tests the unit action menu (ui_map.c + ui_panels.c) with stubs in place of
// the game engine and the renderer, running frames in main.c's order.
// scripts/check.sh builds and runs it.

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

// --- Stub state --------------------------------------------------------------
static bool          s_busy;
static touchPosition s_touch;
static bool          s_unit_alive;
static int           s_unit_x, s_unit_y;
static char          s_unit_name[48];
static char          s_tile_city[48];
static char          s_tile_terrain[32];
static bool          s_tile_explored;

static UnitMenuItem  s_menu[MAX_UNIT_MENU];
static int           s_menu_n;
static int           s_menu_reads;
static UnitMenuItem  s_targets[MAX_UNIT_TARGETS];
static int           s_targets_n, s_targets_parent;
static UnitMenuItem  s_drop;
static bool          s_drop_ok;

static int           s_sent_n;
static int           s_sent_unit;
static UnitMenuItem  s_sent_item;

static bool          s_req_pending;
static int           s_req_unit, s_req_x, s_req_y;

static char          s_last_toast[64];
static char          s_last_header[80];
static int           s_last_scroll, s_last_sel, s_last_drawn_n;
static bool          s_drew_list, s_drew_ask, s_last_sublist;
static char          s_last_question[80], s_last_note[48];

static int           s_last_menu_req_x, s_last_menu_req_y;

// --- Libctru / server / options stubs ----------------------------------------
void hidTouchRead(touchPosition *t) { *t = s_touch; }
void hidCircleRead(circlePosition *p) { memset(p, 0, sizeof(*p)); }
u32 hidKeysDownRepeat(void) { return 0; }
bool fc3ds_server_is_busy(void) { return s_busy; }
void fc3ds_server_request_end_turn(void) {}
bool options_save(void) { return true; }

// --- Game stubs --------------------------------------------------------------
void get_map_dimensions(int *w, int *h) { *w = 40; *h = 40; }
bool map_wraps_x(void) { return true; }
bool map_wraps_y(void) { return true; }
int get_game_turn(void) { return 1; }
void get_game_result(GameResult *out) { memset(out, 0, sizeof(*out)); }
bool find_pov_unit_tile(int *x, int *y) { return false; }
bool find_unit_tile_by_id(int unit_id, int *x, int *y)
{
    if (!s_unit_alive || unit_id != 7) return false;
    *x = s_unit_x;
    *y = s_unit_y;
    return true;
}
void get_tile_info(int x, int y, TileInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->city_owner = -1;
    out->unit_owner = -1;
    if (s_tile_city[0] && x == s_req_x && y == s_req_y) {
        out->city_owner = 1;
        snprintf(out->city_name, sizeof(out->city_name), "%s", s_tile_city);
    }
}
void tile_info_show_unit(TileInfo *info, int x, int y, int unit_id)
{
    if (s_unit_alive && unit_id == 7) {
        snprintf(info->unit_name, sizeof(info->unit_name), "%s", s_unit_name);
    }
}
void get_tile_details(int x, int y, TileDetails *out)
{
    memset(out, 0, sizeof(*out));
    out->explored = s_tile_explored;
    snprintf(out->terrain, sizeof(out->terrain), "%s", s_tile_terrain);
}
int get_unit_menu(int unit_id, int x, int y, UnitMenuItem *out, int max)
{
    s_menu_reads++;
    s_last_menu_req_x = x;
    s_last_menu_req_y = y;
    int n = s_menu_n < max ? s_menu_n : max;
    for (int i = 0; i < n; i++) out[i] = s_menu[i];
    return n;
}
int get_unit_menu_targets(int unit_id, const UnitMenuItem *row, UnitMenuItem *out, int max)
{
    s_menu_reads++;
    s_targets_parent = row->command;
    for (int i = 0; i < s_targets_n && i < max; i++) out[i] = s_targets[i];
    return s_targets_n < max ? s_targets_n : max;
}
bool get_paradrop_row(int unit_id, int x, int y, UnitMenuItem *out, char *why, size_t whysz)
{
    s_menu_reads++;
    if (!s_drop_ok) {
        snprintf(why, whysz, "Too far: 14 tiles, at most 10");
        return false;
    }
    *out = s_drop;
    out->x = x;
    out->y = y;
    return true;
}
void freeciv_request_unit_menu(int unit_id, const UnitMenuItem *item)
{
    s_sent_n++;
    s_sent_unit = unit_id;
    s_sent_item = *item;
}
bool freeciv_take_menu_request(int *unit_id, int *x, int *y)
{
    if (!s_req_pending) return false;
    s_req_pending = false;
    *unit_id = s_req_unit;
    *x = s_req_x;
    *y = s_req_y;
    return true;
}
bool freeciv_take_action_notice(char *buf, size_t n) { return false; }
void freeciv_request_unit_move(int unit_id, MoveDir dir) {}
void freeciv_request_unit_action(int unit_id, UnitActionKind kind) {}
void freeciv_request_unit_goto(int unit_id, int x, int y) {}
void freeciv_request_save_game(const char *name) {}
void get_civ_info(CivInfo *out) { memset(out, 0, sizeof(*out)); }
int get_message_lines(MessageLine *out, int max) { return 0; }
int get_pov_summary(char *name, int n, bool *is_ai, int *index)
{
    if (n > 0) name[0] = '\0';
    *is_ai = false;
    *index = -1;
    return 0;
}
bool get_unit_goto_tile(int unit_id, int *x, int *y) { return false; }
bool is_pov_unit_owner(int owner) { return false; }
int select_pov_unit_on_tile(int x, int y, int cur, bool adv) { return -1; }
int select_founder_on_tile(int x, int y) { return -1; }
void get_city_info(int city_id, CityInfo *out) { memset(out, 0, sizeof(*out)); }
int get_city_buildables(int city_id, BuildOption *out, int max) { return 0; }
int get_city_worklist(int city_id, WorklistEntry *out, int max) { return 0; }
void freeciv_request_city_production(int city_id, int kind, int value) {}
void freeciv_request_city_buy(int city_id) {}
void freeciv_request_city_worklist_append(int city_id, int kind, int value) {}
void freeciv_request_city_worklist_remove(int city_id, int index) {}
int get_city_buildings(int city_id, CityBuilding *out, int max) { return 0; }
void get_city_tiles(int city_id, CityTilesInfo *out) { memset(out, 0, sizeof(*out)); }
int get_city_specialists(int city_id, CitySpecialist *out, int max) { return 0; }
void freeciv_request_city_sell(int city_id, int building_id) {}
void freeciv_request_city_toggle_tile(int city_id, int tile_id) {}
void freeciv_request_city_change_specialist(int city_id, int from, int to) {}
int get_researchable(TechOption *out, int max) { return 0; }
int get_tech_tree(TechNode *out, int max) { return 0; }
void freeciv_request_set_research(int tech) {}
void freeciv_request_set_rates(int tax, int lux, int sci) {}
int get_governments(GovOption *out, int max) { return 0; }
void freeciv_request_set_government(int government) {}
int get_other_players(PlayerOption *out, int max) { return 0; }
void get_diplo_info(int cid, DiploInfo *out) { memset(out, 0, sizeof(*out)); }
void get_diplo_state(int cid, DiploState *out) { memset(out, 0, sizeof(*out)); }
void get_spaceship(int player_id, SpaceshipInfo *out) { memset(out, 0, sizeof(*out)); out->player_id = -1; out->turns_left = -1; }
int get_spaceship_players(int *out_ids, int max) { return 0; }
void freeciv_request_spaceship_launch(void) {}
void render_spaceship_top(const SpaceshipInfo *ship, int idx, int count) {}
void render_spaceship_panel(const SpaceshipInfo *ship, int idx, int count, bool asking) {}
void freeciv_request_diplomacy_init(int cid) {}
void freeciv_request_diplomacy_cancel(int cid) {}
void freeciv_request_diplomacy_add_clause(int cid, int type, int val) {}
void freeciv_request_diplomacy_remove_clause(int cid, int type, int val) {}
void freeciv_request_diplomacy_accept(int cid) {}
void freeciv_request_diplomacy_cancel_pact(int cid) {}

// --- Render stubs ------------------------------------------------------------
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
void render_set_slide(float dx, float z_base) {}
void render_toast(const char *text) { snprintf(s_last_toast, sizeof(s_last_toast), "%s", text); }
void render_toast_at(const char *text, float y_offset) { render_toast(text); }
void render_top_screen(const TileInfo *sel, const HudInfo *hud, int sx, int sy, int u,
                       int tx, int ty, int armed, int cx, int cy) {}
void render_city_top(const CityInfo *info, int gs) {}
void render_city_panel(const CityInfo *info, const BuildOption *o, int n, int s,
                       const WorklistEntry *w, int wn, bool q) {}
void render_city_citizens_panel(const CityInfo *info, const CityTilesInfo *t,
                                const CitySpecialist *sp, int spn) {}
void render_city_buildings_panel(const CityInfo *info, const CityBuilding *b, int n, int s) {}
void render_civ_top(const CivInfo *civ, const char *title) {}
void render_research_panel(const TechOption *o, int n, int s) {}
void render_tech_tree_panel(const TechNode *n, int c, int s) {}
int techtree_hit_test(const TechNode *n, int c, int s, int px, int py) { return -1; }
void render_rates_panel(const CivInfo *civ) {}
void render_government_panel(const GovOption *o, int n, int s, int cg) {}
void render_diplomacy_top(int st, const char *cn, const DiploInfo *d, const DiploState *ds) {}
void render_diplomacy_panel(int st, const char *cn, const PlayerOption *p, int pn, int s,
                            const DiploInfo *d, const DiploState *ds) {}
void render_messages_top(const MessageLine *l, int n, int s) {}
void render_messages_panel(int n, int s) {}
void render_options_top(const OptionLine *l) {}
void render_options_panel(const OptionLine *l, int n, int sel, bool in_game) {}
void render_scores_top(const GameResult *res) {}
void render_scores_panel(const GameResult *res) {}

void render_unit_menu_panel(const char *header, const UnitMenuItem *items, int n,
                            int scroll, int selected, bool is_sublist)
{
    s_drew_list = true;
    snprintf(s_last_header, sizeof(s_last_header), "%s", header);
    s_last_drawn_n = n;
    s_last_scroll = scroll;
    s_last_sel = selected;
    s_last_sublist = is_sublist;
}

void render_unit_menu_ask(const char *question, const char *note)
{
    s_drew_ask = true;
    snprintf(s_last_question, sizeof(s_last_question), "%s", question);
    snprintf(s_last_note, sizeof(s_last_note), "%s", note ? note : "");
}

// --- Helpers -----------------------------------------------------------------
static UnitMenuItem make_item(int cmd, const char *text, const char *note, bool confirm)
{
    UnitMenuItem it;
    memset(&it, 0, sizeof(it));
    it.command = cmd;
    it.target = -1;
    it.sub_target = -1;
    it.x = s_unit_x;
    it.y = s_unit_y;
    snprintf(it.text, sizeof(it.text), "%s", text);
    snprintf(it.note, sizeof(it.note), "%s", note ? note : "");
    it.confirm = confirm;
    return it;
}

static void reset_state(const char *unit_name)
{
    memset(&ui, 0, sizeof(ui));
    ui.mode = UI_MAP;
    ui.unit_id = 7;
    ui.sel_x = 10;
    ui.sel_y = 12;
    s_busy = false;
    s_unit_alive = true;
    s_unit_x = 10;
    s_unit_y = 12;
    snprintf(s_unit_name, sizeof(s_unit_name), "%s", unit_name);
    s_tile_city[0] = '\0';
    snprintf(s_tile_terrain, sizeof(s_tile_terrain), "Grassland");
    s_tile_explored = true;
    s_menu_n = 0;
    s_menu_reads = 0;
    s_sent_n = 0;
    s_sent_unit = -1;
    memset(&s_sent_item, 0, sizeof(s_sent_item));
    s_req_pending = false;
    s_last_toast[0] = '\0';
    s_last_header[0] = '\0';
    s_last_question[0] = '\0';
    s_last_note[0] = '\0';
    s_drew_list = s_drew_ask = false;
}

// Matches run_game_frame() in 3ds_port/source/main.c.
static void frame(u32 kDown, u32 kHeld)
{
    UiMode mode_at_start = ui.mode;
    map_shortcuts(kDown);
    if (ui.mode == UI_MAP) {
        map_keys(kDown, kHeld);
    } else {
        panel_keys(kDown);
    }
    map_tick(s_busy);
    if (!s_busy) {
        if (ui.mode == UI_MAP && (kHeld & KEY_TOUCH)) map_touch(kDown);
        if (mode_at_start != UI_MAP && ui.mode != UI_MAP && (kDown & KEY_TOUCH)) {
            panel_touch();
            if (ui.mode == UI_MAP) map_ignore_touch();
        }
        map_refresh();
        if (ui.mode != UI_MAP) panel_refresh();
    }
    s_drew_list = s_drew_ask = false;
    if (ui.mode == UI_MAP) {
        map_draw_bottom();
    } else {
        panel_draw_bottom();
    }
}

static void tap(int px, int py)
{
    s_touch = (touchPosition){ .px = px, .py = py };
    frame(KEY_TOUCH, KEY_TOUCH);
    frame(0, KEY_TOUCH); // stylus still down must not trigger a second tap
    frame(0, 0);
}

// A question takes no answer in its first moments, so wait like a reader does.
static void answer(int px, int py)
{
    for (int i = 0; i < 30; i++) frame(0, 0);
    tap(px, py);
}

// --- Tests -------------------------------------------------------------------
static void test_open_when_parked_and_x_twice(void)
{
    reset_state("Settlers");
    s_menu[0] = make_item(1, "Found City", "", false);
    s_menu[1] = make_item(2, "Build Road", "3 turns", false);
    s_menu[2] = make_item(9, "Disband", "", true);
    s_menu_n = 3;

    // X while busy must not read game state or open yet.
    s_busy = true;
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_MAP, "X while busy opened the menu");
    CHECK(s_menu_reads == 0, "X while busy read game state");

    // Once parked, the pending X opens the menu with row 0 marked.
    s_busy = false;
    frame(0, 0);
    CHECK(ui.mode == UI_UNIT_MENU, "pending X did not open menu when parked");
    CHECK(s_drew_list && s_last_sel == 0 && s_last_scroll == 0, "row 0 not marked on open");
    CHECK(strcmp(s_last_header, "Settlers") == 0, "header=%s", s_last_header);

    // Second X runs row 0 and returns to the map with unit selected.
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_MAP, "menu did not close after sending");
    CHECK(ui.unit_id == 7, "unit was deselected after sending");
    CHECK(s_sent_n == 1 && s_sent_item.command == 1, "first row not sent (n=%d cmd=%d)",
          s_sent_n, s_sent_item.command);
}

static void test_one_row_and_only_disband(void)
{
    // Only Disband -> toast, no menu.
    reset_state("Warriors");
    s_menu[0] = make_item(9, "Disband", "", true);
    s_menu_n = 1;
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_MAP, "single Disband row should not open menu");
    CHECK(s_sent_n == 0, "single Disband row sent a command");
    CHECK(strcmp(s_last_toast, "Warriors: nothing to do here") == 0,
          "toast='%s'", s_last_toast);

    // One other row: X only shows it. Warriors must not start to explore by a
    // single press.
    reset_state("Warriors");
    s_menu[0] = make_item(1, "Explore automatically", "", false);
    s_menu[1] = make_item(9, "Disband", "", true);
    s_menu_n = 2;
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_UNIT_MENU && s_sent_n == 0, "one press of X ran the only action");
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_MAP && s_sent_n == 1 && s_sent_item.command == 1,
          "X twice didn't run the only action");

    // One confirm row + Disband -> must open menu so player can confirm.
    reset_state("Warriors");
    s_menu[0] = make_item(3, "Pillage", "", true);
    s_menu[1] = make_item(9, "Disband", "", true);
    s_menu_n = 2;
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_UNIT_MENU, "confirm action must open menu");
    CHECK(s_sent_n == 0, "confirm action ran without asking");
}

static void test_scroll_and_tap(void)
{
    reset_state("Workers");
    s_menu_n = 20;
    for (int i = 0; i < 20; i++) {
        char text[40];
        snprintf(text, sizeof(text), "Action %d", i);
        s_menu[i] = make_item(100 + i, text, i == 19 ? "" : "2 turns", i == 19);
    }

    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_UNIT_MENU && s_last_drawn_n == 20, "20-row menu did not open");

    // Move down 8 times: sel=8, scroll=3 (visible rows 3..8).
    for (int i = 0; i < 8; i++) frame(KEY_DDOWN, KEY_DDOWN);
    CHECK(s_last_sel == 8 && s_last_scroll == 3, "sel=%d scroll=%d", s_last_sel, s_last_scroll);

    // Move back up 1: sel=7, scroll stays 3.
    frame(KEY_DUP, KEY_DUP);
    CHECK(s_last_sel == 7 && s_last_scroll == 3, "sel=%d scroll=%d", s_last_sel, s_last_scroll);

    // Tap the 4th visible slot (row 3 + 3 = 6).
    tap(40, PANEL_LIST_Y + 3 * PANEL_ROW_H + 5);
    CHECK(ui.mode == UI_MAP, "tap did not close menu");
    CHECK(s_sent_n == 1 && s_sent_item.command == 106, "tap sent cmd=%d", s_sent_item.command);
    CHECK(ui.unit_id == 7, "unit deselected after tap");

    // A button also executes the marked row.
    s_sent_n = 0;
    frame(KEY_X, KEY_X);
    frame(KEY_DDOWN, KEY_DDOWN);
    frame(KEY_A, KEY_A);
    CHECK(s_sent_n == 1 && s_sent_item.command == 101, "A sent cmd=%d", s_sent_item.command);

    // B closes without sending.
    s_sent_n = 0;
    frame(KEY_X, KEY_X);
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_MAP && s_sent_n == 0, "B failed to close cleanly");

    // Close footer tap closes without sending.
    frame(KEY_X, KEY_X);
    tap(220, PANEL_FOOTER_Y + 10);
    CHECK(ui.mode == UI_MAP && s_sent_n == 0, "Close tap failed to close cleanly");
}

static void test_confirm_and_y_disband(void)
{
    reset_state("Warriors");
    s_menu[0] = make_item(1, "Attack", "50%", true);
    s_menu[1] = make_item(9, "Disband", "", true);
    s_menu_n = 2;

    // Opening question with X does not answer it.
    frame(KEY_X, KEY_X);
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_ask, "X on confirm row did not ask");
    CHECK(strcmp(s_last_question, "Attack?") == 0, "question='%s'", s_last_question);
    CHECK(strcmp(s_last_note, "50%") == 0, "note='%s'", s_last_note);
    CHECK(s_sent_n == 0, "opening X answered confirm");

    // X/A on the question does not send.
    frame(KEY_X, KEY_X);
    frame(KEY_A, KEY_A);
    CHECK(s_sent_n == 0 && s_drew_ask, "X/A answered confirm");

    // B means No and goes back to the list.
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_list, "B did not return to list");
    CHECK(s_sent_n == 0, "B sent confirm row");

    // Tap on row 1 (Disband) opens "Disband Warriors?" without answering even
    // though DIPLO_YESNO_Y overlaps PANEL_LIST_Y..PANEL_FOOTER_Y.
    s_touch = (touchPosition){ .px = 50, .py = PANEL_LIST_Y + PANEL_ROW_H + 5 };
    frame(KEY_TOUCH, KEY_TOUCH);
    frame(0, KEY_TOUCH);
    frame(0, 0);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_ask, "tap on Disband did not ask");
    CHECK(strcmp(s_last_question, "Disband Warriors?") == 0, "question='%s'", s_last_question);
    CHECK(s_sent_n == 0, "opening tap answered confirm");
    tap(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(s_sent_n == 0 && ui.mode == UI_UNIT_MENU, "a double tap answers the question");

    // Tap No -> back to list, nothing sent.
    answer(DIPLO_NO_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_list && s_sent_n == 0, "No did not return to list");

    // Y on the map asks for Disband; never disbands without Yes.
    frame(KEY_B, KEY_B);
    frame(KEY_Y, KEY_Y);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_ask, "Y did not open Disband question");
    CHECK(strcmp(s_last_question, "Disband Warriors?") == 0, "Y question='%s'", s_last_question);
    CHECK(s_sent_n == 0, "Y disbanded without Yes");

    // B cancels Y's question back to the map.
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_MAP && s_sent_n == 0, "B on Y disband did not close safely");

    // Y then Yes disbands.
    frame(KEY_Y, KEY_Y);
    answer(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(ui.mode == UI_MAP && s_sent_n == 1 && s_sent_item.command == 9, "Yes did not disband");
}

static void test_engine_request(void)
{
    // City target header.
    reset_state("Diplomat");
    s_menu[0] = make_item(20, "Establish Embassy", "", false);
    s_menu[0].x = 11;
    s_menu[0].y = 12;
    s_menu[1] = make_item(21, "Sabotage City", "may start war", true);
    s_menu[1].x = 11;
    s_menu[1].y = 12;
    s_menu_n = 2;
    s_req_pending = true;
    s_req_unit = 7;
    s_req_x = 11;
    s_req_y = 12;
    snprintf(s_tile_city, sizeof(s_tile_city), "Berlin");

    frame(0, 0);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_list, "engine request did not open menu");
    CHECK(s_last_menu_req_x == 11 && s_last_menu_req_y == 12, "wrong target tile queried");
    CHECK(strstr(s_last_header, "Berlin") != NULL, "header='%s' missing city", s_last_header);

    // Terrain target header when no city.
    reset_state("Workers");
    s_menu[0] = make_item(22, "Build Road", "", false);
    s_menu[0].x = 11;
    s_menu[0].y = 12;
    s_menu_n = 1;
    s_req_pending = true;
    s_req_unit = 7;
    s_req_x = 11;
    s_req_y = 12;
    snprintf(s_tile_terrain, sizeof(s_tile_terrain), "Forest");

    frame(0, 0);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_list, "terrain request did not open menu");
    CHECK(strstr(s_last_header, "Forest") != NULL, "header='%s' missing terrain", s_last_header);
}

static void test_list_changes_and_unit_death(void)
{
    reset_state("Workers");
    s_menu[0] = make_item(1, "Build Road", "", false);
    s_menu[1] = make_item(2, "Build Mine", "", true);
    s_menu[2] = make_item(9, "Disband", "", true);
    s_menu_n = 3;

    frame(KEY_X, KEY_X);
    frame(KEY_DDOWN, KEY_DDOWN);
    frame(KEY_DDOWN, KEY_DDOWN);
    CHECK(s_last_sel == 2, "sel=%d", s_last_sel);

    // List shrinks while open: mark stays in range.
    s_menu_n = 2;
    frame(0, 0);
    CHECK(ui.mode == UI_UNIT_MENU && s_last_sel == 1, "sel out of range: %d", s_last_sel);

    // Open question on row 1 (Build Mine), then remove that row -> back to list.
    frame(KEY_X, KEY_X);
    CHECK(s_drew_ask, "question did not open");
    s_menu_n = 1;
    frame(0, 0);
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_list, "vanished question row stayed open");

    // Re-open question, then remove row just before Yes tap -> must not send.
    s_menu[1] = make_item(2, "Build Mine", "", true);
    s_menu_n = 2;
    frame(0, 0);
    frame(KEY_DDOWN, KEY_DDOWN);
    frame(KEY_X, KEY_X);
    CHECK(s_drew_ask, "question did not re-open");
    s_menu_n = 1;
    s_touch = (touchPosition){ .px = DIPLO_YES_X + 10, .py = DIPLO_YESNO_Y + 10 };
    frame(KEY_TOUCH, KEY_TOUCH);
    CHECK(s_sent_n == 0, "sent a row that vanished from the list");
    CHECK(ui.mode == UI_UNIT_MENU && s_drew_list, "did not return to list after vanish");

    // Unit dies while menu is open -> closes menu.
    s_unit_alive = false;
    frame(0, 0);
    CHECK(ui.mode == UI_MAP, "menu stayed open after unit died");
    CHECK(ui.unit_id == -1, "dead unit stayed selected");
}

// A row that opens a list: Spy targets and airlifts.
static void test_targets(void)
{
    reset_state("Spy");
    s_menu[0] = make_item(1, "Establish Embassy", "", false);
    s_menu[1] = make_item(2, "Sabotage Building...", "", false);
    s_menu[1].opens = MENU_OPENS_LIST;
    s_menu_n = 2;
    s_targets_n = 30;
    for (int i = 0; i < 30; i++) {
        char text[40];
        snprintf(text, sizeof(text), "Building %d", i);
        s_targets[i] = make_item(2, text, "", true);
        s_targets[i].sub_target = i;
    }
    frame(KEY_X, KEY_X);
    frame(KEY_DDOWN, KEY_DDOWN);
    frame(KEY_X, KEY_X);
    CHECK(s_sent_n == 0 && s_last_sublist && s_last_drawn_n == 30 && s_last_sel == 0,
          "the list did not open (sent %d, rows %d)", s_sent_n, s_last_drawn_n);
    CHECK(!strcmp(s_last_header, "Spy: Sabotage Building"), "header '%s'", s_last_header);

    // The whole list can be reached, past the size of the first menu.
    for (int i = 0; i < 29; i++) frame(KEY_DDOWN, KEY_DDOWN);
    CHECK(s_last_sel == 29, "row %d after 29 steps", s_last_sel);
    frame(KEY_A, KEY_A);
    CHECK(s_drew_ask && !strcmp(s_last_question, "Sabotage Building: Building 29?"),
          "question '%s'", s_last_question);
    // B leaves the question, then the list, then the menu.
    frame(KEY_B, KEY_B);
    CHECK(s_drew_list && s_last_sublist && s_last_sel == 29, "B did not go back to the list");
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_UNIT_MENU && !s_last_sublist && s_last_drawn_n == 2 && s_last_sel == 1,
          "B did not go back to the row that opened the list (row %d)", s_last_sel);
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_MAP && s_sent_n == 0, "B did not close the menu");

    // Touch: the row, a target, Yes.
    frame(KEY_X, KEY_X);
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 5);
    CHECK(s_last_sublist && !s_drew_ask, "a tap did not open the list");
    tap(40, PANEL_LIST_Y + 2 * PANEL_ROW_H + 5);
    CHECK(s_drew_ask, "a tap on a target did not ask");
    answer(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(ui.mode == UI_MAP && s_sent_n == 1 && s_sent_item.sub_target == 2,
          "Yes sent %d rows, target %d", s_sent_n, s_sent_item.sub_target);

    // The footer goes one step back. A list that gets empty does too.
    frame(KEY_X, KEY_X);
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 5);
    tap(260, PANEL_FOOTER_Y + 10);
    CHECK(ui.mode == UI_UNIT_MENU && !s_last_sublist, "Back closed the menu");
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 5);
    CHECK(s_last_sublist, "the list did not open again");
    s_targets_n = 0;
    frame(0, 0);
    CHECK(ui.mode == UI_UNIT_MENU && !s_last_sublist && s_last_drawn_n == 2,
          "an empty list stayed on the screen");
    // Opening it now shows nothing and does not close the menu.
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 5);
    CHECK(ui.mode == UI_UNIT_MENU && !s_last_sublist, "an empty list opened");

    // The buttons work while the server is busy, but the game is not read then.
    s_targets_n = 3;
    s_busy = true;
    s_menu_reads = 0;
    frame(KEY_A, KEY_A);
    CHECK(s_menu_reads == 0, "A read the game while the server was busy");
    s_busy = false;
    frame(0, 0);
    CHECK(s_last_sublist && s_last_drawn_n == 3, "the list did not open after the wait");

    // An airlift has no question, and the camera follows it.
    s_targets[1] = make_item(5, "Roma", "17 tiles", false);
    s_targets[1].x = 30;
    s_targets[1].y = 30;
    frame(0, 0);
    ui.cam_x = ui.cam_y = 0;
    s_sent_n = 0;
    tap(40, PANEL_LIST_Y + PANEL_ROW_H + 5);
    int cx, cy;
    view_center_camera(30, 30, &cx, &cy);
    CHECK(ui.mode == UI_MAP && s_sent_n == 1 && s_sent_item.command == 5, "airlift not sent");
    CHECK(ui.cam_x == cx && ui.cam_y == cy, "the camera stayed at %d,%d", ui.cam_x, ui.cam_y);
    // It stays if the tile can be seen, but not if the buttons cover it.
    ui.cam_x = cx + 60;
    map_look_at(30, 30);
    CHECK(ui.cam_x == cx + 60, "the camera moved to a tile that was on the screen");
    ui.cam_x = cx - 125;
    map_look_at(30, 30);
    CHECK(ui.cam_x == cx, "the tile stayed under the buttons");
}

static void test_paradrop(void)
{
    reset_state("Paratroopers");
    s_menu[0] = make_item(8, "Paradrop...", "up to 10 tiles", false);
    s_menu[0].opens = MENU_OPENS_MAP;
    s_menu[1] = make_item(9, "Disband", "", true);
    s_menu_n = 2;
    s_drop = make_item(8, "Paradrop here", "", false);
    int px, py;
    view_tile_to_world(s_unit_x + 1, s_unit_y + 1, &px, &py);
    view_center_camera(s_unit_x, s_unit_y, &ui.cam_x, &ui.cam_y);
    px += -ui.cam_x + 15;
    py += -ui.cam_y + 15;

    frame(KEY_X, KEY_X);
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_MAP && ui.tap == TAP_PARADROP && s_sent_n == 0, "no tile is asked for");
    // A bad tile says why, and the next tap can try again.
    s_drop_ok = false;
    tap(px, py);
    CHECK(ui.tap == TAP_PARADROP && s_sent_n == 0 && !strncmp(s_last_toast, "Too far", 7),
          "bad tile: tap %d, toast '%s'", ui.tap, s_last_toast);
    s_drop_ok = true;
    tap(px, py);
    CHECK(ui.tap == TAP_SELECTS && s_sent_n == 1 && s_sent_item.command == 8
          && s_sent_item.x == s_unit_x + 1 && s_sent_item.y == s_unit_y + 1,
          "drop not sent: n %d to %d,%d", s_sent_n, s_sent_item.x, s_sent_item.y);

    // A tile out of sight asks first. No and B send nothing.
    s_sent_n = 0;
    s_drop = make_item(8, "Paradrop here", "You can't see that tile", true);
    ui.unit_id = 7;
    frame(KEY_X, KEY_X);
    frame(KEY_X, KEY_X);
    view_center_camera(s_unit_x, s_unit_y, &ui.cam_x, &ui.cam_y);
    tap(px, py);
    CHECK(s_drew_ask && !strcmp(s_last_question, "Paradrop here?"), "question '%s'", s_last_question);
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_MAP && s_sent_n == 0, "B did not cancel the drop");
    frame(KEY_X, KEY_X);
    frame(KEY_X, KEY_X);
    tap(px, py);
    answer(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(ui.mode == UI_MAP && s_sent_n == 1, "Yes did not send the drop");

    // B leaves the mode, and does not fortify or move.
    frame(KEY_X, KEY_X);
    frame(KEY_X, KEY_X);
    frame(KEY_B, KEY_B);
    CHECK(ui.tap == TAP_SELECTS && ui.mode == UI_MAP, "B did not leave the mode");
}

int main(void)
{
    test_targets();
    test_paradrop();
    test_open_when_parked_and_x_twice();
    test_one_row_and_only_disband();
    test_scroll_and_tap();
    test_confirm_and_y_disband();
    test_engine_request();
    test_list_changes_and_unit_death();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
