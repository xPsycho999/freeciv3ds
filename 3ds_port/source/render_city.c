#include "render.h"

#include <stdio.h>

#define CITY_GARRISON_VISIBLE 3

void render_city_top(const CityInfo *info, int garrison_sel)
{
    render_clear_text();

    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 label = C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF);
    char line[160]; // wide enough for "In city (N): <garrison names>"

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, owner_color(info->owner));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    render_draw_text(8, 5, 0.8f, white, info->name[0] ? info->name : "?");
    snprintf(line, sizeof(line), "Size %d", info->size);
    render_draw_text(320, 8, 0.6f, white, line);

    // surplus[] index order is documented on CityInfo: food,shield,trade,gold,lux,sci.
    snprintf(line, sizeof(line), "Food %+d  Shield %+d  Trade %+d",
             info->surplus[0], info->surplus[1], info->surplus[2]);
    render_draw_text(8, 44, 0.6f, dim, line);
    snprintf(line, sizeof(line), "Gold %+d  Lux %+d  Sci %+d",
             info->surplus[3], info->surplus[4], info->surplus[5]);
    render_draw_text(8, 68, 0.6f, dim, line);

    snprintf(line, sizeof(line), "Food: %d/%d", info->food_stock, info->food_needed);
    render_draw_text(8, 96, 0.6f, dim, line);
    if (info->grow_turns >= 0) {
        snprintf(line, sizeof(line), "grow in %d", info->grow_turns);
    } else {
        snprintf(line, sizeof(line), "not growing");
    }
    render_draw_text(150, 96, 0.55f, label, line);

    snprintf(line, sizeof(line), "Building: %s", info->producing[0] ? info->producing : "?");
    render_draw_text(8, 122, 0.6f, white, line);
    snprintf(line, sizeof(line), "%d/%d shields (%d turns)",
             info->shield_stock, info->prod_cost, info->prod_turns);
    render_draw_text(8, 146, 0.55f, dim, line);

    // Garrison: pov units in the city, one per line, highlighting the
    // L/R-cycled ui_garrison_sel entry so "Y: take a unit out" acts on a
    // specific unit, not always the first.
    if (info->garrison_count > 0) {
        snprintf(line, sizeof(line), "In city (%d):", info->garrison_count);
        render_draw_text(8, 168, 0.5f, label, line);

        int window = (garrison_sel / CITY_GARRISON_VISIBLE) * CITY_GARRISON_VISIBLE;
        int shown = info->garrison_count - window;
        if (shown > CITY_GARRISON_VISIBLE) shown = CITY_GARRISON_VISIBLE;
        for (int i = 0; i < shown; i++) {
            int idx = window + i;
            bool sel = (idx == garrison_sel);
            snprintf(line, sizeof(line), "%s%s", sel ? "> " : "  ", info->garrison_names[idx]);
            render_draw_text(70, 168 + i * 11, 0.5f,
                             sel ? C2D_Color32(0xFF, 0xE0, 0x60, 0xFF) : dim, line);
        }
        if (window + shown < info->garrison_count) {
            snprintf(line, sizeof(line), "+%d more", info->garrison_count - (window + shown));
            render_draw_text(70, 168 + shown * 11, 0.45f, label, line);
        }
    } else {
        render_draw_text(8, 168, 0.5f, label, "In city: (no units)");
    }

    render_draw_text(8, 212, 0.5f, label, "Tap a row below: change build");
    render_draw_text(8, 228, 0.5f, label,
                     info->garrison_count > 0 ? "B: Close  L/R: pick  Y: take out" : "B: Close");
}

void render_city_panel(const CityInfo *info, const BuildOption *opts, int n, int scroll,
                       const WorklistEntry *worklist, int worklist_n, bool queue_mode)
{
    render_clear_text();

    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 cur   = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    char line[96];

    C2D_DrawRectSolid(0, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    render_draw_text(8, 5, 0.6f, white, info->name[0] ? info->name : "?");

    // NOW/QUEUE toggle - switches what tapping a buildable
    // row below does. Sits in the header band, well clear of the list/footer
    // rows ui_panels.c hit-tests separately.
    C2D_DrawRectSolid(CITY_TOGGLE_X, CITY_TOGGLE_Y, 0.0f, CITY_TOGGLE_W, CITY_TOGGLE_H,
                      queue_mode ? C2D_Color32(0x80, 0x60, 0x20, 0xFF) : C2D_Color32(0x20, 0x60, 0x30, 0xFF));
    render_draw_text(CITY_TOGGLE_X + 8, CITY_TOGGLE_Y + 4, 0.45f, white, queue_mode ? "QUEUE" : "NOW");

    snprintf(line, sizeof(line), "Now: %s (%d/%d, %d turns)",
             info->producing[0] ? info->producing : "?",
             info->shield_stock, info->prod_cost, info->prod_turns);
    render_draw_text(8, PANEL_HEADER_H + 4, 0.45f, white, line);
    render_draw_text(8, PANEL_HEADER_H + 24, 0.45f, dim,
                     queue_mode ? "Tap: add to queue ->" : "Tap: build now ->");

    // Buildable list (left column) - names truncated so they never run into
    // the worklist column starting at CITY_WORKLIST_COL_X.
    ScrollRow rows[PANEL_ROWS_VISIBLE];
    int visible = 0;
    for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= n) break;
        const BuildOption *opt = &opts[idx];
        snprintf(rows[visible].text, sizeof(rows[visible].text), "%s%.13s(%d)",
                 opt->is_current ? "> " : "  ", opt->name, opt->cost);
        rows[visible].color = opt->is_current ? cur : white;
        visible++;
    }
    draw_scroll_list(8, rows, visible);

    // Worklist column (right, "beside" the buildables list) - not
    // independently scrollable, so only the first PANEL_ROWS_VISIBLE
    // queued items show; "x" hints that tapping a row removes it.
    C2D_DrawRectSolid(CITY_WORKLIST_COL_X - 4, PANEL_LIST_Y, 0.0f, 2,
                      PANEL_ROW_H * PANEL_ROWS_VISIBLE, C2D_Color32(0x40, 0x48, 0x54, 0xFF));
    ScrollRow wrows[PANEL_ROWS_VISIBLE];
    int wvisible = 0;
    for (int i = 0; i < PANEL_ROWS_VISIBLE && i < worklist_n; i++) {
        snprintf(wrows[wvisible].text, sizeof(wrows[wvisible].text), "x %.10s", worklist[i].name);
        wrows[wvisible].color = dim;
        wvisible++;
    }
    draw_scroll_list(CITY_WORKLIST_COL_X + 4, wrows, wvisible);

    C2D_DrawRectSolid(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    if (info->can_buy) {
        snprintf(line, sizeof(line), "Buy (%d g)", info->buy_cost);
        render_draw_text(12, PANEL_FOOTER_Y + 6, 0.55f, C2D_Color32(0x60, 0xE0, 0x60, 0xFF), line);
    } else {
        render_draw_text(12, PANEL_FOOTER_Y + 6, 0.55f, dim, "Buy");
    }
    render_draw_text(110, PANEL_FOOTER_Y + 8, 0.42f, dim, "Y: unit out");
    render_draw_text(200, PANEL_FOOTER_Y + 6, 0.55f, white, "Close");
}
