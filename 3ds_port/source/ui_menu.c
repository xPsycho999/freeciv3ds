#include "ui.h"

#include "fc3ds_server.h"
#include "game_loop.h"
#include "menu_scene.h"
#include "multiplayer.h"
#include "newgame.h"
#include "options.h"
#include "render.h"
#include "save_list.h"
#include "ui_anim.h"
#include "ui_lobby.h"

// The server thread waits for one of the fc3ds_server_begin_*() calls below
// before it touches any Freeciv state, so nothing here may read game state or
// call fc3ds_server_pump()/fc3ds_server_is_busy().

typedef enum {
    MENU_START,
    MENU_LOAD,
    MENU_NEWGAME,
    MENU_NATIONS,
    MENU_LOBBY
} MenuScreen;

static MenuScreen s_screen = MENU_START;
static uint32_t s_screen_start = 0;
static int s_pressed_btn = -1;
static const SaveFile *s_files = NULL; // NULL while they are being read
static int s_file_count = 0;
static int s_scroll = 0;

static NewGameConfig s_newgame;
static bool s_newgame_inited = false;
static int s_setup_row = NEWGAME_ROW_START;
static int s_nation_who = 0; // the person that chooses, from 0
static NationPicker s_nation_picker = { 0, 0 };

static bool newgame_nation_taken_cb(int nation, void *ctx)
{
    (void)ctx;
    return newgame_nation_taken_by(&s_newgame, s_nation_who, nation) >= 0;
}

static void nation_picker_keep_visible(NationPicker *p, int total)
{
    if (p->sel < 0) p->sel = 0;
    if (p->sel >= total) p->sel = total - 1;
    if (p->sel < p->scroll) {
        p->scroll = p->sel;
    } else if (p->sel >= p->scroll + PANEL_ROWS_VISIBLE) {
        p->scroll = p->sel - PANEL_ROWS_VISIBLE + 1;
    }
    p->scroll = clamp_scroll(p->scroll, total, PANEL_ROWS_VISIBLE);
}

void nation_picker_open(NationPicker *p, int current)
{
    int total = newgame_nation_count() + 1;
    p->sel = (current >= 0 && current < total) ? current : 0;
    nation_picker_keep_visible(p, total);
}

int nation_picker_touch(NationPicker *p, int py, bool (*is_taken)(int nation, void *ctx),
                        void *ctx, int *out_nation)
{
    if (py >= PANEL_FOOTER_Y) {
        return -1;
    }
    int total = newgame_nation_count() + 1;
    int row = hit_test_scroll_list(py, p->scroll, total);
    if (row < 0) {
        return 0;
    }
    if (is_taken && is_taken(row, ctx)) {
        return 0;
    }
    *out_nation = row;
    return 1;
}

int nation_picker_keys(NationPicker *p, u32 kDown, bool (*is_taken)(int nation, void *ctx),
                       void *ctx, int *out_nation)
{
    int total = newgame_nation_count() + 1;
    if (kDown & KEY_DUP)   p->sel--;
    if (kDown & KEY_DDOWN) p->sel++;
    if (kDown & KEY_L) p->sel -= PANEL_ROWS_VISIBLE;
    if (kDown & KEY_R) p->sel += PANEL_ROWS_VISIBLE;
    nation_picker_keep_visible(p, total);
    if (kDown & (KEY_A | KEY_X)) {
        if (is_taken && is_taken(p->sel, ctx)) {
            return 0;
        }
        *out_nation = p->sel;
        return 1;
    }
    if (kDown & KEY_B) {
        return -1;
    }
    return 0;
}

static void set_screen(MenuScreen next)
{
    if (s_screen != next) {
        s_screen = next;
        s_screen_start = ui_anim_frame();
        s_pressed_btn = -1;
    }
}

static int start_button_at(int px, int py)
{
    if (px < STARTMENU_BTN_X || px >= STARTMENU_BTN_X + STARTMENU_BTN_W) {
        return -1;
    }
    if (py >= STARTMENU_NEW_Y && py < STARTMENU_NEW_Y + STARTMENU_BTN_H) return 0;
    if (py >= STARTMENU_LOAD_Y && py < STARTMENU_LOAD_Y + STARTMENU_BTN_H) return 1;
    if (py >= STARTMENU_MP_Y && py < STARTMENU_MP_Y + STARTMENU_BTN_H) return 2;
    if (py >= STARTMENU_OPT_Y && py < STARTMENU_OPT_Y + STARTMENU_BTN_H) return 3;
    return -1;
}

// Every way into a game goes through these two, see save_list_wait().
static void begin_new_game(bool dev, const NewGameConfig *cfg)
{
    save_list_wait();
    fc3ds_server_begin_new_game(dev, cfg);
}

static void begin_load_game(const char *filename)
{
    save_list_wait();
    fc3ds_server_begin_load_game(filename);
}

static void ensure_newgame_init(void)
{
    if (!s_newgame_inited) {
        newgame_defaults(&s_newgame);
        s_newgame_inited = true;
    }
}

static void open_nation_picker(int who)
{
    s_nation_who = who;
    nation_picker_open(&s_nation_picker, s_newgame.nation[who]);
    set_screen(MENU_NATIONS);
}

static bool menu_touch(int px, int py, bool dev)
{
    int btn = start_button_at(px, py);
    if (btn == 0) {
        if (dev) {
            begin_new_game(true, NULL);
            return true;
        }
        ensure_newgame_init();
        s_setup_row = NEWGAME_ROW_START;
        set_screen(MENU_NEWGAME);
        return false;
    }
    if (btn == 1) {
        save_list_start();
        s_files = NULL;
        s_file_count = 0;
        s_scroll = 0;
        set_screen(MENU_LOAD);
    }
    if (btn == 2) {
        lobby_open();
        set_screen(MENU_LOBBY);
        return false;
    }
    if (btn == 3) {
        panel_open_options(false);
    }
    return false;
}

static bool load_list_touch(int py)
{
    if (py >= PANEL_FOOTER_Y) {
        set_screen(MENU_START);
        return false;
    }
    int row = hit_test_scroll_list(py, s_scroll, s_file_count);
    if (row < 0) {
        return false;
    }
    begin_load_game(s_files[row].filename);
    return true;
}

static bool newgame_touch(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        set_screen(MENU_START);
        return false;
    }
    if (px >= NEWGAME_START_X && px < NEWGAME_START_X + NEWGAME_START_W
        && py >= NEWGAME_START_Y && py < NEWGAME_START_Y + NEWGAME_START_H) {
        s_setup_row = NEWGAME_ROW_START;
        begin_new_game(false, &s_newgame);
        return true;
    }
    int rel_y = py - NEWGAME_LIST_Y;
    if (rel_y < 0) {
        return false;
    }
    int row = rel_y / NEWGAME_ROW_H;
    if (row >= 0 && row < NEWGAME_ROW_START) {
        s_setup_row = row;
        if (row == NEWGAME_ROW_NATION) {
            open_nation_picker(0);
        } else {
            newgame_step_row(&s_newgame, (NewGameRow)row, +1);
        }
    }
    return false;
}

static void finish_nation_pick(int nation)
{
    s_newgame.nation[s_nation_who] = nation;
    if (s_nation_who + 1 < s_newgame.humans) {
        open_nation_picker(s_nation_who + 1);
    } else {
        set_screen(MENU_NEWGAME);
    }
}

static void nations_touch(int py)
{
    int nation = 0;
    int res = nation_picker_touch(&s_nation_picker, py, newgame_nation_taken_cb, NULL, &nation);
    if (res == 1) {
        finish_nation_pick(nation);
    } else if (res < 0) {
        set_screen(MENU_NEWGAME);
    }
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
    if (s_screen == MENU_LOBBY) {
        int res = lobby_input(kDown, kHeld);
        if (res > 0) return true;
        if (res < 0) set_screen(MENU_START);
        return false;
    }
    if (s_screen == MENU_LOAD && !s_files) {
        s_files = save_list_get(&s_file_count);
    }
    if (kHeld & KEY_TOUCH) {
        touchPosition touch;
        hidTouchRead(&touch);
        s_pressed_btn = (s_screen == MENU_START) ? start_button_at(touch.px, touch.py) : -1;
    } else {
        s_pressed_btn = -1;
    }
    if (kDown & KEY_TOUCH) {
        touchPosition touch;
        hidTouchRead(&touch);
        bool dev = (kHeld & KEY_L) && (kHeld & KEY_R); // quick test game, see dev.serv
        switch (s_screen) {
        case MENU_START:
            if (menu_touch(touch.px, touch.py, dev)) return true;
            break;
        case MENU_LOAD:
            if (load_list_touch(touch.py)) return true;
            break;
        case MENU_NEWGAME:
            if (newgame_touch(touch.px, touch.py)) return true;
            break;
        case MENU_NATIONS:
            nations_touch(touch.py);
            break;
        case MENU_LOBBY:
            break;
        }
        return false;
    }

    if (s_screen == MENU_LOAD) {
        if (kDown & KEY_DUP)   s_scroll--;
        if (kDown & KEY_DDOWN) s_scroll++;
        s_scroll = clamp_scroll(s_scroll, s_file_count, PANEL_ROWS_VISIBLE);
        if (kDown & KEY_B) set_screen(MENU_START);
    } else if (s_screen == MENU_NEWGAME) {
        if (kDown & KEY_DUP) {
            s_setup_row = (s_setup_row + NEWGAME_ROW_COUNT - 1) % NEWGAME_ROW_COUNT;
        }
        if (kDown & KEY_DDOWN) {
            s_setup_row = (s_setup_row + 1) % NEWGAME_ROW_COUNT;
        }
        if (s_setup_row == NEWGAME_ROW_NATION && s_newgame.humans > 1) {
            if (kDown & (KEY_DLEFT | KEY_DRIGHT | KEY_A | KEY_X)) {
                open_nation_picker(0);
                return false;
            }
        } else if (s_setup_row < NEWGAME_ROW_START) {
            if (kDown & KEY_DLEFT) {
                newgame_step_row(&s_newgame, (NewGameRow)s_setup_row, -1);
            }
            if (kDown & (KEY_DRIGHT | KEY_A | KEY_X)) {
                newgame_step_row(&s_newgame, (NewGameRow)s_setup_row, +1);
            }
        } else if (kDown & KEY_A) {
            begin_new_game(false, &s_newgame);
            return true;
        }
        if (kDown & KEY_B) {
            set_screen(MENU_START);
        }
    } else if (s_screen == MENU_NATIONS) {
        int nation = 0;
        int res = nation_picker_keys(&s_nation_picker, kDown, newgame_nation_taken_cb, NULL, &nation);
        if (res == 1) {
            finish_nation_pick(nation);
        } else if (res < 0) {
            set_screen(MENU_NEWGAME);
        }
    }
    return false;
}

void menu_reset(void)
{
    s_screen = mp_state() == MP_FAILED ? MENU_LOBBY : MENU_START; // the lobby says why
    s_screen_start = ui_anim_frame();
    s_pressed_btn = -1;
    lobby_reset();
}

void menu_draw_top(AudioStatus audio)
{
    if (ui.mode == UI_OPTIONS) {
        panel_draw_top();
        return;
    }
    if (s_screen == MENU_LOBBY) {
        lobby_draw_top();
        return;
    }
    if (s_screen == MENU_NEWGAME || s_screen == MENU_NATIONS) {
        ensure_newgame_init();
        if (s_screen == MENU_NATIONS) {
            NewGameConfig preview = s_newgame;
            preview.nation[s_nation_who] = s_nation_picker.sel;
            render_newgame_top(&preview, NEWGAME_ROW_NATION);
        } else {
            render_newgame_top(&s_newgame, s_setup_row);
        }
        return;
    }
    render_start_top(audio);
}

void menu_draw_bottom(void)
{
    if (ui.mode == UI_OPTIONS) {
        menu_scene_draw_bottom(g_options.anim_on);
        panel_draw_bottom();
        return;
    }
    if (s_screen == MENU_START) {
        render_start_menu_anim(s_screen_start, g_options.anim_on, s_pressed_btn);
        return;
    }

    // Sub-screens share the quiet landscape background and slide in from the right.
    menu_scene_draw_bottom(g_options.anim_on);
    float dx = ui_anim_slide_offset(s_screen_start, UI_ANIM_PANEL_FRAMES,
                                    UI_ANIM_PANEL_SLIDE_PX, g_options.anim_on);
    render_set_slide(dx, 0.7f);
    switch (s_screen) {
    case MENU_LOAD:
        render_load_picker(s_files, s_files ? s_file_count : -1, s_scroll);
        break;
    case MENU_NEWGAME:
        ensure_newgame_init();
        render_newgame_setup(&s_newgame, s_setup_row);
        break;
    case MENU_NATIONS:
        render_nation_picker(&s_newgame, s_nation_who, s_nation_picker.sel,
                             s_nation_picker.scroll, newgame_nation_count() + 1);
        break;
    case MENU_LOBBY:
        lobby_draw_bottom();
        break;
    case MENU_START:
    default:
        break;
    }
    render_set_slide(0.0f, 0.0f);
}
