#include "ui.h"

#include "game_loop.h"
#include "render.h"

#define MAX_BUILD_OPTIONS    200 // classic has < 90 improvements and ~50 units
#define MAX_WORKLIST_ENTRIES 64  // MAX_LEN_WORKLIST in common/worklist.h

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
    s_city_id = city_id;
    s_garrison_sel = 0;
    s_queue_mode = false;
}

void city_panel_keys(u32 kDown)
{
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

void city_panel_touch(int px, int py)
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

void city_panel_refresh(void)
{
    // By id every time: the city can be captured or destroyed while it is open.
    get_city_info(s_city_id, &s_city);
    if (!s_city.valid) {
        ui.mode = UI_MAP;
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

void city_panel_draw_top(void)
{
    render_city_top(&s_city, s_garrison_sel);
}

void city_panel_draw_bottom(void)
{
    render_city_panel(&s_city, s_build, s_build_count, ui.scroll,
                      s_worklist, s_worklist_count, s_queue_mode);
}
