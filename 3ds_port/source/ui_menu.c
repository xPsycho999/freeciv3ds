#include "ui.h"

#include "fc3ds_server.h"
#include "game_loop.h"
#include "render.h"

// The server thread waits for one of the fc3ds_server_begin_*() calls below
// before it touches any Freeciv state, so nothing here may read game state or
// call fc3ds_server_pump()/fc3ds_server_is_busy().

static bool s_load_list = false; // showing the load list instead of the menu
static SaveFile s_files[MAX_SAVE_FILES];
static int s_file_count = 0;
static int s_scroll = 0;

static bool menu_touch(int px, int py, bool dev)
{
    if (px < STARTMENU_BTN_X || px >= STARTMENU_BTN_X + STARTMENU_BTN_W) {
        return false;
    }
    if (py >= STARTMENU_NEW_Y && py < STARTMENU_NEW_Y + STARTMENU_BTN_H) {
        fc3ds_server_begin_new_game(dev);
        return true;
    }
    if (py >= STARTMENU_LOAD_Y && py < STARTMENU_LOAD_Y + STARTMENU_BTN_H) {
        s_file_count = get_save_files(s_files, MAX_SAVE_FILES);
        s_scroll = 0;
        s_load_list = true;
    }
    if (py >= STARTMENU_OPT_Y && py < STARTMENU_OPT_Y + STARTMENU_BTN_H) {
        panel_open_options(false);
    }
    return false;
}

static bool load_list_touch(int py)
{
    if (py >= PANEL_FOOTER_Y) {
        s_load_list = false;
        return false;
    }
    int row = hit_test_scroll_list(py, s_scroll, s_file_count);
    if (row < 0) {
        return false;
    }
    fc3ds_server_begin_load_game(s_files[row].filename);
    return true;
}

bool menu_input(u32 kDown, u32 kHeld)
{
    if (ui.mode == UI_OPTIONS) {
        // The options panel, opened from this menu. Its touch can close it,
        // so the keys are only passed on while it is still open.
        if (kDown & KEY_TOUCH) panel_touch();
        if (ui.mode == UI_OPTIONS) panel_keys(kDown);
        return false;
    }
    if (kDown & KEY_TOUCH) {
        touchPosition touch;
        hidTouchRead(&touch);
        bool dev = (kHeld & KEY_L) && (kHeld & KEY_R); // quick test game, see dev.serv
        if (s_load_list ? load_list_touch(touch.py) : menu_touch(touch.px, touch.py, dev)) {
            return true;
        }
    }
    if (s_load_list) {
        if (kDown & KEY_DUP)   s_scroll--;
        if (kDown & KEY_DDOWN) s_scroll++;
        s_scroll = clamp_scroll(s_scroll, s_file_count, PANEL_ROWS_VISIBLE);
        if (kDown & KEY_B) s_load_list = false;
    }
    return false;
}

void menu_draw_top(AudioStatus audio)
{
    if (ui.mode == UI_OPTIONS) {
        panel_draw_top();
        return;
    }
    render_start_top(audio);
}

void menu_draw_bottom(void)
{
    if (ui.mode == UI_OPTIONS) {
        panel_draw_bottom();
    } else if (s_load_list) {
        render_load_picker(s_files, s_file_count, s_scroll);
    } else {
        render_start_menu();
    }
}
