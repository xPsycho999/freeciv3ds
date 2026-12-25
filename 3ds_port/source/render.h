#ifndef RENDER_H
#define RENDER_H

#include <citro2d.h>
#include "advice.h"
#include "audio.h"
#include "game_loop.h"
#include "map_anim.h"
#include "newgame.h"

extern C2D_SpriteSheet g_spriteSheet;

// The colour of a player, by index. -1 gives neutral gray.
u32 owner_color(int idx);

// Must be called once after C2D_Prepare().
void render_init(void);
void render_deinit(void);
// The next map can have another size.
void render_forget_map(void);

// sel is the info for the currently selected tile (may be NULL if none selected).
// armed_unit_id is the unit D-Pad/B/X/Y currently act on, or -1 if none - the
// source of truth for the "Selected" hint, independent of which unit happens
// to be listed first at the tile (may differ, e.g. after the armed unit is
// consumed by an action but another of the player's units remains there).
// touch_px/touch_py is the last raw touch position (-1 if none) for debugging.
// tap is a MapTap: while the next map tap picks a tile, the control hint says so.
void render_top_screen(const TileInfo *sel, const HudInfo *hud, int sel_x, int sel_y, int armed_unit_id,
                       int touch_px, int touch_py, int tap, int cam_x, int cam_y);
// Redraws the last frame rendered by render_top_screen() without reading game state.
void render_top_screen_cached(void);

// sel_x/sel_y is the selected tile, or -1 for none.
// touch_px/touch_py draws a crosshair at the last raw touch point (-1 = none).
// goto_x/goto_y (or -1) is the armed unit's pending goto destination
// (get_unit_goto_tile()) - drawn as a target marker on top
// of the live map.
// armed_unit_id (or -1) is drawn on the selected tile in place of the top
// unit of its stack.
void render_bottom_screen(int cam_x, int cam_y, int sel_x, int sel_y, int armed_unit_id,
                          int touch_px, int touch_py, int goto_x, int goto_y);
// Redraws the last overhead map frame without reading game state.
void render_bottom_screen_cached(void);
bool render_bottom_has_cache(void);
// For map_anim.c: the visibility of a tile in that cache (0 if it is not there), and
// a change to it, so that a busy turn can move units on the cached map.
int render_bottom_probe(int x, int y);
void render_bottom_cache_edit(const MapEdit *e);

// Which headline render_processing_overlay() shows - the server-thread step
// that's making the app "busy" this frame. PROC_SAVING exists because an
// on-demand save is a normal busy step like any other and gets the
// same full overlay while it writes to the SD card - without this it would
// silently reuse PROC_TURN's "Processing turn..." wording, which is
// misleading for what's actually a save.
// PROC_LOADING makes a new game, PROC_OPENING reads a saved one.
typedef enum { PROC_LOADING, PROC_OPENING, PROC_SAVING, PROC_TURN } ProcessingReason;

// Drawn on both screens instead of the normal map/HUD while the server
// coroutine is busy (fc3ds_server_is_busy()) - touches no Freeciv game
// state, since that's unsafe to read mid-step.
void render_processing_overlay(int screen_w, int screen_h, ProcessingReason reason);
// Narrow status strip drawn over the cached map/scene while the server is busy.
// Delays UI_ANIM_STRIP_DELAY frames on turn/save when animate is true so short steps do not flash.
void render_busy_strip(int screen_w, int screen_h, ProcessingReason reason,
                       uint32_t busy_start, bool animate);
// Slides a turn banner (e.g. "Turn 27 - 2700 BC") over the bottom of the map, where
// render_busy_strip() was. It blocks nothing: touches go to the map.
void render_turn_banner(const char *text, uint32_t start_frame, bool animate);
// Sets horizontal slide offset and base z for the next panel draw call.
void render_set_slide(float dx, float z_base);
float render_slide_x(void);

// Small corner "..." badge drawn over an already-rendered modal panel while
// the server is busy - unlike render_processing_overlay(),
// this does not cover the panel, since the panel itself is only ever drawn
// from the last cached !busy snapshot and needs no fresh reads.
void render_busy_indicator(int screen_w);

// On-screen action bar (bottom-screen right edge, UI_MAP only) - reaches
// panels that have no dedicated shoulder-button shortcut left.
// L/R keep opening Research/Rates directly; this is the discoverable,
// touch-only path to the same panels plus future ones.
typedef enum {
    ACTIONBAR_RES,
    ACTIONBAR_TAX,
    ACTIONBAR_GOV,
    ACTIONBAR_DIP,
    ACTIONBAR_MSG,
    ACTIONBAR_SAV,
    ACTIONBAR_OPT,  // the options panel
    ACTIONBAR_GOTO, // only does something while a unit is armed
    ACTIONBAR_COUNT
} ActionBarButton;

// Eight buttons fill the 240px height: 8 * 25 + 7 * 4 = 228, from y=6 to 233.
// A taller button would not fit: 8 * 29 + 7 * 4 = 260.
#define ACTIONBAR_BTN_W    36
#define ACTIONBAR_BTN_H    25
#define ACTIONBAR_GAP      4
#define ACTIONBAR_X        (320 - ACTIONBAR_BTN_W)
#define ACTIONBAR_Y(i)     (6 + (i) * (ACTIONBAR_BTN_H + ACTIONBAR_GAP))

// Draws the action-bar buttons described above. Bottom screen, UI_MAP only.
void render_action_bar(void);

// Transient status banner (e.g. "Saved") drawn over the bottom-screen
// map/action-bar. Purely cosmetic - ui_map.c owns the
// on/off countdown and only calls this while it wants the banner visible.
void render_toast(const char *text);
void render_toast_at(const char *text, float y_offset);

// ---- City / research / rates modal panels (bottom-screen 320x240 logical
// space; touch space == render space, see UiMode in ui.h) ----
//
// Shared bottom-panel layout constants - ui_panels.c hit-tests touches against
// these same rects, so draw and hit-test never drift apart.
#define PANEL_HEADER_H     30
#define PANEL_LIST_Y       90
#define PANEL_ROW_H        20
#define PANEL_ROWS_VISIBLE 6
#define PANEL_FOOTER_Y     (PANEL_LIST_Y + PANEL_ROW_H * PANEL_ROWS_VISIBLE) // 210

// One already-formatted, already-scrolled-into-view row for draw_scroll_list()
// below. Callers slice their own [scroll, scroll+PANEL_ROWS_VISIBLE) window and
// pick per-row color (current/available/disabled) themselves - this only
// owns the layout math every bottom-panel list (build, research, government)
// was repeating identically.
typedef struct {
    char text[64];
    u32  color;
} ScrollRow;

// Shared text and rect helpers for render_city.c.
void render_clear_text(void);
void render_draw_text(float x, float y, float scale, u32 color, const char *str);
void render_draw_text_z(float x, float y, float z, float scale, u32 color, const char *str);
void render_draw_text_fit(float x, float y, float scale, float max_w, u32 color, const char *str);
void render_draw_hollow_rect(float x, float y, float w, float h, float thickness, u32 color);
void render_draw_overhead_terrain(TerrainType t, int draw_x, int draw_y, float z,
                                  const C2D_ImageTint *tint);

// Draws rows[0..count) at (x, PANEL_LIST_Y), one per PANEL_ROW_H, top to
// bottom. count must already be <= PANEL_ROWS_VISIBLE (the caller's slice).
// x lets a panel place more than one column of rows side by side (see the
// city panel's worklist column).
void draw_scroll_list(int x, const ScrollRow *rows, int count);

// Rates panel row/button rects (bottom screen).
#define RATES_TAX_Y        84
#define RATES_LUX_Y        124
#define RATES_SCI_Y         164
#define RATES_ROW_TOUCH_H  24
#define RATES_BTN_MINUS_X  200
#define RATES_BTN_PLUS_X   260
#define RATES_BTN_W        40

// City panel tab bar (shared by Build, Citizens, Buildings) and Citizens map.
#define CITY_TAB_Y            0
#define CITY_TAB_H            26
#define CITY_TAB_W(i)         ((i) == 2 ? 107 : 106)
#define CITY_TAB_X(i)         ((i) == 0 ? 0 : (i) == 1 ? 106 : 213)

// Build page controls: NOW/QUEUE toggle sits below the tabs and above the list.
#define CITY_WORKLIST_COL_X   200
#define CITY_TOGGLE_X         228
#define CITY_TOGGLE_Y         32
#define CITY_TOGGLE_W         84
#define CITY_TOGGLE_H         22

// Citizens page map viewport and specialist button strip.
#define CITY_MAP_Y            28
#define CITY_MAP_H            152
#define CITY_MAP_CX           160
#define CITY_MAP_CY_OVERHEAD  104
#define CITY_MAP_CY_ISO       110
#define CITY_SPEC_Y           182
#define CITY_SPEC_H           26

// Top-screen readout for the open city (mirrors render_top_screen's role).
// garrison_sel is the L/R-cycled highlighted index into
// info->garrison_ids/garrison_names; ignored if
// garrison_count == 0.
void render_city_top(const CityInfo *info, int garrison_sel);

// Bottom-screen city panel (Build tab): tab bar + NOW/QUEUE toggle + scrollable
// build list (rows [scroll, scroll+PANEL_ROWS_VISIBLE) of opts[0..n)) beside
// a worklist column (worklist[0..worklist_n), unscrolled, capped to
// PANEL_ROWS_VISIBLE) + Buy/Close footer.
void render_city_panel(const CityInfo *info, const BuildOption *opts, int n, int scroll,
                       const WorklistEntry *worklist, int worklist_n, bool queue_mode);

// Bottom-screen Citizens tab: city radius map in the current view (iso or
// overhead) with tile yields, worked highlight, dimmed held tiles, and
// tappable specialist buttons below.
void render_city_citizens_panel(const CityInfo *info, const CityTilesInfo *tiles,
                                const CitySpecialist *specs, int spec_n);

// Hit-test a tap on the Citizens map. Returns index into tiles->tiles[0..count)
// for a valid non-OFF tile, or -1.
int city_map_hit_test(const CityTilesInfo *tiles, int px, int py);

// Hit-test a tap on the specialist row. Returns index into 0..spec_n, or -1.
int city_spec_hit_test(int px, int py, int spec_n);

// Bottom-screen Buildings tab: scrollable list of buildings/wonders with
// upkeep and sell price (or grey with reason).
void render_city_buildings_panel(const CityInfo *info, const CityBuilding *list, int n, int scroll);

// Draws the Build / Citizens / Buildings tab strip at the top of the city panel.
void render_city_tabs(int active_page);

// Top-screen readout for the civ-level (research/rates) panels. title is
// the panel name shown in the header bar ("Research" / "Tax & Science").
void render_civ_top(const CivInfo *civ, const char *title);

// Bottom-screen research panel: scrollable researchable-tech list + Close.
// tree_view_available is shown as a footer hint ("Y: Tree View") - the flat
// list itself is the default view.
void render_research_panel(const TechOption *opts, int n, int scroll);

// Tiered tech-tree view - one row per tier (a consecutive
// run in nodes[], see TechNode's ordering contract), each tech in that row a
// small tappable box: bright = PREREQS_KNOWN (tappable), dim = KNOWN, grey =
// UNKNOWN (both non-tappable). No connecting lines. scroll counts
// tier-rows, not techs - a different unit from the flat list's scroll, so
// ui_panels.c resets it to 0 when toggling views.
#define TECHTREE_TIER_LABEL_W      28
#define TECHTREE_BOX_W             58
#define TECHTREE_BOX_GAP           2
// (320 - 8 left margin - TECHTREE_TIER_LABEL_W) / (BOX_W + GAP), floored.
#define TECHTREE_MAX_BOXES_PER_ROW 4
void render_tech_tree_panel(const TechNode *nodes, int n, int scroll);

// Hit-tests a bottom-screen tap against the tiered tech-tree view above.
// Returns the index into nodes[0..n) under (px, py), or -1 if the tap isn't
// over a box. Shares render_tech_tree_panel()'s exact row/box-layout walk
// (same source file, same constants) so draw and hit-test can't drift apart
// - the caller still must check nodes[idx].state == TECH_PREREQS_KNOWN
// before acting, same as the grey/non-tappable boxes being non-tappable.
int techtree_hit_test(const TechNode *nodes, int n, int scroll, int px, int py);

// Bottom-screen tax/luxury/science rates panel: +/- on tax and luxury,
// science shown as the auto-balanced remainder, + Close.
void render_rates_panel(const CivInfo *civ);

// Bottom-screen government panel: scrollable list of every government in
// the ruleset, current one marked, unavailable ones
// greyed/non-tappable, + Close.
void render_government_panel(const GovOption *opts, int n, int scroll, int current_gov_id);

// Message history. The lines go on the top screen, which is wide enough for
// them; the bottom screen has the paging buttons. lines[] is oldest first and
// scroll is the index of the first one shown.
#define MESSAGES_ROWS_VISIBLE 14
#define MESSAGES_BTN_X        55
#define MESSAGES_BTN_W        210
#define MESSAGES_BTN_H        36
#define MESSAGES_OLDER_Y      48
#define MESSAGES_NEWER_Y      96
#define MESSAGES_SCORES_Y     156
void render_messages_top(const MessageLine *lines, int n, int scroll);
void render_messages_panel(int n, int scroll);

// Rectangles of the diplomacy panel. The rest of it is in render_treaty.h.
// Footer is a 3-way Accept/Cancel/Close split instead of the usual 1-2
// buttons - x < DIPLO_FOOTER_SPLIT1 is Accept, between the splits is
// Cancel, >= DIPLO_FOOTER_SPLIT2 is Close.
#define DIPLO_FOOTER_SPLIT1   106
#define DIPLO_FOOTER_SPLIT2   213

// Stage 3 is the question "declare war?" with two big buttons. Its rectangles
// are low on the screen, far from the header button, so that a second tap on
// that button cannot answer Yes.
#define DIPLO_CANCEL_BTN_X 200 // the red header button of stage 2
#define DIPLO_CANCEL_BTN_Y 3
#define DIPLO_CANCEL_BTN_W 116
#define DIPLO_CANCEL_BTN_H 24
#define DIPLO_YESNO_Y      128
#define DIPLO_YESNO_H      72
#define DIPLO_YESNO_W      144
#define DIPLO_YES_X        8
#define DIPLO_NO_X         168

// ---- Between two people at one console (ui_hotseat.c) ----
// Must show nothing of the game but the turn and the name of the next person.
#define HANDOFF_BTN_X 40
#define HANDOFF_BTN_Y 90
#define HANDOFF_BTN_W 240
#define HANDOFF_BTN_H 80
void render_handoff_top(const HumanInfo *next, int turn, const char *fallen);
void render_handoff_panel(const HumanInfo *next, bool enabled);

// ---- Start menu / load picker ----
//
// Shown before the server coroutine is released to run setup (see
// fc3ds_server_begin_new_game()/_begin_load_game(), fc3ds_server.h) - drawn
// on the bottom screen only, same as every other touch-driven panel here.
#define STARTMENU_BTN_W   200
#define STARTMENU_BTN_H   34
#define STARTMENU_BTN_X   ((320 - STARTMENU_BTN_W) / 2)
// Four buttons fill y=44..210 between the header (36) and the bottom hint (218).
#define STARTMENU_GAP     10
#define STARTMENU_NEW_Y   44
#define STARTMENU_LOAD_Y  (STARTMENU_NEW_Y + STARTMENU_BTN_H + STARTMENU_GAP)
#define STARTMENU_MP_Y    (STARTMENU_LOAD_Y + STARTMENU_BTN_H + STARTMENU_GAP)
#define STARTMENU_OPT_Y   (STARTMENU_MP_Y + STARTMENU_BTN_H + STARTMENU_GAP)

void render_start_menu(void);
void render_start_menu_anim(uint32_t start_frame, bool animate, int pressed_btn);
// Top screen of the start menu and load picker: says why there is no sound, if so.
void render_start_top(AudioStatus audio);

// Load-file picker: uses the PANEL_* list layout above, so hit_test_scroll_list()
// applies to it too.
#define MAX_SAVE_FILES 32
// n < 0: the saves are still being read.
void render_load_picker(const SaveFile *files, int n, int scroll);

// New-game setup screen (bottom screen) and nation picker (uses PANEL_* layout).
#define NEWGAME_LIST_Y   36
#define NEWGAME_ROW_H    22
#define NEWGAME_START_X  60
#define NEWGAME_START_W  200
#define NEWGAME_START_Y  172
#define NEWGAME_START_H  34
void render_newgame_top(const NewGameConfig *cfg, int row);
void render_newgame_setup(const NewGameConfig *cfg, int selected_row);
// who: the person that chooses, from 0. A nation that an earlier one has is grey.
void render_nation_picker(const NewGameConfig *cfg, int who, int selected, int scroll, int total);
// Shared nation picker list. is_taken returns true for nations that cannot be chosen.
void render_nation_picker_ex(const char *title, bool (*is_taken)(int nation, void *ctx),
                             void *ctx, int selected, int scroll, int total);

// ---- Options panel (ui_panels.c builds the rows) ----
// Each option has two choices side by side, so that both can be seen.
#define OPTIONS_LIST_Y   38
#define OPTIONS_ROW_H    42
#define OPTIONS_CHOICE_X 126 // the left choice, the right one follows
#define OPTIONS_CHOICE_W 93
#define OPTIONS_MENU_W   150 // "Main menu", at the left of the footer

typedef struct {
    const char *name;
    const char *choice[2]; // NULL for the main menu button
    const char *help[2];   // what each choice does, up to two lines
    const char *blocked;   // why it can't be changed now, or NULL
    int current;           // 0 or 1
} OptionLine;

// The top screen explains the selected line.
void render_options_top(const OptionLine *line);
// selected == n: the main menu button, which is only there in a game.
void render_options_panel(const OptionLine *lines, int n, int selected, bool in_game);

// ---- Unit action menu (bottom screen, PANEL_* list layout) ----
// Top screen reuses map_draw_top().
void render_unit_menu_panel(const char *header, const UnitMenuItem *items, int n,
                            int scroll, int selected, bool is_sublist);
// Shares the diplomacy stage-3 Yes/No layout (DIPLO_YESNO_*).
void render_unit_menu_ask(const char *question, const char *note);

// ---- Scores / game end panel ----
#define SCORES_MENU_W 180 // left part of the footer, after the end: to the main menu
void render_scores_top(const GameResult *res);
void render_scores_panel(const GameResult *res);

// ---- Advisor badge and panel (ui_advice.c) ----
#define ADVICE_BADGE_X 6
#define ADVICE_BADGE_Y 213 // under the busy strip, which is 28 high
#define ADVICE_BADGE_W 50
#define ADVICE_BADGE_H 24
void render_advice_badge(int count, bool urgent);
void render_advice_top(const Advice *sel, int index, int count);
void render_advice_panel(const Advice *items, int n, int scroll, int selected);

#endif // RENDER_H
