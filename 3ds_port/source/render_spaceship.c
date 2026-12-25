#include "render_spaceship.h"

#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#include "render.h"

static C2D_TextBuf s_textBuf;

static void ensure_textbuf(void)
{
    if (!s_textBuf) {
        s_textBuf = C2D_TextBufNew(4096);
    }
}

static void draw_text_fit(float x, float y, float scale, float max_w, u32 color, const char *str)
{
    if (!str || !str[0]) {
        return;
    }
    C2D_Text txt;
    float w = 0.0f;
    C2D_TextParse(&txt, s_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
    if (max_w > 0.0f && w > max_w) {
        scale *= max_w / w;
    }
    C2D_DrawText(&txt, C2D_WithColor, x, y, 0.0f, scale, scale, color);
}

static void draw_rect_border(float x, float y, float w, float h, u32 fill, u32 border)
{
    C2D_DrawRectSolid(x, y, 0.0f, w, h, border);
    C2D_DrawRectSolid(x + 1.0f, y + 1.0f, 0.0f, w - 2.0f, h - 2.0f, fill);
}

// Part centre coordinates and connections, from Freeciv's common/spaceship.c.
typedef struct {
    int x, y;
} PartPos;

static const PartPos STRUCTURALS_POS[SPACESHIP_MAX_STRUCTURALS] = {
    {19, 13}, {19, 15}, {19, 11}, {19, 17}, {19,  9}, {19, 19}, {17,  9}, {17, 19},
    {21, 11}, {21, 17}, {15,  9}, {15, 19}, {23, 11}, {23, 17}, {13,  9}, {13, 19},
    {11,  9}, {11, 19}, { 9,  9}, { 9, 19}, { 7,  9}, { 7, 19}, {19,  7}, {19, 21},
    {19,  5}, {19, 23}, {21,  5}, {21, 23}, {23,  5}, {23, 23}, { 5,  9}, { 5, 19}
};

static const PartPos COMPONENTS_POS[SPACESHIP_MAX_COMPONENTS] = {
    {21, 13}, {24, 13}, {21, 15}, {24, 15}, {21,  9}, {24,  9}, {21, 19}, {24, 19},
    {21,  7}, {24,  7}, {21, 21}, {24, 21}, {21,  3}, {24,  3}, {21, 25}, {24, 25}
};

static const PartPos MODULES_POS[SPACESHIP_MAX_MODULES] = {
    {16, 12}, {16, 16}, {14,  6}, {12, 16}, {12, 12}, {14, 22},
    { 8, 12}, { 8, 16}, { 6,  6}, { 4, 16}, { 4, 12}, { 6, 22}
};

static void draw_ship_canvas(const SpaceshipInfo *ship, float vx, float vy, float vw, float vh)
{
    u32 space_bg = C2D_Color32(0x07, 0x0B, 0x18, 0xFF);
    u32 frame    = C2D_Color32(0x38, 0x4C, 0x70, 0xFF);
    draw_rect_border(vx, vy, vw, vh, space_bg, frame);

    // Deterministic star dots inside the viewport.
    u32 star_dim = C2D_Color32(0x88, 0x98, 0xB8, 0xFF);
    u32 star_lit = C2D_Color32(0xE8, 0xF0, 0xFF, 0xFF);
    for (int i = 0; i < 36; i++) {
        int sx = (i * 73 + 19) % (int)(vw - 8.0f);
        int sy = (i * 41 + 11) % (int)(vh - 8.0f);
        float sz = (i % 5 == 0) ? 2.0f : 1.0f;
        C2D_DrawRectSolid(vx + 4.0f + sx, vy + 4.0f + sy, 0.0f, sz, sz,
                          (i % 4 == 0) ? star_lit : star_dim);
    }

    if (ship->state == SPACESHIP_NONE) {
        draw_text_fit(vx + 56.0f, vy + vh * 0.5f - 8.0f, 0.48f, vw - 72.0f,
                      C2D_Color32(0x80, 0x8C, 0xA4, 0xFF), "No spaceship started");
        return;
    }

    // Map Freeciv's 28x28 grid (plus exhaust room on the right) into the viewport.
    const float u = 7.0f;
    const float ox = vx + 22.0f;
    const float oy = vy + (vh - 28.0f * u) * 0.5f;

    u32 col_hab     = C2D_Color32(0xE8, 0xB4, 0x40, 0xFF);
    u32 col_hab_b   = C2D_Color32(0x8C, 0x68, 0x18, 0xFF);
    u32 col_life    = C2D_Color32(0x40, 0xB8, 0x70, 0xFF);
    u32 col_life_b  = C2D_Color32(0x1E, 0x68, 0x3C, 0xFF);
    u32 col_solar   = C2D_Color32(0x38, 0x78, 0xE0, 0xFF);
    u32 col_solar_b = C2D_Color32(0x88, 0xC4, 0xFF, 0xFF);
    u32 col_fuel    = C2D_Color32(0xC8, 0x54, 0x48, 0xFF);
    u32 col_fuel_b  = C2D_Color32(0xE8, 0xC8, 0xC0, 0xFF);
    u32 col_prop    = C2D_Color32(0x98, 0xA4, 0xB8, 0xFF);
    u32 col_prop_b  = C2D_Color32(0x48, 0x52, 0x64, 0xFF);
    u32 col_struct  = C2D_Color32(0xB8, 0xC4, 0xD8, 0xFF);
    u32 col_hole    = C2D_Color32(0x28, 0x32, 0x46, 0xFF);
    u32 col_flame1  = C2D_Color32(0xFF, 0xA8, 0x20, 0xFF);
    u32 col_flame2  = C2D_Color32(0xFF, 0xF0, 0x80, 0xFF);

    // Draw modules first, then components, then structurals, as put_spaceship() does.
    for (int i = 0; i < SPACESHIP_MAX_MODULES; i++) {
        int j = i / 3;
        int k = i % 3;
        if ((k == 0 && j >= ship->habitation)
            || (k == 1 && j >= ship->life_support)
            || (k == 2 && j >= ship->solar_panels)) {
            continue;
        }
        float mx = ox + (MODULES_POS[i].x - 2) * u + 1.0f;
        float my = oy + (MODULES_POS[i].y - 2) * u + 1.0f;
        float mw = 4.0f * u - 2.0f;
        float mh = 4.0f * u - 2.0f;
        if (k == 0) {
            draw_rect_border(mx, my, mw, mh, col_hab, col_hab_b);
            // Tiny lit windows.
            C2D_DrawRectSolid(mx + 4.0f, my + 6.0f, 0.0f, 4.0f, 4.0f, col_flame2);
            C2D_DrawRectSolid(mx + mw - 8.0f, my + 6.0f, 0.0f, 4.0f, 4.0f, col_flame2);
            C2D_DrawRectSolid(mx + 4.0f, my + mh - 10.0f, 0.0f, 4.0f, 4.0f, col_flame2);
            C2D_DrawRectSolid(mx + mw - 8.0f, my + mh - 10.0f, 0.0f, 4.0f, 4.0f, col_flame2);
        } else if (k == 1) {
            draw_rect_border(mx, my, mw, mh, col_life, col_life_b);
            C2D_DrawRectSolid(mx + 3.0f, my + mh * 0.5f - 2.0f, 0.0f, mw - 6.0f, 4.0f,
                              C2D_Color32(0xA8, 0xF0, 0xC0, 0xFF));
        } else {
            draw_rect_border(mx, my, mw, mh, col_solar, col_solar_b);
            C2D_DrawRectSolid(mx + mw * 0.5f, my + 1.0f, 0.0f, 1.0f, mh - 2.0f, col_solar_b);
            C2D_DrawRectSolid(mx + 1.0f, my + mh * 0.5f, 0.0f, mw - 2.0f, 1.0f, col_solar_b);
        }
    }

    for (int i = 0; i < SPACESHIP_MAX_COMPONENTS; i++) {
        int j = i / 2;
        int k = i % 2;
        if ((k == 0 && j >= ship->fuel) || (k == 1 && j >= ship->propulsion)) {
            continue;
        }
        float cx = ox + COMPONENTS_POS[i].x * u;
        float cy = oy + COMPONENTS_POS[i].y * u;
        if (k == 0) {
            draw_rect_border(cx - 7.0f, cy - 6.0f, 14.0f, 12.0f, col_fuel, col_fuel_b);
        } else {
            draw_rect_border(cx - 10.0f, cy - 6.0f, 20.0f, 12.0f, col_prop, col_prop_b);
            C2D_DrawRectSolid(cx + 8.0f, cy - 4.0f, 0.0f, 3.0f, 8.0f, col_prop_b);
            if (ship->state == SPACESHIP_LAUNCHED || ship->state == SPACESHIP_ARRIVED) {
                C2D_DrawRectSolid(cx + 11.0f, cy - 4.0f, 0.0f, 18.0f, 8.0f, col_flame1);
                C2D_DrawRectSolid(cx + 11.0f, cy - 2.0f, 0.0f, 10.0f, 4.0f, col_flame2);
            }
        }
    }

    for (int i = 0; i < SPACESHIP_MAX_STRUCTURALS; i++) {
        if (!(ship->structure_mask & (1u << i))) {
            continue;
        }
        float sx = ox + STRUCTURALS_POS[i].x * u - 7.0f;
        float sy = oy + STRUCTURALS_POS[i].y * u - 7.0f;
        C2D_DrawRectSolid(sx, sy, 0.0f, 14.0f, 14.0f, col_struct);
        C2D_DrawRectSolid(sx + 3.0f, sy + 3.0f, 0.0f, 8.0f, 8.0f, col_hole);
    }
}

static const char *state_label(SpaceshipState st)
{
    switch (st) {
    case SPACESHIP_BUILDING: return "Building";
    case SPACESHIP_LAUNCHED: return "Launched";
    case SPACESHIP_ARRIVED:  return "Arrived";
    default:                 return "Not started";
    }
}

static u32 state_color(SpaceshipState st)
{
    switch (st) {
    case SPACESHIP_BUILDING: return C2D_Color32(0x70, 0xC8, 0xFF, 0xFF);
    case SPACESHIP_LAUNCHED: return C2D_Color32(0xFF, 0xD0, 0x50, 0xFF);
    case SPACESHIP_ARRIVED:  return C2D_Color32(0x60, 0xE8, 0x80, 0xFF);
    default:                 return C2D_Color32(0x90, 0x98, 0xA8, 0xFF);
    }
}

void render_spaceship_top(const SpaceshipInfo *ship, int player_idx, int player_count)
{
    ensure_textbuf();
    C2D_TextBufClear(s_textBuf);

    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0xB0, 0xB8, 0xC4, 0xFF);
    u32 gold  = C2D_Color32(0xFF, 0xD8, 0x58, 0xFF);

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 34, C2D_Color32(0x1C, 0x30, 0x58, 0xFF));
    C2D_DrawRectSolid(0, 34, 0.0f, 400, 2, state_color(ship->state));

    char title[72];
    if (ship->is_self) {
        snprintf(title, sizeof(title), "Your Spaceship");
    } else {
        snprintf(title, sizeof(title), "%s Spaceship", ship->nation[0] ? ship->nation : ship->owner_name);
    }
    draw_text_fit(12, 6, 0.68f, player_count > 1 ? 316.0f : 376.0f, white, title);

    if (player_count > 1) {
        char pager[32];
        snprintf(pager, sizeof(pager), "%d / %d", player_idx + 1, player_count);
        draw_text_fit(336, 9, 0.50f, 56.0f, gold, pager);
    }

    draw_ship_canvas(ship, 8.0f, 40.0f, 256.0f, 194.0f);

    // Right sidebar: status + legend.
    float sx = 272.0f;
    draw_text_fit(sx, 42.0f, 0.52f, 120.0f, state_color(ship->state), state_label(ship->state));

    struct { u32 col; const char *name; int n, max; } legend[6] = {
        { C2D_Color32(0xE8, 0xB4, 0x40, 0xFF), "Hab.",   ship->habitation,   ship->max_habitation },
        { C2D_Color32(0x40, 0xB8, 0x70, 0xFF), "Life",   ship->life_support, ship->max_life_support },
        { C2D_Color32(0x38, 0x78, 0xE0, 0xFF), "Solar",  ship->solar_panels, ship->max_solar_panels },
        { C2D_Color32(0xB8, 0xC4, 0xD8, 0xFF), "Struct", ship->structurals,  ship->max_structurals },
        { C2D_Color32(0xC8, 0x54, 0x48, 0xFF), "Fuel",   ship->fuel,         ship->max_fuel },
        { C2D_Color32(0x98, 0xA4, 0xB8, 0xFF), "Prop.",  ship->propulsion,   ship->max_propulsion },
    };
    for (int i = 0; i < 6; i++) {
        float ly = 68.0f + i * 20.0f;
        C2D_DrawRectSolid(sx, ly + 2.0f, 0.0f, 10.0f, 10.0f, legend[i].col);
        char line[32];
        snprintf(line, sizeof(line), "%s  %d/%d", legend[i].name, legend[i].n, legend[i].max);
        draw_text_fit(sx + 16.0f, ly, 0.44f, 104.0f, dim, line);
    }

    if (ship->state == SPACESHIP_LAUNCHED && ship->turns_left >= 0) {
        char line[40];
        snprintf(line, sizeof(line), "%d %s left",
                 ship->turns_left, ship->turns_left == 1 ? "turn" : "turns");
        draw_text_fit(sx, 196.0f, 0.46f, 120.0f, gold, line);
        if (ship->arrival_text[0]) {
            snprintf(line, sizeof(line), "Arr: %s", ship->arrival_text);
            draw_text_fit(sx, 214.0f, 0.44f, 120.0f, white, line);
        }
    } else if (ship->state == SPACESHIP_ARRIVED) {
        draw_text_fit(sx, 200.0f, 0.46f, 120.0f, state_color(SPACESHIP_ARRIVED), "Alpha Centauri!");
    } else if (ship->state == SPACESHIP_BUILDING && ship->success_pct > 0) {
        char line[32];
        snprintf(line, sizeof(line), "Chance: %d%%", ship->success_pct);
        draw_text_fit(sx, 200.0f, 0.46f, 120.0f, white, line);
    }
}

static void draw_row(int idx, const char *label, const char *val, u32 val_col)
{
    float dx = render_slide_x();
    u32 bg  = (idx % 2 == 0) ? C2D_Color32(0x18, 0x1E, 0x2A, 0xFF)
                             : C2D_Color32(0x12, 0x16, 0x20, 0xFF);
    u32 dim = C2D_Color32(0xA4, 0xAE, 0xBE, 0xFF);
    float y = 32.0f + idx * 19.0f;
    C2D_DrawRectSolid(4 + dx, y, 0.0f, 312, 18, bg);
    draw_text_fit(10 + dx, y + 2.0f, 0.42f, 120.0f, dim, label);
    draw_text_fit(134 + dx, y + 2.0f, 0.42f, 178.0f, val_col, val);
}

void render_spaceship_panel(const SpaceshipInfo *ship, int player_idx, int player_count,
                            bool asking)
{
    ensure_textbuf();
    C2D_TextBufClear(s_textBuf);

    float dx = render_slide_x();
    u32 white  = C2D_Color32(0xF0, 0xF0, 0xF0, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB8, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xD8, 0x58, 0xFF);
    u32 green  = C2D_Color32(0x2A, 0x6C, 0x3A, 0xFF);
    u32 grey_b = C2D_Color32(0x38, 0x3C, 0x44, 0xFF);

    if (asking) {
        C2D_DrawRectSolid(dx, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x58, 0x38, 0xFF));
        draw_text_fit(8 + dx, 5, 0.58f, 304.0f, white, "Launch spaceship?");

        char line1[64], line2[64];
        snprintf(line1, sizeof(line1), "Success chance: %d%%", ship->success_pct);
        snprintf(line2, sizeof(line2), "Estimated arrival: %s",
                 ship->arrival_text[0] ? ship->arrival_text : "unknown");
        draw_text_fit(16 + dx, 48, 0.54f, 288.0f, white, "Launch your spaceship now?");
        draw_text_fit(16 + dx, 74, 0.50f, 288.0f, gold, line1);
        draw_text_fit(16 + dx, 96, 0.50f, 288.0f, dim, line2);

        draw_rect_border(DIPLO_YES_X + dx, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H,
                         green, C2D_Color32(0x60, 0xD0, 0x80, 0xFF));
        draw_text_fit(DIPLO_YES_X + 42 + dx, DIPLO_YESNO_Y + 24, 0.62f, DIPLO_YESNO_W - 50, white, "Launch");

        draw_rect_border(DIPLO_NO_X + dx, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H,
                         grey_b, C2D_Color32(0x78, 0x80, 0x90, 0xFF));
        draw_text_fit(DIPLO_NO_X + 44 + dx, DIPLO_YESNO_Y + 24, 0.62f, DIPLO_YESNO_W - 52, white, "Cancel");
        return;
    }

    // Header
    C2D_DrawRectSolid(dx, 0, 0.0f, 320, PANEL_HEADER_H, C2D_Color32(0x1C, 0x30, 0x58, 0xFF));
    char hdr[64];
    if (ship->is_self) {
        snprintf(hdr, sizeof(hdr), "Spaceship (%s)", ship->owner_name[0] ? ship->owner_name : "You");
    } else {
        snprintf(hdr, sizeof(hdr), "%s", ship->owner_name[0] ? ship->owner_name : "Opponent");
    }
    draw_text_fit(8 + dx, 5, 0.54f, player_count > 1 ? 230.0f : 304.0f, white, hdr);

    if (player_count > 1) {
        u32 btn_bg = C2D_Color32(0x2E, 0x48, 0x74, 0xFF);
        u32 btn_bd = C2D_Color32(0x68, 0x8C, 0xC4, 0xFF);
        draw_rect_border(SPACESHIP_PREV_X + dx, 3, SPACESHIP_PREV_W, PANEL_HEADER_H - 6, btn_bg, btn_bd);
        draw_text_fit(SPACESHIP_PREV_X + 10 + dx, 4, 0.56f, 16.0f, white, "<");
        draw_rect_border(SPACESHIP_NEXT_X + dx, 3, SPACESHIP_NEXT_W, PANEL_HEADER_H - 6, btn_bg, btn_bd);
        draw_text_fit(SPACESHIP_NEXT_X + 10 + dx, 4, 0.56f, 16.0f, white, ">");
    }

    // Rows
    char buf[64];
    if (ship->state == SPACESHIP_LAUNCHED && ship->turns_left >= 0) {
        snprintf(buf, sizeof(buf), "Launched (%d %s left)",
                 ship->turns_left, ship->turns_left == 1 ? "turn" : "turns");
    } else {
        snprintf(buf, sizeof(buf), "%s", state_label(ship->state));
    }
    draw_row(0, "Status", buf, state_color(ship->state));

    snprintf(buf, sizeof(buf), "%d / %d", ship->structurals, ship->max_structurals);
    draw_row(1, "Structurals", buf, white);

    snprintf(buf, sizeof(buf), "Fuel %d/%d  Prop. %d/%d",
             ship->fuel, ship->max_fuel, ship->propulsion, ship->max_propulsion);
    draw_row(2, "Components", buf, white);

    snprintf(buf, sizeof(buf), "H %d/%d  L %d/%d  S %d/%d",
             ship->habitation, ship->max_habitation,
             ship->life_support, ship->max_life_support,
             ship->solar_panels, ship->max_solar_panels);
    draw_row(3, "Modules", buf, white);

    snprintf(buf, sizeof(buf), "%d", ship->population);
    draw_row(4, "Population", buf, white);

    snprintf(buf, sizeof(buf), "%d%% / %d%%", ship->support_pct, ship->energy_pct);
    draw_row(5, "Support / Energy", buf, white);

    snprintf(buf, sizeof(buf), "%d tons", ship->mass);
    draw_row(6, "Mass", buf, white);

    snprintf(buf, sizeof(buf), "%d%%", ship->success_pct);
    draw_row(7, "Success chance", buf, ship->success_pct > 0 ? gold : dim);

    if (ship->fuel > 0 && ship->propulsion > 0) {
        snprintf(buf, sizeof(buf), "%.1f yrs  (Arr. %s)",
                 ship->travel_time, ship->arrival_text[0] ? ship->arrival_text : "-");
    } else {
        snprintf(buf, sizeof(buf), "N/A");
    }
    draw_row(8, "Travel / Arrival", buf, (ship->fuel > 0 && ship->propulsion > 0) ? white : dim);

    // Footer
    C2D_DrawRectSolid(dx, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y,
                      C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    if (ship->is_self) {
        u32 lbg = ship->can_launch ? green : grey_b;
        u32 lbd = ship->can_launch ? C2D_Color32(0x60, 0xD0, 0x80, 0xFF)
                                   : C2D_Color32(0x56, 0x5A, 0x64, 0xFF);
        draw_rect_border(SPACESHIP_LAUNCH_X + dx, PANEL_FOOTER_Y + 4, SPACESHIP_LAUNCH_W, 26, lbg, lbd);
        draw_text_fit(SPACESHIP_LAUNCH_X + 48 + dx, PANEL_FOOTER_Y + 8, 0.52f,
                      SPACESHIP_LAUNCH_W - 56, ship->can_launch ? white : dim, "Launch");
    } else if (player_count > 1) {
        draw_text_fit(12 + dx, PANEL_FOOTER_Y + 10, 0.42f, 160.0f, dim, "< / >: Other ships");
    }
    draw_text_fit(SPACESHIP_CLOSE_X + 28 + dx, PANEL_FOOTER_Y + 8, 0.54f, 100.0f, white, "Close");
}
