#include "ui.h"

#include <stdio.h>
#include <stdlib.h>

#include "fc3ds_server.h"
#include "game_loop.h"
#include "map_anim.h"
#include "options.h"
#include "multiplayer.h"
#include "render.h"
#include "render_anim.h"
#include "render_iso.h"
#include "ui_advice.h"
#include "ui_anim.h"
#include "ui_hotseat.h"
#include "view.h"

#define TOAST_FRAMES 90 // 1.5s

#define SAVE_NAME_BUF (SAVE_NAME_MAX * 3 + 1) // UTF-8 from the keyboard

static int  s_toast_frames = 0; // > 0 while s_toast_text shows
static char s_toast_text[40] = "";
static int  s_touch_px = -1, s_touch_py = -1; // last stylus position
// True for the rest of a tap that set or cancelled a goto, or closed a panel. The
// stylus is usually still down on the next frame, which would otherwise count as
// a tap on the tile there and deselect the unit.
static bool s_touch_used = false;

// Remembered from map_keys(), which may not read game state; acted on in map_tick().
typedef enum { WANT_NONE, WANT_MENU, WANT_DISBAND } MenuWish;
static MenuWish s_want_action = WANT_NONE;

// Saved by map_refresh() for drawing.
static TileInfo     s_sel_info;
static bool         s_have_sel = false;
static HudInfo      s_hud;
static int          s_goto_x = -1, s_goto_y = -1; // unit_id's destination, -1 if none
static GameResult   s_result;
static GameEndState s_shown_result = GAME_RUNNING;
static int          s_last_turn = 0;
static int          s_pov_idx = -1;      // for map_anim.c, once the player exists
static ViewMode     s_anim_view = VIEW_ISO; // the view that the animations were made for
static uint32_t     s_banner_start = 0;
static bool         s_banner_active = false;
static char         s_turn_banner[64] = "";

bool map_game_ended(void)
{
    return s_result.state == GAME_WON || s_result.state == GAME_LOST;
}

static void center_camera(int x, int y)
{
    view_center_camera(x, y, &ui.cam_x, &ui.cam_y);
}

static void request_move(MoveDir pressed)
{
    freeciv_request_unit_move(ui.unit_id, view_dpad_to_map_dir(pressed, g_options.dpad_by_map));
}

// Prefilled with the automatic "3ds-T<turn>" name. Returns false if the player
// cancelled. Blocks, so call it between frames; the suspend hook in
// fc3ds_server.c covers the applet too.
static bool ask_save_name(char *out, size_t outsz)
{
    static SwkbdState kb;
    char initial[32];
    snprintf(initial, sizeof(initial), "3ds-T%d", get_game_turn());
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, SAVE_NAME_MAX);
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    swkbdSetInitialText(&kb, initial);
    swkbdSetHintText(&kb, "Save name");
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "Save", true);
    return swkbdInputText(&kb, out, outsz) == SWKBD_BUTTON_RIGHT;
}

void map_shortcuts(u32 kDown)
{
    // Not from a panel: the turn would run behind it.
    if (ui.mode == UI_MAP && (kDown & KEY_A)) {
        if (map_game_ended()) {
            map_toast("The game is over");
        } else if (!mp_end_turn() && !hotseat_end_turn()) {
            fc3ds_server_request_end_turn();
        }
    }

    // SELECT: back to your own units. Runs before this frame's busy check in
    // main.c, so it needs its own.
    if (ui.mode == UI_MAP && (kDown & KEY_SELECT) && !fc3ds_server_is_busy()) {
        int x, y;
        if (find_pov_unit_tile(&x, &y)) {
            center_camera(x, y);
            ui.sel_x = x;
            ui.sel_y = y;
        }
    }

    if (ui.mode == UI_MAP && (kDown & KEY_L)) open_panel(UI_RESEARCH);
    if (ui.mode == UI_MAP && (kDown & KEY_R)) open_panel(UI_RATES);
}

// One press moves the unit one tile, so holding the button doesn't use up its
// moves. A diagonal is a press on a corner of the D-Pad, but fingers rarely
// close both switches in the same frame. So the first direction waits up to
// DIAG_WINDOW_FRAMES for a second one before it counts as a straight move.
#define DIAG_WINDOW_FRAMES 8
static void move_unit(u32 kDown)
{
    static int vert_pending = 0, horiz_pending = 0;
    static bool vert_is_up = false, horiz_is_right = false;

    bool up = kDown & KEY_DUP, down = kDown & KEY_DDOWN;
    bool left = kDown & KEY_DLEFT, right = kDown & KEY_DRIGHT;

    if (up || down) {
        if (horiz_pending > 0) {
            request_move(up ? (horiz_is_right ? MOVE_DIR_NORTHEAST : MOVE_DIR_NORTHWEST)
                            : (horiz_is_right ? MOVE_DIR_SOUTHEAST : MOVE_DIR_SOUTHWEST));
            horiz_pending = 0;
        } else {
            vert_pending = DIAG_WINDOW_FRAMES;
            vert_is_up = up;
        }
    }
    if (left || right) {
        if (vert_pending > 0) {
            request_move(right ? (vert_is_up ? MOVE_DIR_NORTHEAST : MOVE_DIR_SOUTHEAST)
                               : (vert_is_up ? MOVE_DIR_NORTHWEST : MOVE_DIR_SOUTHWEST));
            vert_pending = 0;
        } else {
            horiz_pending = DIAG_WINDOW_FRAMES;
            horiz_is_right = right;
        }
    }
    if (vert_pending > 0 && --vert_pending == 0) {
        request_move(vert_is_up ? MOVE_DIR_NORTH : MOVE_DIR_SOUTH);
    }
    if (horiz_pending > 0 && --horiz_pending == 0) {
        request_move(horiz_is_right ? MOVE_DIR_EAST : MOVE_DIR_WEST);
    }
}

void map_keys(u32 kDown, u32 kHeld)
{
    // Here and not in map_touch(), which doesn't run while the server is busy.
    // A tap that starts then would count as the rest of the one before it.
    if (kDown & KEY_TOUCH) s_touch_used = false;

    if (ui.unit_id >= 0 && ui.tap != TAP_SELECTS) {
        if (kDown & KEY_B) ui.tap = TAP_SELECTS;
    } else if (ui.unit_id >= 0) {
        move_unit(kDown);
        // The server ignores whatever the unit can't do.
        if (kDown & KEY_B) freeciv_request_unit_action(ui.unit_id, UNIT_ACTION_FORTIFY_SENTRY);
        if (kDown & KEY_X) s_want_action = WANT_MENU;
        if (kDown & KEY_Y) s_want_action = WANT_DISBAND;
    } else {
        if (kHeld & KEY_DUP)    ui.cam_y -= 2;
        if (kHeld & KEY_DDOWN)  ui.cam_y += 2;
        if (kHeld & KEY_DLEFT)  ui.cam_x -= 2;
        if (kHeld & KEY_DRIGHT) ui.cam_x += 2;
    }
}

void map_pan(void)
{
    circlePosition pos;
    hidCircleRead(&pos);
    if (abs(pos.dx) > 15) ui.cam_x += pos.dx / 32;
    if (abs(pos.dy) > 15) ui.cam_y -= pos.dy / 32;
}

void map_toast(const char *text)
{
    snprintf(s_toast_text, sizeof(s_toast_text), "%s", text);
    s_toast_frames = TOAST_FRAMES;
}

static bool turn_banner_showing(void)
{
    if (!s_banner_active) {
        return false;
    }
    int32_t elapsed = (int32_t)(ui_anim_frame() - s_banner_start);
    int total = g_options.anim_on ? UI_ANIM_BANNER_TOTAL : 60;
    return elapsed >= 0 && elapsed < total;
}

static void draw_turn_banner(void)
{
    if (s_banner_active) {
        render_turn_banner(s_turn_banner, s_banner_start, g_options.anim_on);
    }
}

static float toast_y_offset(void)
{
    if (!g_options.anim_on) {
        return 0.0f;
    }
    int elapsed = TOAST_FRAMES - s_toast_frames;
    if (elapsed < UI_ANIM_TOAST_IN) {
        float t = ui_anim_ease_out((float)elapsed / (float)UI_ANIM_TOAST_IN);
        return -34.0f * (1.0f - t);
    }
    if (s_toast_frames < UI_ANIM_TOAST_OUT) {
        float t = ui_anim_ease_in((float)(UI_ANIM_TOAST_OUT - s_toast_frames)
                                  / (float)UI_ANIM_TOAST_OUT);
        return -34.0f * t;
    }
    return 0.0f;
}

void map_draw_toast(void)
{
    if (s_toast_frames > 0) {
        render_toast_at(s_toast_text, toast_y_offset());
    }
}

void map_tick(bool busy)
{
    if (s_toast_frames > 0) s_toast_frames--;
    // Also while the server is busy: the engine sends the moves and fights as they
    // happen. A panel on top takes them and drops them.
    if (g_view != s_anim_view) {
        s_anim_view = g_view;
        map_anim_reset();
    }
    map_anim_tick(g_options.anim_on, ui.mode == UI_MAP, render_anim_hooks());
    if (busy) {
        return;
    }
    if (freeciv_take_action_notice(s_toast_text, sizeof(s_toast_text))) {
        s_toast_frames = TOAST_FRAMES;
    }
    int req_unit, req_x, req_y;
    bool have_req = freeciv_take_menu_request(&req_unit, &req_x, &req_y);
    get_game_result(&s_result);
    if (s_result.turn > 0 && s_result.turn != s_last_turn) {
        s_last_turn = s_result.turn;
        if (s_result.year[0]) {
            snprintf(s_turn_banner, sizeof(s_turn_banner), "Turn %d - %s",
                     s_result.turn, s_result.year);
        } else {
            snprintf(s_turn_banner, sizeof(s_turn_banner), "Turn %d", s_result.turn);
        }
        s_banner_start = ui_anim_frame();
        s_banner_active = true;
    }
    if (s_result.state == GAME_RUNNING) {
        s_shown_result = GAME_RUNNING;
    } else if (s_result.state != s_shown_result) {
        s_shown_result = s_result.state;
        s_want_action = WANT_NONE;
        ui.tap = TAP_SELECTS;
        open_panel(UI_SCORES);
        return;
    }
    if (ui.mode != UI_MAP) {
        s_want_action = WANT_NONE;
        return;
    }
    if (map_game_ended()) {
        if (s_want_action != WANT_NONE) {
            s_want_action = WANT_NONE;
            map_toast("The game is over");
        }
        return;
    }
    if (have_req) {
        s_want_action = WANT_NONE;
        int ux, uy;
        if (find_unit_tile_by_id(req_unit, &ux, &uy)) {
            ui.unit_id = req_unit;
            ui.sel_x = ux;
            ui.sel_y = uy;
            open_unit_menu(req_unit, req_x, req_y, true);
        }
        return;
    }
    if (s_want_action != WANT_NONE) {
        MenuWish wish = s_want_action;
        s_want_action = WANT_NONE;
        int ux, uy;
        if (ui.unit_id >= 0 && find_unit_tile_by_id(ui.unit_id, &ux, &uy)) {
            ui.sel_x = ux;
            ui.sel_y = uy;
            if (wish == WANT_MENU) {
                open_unit_menu(ui.unit_id, ux, uy, false);
            } else {
                open_unit_disband(ui.unit_id, ux, uy);
            }
        }
    }
}

static void action_bar_tap(int py)
{
    int button = -1;
    for (int i = 0; i < ACTIONBAR_COUNT; i++) {
        if (py >= ACTIONBAR_Y(i) && py < ACTIONBAR_Y(i) + ACTIONBAR_BTN_H) {
            button = i;
        }
    }
    switch (button) {
    case ACTIONBAR_RES: open_panel(UI_RESEARCH);   break;
    case ACTIONBAR_TAX: open_panel(UI_RATES);      break;
    case ACTIONBAR_GOV: open_panel(UI_GOVERNMENT); break;
    case ACTIONBAR_DIP: open_panel(UI_DIPLOMACY);  break;
    case ACTIONBAR_MSG: open_panel(UI_MESSAGES);   break;
    case ACTIONBAR_SAV: {
        if (map_game_ended()) {
            map_toast("The game is over");
            break;
        }
        if (mp_is_guest()) {
            map_toast("Only the host can save the game");
            break;
        }
        char name[SAVE_NAME_BUF];
        // The keyboard stops the network, and the others would wait or lose the line.
        bool ask = !mp_playing();
        if (!ask) snprintf(name, sizeof(name), "multi-T%d", get_game_turn());
        if (!ask || ask_save_name(name, sizeof(name))) {
            freeciv_request_save_game(name);
            snprintf(s_toast_text, sizeof(s_toast_text), "Saved");
            s_toast_frames = TOAST_FRAMES;
            ui.saving = true;
        }
        break;
    }
    case ACTIONBAR_OPT: panel_open_options(true); break;
    case ACTIONBAR_GOTO:
        if (map_game_ended()) {
            map_toast("The game is over");
        } else if (ui.unit_id >= 0) {
            ui.tap = TAP_GOTO;
        }
        break;
    default:
        break;
    }
}

// The map tile under a bottom-screen position, or false if it is off the map.
static bool tile_at(int px, int py, int *x, int *y)
{
    int w = 40, h = 40;
    get_map_dimensions(&w, &h);
    view_world_to_tile(px + ui.cam_x, py + ui.cam_y, x, y);
    bool on_x = view_wrap(x, w, map_wraps_x());
    bool on_y = view_wrap(y, h, map_wraps_y());
    return on_x && on_y;
}

static void set_goto(int x, int y)
{
    int ux, uy;
    ui.tap = TAP_SELECTS;
    s_touch_used = true;
    if (find_unit_tile_by_id(ui.unit_id, &ux, &uy) && ux == x && uy == y) {
        return; // tapping the unit itself cancels
    }
    freeciv_request_unit_goto(ui.unit_id, x, y);
    ui.sel_x = x;
    ui.sel_y = y;
}

void map_ask_paradrop(void)
{
    ui.tap = TAP_PARADROP;
}

// A tile where the unit can't land says why, and the next tap can try another one.
static void pick_paradrop_tile(int x, int y)
{
    int ux, uy;
    s_touch_used = true;
    if (find_unit_tile_by_id(ui.unit_id, &ux, &uy) && ux == x && uy == y) {
        ui.tap = TAP_SELECTS; // tapping the unit itself cancels, as for Goto
        return;
    }
    UnitMenuItem row;
    char why[sizeof(s_toast_text)];
    if (!get_paradrop_row(ui.unit_id, x, y, &row, why, sizeof(why))) {
        map_toast(why);
        return;
    }
    ui.tap = TAP_SELECTS;
    if (row.confirm) {
        open_unit_paradrop(ui.unit_id, &row);
    } else {
        freeciv_request_unit_menu(ui.unit_id, &row);
    }
}

void map_look_at(int x, int y)
{
    int cx, cy;
    view_center_camera(x, y, &cx, &cy);
    // Where the middle of the tile is now. The buttons cover the right edge.
    int sx = 160 + cx - ui.cam_x, sy = 120 + cy - ui.cam_y;
    if (sx < 20 || sx > ACTIONBAR_X - 40 || sy < 20 || sy > 220) {
        ui.cam_x = cx;
        ui.cam_y = cy;
    }
}

// Your own city opens, even with units in it. Your own unit gets selected, and
// tapping a stack again selects the next unit in it. Anything else deselects.
static void select_tile(int x, int y, bool new_tap)
{
    ui.sel_x = x;
    ui.sel_y = y;
    TileInfo info;
    get_tile_info(x, y, &info);
    int unit = select_pov_unit_on_tile(x, y, ui.unit_id, new_tap);
    if (info.city_owner >= 0 && is_pov_unit_owner(info.city_owner)) {
        open_city(info.city_id);
        ui.unit_id = -1;
        ui.tap = TAP_SELECTS;
    } else {
        ui.unit_id = unit;
        if (unit < 0) ui.tap = TAP_SELECTS;
    }
}

void map_ignore_touch(void)
{
    s_touch_used = true;
}

void map_touch(u32 kDown)
{
    touchPosition touch;
    hidTouchRead(&touch);
    s_touch_px = touch.px;
    s_touch_py = touch.py;

    bool new_tap = kDown & KEY_TOUCH;

    int x, y;
    if (touch.px >= ACTIONBAR_X && touch.px < ACTIONBAR_X + ACTIONBAR_BTN_W) {
        if (new_tap) action_bar_tap(touch.py);
    } else if (advice_badge_visible(turn_banner_showing()) && advice_badge_hit(touch.px, touch.py)) {
        if (new_tap) {
            open_panel(UI_ADVICE);
            s_touch_used = true;
        }
    } else if (ui.tap == TAP_GOTO) {
        if (new_tap && tile_at(touch.px, touch.py, &x, &y)) set_goto(x, y);
    } else if (ui.tap == TAP_PARADROP) {
        if (new_tap && tile_at(touch.px, touch.py, &x, &y)) pick_paradrop_tile(x, y);
    } else if (!s_touch_used) {
        if (tile_at(touch.px, touch.py, &x, &y)) select_tile(x, y, new_tap);
    }
}

// Once, as soon as your units exist: they are placed a little after the map is
// generated, and not necessarily before the other players' units.
static bool s_centered = false;
static void center_on_first_unit(void)
{
    int x, y;
    if (s_centered || !find_pov_unit_tile(&x, &y)) {
        return;
    }
    center_camera(x, y);
    ui.sel_x = x;
    ui.sel_y = y;
    ui.unit_id = select_founder_on_tile(x, y);
    s_centered = true;
}

// For the "thin strip of map after world generation" bug in STATUS.md.
static bool s_pov_logged = false;
static void log_pov_once(void)
{
    if (s_pov_logged || get_game_turn() <= 0) {
        return;
    }
    char name[48];
    bool ai = false;
    int idx = -1, x = -1, y = -1;
    int units = get_pov_summary(name, sizeof(name), &ai, &idx);
    bool found = find_pov_unit_tile(&x, &y);
    printf("POV DIAG: player='%s' idx=%d is_ai=%d units=%d "
           "found_unit_tile=%d (%d,%d) cam=(%d,%d)\n",
           name, idx, (int)ai, units, (int)found, x, y, ui.cam_x, ui.cam_y);
    fflush(stdout);
    s_pov_logged = true;
}

void map_reset(void)
{
    s_centered = s_pov_logged = s_have_sel = s_touch_used = false;
    s_toast_frames = 0;
    s_want_action = WANT_NONE;
    s_goto_x = s_goto_y = -1;
    s_shown_result = GAME_RUNNING;
    s_result.state = GAME_RUNNING;
    s_last_turn = 0;
    s_banner_active = false;
    s_turn_banner[0] = '\0';
    s_pov_idx = -1;
    s_anim_view = g_view;
    map_anim_reset();
    city_panel_reset();
    advice_reset();
}

void map_new_person(bool center)
{
    s_centered = !center;
    s_have_sel = false;
    s_toast_frames = 0;
    s_want_action = WANT_NONE;
    s_goto_x = s_goto_y = -1;
    s_last_turn = 0; // show them the turn too
    s_banner_active = false;
    s_pov_idx = -1;
    map_anim_reset();
    advice_mark_dirty();
}

void map_refresh(void)
{
    if (ui.unit_id >= 0) {
        int x, y;
        if (find_unit_tile_by_id(ui.unit_id, &x, &y)) {
            ui.sel_x = x; // follow the unit as its moves are carried out
            ui.sel_y = y;
        } else {
            ui.unit_id = -1; // it no longer exists
            ui.tap = TAP_SELECTS;
        }
    }
    if (!get_unit_goto_tile(ui.unit_id, &s_goto_x, &s_goto_y)) {
        s_goto_x = s_goto_y = -1;
    }

    center_on_first_unit();
    log_pov_once();
    int map_w = 0, map_h = 0;
    get_map_dimensions(&map_w, &map_h);
    if (s_pov_idx < 0 && get_game_turn() > 0) {
        char name[48];
        bool ai = false;
        get_pov_summary(name, sizeof(name), &ai, &s_pov_idx);
    }
    s_anim_view = g_view;
    map_anim_set_world(map_w, map_h, map_wraps_x(), map_wraps_y(), s_pov_idx);

    s_have_sel = ui.sel_x >= 0;
    if (s_have_sel) {
        get_tile_info(ui.sel_x, ui.sel_y, &s_sel_info);
        tile_info_show_unit(&s_sel_info, ui.sel_x, ui.sel_y, ui.unit_id);
        get_tile_details(ui.sel_x, ui.sel_y, &s_hud.tile);
    }
    if (ui.mode == UI_MAP || ui.mode == UI_UNIT_MENU) {
        get_civ_info(&s_hud.civ);
        s_hud.message_count = get_message_lines(s_hud.messages, HUD_MESSAGE_LINES);
        mp_status(s_hud.person, sizeof(s_hud.person));
        if (!s_hud.person[0]) get_person_title(s_hud.person, sizeof(s_hud.person));
    }
    advice_tick_refresh(s_result.turn, ui.mode == UI_MAP);
}

void map_draw_top(void)
{
    render_top_screen(s_have_sel ? &s_sel_info : NULL, &s_hud, ui.sel_x, ui.sel_y, ui.unit_id,
                      s_touch_px, s_touch_py, ui.tap, ui.cam_x, ui.cam_y);
}

void map_draw_bottom(void)
{
    if (g_view == VIEW_ISO && render_iso_ready() && get_game_turn() > 0) {
        render_iso_map(ui.cam_x, ui.cam_y, ui.sel_x, ui.sel_y, ui.unit_id, s_goto_x, s_goto_y);
    } else {
        render_bottom_screen(ui.cam_x, ui.cam_y, ui.sel_x, ui.sel_y, ui.unit_id,
                             s_touch_px, s_touch_py, s_goto_x, s_goto_y);
    }
    render_action_bar();
    advice_draw_badge(turn_banner_showing());
    draw_turn_banner();
    map_draw_toast();
}

void map_draw_top_cached(void)
{
    render_top_screen_cached();
}

void map_draw_bottom_cached(void)
{
    if (g_view == VIEW_ISO && render_iso_ready() && render_iso_has_cache()) {
        render_iso_draw_cached();
    } else if (render_bottom_has_cache()) {
        render_bottom_screen_cached();
    }
    render_action_bar();
    advice_draw_badge(turn_banner_showing()); // the busy strip covers it
    draw_turn_banner();
    map_draw_toast();
}
