// Tests the scores / game-end panel and post-end UI guards (ui_map.c +
// ui_panels.c) with stubs in place of the game engine and the renderer,
// running frames in main.c's order. scripts/check.sh builds and runs it.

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
static GameResult    s_stub_result;
static int           s_result_reads;
static int           s_end_turns;
static int           s_save_requests;
static char          s_last_toast[64];
static GameResult    s_drawn_result;
static bool          s_drew_scores_top;
static bool          s_drew_scores_bot;
static int           s_unit_menu_reads;

// --- Libctru / server / options stubs ----------------------------------------
void hidTouchRead(touchPosition *t) { *t = s_touch; }
void hidCircleRead(circlePosition *p) { memset(p, 0, sizeof(*p)); }
u32 hidKeysDownRepeat(void) { return 0; }
bool fc3ds_server_is_busy(void) { return s_busy; }
void fc3ds_server_request_end_turn(void) { s_end_turns++; }
static int s_opt_saves;
bool options_save(void) { s_opt_saves++; return true; }

// --- Game stubs --------------------------------------------------------------
void get_map_dimensions(int *w, int *h) { *w = 40; *h = 40; }
bool map_wraps_x(void) { return true; }
bool map_wraps_y(void) { return true; }
int get_game_turn(void) { return s_stub_result.turn; }
void get_game_result(GameResult *out)
{
    s_result_reads++;
    *out = s_stub_result;
}
bool find_pov_unit_tile(int *x, int *y) { return false; }
bool find_unit_tile_by_id(int unit_id, int *x, int *y)
{
    if (unit_id != 7) return false;
    *x = 10;
    *y = 12;
    return true;
}
void get_tile_info(int x, int y, TileInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->city_owner = -1;
    out->unit_owner = -1;
}
void tile_info_show_unit(TileInfo *info, int x, int y, int unit_id) {}
void get_tile_details(int x, int y, TileDetails *out) { memset(out, 0, sizeof(*out)); }
int get_unit_menu(int unit_id, int x, int y, UnitMenuItem *out, int max)
{
    s_unit_menu_reads++;
    return 0;
}
void freeciv_request_unit_menu(int unit_id, const UnitMenuItem *item) {}
bool freeciv_take_menu_request(int *unit_id, int *x, int *y) { return false; }
bool freeciv_take_action_notice(char *buf, size_t n) { return false; }
void freeciv_request_unit_move(int unit_id, MoveDir dir) {}
void freeciv_request_unit_action(int unit_id, UnitActionKind kind) {}
void freeciv_request_unit_goto(int unit_id, int x, int y) {}
void freeciv_request_save_game(const char *name) { s_save_requests++; }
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
void get_city_info(int city_id, CityInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->valid = (city_id == 42);
    out->city_id = city_id;
}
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
int get_unit_menu_targets(int unit_id, const UnitMenuItem *row, UnitMenuItem *out, int max) { return 0; }
bool get_paradrop_row(int unit_id, int x, int y, UnitMenuItem *out, char *why, size_t whysz) { return false; }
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
static OptionLine s_opt_top, s_opt_lines[8];
static int s_opt_n, s_opt_sel;
void render_options_top(const OptionLine *l) { s_opt_top = *l; }
void render_options_panel(const OptionLine *l, int n, int sel, bool in_game)
{
    memcpy(s_opt_lines, l, n * sizeof(*l));
    s_opt_n = n;
    s_opt_sel = sel;
}
void render_unit_menu_panel(const char *h, const UnitMenuItem *i, int n, int s, int sel, bool is_sublist) {}
void render_unit_menu_ask(const char *q, const char *n) {}
void render_scores_top(const GameResult *res)
{
    s_drew_scores_top = true;
    s_drawn_result = *res;
}
void render_scores_panel(const GameResult *res)
{
    s_drew_scores_bot = true;
    s_drawn_result = *res;
}
void get_spaceship(int player_id, SpaceshipInfo *out) { memset(out, 0, sizeof(*out)); out->player_id = -1; out->turns_left = -1; }
int get_spaceship_players(int *out_ids, int max) { return 0; }
void freeciv_request_spaceship_launch(void) {}
void render_spaceship_top(const SpaceshipInfo *ship, int idx, int count) {}
void render_spaceship_panel(const SpaceshipInfo *ship, int idx, int count, bool asking) {}

// --- Helpers -----------------------------------------------------------------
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
        if (mode_at_start != UI_MAP && ui.mode == mode_at_start && (kDown & KEY_TOUCH)) {
            panel_touch();
            if (ui.mode == UI_MAP) map_ignore_touch();
        }
        map_refresh();
        if (ui.mode != UI_MAP) panel_refresh();
    }
    s_drew_scores_top = s_drew_scores_bot = false;
    s_last_toast[0] = '\0';
    if (ui.mode == UI_MAP) {
        map_draw_top();
        map_draw_bottom();
    } else {
        panel_draw_top();
        panel_draw_bottom();
    }
}

static void tap(int px, int py)
{
    s_touch = (touchPosition){ .px = px, .py = py };
    frame(KEY_TOUCH, KEY_TOUCH);
    frame(0, KEY_TOUCH);
    frame(0, 0);
}

static void reset_running(void)
{
    memset(&ui, 0, sizeof(ui));
    ui.mode = UI_MAP;
    ui.unit_id = 7;
    ui.sel_x = 10;
    ui.sel_y = 12;
    s_busy = false;
    s_end_turns = 0;
    s_save_requests = 0;
    s_result_reads = 0;
    s_unit_menu_reads = 0;
    s_last_toast[0] = '\0';
    memset(&s_stub_result, 0, sizeof(s_stub_result));
    s_stub_result.state = GAME_RUNNING;
    s_stub_result.turn = 5;
    snprintf(s_stub_result.year, sizeof(s_stub_result.year), "3500 BC");
    // Sync ui_map.c's internal state back to running.
    frame(0, 0);
    s_result_reads = 0;
}

// --- Tests -------------------------------------------------------------------
static void test_opens_once_over_panel_and_stays_closed(void)
{
    reset_running();
    open_city(42);
    frame(0, 0);
    CHECK(ui.mode == UI_CITY, "city panel did not stay open while running");

    // Game ends while server is busy: must not read state or open yet.
    s_result_reads = 0;
    s_busy = true;
    s_stub_result.state = GAME_WON;
    snprintf(s_stub_result.reason, sizeof(s_stub_result.reason), "Conquest");
    frame(0, 0);
    CHECK(ui.mode == UI_CITY, "scores opened while server busy");
    CHECK(s_result_reads == 0, "read game result while server busy");

    // Server parks while a stale footer tap arrives on the old city panel:
    // UI_SCORES must open over UI_CITY and ignore that stale tap.
    s_busy = false;
    s_touch = (touchPosition){ .px = 220, .py = PANEL_FOOTER_Y + 10 };
    frame(KEY_TOUCH, KEY_TOUCH);
    CHECK(ui.mode == UI_SCORES, "scores did not open over city panel");
    CHECK(s_drew_scores_top && s_drew_scores_bot, "scores panel did not draw");
    CHECK(s_drawn_result.state == GAME_WON, "wrong state drawn: %d", s_drawn_result.state);
    CHECK(strcmp(s_drawn_result.reason, "Conquest") == 0, "wrong reason: %s", s_drawn_result.reason);

    // Release stylus, then close with B -> stays closed.
    frame(0, 0);
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_MAP, "B did not close scores");
    frame(0, 0);
    frame(0, 0);
    CHECK(ui.mode == UI_MAP, "scores reopened after B close");

    // Re-open manually from Messages, close with footer tap -> stays closed.
    open_panel(UI_MESSAGES);
    frame(0, 0);
    tap(MESSAGES_BTN_X + 10, MESSAGES_SCORES_Y + 10);
    CHECK(ui.mode == UI_SCORES, "Messages Scores button did not open scores");
    tap(220, PANEL_FOOTER_Y + 10);
    CHECK(ui.mode == UI_MAP, "footer tap did not close scores");
    frame(0, 0);
    CHECK(ui.mode == UI_MAP, "scores reopened after footer close");
}

static void test_buttons_after_game_over(void)
{
    reset_running();
    s_stub_result.state = GAME_LOST;
    snprintf(s_stub_result.reason, sizeof(s_stub_result.reason), "Conquest");
    frame(0, 0);
    CHECK(ui.mode == UI_SCORES, "scores did not open on loss");
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_MAP, "B did not close scores");

    // A shows toast and queues no end turn.
    frame(KEY_A, KEY_A);
    CHECK(s_end_turns == 0, "A queued end turn after game over");
    CHECK(strcmp(s_last_toast, "The game is over") == 0, "A toast='%s'", s_last_toast);

    // Save button shows toast, does not set ui.saving or request save.
    tap(ACTIONBAR_X + 5, ACTIONBAR_Y(ACTIONBAR_SAV) + 5);
    CHECK(!ui.saving, "ui.saving was set after game over");
    CHECK(s_save_requests == 0, "save requested after game over");

    s_touch = (touchPosition){ .px = ACTIONBAR_X + 5, .py = ACTIONBAR_Y(ACTIONBAR_SAV) + 5 };
    frame(KEY_TOUCH, KEY_TOUCH);
    CHECK(strcmp(s_last_toast, "The game is over") == 0, "SAV toast='%s'", s_last_toast);
    frame(0, 0);

    // Goto button does not arm goto.
    s_touch = (touchPosition){ .px = ACTIONBAR_X + 5, .py = ACTIONBAR_Y(ACTIONBAR_GOTO) + 5 };
    frame(KEY_TOUCH, KEY_TOUCH);
    CHECK(ui.tap == TAP_SELECTS, "goto armed after game over");
    CHECK(strcmp(s_last_toast, "The game is over") == 0, "GOTO toast='%s'", s_last_toast);
    frame(0, 0);

    // X/Y do not open unit menu after game over.
    frame(KEY_X, KEY_X);
    CHECK(ui.mode == UI_MAP && s_unit_menu_reads == 0, "X opened unit menu after game over");
    CHECK(strcmp(s_last_toast, "The game is over") == 0, "X toast='%s'", s_last_toast);

    frame(KEY_Y, KEY_Y);
    CHECK(ui.mode == UI_MAP && s_unit_menu_reads == 0, "Y opened disband after game over");
    CHECK(strcmp(s_last_toast, "The game is over") == 0, "Y toast='%s'", s_last_toast);
}

static void test_defeated_and_loaded_dead_save(void)
{
    reset_running();
    // Simulate a loaded save where the player is already dead on the first frame.
    s_stub_result.state = GAME_DEFEATED;
    snprintf(s_stub_result.reason, sizeof(s_stub_result.reason), "Defeated");
    frame(0, 0);
    CHECK(ui.mode == UI_SCORES, "scores did not open on defeated");
    frame(KEY_B, KEY_B);
    CHECK(ui.mode == UI_MAP, "B did not close defeated scores");
    frame(0, 0);
    frame(0, 0);
    CHECK(ui.mode == UI_MAP, "defeated scores reopened");

    // A defeated player in a running game can still end turns and watch.
    frame(KEY_A, KEY_A);
    CHECK(s_end_turns == 1, "defeated player could not end turn (%d)", s_end_turns);

    // Later the AI finishes the game: scores opens once more for GAME_LOST.
    s_stub_result.state = GAME_LOST;
    snprintf(s_stub_result.reason, sizeof(s_stub_result.reason), "Conquest");
    frame(0, 0);
    CHECK(ui.mode == UI_SCORES, "scores did not open when defeated became lost");
    frame(KEY_B, KEY_B);
    frame(0, 0);
    CHECK(ui.mode == UI_MAP, "lost scores reopened after close");
}

static void wait_frames(int n)
{
    for (int i = 0; i < n; i++) frame(0, 0);
}

static void test_options_panel(void)
{
    const int left = OPTIONS_CHOICE_X + 10, right = left + OPTIONS_CHOICE_W;
    #define ROW_Y(i) (OPTIONS_LIST_Y + (i) * OPTIONS_ROW_H + 15)
    reset_running();
    g_options = (Options){ .iso_view = true, .dpad_by_map = true, .anim_on = true, .tidy_autosaves = true };
    g_view = VIEW_ISO;
    panel_open_options(true);
    frame(0, 0);
    CHECK(s_opt_n == 4 && s_opt_sel == 0, "%d options, selected %d", s_opt_n, s_opt_sel);
    CHECK(OPTIONS_LIST_Y + s_opt_n * OPTIONS_ROW_H <= PANEL_FOOTER_Y, "the rows run into the footer");
    for (int i = 0; i < s_opt_n; i++) {
        CHECK(s_opt_lines[i].current == 0 && !s_opt_lines[i].blocked, "%s is wrong", s_opt_lines[i].name);
        CHECK(s_opt_lines[i].help[0] && s_opt_lines[i].help[1], "%s has no help", s_opt_lines[i].name);
    }

    // A tap picks the choice under it. The one that is already set stays.
    s_opt_saves = 0;
    tap(right, ROW_Y(2));
    CHECK(!g_options.anim_on && s_opt_sel == 2 && s_opt_lines[2].current == 1, "the tap on Off did nothing");
    CHECK(!strcmp(s_opt_top.name, s_opt_lines[2].name), "the top screen explains %s", s_opt_top.name);
    tap(right, ROW_Y(2));
    CHECK(!g_options.anim_on && s_opt_saves == 1, "a second tap on Off changes it, %d saves", s_opt_saves);
    tap(left, ROW_Y(2));
    CHECK(g_options.anim_on, "the tap on On did nothing");
    tap(20, ROW_Y(3)); // on the name: only explains it
    CHECK(s_opt_sel == 3 && g_options.tidy_autosaves, "a tap on the name changes the option");

    // The same with the buttons.
    frame(KEY_DRIGHT, KEY_DRIGHT);
    CHECK(!g_options.tidy_autosaves, "Right doesn't choose the right one");
    frame(KEY_DLEFT, KEY_DLEFT);
    CHECK(g_options.tidy_autosaves, "Left doesn't choose the left one");
    frame(KEY_A, KEY_A);
    CHECK(!g_options.tidy_autosaves && s_end_turns == 0, "A doesn't change the option");
    frame(KEY_A, KEY_A);
    frame(KEY_DDOWN, KEY_DDOWN);
    CHECK(s_opt_sel == 4 && !s_opt_top.choice[0], "Down doesn't reach the main menu button");
    frame(KEY_DDOWN, KEY_DDOWN);
    CHECK(s_opt_sel == 0, "Down doesn't go round to the first option");
    frame(KEY_DUP, KEY_DUP);
    frame(KEY_A, KEY_A);
    wait_frames(30);
    tap(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(ui.leave, "A on the main menu button doesn't ask");

    // The D-Pad option means nothing on the overhead map.
    reset_running();
    panel_open_options(false);
    tap(right, ROW_Y(0));
    CHECK(!g_options.iso_view && g_view == VIEW_OVERHEAD, "the map view didn't change");
    CHECK(s_opt_lines[1].blocked != NULL, "the D-Pad can be chosen on the overhead map");
    tap(right, ROW_Y(1));
    CHECK(g_options.dpad_by_map && s_opt_sel == 1, "a blocked option changed");
    frame(KEY_DUP, KEY_DUP);
    frame(KEY_DUP, KEY_DUP);
    CHECK(s_opt_sel == 3, "the start menu has a main menu button, selected %d", s_opt_sel);
    tap(left, ROW_Y(0));
    tap(300, PANEL_FOOTER_Y + 10);
    CHECK(ui.mode == UI_MAP && g_view == VIEW_ISO, "Back doesn't close the options");
    #undef ROW_Y
}

static void test_main_menu(void)
{
    const int row = PANEL_FOOTER_Y + 10; // the button at the left of the footer
    s_busy = false;
    reset_running();
    s_stub_result.state = GAME_RUNNING;
    panel_open_options(true);
    tap(60, row);
    tap(60, row); // a double tap: Yes is under the same place
    CHECK(!ui.leave, "a double tap leaves the game");
    wait_frames(30);
    tap(DIPLO_NO_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(!ui.leave && ui.mode == UI_OPTIONS, "No doesn't go back to the options");
    tap(60, row);
    wait_frames(30);
    tap(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(ui.leave, "Yes doesn't leave the game");

    reset_running();
    panel_open_options(false); // from the start menu
    tap(60, row);
    wait_frames(30);
    tap(DIPLO_YES_X + 10, DIPLO_YESNO_Y + 10);
    CHECK(!ui.leave, "the start menu offers to leave a game");

    reset_running();
    open_panel(UI_SCORES);
    frame(0, 0);
    tap(20, PANEL_FOOTER_Y + 5);
    CHECK(!ui.leave && ui.mode == UI_MAP, "the scores of a running game leave it");
    s_stub_result.state = GAME_WON;
    wait_frames(2);
    CHECK(ui.mode == UI_SCORES, "no end screen");
    tap(20, PANEL_FOOTER_Y + 5);
    CHECK(ui.leave, "Main menu on the end screen does nothing");
}

int main(void)
{
    test_options_panel();
    test_main_menu();
    test_opens_once_over_panel_and_stays_closed();
    test_buttons_after_game_over();
    test_defeated_and_loaded_dead_save();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
