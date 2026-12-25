// Tests the spaceship panel (ui_panels.c + ui_spaceship.c) with stubs in
// place of the game engine and renderer. scripts/check.sh builds and runs it.

#include <stdio.h>
#include <string.h>

#include "fc3ds_server.h"
#include "game_loop.h"
#include "options.h"
#include "render.h"
#include "render_anim.h"
#include "render_iso.h"
#include "render_spaceship.h"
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
static touchPosition s_touch;
static SpaceshipInfo s_ships[3];
static int           s_ship_ids[3] = { 0, 1, 2 };
static int           s_ship_count = 3;
static int           s_launch_calls;
static SpaceshipInfo s_drawn_ship;
static int           s_drawn_idx;
static int           s_drawn_count;
static bool          s_drawn_asking;

// --- Libctru / server / options stubs ----------------------------------------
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
int get_game_turn(void) { return 10; }
void get_game_result(GameResult *out)
{
    memset(out, 0, sizeof(*out));
    out->state = GAME_RUNNING;
}
void get_spaceship(int player_id, SpaceshipInfo *out)
{
    for (int i = 0; i < s_ship_count; i++) {
        if (s_ship_ids[i] == player_id) {
            *out = s_ships[i];
            return;
        }
    }
    memset(out, 0, sizeof(*out));
    out->player_id = -1;
    out->turns_left = -1;
}
int get_spaceship_players(int *out_ids, int max)
{
    int n = s_ship_count < max ? s_ship_count : max;
    for (int i = 0; i < n; i++) out_ids[i] = s_ship_ids[i];
    return n;
}
void freeciv_request_spaceship_launch(void) { s_launch_calls++; }
bool find_pov_unit_tile(int *x, int *y) { return false; }
bool find_unit_tile_by_id(int unit_id, int *x, int *y) { return false; }
void get_tile_info(int x, int y, TileInfo *out) { memset(out, 0, sizeof(*out)); out->city_owner = -1; out->unit_owner = -1; }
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
int get_pov_summary(char *name, int n, bool *is_ai, int *index) { if (n > 0) name[0] = '\0'; *is_ai = false; *index = 0; return 0; }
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
void render_iso_map(int cx, int cy, int sx, int sy, int u, int gx, int gy) {}
bool render_iso_ready(void) { return true; }
void render_toast(const char *text) {}
void render_toast_at(const char *text, float y_offset) {}
void render_set_slide(float dx, float z_base) {}
void render_top_screen_cached(void) {}
void render_bottom_screen_cached(void) {}
bool render_bottom_has_cache(void) { return false; }
bool freeciv_take_unit_event(UnitEvent *out) { return false; }
const MapAnimHooks *render_anim_hooks(void) { return NULL; }
void render_iso_draw_cached(void) {}
bool render_iso_has_cache(void) { return false; }
void render_turn_banner(const char *text, uint32_t start, bool animate) {}
int get_unit_menu_targets(int unit_id, const UnitMenuItem *row, UnitMenuItem *out, int max) { return 0; }
bool get_paradrop_row(int unit_id, int x, int y, UnitMenuItem *out, char *why, size_t whysz) { return false; }
void render_top_screen(const TileInfo *sel, const HudInfo *hud, int sx, int sy, int uid, int tx, int ty, int g, int cx, int cy) {}
void render_bottom_screen(int cx, int cy, int sx, int sy, int uid, int tx, int ty, int gx, int gy) {}
void render_city_top(const CityInfo *info, int gs) {}
void render_city_panel(const CityInfo *info, const BuildOption *o, int n, int s, const WorklistEntry *w, int wn, bool q) {}
void render_civ_top(const CivInfo *civ, const char *title) {}
void render_research_panel(const TechOption *o, int n, int s) {}
void render_tech_tree_panel(const TechNode *nodes, int n, int s) {}
int  techtree_hit_test(const TechNode *nodes, int n, int s, int px, int py) { return -1; }
void render_rates_panel(const CivInfo *civ) {}
void render_government_panel(const GovOption *o, int n, int s, int g) {}
void render_messages_top(const MessageLine *l, int n, int s) {}
void render_messages_panel(int n, int s) {}
void render_diplomacy_top(int st, const char *nm, const DiploInfo *d, const DiploState *ds) {}
void render_diplomacy_panel(int st, const char *nm, const PlayerOption *p, int pc, int s, const DiploInfo *d, const DiploState *ds) {}
void render_options_top(const OptionLine *l) {}
void render_options_panel(const OptionLine *l, int n, int sel, bool in_game) {}
void render_unit_menu_panel(const char *h, const UnitMenuItem *it, int n, int s, int sel, bool is_sublist) {}
void render_unit_menu_ask(const char *q, const char *note) {}
void render_scores_top(const GameResult *res) {}
void render_scores_panel(const GameResult *res) {}
void render_spaceship_top(const SpaceshipInfo *ship, int idx, int count)
{
    s_drawn_ship = *ship;
    s_drawn_idx = idx;
    s_drawn_count = count;
}
void render_spaceship_panel(const SpaceshipInfo *ship, int idx, int count, bool asking)
{
    s_drawn_ship = *ship;
    s_drawn_idx = idx;
    s_drawn_count = count;
    s_drawn_asking = asking;
}

static void step(u32 kDown)
{
    if (kDown & KEY_TOUCH) panel_touch();
    else panel_keys(kDown);
    panel_refresh();
    panel_draw_top();
    panel_draw_bottom();
}

static void tap(int px, int py)
{
    s_touch = (touchPosition){ .px = px, .py = py };
    step(KEY_TOUCH);
}

static void reset_ships(void)
{
    memset(s_ships, 0, sizeof(s_ships));
    s_ships[0].player_id = 0;
    s_ships[0].is_self = true;
    s_ships[0].state = SPACESHIP_BUILDING;
    s_ships[0].has_capital = true;
    s_ships[0].spacerace_enabled = true;
    s_ships[0].can_launch = true;
    s_ships[0].success_pct = 100;
    strcpy(s_ships[0].arrival_text, "2010 AD");
    s_ships[0].turns_left = -1;

    s_ships[1].player_id = 1;
    s_ships[1].is_self = false;
    s_ships[1].state = SPACESHIP_LAUNCHED;
    s_ships[1].can_launch = false;
    s_ships[1].turns_left = 4;

    s_ships[2].player_id = 2;
    s_ships[2].is_self = false;
    s_ships[2].state = SPACESHIP_BUILDING;
    s_ships[2].can_launch = false;
    s_ships[2].turns_left = -1;
    s_launch_calls = 0;
}

// The city panel's functions, as in test_scores.c.
int get_city_buildings(int city_id, CityBuilding *out, int max) { return 0; }
void get_city_tiles(int city_id, CityTilesInfo *out) { memset(out, 0, sizeof(*out)); }
int get_city_specialists(int city_id, CitySpecialist *out, int max) { return 0; }
void freeciv_request_city_sell(int city_id, int building_id) {}
void freeciv_request_city_toggle_tile(int city_id, int tile_id) {}
void freeciv_request_city_change_specialist(int city_id, int from, int to) {}
void render_city_citizens_panel(const CityInfo *info, const CityTilesInfo *t,
                                const CitySpecialist *sp, int spn) {}
void render_city_buildings_panel(const CityInfo *info, const CityBuilding *b, int n, int s) {}

int main(void)
{
    reset_ships();
    open_panel(UI_SCORES);
    panel_refresh();

    // Open spaceship from the Scores header button.
    tap(SCORES_SHIP_BTN_X + 8, PANEL_HEADER_H / 2);
    CHECK(ui.mode == UI_SPACESHIP, "expected UI_SPACESHIP, got %d", ui.mode);
    CHECK(s_drawn_ship.player_id == 0 && s_drawn_idx == 0 && s_drawn_count == 3,
          "own ship should come first: id=%d idx=%d cnt=%d", s_drawn_ship.player_id, s_drawn_idx, s_drawn_count);

    // Cycle right/left with wrap.
    step(KEY_DRIGHT);
    CHECK(s_drawn_ship.player_id == 1 && s_drawn_idx == 1, "DRIGHT id=%d idx=%d", s_drawn_ship.player_id, s_drawn_idx);
    // Launch tap on another player's ship does nothing.
    tap(SPACESHIP_LAUNCH_X + 10, PANEL_FOOTER_Y + 10);
    CHECK(!s_drawn_asking && s_launch_calls == 0, "opened launch confirm on foreign ship");
    step(KEY_R);
    CHECK(s_drawn_ship.player_id == 2 && s_drawn_idx == 2, "R id=%d idx=%d", s_drawn_ship.player_id, s_drawn_idx);
    step(KEY_DRIGHT);
    CHECK(s_drawn_ship.player_id == 0 && s_drawn_idx == 0, "wrap right id=%d", s_drawn_ship.player_id);
    step(KEY_DLEFT);
    CHECK(s_drawn_ship.player_id == 2 && s_drawn_idx == 2, "wrap left id=%d", s_drawn_ship.player_id);
    // Header < and > buttons cycle too.
    tap(SPACESHIP_NEXT_X + 4, PANEL_HEADER_H / 2);
    CHECK(s_drawn_ship.player_id == 0, "header > id=%d", s_drawn_ship.player_id);
    tap(SPACESHIP_PREV_X + 4, PANEL_HEADER_H / 2);
    CHECK(s_drawn_ship.player_id == 2, "header < id=%d", s_drawn_ship.player_id);
    tap(SPACESHIP_NEXT_X + 4, PANEL_HEADER_H / 2);
    CHECK(s_drawn_ship.player_id == 0, "back to own id=%d", s_drawn_ship.player_id);

    // Tap Launch -> opens question, does NOT launch yet.
    tap(SPACESHIP_LAUNCH_X + 10, PANEL_FOOTER_Y + 10);
    CHECK(s_drawn_asking && s_launch_calls == 0, "launch should ask first");

    // Tap Yes immediately during QUESTION_DELAY -> ignored!
    tap(DIPLO_YES_X + 20, DIPLO_YESNO_Y + 20);
    CHECK(s_drawn_asking && s_launch_calls == 0, "Yes accepted during QUESTION_DELAY");

    // B cancels the question without launching.
    step(KEY_B);
    CHECK(!s_drawn_asking && ui.mode == UI_SPACESHIP && s_launch_calls == 0, "B should cancel question");

    // Open question, wait past delay, verify No cancels.
    tap(SPACESHIP_LAUNCH_X + 10, PANEL_FOOTER_Y + 10);
    for (int i = 0; i < 22; i++) step(0);
    tap(DIPLO_NO_X + 20, DIPLO_YESNO_Y + 20);
    CHECK(!s_drawn_asking && s_launch_calls == 0, "No should cancel launch");

    // Open question, lose capital before confirming -> Yes sends nothing.
    tap(SPACESHIP_LAUNCH_X + 10, PANEL_FOOTER_Y + 10);
    s_ships[0].can_launch = false;
    panel_refresh();
    panel_draw_bottom();
    CHECK(!s_drawn_asking, "question should close when ship can no longer launch");

    // Open question, wait past delay, Yes launches!
    s_ships[0].can_launch = true;
    panel_refresh();
    tap(SPACESHIP_LAUNCH_X + 10, PANEL_FOOTER_Y + 10);
    for (int i = 0; i < 22; i++) step(0);
    tap(DIPLO_YES_X + 20, DIPLO_YESNO_Y + 20);
    CHECK(!s_drawn_asking && s_launch_calls == 1, "Yes should launch: ask=%d calls=%d", s_drawn_asking, s_launch_calls);

    // Close / B returns to UI_SCORES.
    tap(SPACESHIP_CLOSE_X + 20, PANEL_FOOTER_Y + 10);
    CHECK(ui.mode == UI_SCORES, "Close should return to UI_SCORES, got %d", ui.mode);
    tap(SCORES_SHIP_BTN_X + 8, PANEL_HEADER_H / 2);
    CHECK(ui.mode == UI_SPACESHIP, "reopen failed");
    step(KEY_B);
    CHECK(ui.mode == UI_SCORES, "B should return to UI_SCORES, got %d", ui.mode);

    printf("spaceship: %d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
