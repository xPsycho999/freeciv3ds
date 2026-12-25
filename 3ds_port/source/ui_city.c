#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "game_loop.h"
#include "render.h"
#include "render_iso.h"
#include "view.h"

#define MAX_BUILD_OPTIONS    200 // classic has < 90 improvements and ~50 units
#define MAX_WORKLIST_ENTRIES 64  // MAX_LEN_WORKLIST in common/worklist.h
#define QUESTION_DELAY       20  // same guard as ui_panels.c against double-tap Yes

static int            s_city_id = -1;
static int            s_garrison_sel = 0; // the unit in the city that Y takes out
static bool           s_queue_mode = false; // taps add to the worklist
static CityPage       s_city_page = CITY_PAGE_BUILD; // kept when opening the next city
static CityInfo       s_city;
static BuildOption    s_build[MAX_BUILD_OPTIONS];
static int            s_build_count = 0;
static WorklistEntry  s_worklist[MAX_WORKLIST_ENTRIES];
static int            s_worklist_count = 0;
static CityBuilding   s_buildings[CITY_MAX_BUILDINGS];
static int            s_building_count = 0;
static CityTilesInfo  s_tiles;
static CitySpecialist s_specs[CITY_MAX_SPECIALISTS];
static int            s_spec_count = 0;

// Sell confirmation dialog state.
static bool s_sell_ask = false;
static int  s_sell_id = -1;
static int  s_sell_price = 0;
static char s_sell_name[48];
static int  s_sell_wait = 0;

static int floor_div_local(int a, int b)
{
    int q = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

static int hit_test_yesno(int px, int py)
{
    if (py < DIPLO_YESNO_Y || py >= DIPLO_YESNO_Y + DIPLO_YESNO_H) {
        return 0;
    }
    if (px >= DIPLO_YES_X && px < DIPLO_YES_X + DIPLO_YESNO_W) return 1;
    if (px >= DIPLO_NO_X && px < DIPLO_NO_X + DIPLO_YESNO_W)   return -1;
    return 0;
}

int city_map_hit_test(const CityTilesInfo *tiles, int px, int py)
{
    if (!tiles->valid || py < CITY_MAP_Y || py >= CITY_MAP_Y + CITY_MAP_H) {
        return -1;
    }
    int dx, dy;
    if (g_view == VIEW_ISO && render_iso_ready()) {
        int wx = px - CITY_MAP_CX;
        int wy = py - (CITY_MAP_CY_ISO - ISO_TILE_H / 2);
        dx = floor_div_local(wx + 2 * wy, ISO_TILE_W);
        dy = floor_div_local(2 * wy - wx, ISO_TILE_W);
    } else {
        dx = floor_div_local(px - (CITY_MAP_CX - OVERHEAD_TILE_PX / 2), OVERHEAD_TILE_PX);
        dy = floor_div_local(py - (CITY_MAP_CY_OVERHEAD - OVERHEAD_TILE_PX / 2), OVERHEAD_TILE_PX);
    }
    for (int i = 0; i < tiles->count; i++) {
        if (tiles->tiles[i].dx == dx && tiles->tiles[i].dy == dy
            && tiles->tiles[i].status != CITY_TILE_OFF
            && tiles->tiles[i].tile_id >= 0) {
            return i;
        }
    }
    return -1;
}

int city_spec_hit_test(int px, int py, int spec_n)
{
    if (spec_n <= 0 || py < CITY_SPEC_Y || py >= CITY_SPEC_Y + CITY_SPEC_H
        || px < 0 || px >= 320) {
        return -1;
    }
    int slot_w = 320 / spec_n;
    int idx = px / slot_w;
    return (idx >= 0 && idx < spec_n) ? idx : -1;
}

static int find_building_by_id(const CityBuilding *list, int n, int id)
{
    for (int i = 0; i < n; i++) {
        if (list[i].id == id) return i;
    }
    return -1;
}

void city_panel_reset(void)
{
    s_city_id = -1;
    s_garrison_sel = 0;
    s_queue_mode = false;
    s_city_page = CITY_PAGE_BUILD;
    s_sell_ask = false;
    s_sell_wait = 0;
}

void open_city(int city_id)
{
    ui.mode = UI_CITY;
    ui.scroll = 0;
    panel_mark_opened();
    s_city_id = city_id;
    s_garrison_sel = 0;
    s_queue_mode = false;
    s_sell_ask = false;
    s_sell_wait = 0;
    // Keep s_city_page across cities as the brief specifies.
}

void city_panel_keys(u32 kDown)
{
    if (s_sell_ask) {
        if (kDown & KEY_B) s_sell_ask = false;
        return;
    }
    if (kDown & KEY_DUP)   ui.scroll--;
    if (kDown & KEY_DDOWN) ui.scroll++;
    if (kDown & KEY_B) ui.mode = UI_MAP;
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
        ui.mode = UI_MAP;
    }
}

static void city_touch_tabs(int px)
{
    for (int i = 0; i < CITY_PAGE_COUNT; i++) {
        int x = CITY_TAB_X(i);
        int w = CITY_TAB_W(i);
        if (px >= x && px < x + w) {
            if ((CityPage)i != s_city_page) {
                s_city_page = (CityPage)i;
                ui.scroll = 0;
                s_sell_ask = false;
                panel_mark_opened();
            }
            return;
        }
    }
}

static void city_touch_build(int px, int py)
{
    if (px >= CITY_TOGGLE_X && px < CITY_TOGGLE_X + CITY_TOGGLE_W
        && py >= CITY_TOGGLE_Y && py < CITY_TOGGLE_Y + CITY_TOGGLE_H) {
        s_queue_mode = !s_queue_mode;
    } else if (py >= PANEL_FOOTER_Y) {
        if (px >= 160) {
            ui.mode = UI_MAP;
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

static void city_touch_citizens(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        if (px >= 160) ui.mode = UI_MAP;
        return;
    }
    int tile_idx = city_map_hit_test(&s_tiles, px, py);
    if (tile_idx >= 0) {
        freeciv_request_city_toggle_tile(s_city_id, s_tiles.tiles[tile_idx].tile_id);
        return;
    }
    int sp_idx = city_spec_hit_test(px, py, s_spec_count);
    if (sp_idx >= 0) {
        if (!s_specs[sp_idx].allowed) {
            map_toast("Specialist not allowed");
            return;
        }
        if (s_specs[sp_idx].count <= 0) {
            map_toast("No specialist of that kind");
            return;
        }
        int next = -1;
        for (int k = 1; k < s_spec_count; k++) {
            int cand = (sp_idx + k) % s_spec_count;
            if (s_specs[cand].allowed) {
                next = cand;
                break;
            }
        }
        if (next < 0) {
            map_toast("No other specialist allowed");
        } else {
            freeciv_request_city_change_specialist(s_city_id, s_specs[sp_idx].id, s_specs[next].id);
        }
    }
}

static void city_touch_buildings(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        if (px >= 160) ui.mode = UI_MAP;
        return;
    }
    int row = hit_test_scroll_list(py, ui.scroll, s_building_count);
    if (row < 0) {
        return;
    }
    const CityBuilding *b = &s_buildings[row];
    if (!b->can_sell) {
        char msg[40];
        snprintf(msg, sizeof(msg), "Cannot sell: %.24s", b->reason[0] ? b->reason : "refused");
        map_toast(msg);
        return;
    }
    s_sell_ask = true;
    s_sell_id = b->id;
    s_sell_price = b->sell_gold;
    snprintf(s_sell_name, sizeof(s_sell_name), "%s", b->name);
    s_sell_wait = QUESTION_DELAY;
}

static void city_touch_sell_question(int px, int py)
{
    if (s_sell_wait > 0) {
        return;
    }
    int hit = hit_test_yesno(px, py);
    if (hit < 0) {
        s_sell_ask = false;
    } else if (hit > 0) {
        // Re-check against fresh state before selling.
        static CityBuilding fresh[CITY_MAX_BUILDINGS];
        int fn = get_city_buildings(s_city_id, fresh, CITY_MAX_BUILDINGS);
        int idx = find_building_by_id(fresh, fn, s_sell_id);
        if (idx >= 0 && fresh[idx].can_sell) {
            freeciv_request_city_sell(s_city_id, s_sell_id);
        } else {
            map_toast("Cannot sell this building now");
        }
        s_sell_ask = false;
    }
}

void city_panel_touch(int px, int py)
{
    if (s_sell_ask) {
        city_touch_sell_question(px, py);
        return;
    }
    if (py >= CITY_TAB_Y && py < CITY_TAB_Y + CITY_TAB_H) {
        city_touch_tabs(px);
        return;
    }
    switch (s_city_page) {
    case CITY_PAGE_BUILD:     city_touch_build(px, py); break;
    case CITY_PAGE_CITIZENS:  city_touch_citizens(px, py); break;
    case CITY_PAGE_BUILDINGS: city_touch_buildings(px, py); break;
    default: break;
    }
}

void city_panel_refresh(void)
{
    if (s_sell_wait > 0) s_sell_wait--;
    // By id every time: the city can be captured or destroyed while it is open.
    get_city_info(s_city_id, &s_city);
    if (!s_city.valid) {
        ui.mode = UI_MAP;
        s_sell_ask = false;
        return;
    }
    if (s_city_page == CITY_PAGE_BUILD) {
        s_build_count = get_city_buildables(s_city_id, s_build, MAX_BUILD_OPTIONS);
        ui.scroll = clamp_scroll(ui.scroll, s_build_count, PANEL_ROWS_VISIBLE);
        s_worklist_count = get_city_worklist(s_city_id, s_worklist, MAX_WORKLIST_ENTRIES);
    } else if (s_city_page == CITY_PAGE_CITIZENS) {
        get_city_tiles(s_city_id, &s_tiles);
        s_spec_count = get_city_specialists(s_city_id, s_specs, CITY_MAX_SPECIALISTS);
    } else if (s_city_page == CITY_PAGE_BUILDINGS) {
        s_building_count = get_city_buildings(s_city_id, s_buildings, CITY_MAX_BUILDINGS);
        ui.scroll = clamp_scroll(ui.scroll, s_building_count, PANEL_ROWS_VISIBLE);
        if (s_sell_ask) {
            int idx = find_building_by_id(s_buildings, s_building_count, s_sell_id);
            if (idx < 0 || !s_buildings[idx].can_sell) {
                s_sell_ask = false;
            }
        }
    }
    if (s_city.garrison_count == 0) {
        s_garrison_sel = 0;
    } else if (s_garrison_sel >= s_city.garrison_count) {
        s_garrison_sel = s_city.garrison_count - 1;
    }
}

void city_panel_draw_top(void)
{
    render_city_top(&s_city, s_garrison_sel);
}

void city_panel_draw_bottom(void)
{
    if (s_sell_ask) {
        char question[80];
        snprintf(question, sizeof(question), "Sell %s for %d gold?", s_sell_name, s_sell_price);
        render_unit_menu_ask(question, "Only one building can be sold per turn.");
    } else {
        switch (s_city_page) {
        case CITY_PAGE_BUILD:
            render_city_panel(&s_city, s_build, s_build_count, ui.scroll,
                              s_worklist, s_worklist_count, s_queue_mode);
            break;
        case CITY_PAGE_CITIZENS:
            render_city_citizens_panel(&s_city, &s_tiles, s_specs, s_spec_count);
            break;
        case CITY_PAGE_BUILDINGS:
            render_city_buildings_panel(&s_city, s_buildings, s_building_count, ui.scroll);
            break;
        default:
            break;
        }
    }
    map_draw_toast();
}
