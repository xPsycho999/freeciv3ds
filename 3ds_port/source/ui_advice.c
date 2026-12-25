#include "ui_advice.h"

#include "advice.h"
#include "render.h"
#include "ui.h"
#include "ui_anim.h"

static Advice   s_items[MAX_ADVICE];
static int      s_count = 0;
static bool     s_urgent = false;
static bool     s_dirty = true;
static bool     s_has_refreshed = false;
static bool     s_was_on_map = true;
static int      s_last_turn = 0;
static uint32_t s_last_refresh_frame = 0;
static int      s_sel = 0;
static int      s_go_idx = -1; // deferred from advice_keys() until parked

static void keep_sel_visible(void)
{
    if (s_sel < ui.scroll) {
        ui.scroll = s_sel;
    } else if (s_sel >= ui.scroll + PANEL_ROWS_VISIBLE) {
        ui.scroll = s_sel - PANEL_ROWS_VISIBLE + 1;
    }
    ui.scroll = clamp_scroll(ui.scroll, s_count, PANEL_ROWS_VISIBLE);
}

static void refresh_now(void)
{
    s_count = get_advice(s_items, MAX_ADVICE);
    s_urgent = false;
    for (int i = 0; i < s_count; i++) {
        if (s_items[i].kind <= ADVICE_STARVING) {
            s_urgent = true;
            break;
        }
    }
    if (s_sel >= s_count) {
        s_sel = s_count > 0 ? s_count - 1 : 0;
    }
    if (s_sel < 0) {
        s_sel = 0;
    }
    if (ui.mode == UI_ADVICE) {
        keep_sel_visible();
    }
    s_dirty = false;
    s_has_refreshed = true;
    s_last_refresh_frame = ui_anim_frame();
}

static void advice_go(int idx)
{
    if (idx < 0 || idx >= s_count) {
        return;
    }
    const Advice *a = &s_items[idx];
    switch (a->target) {
    case ADVICE_GO_CITY:
        open_city(a->id);
        break;
    case ADVICE_GO_UNIT: {
        int ux = a->x, uy = a->y;
        if (find_unit_tile_by_id(a->id, &ux, &uy)) {
            ui.mode = UI_MAP;
            ui.unit_id = a->id;
            ui.sel_x = ux;
            ui.sel_y = uy;
            ui.tap = TAP_SELECTS;
            map_look_at(ux, uy);
        } else {
            s_dirty = true;
        }
        break;
    }
    case ADVICE_GO_RATES:
        open_panel(UI_RATES);
        break;
    case ADVICE_GO_RESEARCH:
        open_panel(UI_RESEARCH);
        break;
    case ADVICE_GO_GOVERNMENT:
        open_panel(UI_GOVERNMENT);
        break;
    }
}

void advice_reset(void)
{
    s_count = 0;
    s_urgent = false;
    s_dirty = true;
    s_has_refreshed = false;
    s_was_on_map = true;
    s_last_turn = 0;
    s_last_refresh_frame = 0;
    s_sel = 0;
    s_go_idx = -1;
}

void advice_mark_dirty(void)
{
    s_dirty = true;
}

void advice_open(void)
{
    s_sel = 0;
    s_go_idx = -1;
    ui.scroll = 0;
    s_dirty = true;
}

void advice_tick_refresh(int turn, bool on_map)
{
    bool panel_closed = !s_was_on_map && on_map;
    bool new_turn = turn != s_last_turn;
    s_was_on_map = on_map;
    s_last_turn = turn;

    if (panel_closed || new_turn) {
        s_dirty = true;
    }
    uint32_t now = ui_anim_frame();
    if (!s_has_refreshed || s_dirty
        || (uint32_t)(now - s_last_refresh_frame) >= ADVICE_REFRESH_FRAMES) {
        refresh_now();
    }
}

bool advice_badge_visible(bool banner_showing)
{
    return s_count > 0 && !banner_showing && ui.tap == TAP_SELECTS;
}

bool advice_badge_hit(int px, int py)
{
    return px >= ADVICE_BADGE_X && px < ADVICE_BADGE_X + ADVICE_BADGE_W
           && py >= ADVICE_BADGE_Y && py < ADVICE_BADGE_Y + ADVICE_BADGE_H;
}

void advice_draw_badge(bool banner_showing)
{
    if (advice_badge_visible(banner_showing)) {
        render_advice_badge(s_count, s_urgent);
    }
}

void advice_keys(u32 kDown)
{
    if (kDown & KEY_B) {
        ui.mode = UI_MAP;
        return;
    }
    if (kDown & KEY_DUP) {
        if (s_sel > 0) {
            s_sel--;
            keep_sel_visible();
        }
    }
    if (kDown & KEY_DDOWN) {
        if (s_sel + 1 < s_count) {
            s_sel++;
            keep_sel_visible();
        }
    }
    if ((kDown & KEY_A) && s_count > 0 && s_sel >= 0 && s_sel < s_count) {
        s_go_idx = s_sel;
    }
}

void advice_touch(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        ui.mode = UI_MAP;
        return;
    }
    int row = hit_test_scroll_list(py, ui.scroll, s_count);
    if (row >= 0) {
        s_sel = row;
        advice_go(row);
    }
    (void)px;
}

void advice_refresh(void)
{
    if (s_go_idx >= 0) {
        int idx = s_go_idx;
        s_go_idx = -1;
        advice_go(idx);
        return;
    }
    if (s_dirty) {
        refresh_now();
    }
}

void advice_draw_top(void)
{
    const Advice *sel = (s_count > 0 && s_sel >= 0 && s_sel < s_count) ? &s_items[s_sel] : NULL;
    render_advice_top(sel, s_sel, s_count);
}

void advice_draw_bottom(void)
{
    render_advice_panel(s_items, s_count, ui.scroll, s_sel);
}
