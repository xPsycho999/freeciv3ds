#ifndef UI_H
#define UI_H

#include <3ds.h>

#include "audio.h"
#include "game_loop.h"

// The client's screens. main.c runs these in a fixed order each frame:
//   keys -> server step -> touch -> refresh -> draw
// Touch and refresh read live game state, so main.c only calls them while the
// server is parked. Drawing uses what the last refresh saved.

typedef enum { UI_MAP, UI_CITY, UI_RESEARCH, UI_RATES, UI_GOVERNMENT, UI_DIPLOMACY,
               UI_MESSAGES, UI_OPTIONS, UI_UNIT_MENU, UI_SCORES, UI_SPACESHIP,
               UI_HANDOFF, UI_ADVICE } UiMode;

// What the next tap on the map does.
typedef enum { TAP_SELECTS, TAP_GOTO, TAP_PARADROP } MapTap;

// What the map and the panels share. Everything else is private to its file.
typedef struct {
    UiMode mode;
    int  scroll;       // of the open panel's list
    int  cam_x, cam_y; // world pixel at the bottom screen's top left corner
    int  sel_x, sel_y; // selected tile, -1 if none
    int  unit_id;      // own unit the D-Pad and buttons control, -1 if none
    MapTap tap;        // other than TAP_SELECTS: it picks a tile for unit_id
    bool saving;       // the server's current step is a save
    bool leave;        // go back to the start menu
} UiState;
extern UiState ui;

// --- ui_menu.c: start menu and load list, before a game exists ---
// Returns true once the player has chosen a game and the server is starting.
bool menu_input(u32 kDown, u32 kHeld);
void menu_draw_top(AudioStatus audio);
void menu_draw_bottom(void);
void menu_reset(void); // back to its first screen, after a game

// Shared nation picker state and input (used by ui_menu.c and ui_lobby.c).
typedef struct {
    int sel;
    int scroll;
} NationPicker;
void nation_picker_open(NationPicker *p, int current);
// Returns 1 if *out_nation was picked, -1 if cancelled (Back/B), 0 otherwise.
int  nation_picker_touch(NationPicker *p, int py, bool (*is_taken)(int nation, void *ctx),
                         void *ctx, int *out_nation);
int  nation_picker_keys(NationPicker *p, u32 kDown, bool (*is_taken)(int nation, void *ctx),
                        void *ctx, int *out_nation);

// --- ui_map.c: the map and unit control (UI_MAP) ---
void map_shortcuts(u32 kDown); // buttons that end the turn or open a panel
void map_keys(u32 kDown, u32 kHeld);
void map_pan(void);
void map_tick(bool busy); // counts down the toast, polls notices and menu requests
void map_toast(const char *text); // shows a short banner on the bottom screen
void map_draw_toast(void);       // draws the banner if active (for panels too)
void map_touch(u32 kDown);
void map_ignore_touch(void); // until the stylus goes down again
void map_ask_paradrop(void); // the next tap picks the tile to land on
void map_look_at(int x, int y); // moves the camera if the tile is off the screen
void map_refresh(void);
void map_draw_top(void);
void map_draw_bottom(void);
void map_draw_top_cached(void);
void map_draw_bottom_cached(void);
void map_reset(void); // forget the last game
// Another person has the console. center: go to their first unit.
void map_new_person(bool center);
bool map_game_ended(void); // won or lost, as of the last map_tick()

// --- ui_city.c: city panel (UI_CITY) ---
typedef enum {
    CITY_PAGE_BUILD = 0,
    CITY_PAGE_CITIZENS,
    CITY_PAGE_BUILDINGS,
    CITY_PAGE_COUNT
} CityPage;

void open_city(int city_id);
void city_panel_reset(void); // forget page and prompts between games
void city_panel_keys(u32 kDown);
void city_panel_touch(int px, int py);
void city_panel_refresh(void);
void city_panel_draw_top(void);
void city_panel_draw_bottom(void);

// --- ui_panels.c: every other mode ---
void open_panel(UiMode mode);
// Opens the unit menu for unit_id on tile (x, y). from_request is true for an
// engine request (targets another tile, always opens the list); false for X
// on the unit's own tile (shows a toast instead if there is only Disband).
void open_unit_menu(int unit_id, int x, int y, bool from_request);
// Asks to confirm the Disband row (the last row on the unit's own tile).
void open_unit_disband(int unit_id, int x, int y);
void open_unit_paradrop(int unit_id, const UnitMenuItem *row); // only the question
// The options panel. in_game is false in the start menu, which has no camera
// yet and may not read game state.
void panel_open_options(bool in_game);
void panel_keys(u32 kDown);
void panel_touch(void); // call only on the frame the stylus goes down
void panel_refresh(void);
void panel_draw_top(void);
void panel_draw_bottom(void);
void panel_mark_opened(void); // resets slide animation timer for external panel openers

// --- Lists, shared by the panels and the load list (PANEL_* in render.h) ---
int clamp_scroll(int scroll, int n, int visible);
// The index of the row at py out of n, or -1.
int hit_test_scroll_list(int py, int scroll, int n);

#endif // UI_H
