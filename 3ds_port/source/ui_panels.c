#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "game_loop.h"
#include "options.h"
#include "render.h"
#include "render_iso.h"
#include "ui_anim.h"
#include "view.h"

static uint32_t s_panel_open_frame = 0;

// Each panel has its own section below: its data, saved by refresh() for
// drawing, and its functions. PANELS at the end ties them together. The
// rectangles that touch() tests are the ones render.c draws, from render.h.

#define MAX_BUILD_OPTIONS    200 // classic has < 90 improvements and ~50 units
#define MAX_TECH_OPTIONS     100 // classic has < 90 techs
#define MAX_TECH_TREE_NODES  100
#define MAX_GOV_OPTIONS      16
#define MAX_WORKLIST_ENTRIES 64 // MAX_LEN_WORKLIST in common/worklist.h
#define MAX_DIPL_PLAYERS     32
#define GOLD_OFFER           50 // there is no number entry

static CivInfo s_civ; // shared by the research, rates and government panels

int clamp_scroll(int scroll, int n, int visible)
{
    int max = n > visible ? n - visible : 0;
    return scroll < 0 ? 0 : scroll > max ? max : scroll;
}

int hit_test_scroll_list(int py, int scroll, int n)
{
    int rel_y = py - PANEL_LIST_Y;
    if (rel_y < 0 || rel_y >= PANEL_ROW_H * PANEL_ROWS_VISIBLE) {
        return -1;
    }
    int row = scroll + rel_y / PANEL_ROW_H;
    return row < n ? row : -1;
}

static void close_panel(void)
{
    ui.mode = UI_MAP;
}

static void list_keys(u32 kDown)
{
    if (kDown & KEY_DUP)   ui.scroll--;
    if (kDown & KEY_DDOWN) ui.scroll++;
    if (kDown & KEY_B) close_panel();
}

// --- City -------------------------------------------------------------------
static int           s_city_id = -1;
static int           s_garrison_sel = 0; // the unit in the city that Y takes out
static bool          s_queue_mode = false; // taps add to the worklist
static CityInfo      s_city;
static BuildOption   s_build[MAX_BUILD_OPTIONS];
static int           s_build_count = 0;
static WorklistEntry s_worklist[MAX_WORKLIST_ENTRIES];
static int           s_worklist_count = 0;

void open_city(int city_id)
{
    ui.mode = UI_CITY;
    ui.scroll = 0;
    s_panel_open_frame = ui_anim_frame();
    s_city_id = city_id;
    s_garrison_sel = 0;
    s_queue_mode = false;
}

static void city_keys(u32 kDown)
{
    list_keys(kDown);
    int n = s_city.garrison_count;
    if (ui.mode != UI_CITY || n <= 0) {
        return;
    }
    if (kDown & KEY_L) s_garrison_sel = (s_garrison_sel - 1 + n) % n;
    if (kDown & KEY_R) s_garrison_sel = (s_garrison_sel + 1) % n;

    // Y selects the highlighted unit on the map. Tapping the city's tile can't,
    // because that opens the city.
    if ((kDown & KEY_Y) && s_garrison_sel >= 0 && s_garrison_sel < n) {
        ui.unit_id = s_city.garrison_ids[s_garrison_sel]; // map_refresh() finds its tile
        close_panel();
    }
}

static void city_touch(int px, int py)
{
    if (px >= CITY_TOGGLE_X && px < CITY_TOGGLE_X + CITY_TOGGLE_W
        && py >= CITY_TOGGLE_Y && py < CITY_TOGGLE_Y + CITY_TOGGLE_H) {
        s_queue_mode = !s_queue_mode;
    } else if (py >= PANEL_FOOTER_Y) {
        if (px >= 160) {
            close_panel();
        } else if (s_city.can_buy) {
            freeciv_request_city_buy(s_city_id);
        }
    } else if (px < CITY_WORKLIST_COL_X) {
        int row = hit_test_scroll_list(py, ui.scroll, s_build_count);
        if (row >= 0 && s_queue_mode) {
            freeciv_request_city_worklist_append(s_city_id, s_build[row].kind, s_build[row].value);
        } else if (row >= 0) {
            freeciv_request_city_production(s_city_id, s_build[row].kind, s_build[row].value);
        }
    } else {
        int row = hit_test_scroll_list(py, 0, s_worklist_count); // doesn't scroll
        if (row >= 0) freeciv_request_city_worklist_remove(s_city_id, row);
    }
}

static void city_refresh(void)
{
    // By id every time: the city can be captured or destroyed while it is open.
    get_city_info(s_city_id, &s_city);
    if (!s_city.valid) {
        close_panel();
        return;
    }
    s_build_count = get_city_buildables(s_city_id, s_build, MAX_BUILD_OPTIONS);
    ui.scroll = clamp_scroll(ui.scroll, s_build_count, PANEL_ROWS_VISIBLE);
    s_worklist_count = get_city_worklist(s_city_id, s_worklist, MAX_WORKLIST_ENTRIES);
    if (s_city.garrison_count == 0) {
        s_garrison_sel = 0;
    } else if (s_garrison_sel >= s_city.garrison_count) {
        s_garrison_sel = s_city.garrison_count - 1;
    }
}

static void city_draw_top(void)
{
    render_city_top(&s_city, s_garrison_sel);
}

static void city_draw_bottom(void)
{
    render_city_panel(&s_city, s_build, s_build_count, ui.scroll,
                      s_worklist, s_worklist_count, s_queue_mode);
}

// --- Research ---------------------------------------------------------------
static bool       s_tree_view = false; // the tech tree instead of the list
static TechOption s_techs[MAX_TECH_OPTIONS];
static int        s_tech_count = 0;
static TechNode   s_tree[MAX_TECH_TREE_NODES];
static int        s_tree_count = 0;

static void research_keys(u32 kDown)
{
    list_keys(kDown);
    if (ui.mode == UI_RESEARCH && (kDown & KEY_Y)) {
        s_tree_view = !s_tree_view;
        ui.scroll = 0; // counts tiers in the tree and techs in the list
    }
}

static void research_touch(int px, int py)
{
    if (s_tree_view) {
        int i = techtree_hit_test(s_tree, s_tree_count, ui.scroll, px, py);
        if (i >= 0 && s_tree[i].state == 1) { // TECH_PREREQS_KNOWN
            freeciv_request_set_research(s_tree[i].tech);
        } else if (i < 0 && py >= PANEL_FOOTER_Y) {
            close_panel();
        }
        return;
    }
    int row = hit_test_scroll_list(py, ui.scroll, s_tech_count);
    if (row >= 0) {
        freeciv_request_set_research(s_techs[row].tech);
    } else if (py >= PANEL_FOOTER_Y) {
        close_panel();
    }
}

static void research_refresh(void)
{
    get_civ_info(&s_civ);
    int rows;
    if (s_tree_view) {
        s_tree_count = get_tech_tree(s_tree, MAX_TECH_TREE_NODES);
        rows = 0; // one per tier; the nodes are sorted by tier
        for (int i = 0; i < s_tree_count; i++) {
            if (i == 0 || s_tree[i].tier != s_tree[i - 1].tier) rows++;
        }
    } else {
        s_tech_count = get_researchable(s_techs, MAX_TECH_OPTIONS);
        rows = s_tech_count;
    }
    ui.scroll = clamp_scroll(ui.scroll, rows, PANEL_ROWS_VISIBLE);
}

static void research_draw_top(void)
{
    render_civ_top(&s_civ, "Research");
}

static void research_draw_bottom(void)
{
    if (s_tree_view) {
        render_tech_tree_panel(s_tree, s_tree_count, ui.scroll);
    } else {
        render_research_panel(s_techs, s_tech_count, ui.scroll);
    }
}

// --- Tax rates --------------------------------------------------------------
static void rates_keys(u32 kDown)
{
    if (kDown & KEY_B) close_panel();
}

// Science takes up the difference, so the three always add up to 100. Does
// nothing if a rate would leave [0, max_rate].
static void adjust_rate(bool is_tax, int delta)
{
    int tax = s_civ.tax, lux = s_civ.lux, sci = s_civ.sci - delta;
    int *rate = is_tax ? &tax : &lux;
    *rate += delta;
    if (*rate < 0 || *rate > s_civ.max_rate || sci < 0 || sci > s_civ.max_rate) {
        return;
    }
    freeciv_request_set_rates(tax, lux, sci);
}

static void rates_touch(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        close_panel();
        return;
    }
    bool tax = py >= RATES_TAX_Y && py < RATES_TAX_Y + RATES_ROW_TOUCH_H;
    bool lux = py >= RATES_LUX_Y && py < RATES_LUX_Y + RATES_ROW_TOUCH_H;
    if (!tax && !lux) {
        return;
    }
    if (px >= RATES_BTN_MINUS_X && px < RATES_BTN_MINUS_X + RATES_BTN_W) {
        adjust_rate(tax, -10);
    } else if (px >= RATES_BTN_PLUS_X && px < RATES_BTN_PLUS_X + RATES_BTN_W) {
        adjust_rate(tax, 10);
    }
}

static void rates_refresh(void)
{
    get_civ_info(&s_civ);
}

static void rates_draw_top(void)
{
    render_civ_top(&s_civ, "Tax & Science");
}

static void rates_draw_bottom(void)
{
    render_rates_panel(&s_civ);
}

// --- Government -------------------------------------------------------------
static GovOption s_govs[MAX_GOV_OPTIONS];
static int       s_gov_count = 0;

static void government_touch(int px, int py)
{
    int row = hit_test_scroll_list(py, ui.scroll, s_gov_count);
    if (row >= 0) {
        if (s_govs[row].available) freeciv_request_set_government(s_govs[row].gov_id);
    } else if (py >= PANEL_FOOTER_Y) {
        close_panel();
    }
}

static void government_refresh(void)
{
    get_civ_info(&s_civ);
    s_gov_count = get_governments(s_govs, MAX_GOV_OPTIONS);
    ui.scroll = clamp_scroll(ui.scroll, s_gov_count, PANEL_ROWS_VISIBLE);
}

static void government_draw_top(void)
{
    render_civ_top(&s_civ, "Government");
}

static void government_draw_bottom(void)
{
    render_government_panel(s_govs, s_gov_count, ui.scroll, s_civ.government_id);
}

// --- Diplomacy --------------------------------------------------------------
// Three stages: pick a player (1), then edit the treaty with them (2), then
// answer the question whether to end the state with them (3). Leaving
// stage 2 always cancels the meeting, because there is no way to resume one.
static int          s_dipl_stage = 1;
static PlayerOption s_players[MAX_DIPL_PLAYERS];
static int          s_player_count = 0;
static int          s_other_id = -1;
static char         s_other_name[48] = "";
static DiploInfo    s_treaty;
static DiploState   s_state;
// The step the question asks about: DiploState.cancel_state when it opened.
// -1 before any question.
static int          s_question_to = -1;
// The meeting only starts once the server has handled the request, so an
// inactive meeting means "over" only after it has been active.
static bool         s_meeting_seen = false;

static void diplomacy_keys(u32 kDown)
{
    if (s_dipl_stage == 3) { // the question: B is No, and the meeting stays
        if (kDown & KEY_B) s_dipl_stage = 2;
        return;
    }
    if ((kDown & KEY_B) && s_dipl_stage == 2) freeciv_request_diplomacy_cancel(s_other_id);
    list_keys(kDown);
}

static void diplomacy_touch_players(int py)
{
    int row = hit_test_scroll_list(py, ui.scroll, s_player_count);
    if (row >= 0) {
        s_other_id = s_players[row].player_id;
        snprintf(s_other_name, sizeof(s_other_name), "%s", s_players[row].name);
        freeciv_request_diplomacy_init(s_other_id);
        s_dipl_stage = 2;
        s_meeting_seen = false;
    } else if (py >= PANEL_FOOTER_Y) {
        close_panel();
    }
}

static void diplomacy_touch_treaty(int px, int py)
{
    if (px >= DIPLO_CANCEL_BTN_X && px < DIPLO_CANCEL_BTN_X + DIPLO_CANCEL_BTN_W
        && py >= DIPLO_CANCEL_BTN_Y && py < DIPLO_CANCEL_BTN_Y + DIPLO_CANCEL_BTN_H) {
        // A grey button does nothing: the top screen says why it is grey.
        if (s_state.cancel == CANCEL_ALLOWED) {
            s_question_to = s_state.cancel_state;
            s_dipl_stage = 3;
        }
        return;
    }
    static const struct { int type, value; } CLAUSES[] = { // in button order
        { DIPLO_CLAUSE_PEACE, 0 }, { DIPLO_CLAUSE_CEASEFIRE, 0 },
        { DIPLO_CLAUSE_EMBASSY, 0 }, { DIPLO_CLAUSE_GOLD, GOLD_OFFER },
    };
    if (py >= DIPLO_ADDCLAUSE_Y && py < DIPLO_ADDCLAUSE_Y + DIPLO_ADDCLAUSE_H) {
        int slot_w = DIPLO_ADDCLAUSE_BTN_W + DIPLO_ADDCLAUSE_GAP;
        int i = px / slot_w;
        if (i < 4 && px % slot_w < DIPLO_ADDCLAUSE_BTN_W) {
            freeciv_request_diplomacy_add_clause(s_other_id, CLAUSES[i].type, CLAUSES[i].value);
        }
    } else if (py >= PANEL_FOOTER_Y) {
        if (px < DIPLO_FOOTER_SPLIT1) {
            freeciv_request_diplomacy_accept(s_other_id);
            return;
        }
        freeciv_request_diplomacy_cancel(s_other_id);
        if (px < DIPLO_FOOTER_SPLIT2) { // Cancel: back to the players
            s_dipl_stage = 1;
            ui.scroll = 0;
        } else {
            close_panel();
        }
    } else {
        int row = hit_test_scroll_list(py, 0, s_treaty.clause_count); // doesn't scroll
        if (row >= 0) {
            freeciv_request_diplomacy_remove_clause(s_other_id, s_treaty.clauses[row].type,
                                                    s_treaty.clauses[row].value);
        }
    }
}

// Frames in which a new question takes no answer. The row that opened it can lie
// under the Yes button, so a double tap would confirm.
#define QUESTION_DELAY 20
static int s_question_wait = 0;

// Returns 1 for Yes, -1 for No, 0 outside both buttons.
static int hit_test_yesno(int px, int py)
{
    if (py < DIPLO_YESNO_Y || py >= DIPLO_YESNO_Y + DIPLO_YESNO_H) {
        return 0;
    }
    if (px >= DIPLO_YES_X && px < DIPLO_YES_X + DIPLO_YESNO_W) return 1;
    if (px >= DIPLO_NO_X && px < DIPLO_NO_X + DIPLO_YESNO_W)   return -1;
    return 0;
}

// Yes sends the step only if the engine still gives the step the question
// named. The state is read again, because it may have changed since the
// question was drawn. Anything else goes back to stage 2 and sends nothing.
static void diplomacy_touch_question(int px, int py)
{
    int hit = hit_test_yesno(px, py);
    if (hit < 0) {
        s_dipl_stage = 2;
    } else if (hit > 0) {
        get_diplo_state(s_other_id, &s_state);
        if (s_state.cancel == CANCEL_ALLOWED && s_state.cancel_state == s_question_to) {
            freeciv_request_diplomacy_cancel_pact(s_other_id);
            close_panel();
        } else {
            s_dipl_stage = 2;
        }
    }
}

static void diplomacy_touch(int px, int py)
{
    if (s_dipl_stage == 1) {
        diplomacy_touch_players(py);
    } else if (s_dipl_stage == 3) {
        diplomacy_touch_question(px, py);
    } else {
        diplomacy_touch_treaty(px, py);
    }
}

static void diplomacy_refresh(void)
{
    if (s_dipl_stage == 1) {
        s_player_count = get_other_players(s_players, MAX_DIPL_PLAYERS);
        ui.scroll = clamp_scroll(ui.scroll, s_player_count, PANEL_ROWS_VISIBLE);
        return;
    }
    get_diplo_info(s_other_id, &s_treaty);
    get_diplo_state(s_other_id, &s_state);
    if (s_dipl_stage == 3) {
        // The question stays while the engine gives the same step. A meeting
        // that ends meanwhile doesn't matter: a cancel needs no meeting.
        if (s_state.cancel != CANCEL_ALLOWED || s_state.cancel_state != s_question_to) {
            s_dipl_stage = 2;
        }
        return;
    }
    if (s_treaty.active) {
        s_meeting_seen = true;
    } else if (s_meeting_seen) {
        close_panel(); // agreed, or cancelled by the other side
    }
}

static void diplomacy_draw_top(void)
{
    render_diplomacy_top(s_dipl_stage, s_other_name, &s_treaty, &s_state);
}

static void diplomacy_draw_bottom(void)
{
    render_diplomacy_panel(s_dipl_stage, s_other_name, s_players, s_player_count, ui.scroll,
                           &s_treaty, &s_state);
}

// --- Messages ---------------------------------------------------------------
static MessageLine s_messages[MESSAGE_LOG_LINES];
static int         s_message_count = 0;

static void messages_keys(u32 kDown)
{
    u32 kRepeat = hidKeysDownRepeat();
    if (kRepeat & KEY_DUP)   ui.scroll--;
    if (kRepeat & KEY_DDOWN) ui.scroll++;
    if (kDown & KEY_L) ui.scroll -= MESSAGES_ROWS_VISIBLE;
    if (kDown & KEY_R) ui.scroll += MESSAGES_ROWS_VISIBLE;
    if (kDown & KEY_B) close_panel();
}

static void messages_touch(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        close_panel();
    } else if (px >= MESSAGES_BTN_X && px < MESSAGES_BTN_X + MESSAGES_BTN_W) {
        if (py >= MESSAGES_OLDER_Y && py < MESSAGES_OLDER_Y + MESSAGES_BTN_H) {
            ui.scroll -= MESSAGES_ROWS_VISIBLE;
        } else if (py >= MESSAGES_NEWER_Y && py < MESSAGES_NEWER_Y + MESSAGES_BTN_H) {
            ui.scroll += MESSAGES_ROWS_VISIBLE;
        } else if (py >= MESSAGES_SCORES_Y && py < MESSAGES_SCORES_Y + MESSAGES_BTN_H) {
            open_panel(UI_SCORES);
        }
    }
}

static void messages_refresh(void)
{
    s_message_count = get_message_lines(s_messages, MESSAGE_LOG_LINES);
    ui.scroll = clamp_scroll(ui.scroll, s_message_count, MESSAGES_ROWS_VISIBLE);
}

static void messages_draw_top(void)
{
    render_messages_top(s_messages, s_message_count, ui.scroll);
}

static void messages_draw_bottom(void)
{
    render_messages_panel(s_message_count, ui.scroll);
}

// --- Options ----------------------------------------------------------------
// One entry for each option. A new option is one more entry in OPTION_ROWS.
typedef struct {
    void (*label)(char *out, size_t n);
    bool (*available)(void); // false: drawn grey, and a tap does nothing
    void (*tap)(void);
} OptionRow;

// False in the start menu: there is no camera, and no tile to keep in view.
static bool s_options_in_game = false;

static void view_label(char *out, size_t n)
{
    snprintf(out, n, "Map view: %s%s", g_options.iso_view ? "Isometric" : "Overhead",
             render_iso_ready() ? "" : " (sprites missing)");
}

static bool view_available(void)
{
    return render_iso_ready();
}

static void save_options(void)
{
    if (!options_save()) {
        printf("Options: could not write the options file\n");
        fflush(stdout);
    }
}

static void view_tap(void)
{
    ViewMode next = g_options.iso_view ? VIEW_OVERHEAD : VIEW_ISO;
    int tile_x = 0, tile_y = 0;
    if (s_options_in_game) {
        // The new view draws the map in another way. Keep the tile that is
        // in the middle of the screen in the middle.
        view_world_to_tile(ui.cam_x + 160, ui.cam_y + 120, &tile_x, &tile_y);
    }
    g_options.iso_view = !g_options.iso_view;
    g_view = next;
    if (s_options_in_game) {
        view_center_camera(tile_x, tile_y, &ui.cam_x, &ui.cam_y);
    }
    save_options();
}

static void dpad_label(char *out, size_t n)
{
    snprintf(out, n, "D-Pad: %s", g_options.dpad_by_map ? "Map (up is north)"
                                                        : "Screen (up is straight up)");
}

// The overhead view isn't turned, so there is nothing to choose in it.
static bool dpad_available(void)
{
    return g_view == VIEW_ISO;
}

static void dpad_tap(void)
{
    g_options.dpad_by_map = !g_options.dpad_by_map;
    save_options();
}

static bool s_options_ask = false; // asking whether to leave the game

static void menu_label(char *out, size_t n)
{
    snprintf(out, n, "Go to the main menu");
}

static bool always(void)
{
    return true;
}

static void menu_tap(void)
{
    s_options_ask = true;
    s_question_wait = QUESTION_DELAY;
}

static void anim_label(char *out, size_t n)
{
    snprintf(out, n, "Animations: %s", g_options.anim_on ? "On" : "Off");
}

static void anim_tap(void)
{
    g_options.anim_on = !g_options.anim_on;
    save_options();
}

static const OptionRow OPTION_ROWS[] = {
    { view_label, view_available, view_tap },
    { dpad_label, dpad_available, dpad_tap },
    { anim_label, always, anim_tap },
    { menu_label, always, menu_tap }, // last: not in the start menu itself
};
#define OPTION_ROW_COUNT ((int)(sizeof(OPTION_ROWS) / sizeof(OPTION_ROWS[0])))

static int option_rows(void)
{
    return s_options_in_game ? OPTION_ROW_COUNT : OPTION_ROW_COUNT - 1;
}

void panel_open_options(bool in_game)
{
    ui.mode = UI_OPTIONS;
    ui.scroll = 0;
    s_panel_open_frame = ui_anim_frame();
    s_options_in_game = in_game;
    s_options_ask = false;
}

static void options_keys(u32 kDown)
{
    if (!(kDown & KEY_B)) return;
    if (s_options_ask) {
        s_options_ask = false;
    } else {
        close_panel();
    }
}

static void options_touch(int px, int py)
{
    if (s_options_ask) {
        if (s_question_wait > 0) return;
        int hit = hit_test_yesno(px, py);
        if (hit > 0) ui.leave = true;
        if (hit < 0) s_options_ask = false;
        return;
    }
    if (py >= PANEL_FOOTER_Y) {
        close_panel();
        return;
    }
    int row = hit_test_scroll_list(py, 0, option_rows());
    if (row >= 0 && OPTION_ROWS[row].available()) {
        OPTION_ROWS[row].tap();
    }
}

static void options_refresh(void)
{
    // Nothing here comes from the game, so the start menu can use the panel.
    if (s_question_wait > 0) s_question_wait--;
}

static void options_draw_top(void)
{
    render_options_top();
}

static void options_draw_bottom(void)
{
    if (s_options_ask) {
        render_unit_menu_ask("Leave this game?", "You can load the autosave of this turn later.");
        return;
    }
    OptionLine lines[OPTION_ROW_COUNT];
    for (int i = 0; i < option_rows(); i++) {
        OPTION_ROWS[i].label(lines[i].text, sizeof(lines[i].text));
        lines[i].available = OPTION_ROWS[i].available();
    }
    render_options_panel(lines, option_rows());
}

// --- Unit menu --------------------------------------------------------------
static int          s_menu_unit_id = -1;
static int          s_menu_x = -1, s_menu_y = -1;
static bool         s_menu_from_request = false;
static UnitMenuItem s_menu_items[MAX_UNIT_MENU];
static int          s_menu_count = 0;
static int          s_menu_sel = 0;
static bool         s_menu_ask = false;
static bool         s_menu_ask_direct = false; // opened directly by Y on the map
static bool         s_menu_ask_disband = false;
static UnitMenuItem s_menu_ask_item;
static char         s_menu_unit_name[48] = "";
static char         s_menu_header[100] = "";

static bool same_menu_item(const UnitMenuItem *a, const UnitMenuItem *b)
{
    return a->command == b->command && a->target == b->target
           && a->sub_target == b->sub_target && a->x == b->x && a->y == b->y
           && a->confirm == b->confirm && strcmp(a->text, b->text) == 0;
}

static int find_menu_item(const UnitMenuItem *needle, const UnitMenuItem *list, int n)
{
    for (int i = 0; i < n; i++) {
        if (same_menu_item(needle, &list[i])) return i;
    }
    return -1;
}

// On the unit's own tile, game_loop.h places Disband last with confirm set.
static bool is_disband_row(int idx, int n)
{
    return !s_menu_from_request && n > 0 && idx == n - 1 && s_menu_items[idx].confirm;
}

static void unit_name_on(int unit_id, int x, int y, char *out, size_t outsz)
{
    TileInfo info;
    get_tile_info(x, y, &info);
    tile_info_show_unit(&info, x, y, unit_id);
    snprintf(out, outsz, "%s", info.unit_name[0] ? info.unit_name : "Unit");
}

static void unit_menu_load_names(void)
{
    int ux, uy;
    if (find_unit_tile_by_id(s_menu_unit_id, &ux, &uy)) {
        unit_name_on(s_menu_unit_id, ux, uy, s_menu_unit_name, sizeof(s_menu_unit_name));
    } else {
        snprintf(s_menu_unit_name, sizeof(s_menu_unit_name), "Unit");
    }
    if (!s_menu_from_request) {
        snprintf(s_menu_header, sizeof(s_menu_header), "%s", s_menu_unit_name);
        return;
    }
    TileInfo tinfo;
    TileDetails tdet;
    get_tile_info(s_menu_x, s_menu_y, &tinfo);
    get_tile_details(s_menu_x, s_menu_y, &tdet);
    if (tinfo.city_owner >= 0 && tinfo.city_name[0]) {
        snprintf(s_menu_header, sizeof(s_menu_header), "%s: %s",
                 s_menu_unit_name, tinfo.city_name);
    } else if (tdet.explored && tdet.terrain[0]) {
        snprintf(s_menu_header, sizeof(s_menu_header), "%s: %s",
                 s_menu_unit_name, tdet.terrain);
    } else {
        snprintf(s_menu_header, sizeof(s_menu_header), "%s", s_menu_unit_name);
    }
}

static void unit_menu_keep_sel_visible(void)
{
    if (s_menu_sel < ui.scroll) {
        ui.scroll = s_menu_sel;
    } else if (s_menu_sel >= ui.scroll + PANEL_ROWS_VISIBLE) {
        ui.scroll = s_menu_sel - PANEL_ROWS_VISIBLE + 1;
    }
    ui.scroll = clamp_scroll(ui.scroll, s_menu_count, PANEL_ROWS_VISIBLE);
}

static void unit_menu_leave_question(void)
{
    if (s_menu_ask_direct) {
        close_panel();
    } else {
        s_menu_ask = false;
    }
}

static void unit_menu_choose_row(int row, const UnitMenuItem *items, int count)
{
    if (row < 0 || row >= count) {
        return;
    }
    const UnitMenuItem *item = &items[row];
    if (item->confirm) {
        s_menu_ask = true;
        s_question_wait = QUESTION_DELAY;
        s_menu_ask_direct = false;
        s_menu_ask_item = *item;
        s_menu_ask_disband = !s_menu_from_request && row == count - 1;
        return;
    }
    freeciv_request_unit_menu(s_menu_unit_id, item);
    close_panel();
}

void open_unit_menu(int unit_id, int x, int y, bool from_request)
{
    UnitMenuItem items[MAX_UNIT_MENU];
    int n = get_unit_menu(unit_id, x, y, items, MAX_UNIT_MENU);
    if (!from_request) {
        if (n <= 0 || (n == 1 && items[0].confirm)) {
            char name[48], msg[40];
            unit_name_on(unit_id, x, y, name, sizeof(name));
            snprintf(msg, sizeof(msg), "%.19s: nothing to do here", name);
            map_toast(msg);
            return;
        }
    } else if (n <= 0) {
        return;
    }

    ui.mode = UI_UNIT_MENU;
    ui.scroll = 0;
    s_panel_open_frame = ui_anim_frame();
    s_menu_unit_id = unit_id;
    s_menu_x = x;
    s_menu_y = y;
    s_menu_from_request = from_request;
    s_menu_count = n;
    memcpy(s_menu_items, items, (size_t)n * sizeof(items[0]));
    s_menu_sel = 0;
    s_menu_ask = false;
    s_menu_ask_direct = false;
    s_menu_ask_disband = false;
    unit_menu_load_names();
}

void open_unit_disband(int unit_id, int x, int y)
{
    UnitMenuItem items[MAX_UNIT_MENU];
    int n = get_unit_menu(unit_id, x, y, items, MAX_UNIT_MENU);
    if (n <= 0 || !items[n - 1].confirm) {
        char name[48], msg[40];
        unit_name_on(unit_id, x, y, name, sizeof(name));
        snprintf(msg, sizeof(msg), "%.23s: cannot disband", name);
        map_toast(msg);
        return;
    }

    ui.mode = UI_UNIT_MENU;
    ui.scroll = 0;
    s_panel_open_frame = ui_anim_frame();
    s_menu_unit_id = unit_id;
    s_menu_x = x;
    s_menu_y = y;
    s_menu_from_request = false;
    s_menu_count = n;
    memcpy(s_menu_items, items, (size_t)n * sizeof(items[0]));
    s_menu_sel = n - 1;
    s_menu_ask = true;
    s_question_wait = QUESTION_DELAY;
    s_menu_ask_direct = true;
    s_menu_ask_disband = true;
    s_menu_ask_item = items[n - 1];
    unit_menu_load_names();
}

static void unit_menu_keys(u32 kDown)
{
    if (s_menu_ask) {
        if (kDown & KEY_B) unit_menu_leave_question();
        return;
    }
    if (kDown & KEY_B) {
        close_panel();
        return;
    }
    if (kDown & KEY_DUP) {
        if (s_menu_sel > 0) s_menu_sel--;
        unit_menu_keep_sel_visible();
    }
    if (kDown & KEY_DDOWN) {
        if (s_menu_sel + 1 < s_menu_count) s_menu_sel++;
        unit_menu_keep_sel_visible();
    }
    if (kDown & (KEY_X | KEY_A)) {
        unit_menu_choose_row(s_menu_sel, s_menu_items, s_menu_count);
    }
}

static void unit_menu_touch_question(int px, int py)
{
    if (s_question_wait > 0) return;
    int hit = hit_test_yesno(px, py);
    if (hit < 0) {
        unit_menu_leave_question();
    } else if (hit > 0) {
        // Re-read the list: never send a row that vanished since refresh.
        UnitMenuItem fresh[MAX_UNIT_MENU];
        int n = get_unit_menu(s_menu_unit_id, s_menu_x, s_menu_y, fresh, MAX_UNIT_MENU);
        int idx = find_menu_item(&s_menu_ask_item, fresh, n);
        if (idx >= 0) {
            freeciv_request_unit_menu(s_menu_unit_id, &fresh[idx]);
            close_panel();
        } else {
            unit_menu_leave_question();
        }
    }
}

static void unit_menu_touch(int px, int py)
{
    if (s_menu_ask) {
        unit_menu_touch_question(px, py);
        return;
    }
    int row = hit_test_scroll_list(py, ui.scroll, s_menu_count);
    if (row >= 0) {
        // Check against fresh state before acting on or asking about the row.
        UnitMenuItem target = s_menu_items[row];
        UnitMenuItem fresh[MAX_UNIT_MENU];
        int n = get_unit_menu(s_menu_unit_id, s_menu_x, s_menu_y, fresh, MAX_UNIT_MENU);
        int idx = find_menu_item(&target, fresh, n);
        if (idx >= 0) {
            s_menu_count = n;
            memcpy(s_menu_items, fresh, (size_t)n * sizeof(fresh[0]));
            s_menu_sel = idx;
            unit_menu_choose_row(idx, s_menu_items, s_menu_count);
        }
    } else if (py >= PANEL_FOOTER_Y) {
        close_panel();
    }
}

static void unit_menu_refresh(void)
{
    if (s_question_wait > 0) s_question_wait--;
    int ux, uy;
    if (!find_unit_tile_by_id(s_menu_unit_id, &ux, &uy)) {
        close_panel();
        return;
    }
    UnitMenuItem prev_sel;
    bool have_prev_sel = s_menu_sel >= 0 && s_menu_sel < s_menu_count;
    if (have_prev_sel) prev_sel = s_menu_items[s_menu_sel];

    s_menu_count = get_unit_menu(s_menu_unit_id, s_menu_x, s_menu_y, s_menu_items, MAX_UNIT_MENU);
    if (s_menu_count <= 0) {
        close_panel();
        return;
    }

    if (have_prev_sel) {
        int found = find_menu_item(&prev_sel, s_menu_items, s_menu_count);
        if (found >= 0) s_menu_sel = found;
    }
    if (s_menu_sel >= s_menu_count) s_menu_sel = s_menu_count - 1;
    if (s_menu_sel < 0) s_menu_sel = 0;
    unit_menu_keep_sel_visible();

    if (s_menu_ask) {
        int idx = find_menu_item(&s_menu_ask_item, s_menu_items, s_menu_count);
        if (idx >= 0) {
            s_menu_ask_item = s_menu_items[idx];
            s_menu_ask_disband = is_disband_row(idx, s_menu_count);
        } else {
            unit_menu_leave_question();
        }
    }
    unit_menu_load_names();
}

static void unit_menu_draw_top(void)
{
    map_draw_top();
}

static void unit_menu_draw_bottom(void)
{
    if (s_menu_ask) {
        char question[80];
        if (s_menu_ask_disband) {
            snprintf(question, sizeof(question), "Disband %s?", s_menu_unit_name);
        } else {
            snprintf(question, sizeof(question), "%s?", s_menu_ask_item.text);
        }
        render_unit_menu_ask(question, s_menu_ask_item.note);
        return;
    }
    render_unit_menu_panel(s_menu_header, s_menu_items, s_menu_count, ui.scroll, s_menu_sel);
}

// --- Scores / Game End ------------------------------------------------------
static GameResult s_scores;

static void scores_keys(u32 kDown)
{
    if (kDown & KEY_B) close_panel();
}

static void scores_touch(int px, int py)
{
    if (py < PANEL_FOOTER_Y) return;
    bool over = s_scores.state == GAME_WON || s_scores.state == GAME_LOST;
    if (over && px < SCORES_MENU_W) {
        ui.leave = true; // nothing left to lose, so no question
    } else {
        close_panel();
    }
}

static void scores_refresh(void)
{
    get_game_result(&s_scores);
}

static void scores_draw_top(void)
{
    render_scores_top(&s_scores);
}

static void scores_draw_bottom(void)
{
    render_scores_panel(&s_scores);
}

// ----------------------------------------------------------------------------
typedef struct {
    void (*keys)(u32 kDown);
    void (*touch)(int px, int py);
    void (*refresh)(void);
    void (*draw_top)(void);
    void (*draw_bottom)(void);
} Panel;

static const Panel PANELS[] = {
    [UI_CITY]       = { city_keys, city_touch, city_refresh, city_draw_top, city_draw_bottom },
    [UI_RESEARCH]   = { research_keys, research_touch, research_refresh,
                        research_draw_top, research_draw_bottom },
    [UI_RATES]      = { rates_keys, rates_touch, rates_refresh, rates_draw_top, rates_draw_bottom },
    [UI_GOVERNMENT] = { list_keys, government_touch, government_refresh,
                        government_draw_top, government_draw_bottom },
    [UI_DIPLOMACY]  = { diplomacy_keys, diplomacy_touch, diplomacy_refresh,
                        diplomacy_draw_top, diplomacy_draw_bottom },
    [UI_MESSAGES]   = { messages_keys, messages_touch, messages_refresh,
                        messages_draw_top, messages_draw_bottom },
    [UI_OPTIONS]    = { options_keys, options_touch, options_refresh,
                        options_draw_top, options_draw_bottom },
    [UI_UNIT_MENU]  = { unit_menu_keys, unit_menu_touch, unit_menu_refresh,
                        unit_menu_draw_top, unit_menu_draw_bottom },
    [UI_SCORES]     = { scores_keys, scores_touch, scores_refresh,
                        scores_draw_top, scores_draw_bottom },
};

void open_panel(UiMode mode)
{
    ui.mode = mode;
    s_panel_open_frame = ui_anim_frame();
    // Messages open at the newest; refresh() brings this into range.
    ui.scroll = mode == UI_MESSAGES ? MESSAGE_LOG_LINES : 0;
    if (mode == UI_RESEARCH)  s_tree_view = false;
    if (mode == UI_DIPLOMACY) s_dipl_stage = 1;
}

void panel_keys(u32 kDown)
{
    PANELS[ui.mode].keys(kDown);
}

void panel_touch(void)
{
    touchPosition touch;
    hidTouchRead(&touch);
    PANELS[ui.mode].touch(touch.px, touch.py);
}

void panel_refresh(void)
{
    PANELS[ui.mode].refresh();
}

void panel_draw_top(void)
{
    PANELS[ui.mode].draw_top();
}

void panel_draw_bottom(void)
{
    float dx = ui_anim_slide_offset(s_panel_open_frame, UI_ANIM_PANEL_FRAMES,
                                    UI_ANIM_PANEL_SLIDE_PX, g_options.anim_on);
    float z = (ui.mode == UI_OPTIONS && !s_options_in_game) ? 0.7f : 0.0f;
    render_set_slide(dx, z);
    PANELS[ui.mode].draw_bottom();
    render_set_slide(0.0f, 0.0f);
}
