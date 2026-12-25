#include "render.h"

#include <stdio.h>
#include <string.h>

#include "iso_sprites.h"
#include "render_iso.h"
#include "view.h"

#define CITY_GARRISON_VISIBLE 3

void render_city_tabs(int active_page)
{
    static const char *const LABELS[3] = { "Build", "Citizens", "Buildings" };
    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim   = C2D_Color32(0x9C, 0xAC, 0xBC, 0xFF);
    u32 bg_on = C2D_Color32(0x30, 0x5C, 0x8E, 0xFF);
    u32 bg_off = C2D_Color32(0x1C, 0x26, 0x34, 0xFF);
    u32 line  = C2D_Color32(0x70, 0xB4, 0xEC, 0xFF);
    u32 sep   = C2D_Color32(0x10, 0x16, 0x20, 0xFF);

    for (int i = 0; i < 3; i++) {
        int x = CITY_TAB_X(i);
        int w = CITY_TAB_W(i);
        bool active = (i == active_page);
        C2D_DrawRectSolid(x, CITY_TAB_Y, 0.0f, w, CITY_TAB_H, active ? bg_on : bg_off);
        if (active) {
            C2D_DrawRectSolid(x, CITY_TAB_Y + CITY_TAB_H - 3, 0.0f, w, 3, line);
        } else {
            C2D_DrawRectSolid(x, CITY_TAB_Y + CITY_TAB_H - 1, 0.0f, w, 1,
                              C2D_Color32(0x34, 0x44, 0x58, 0xFF));
        }
        if (i > 0) {
            C2D_DrawRectSolid(x, CITY_TAB_Y, 0.0f, 1, CITY_TAB_H, sep);
        }
        render_draw_text_fit(x + 12, CITY_TAB_Y + 5, 0.52f, w - 16.0f,
                             active ? white : dim, LABELS[i]);
    }
}

void render_city_top(const CityInfo *info, int garrison_sel)
{
    render_clear_text();

    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 label  = C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF);
    u32 green  = C2D_Color32(0x60, 0xE0, 0x60, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xDC, 0x50, 0xFF);
    u32 orange = C2D_Color32(0xFF, 0xA0, 0x40, 0xFF);
    u32 red    = C2D_Color32(0xFF, 0x58, 0x58, 0xFF);
    char line[160]; // wide enough for "In city (N): <garrison names>"

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, owner_color(info->owner));
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
    render_draw_text_fit(8, 5, 0.8f, 300.0f, white, info->name[0] ? info->name : "?");
    snprintf(line, sizeof(line), "Size %d", info->size);
    render_draw_text(320, 8, 0.6f, white, line);

    // surplus[] index order is documented on CityInfo: food,shield,trade,gold,lux,sci.
    snprintf(line, sizeof(line), "Food %+d  Shield %+d  Trade %+d",
             info->surplus[0], info->surplus[1], info->surplus[2]);
    render_draw_text(8, 38, 0.58f, dim, line);
    snprintf(line, sizeof(line), "Gold %+d  Lux %+d  Sci %+d",
             info->surplus[3], info->surplus[4], info->surplus[5]);
    render_draw_text(8, 58, 0.58f, dim, line);

    snprintf(line, sizeof(line), "Food: %d/%d", info->food_stock, info->food_needed);
    render_draw_text(8, 80, 0.55f, dim, line);
    if (info->grow_turns >= 0) {
        snprintf(line, sizeof(line), "grow in %d", info->grow_turns);
    } else if (info->surplus[0] < 0) {
        snprintf(line, sizeof(line), "starving (%d)", info->surplus[0]);
    } else {
        snprintf(line, sizeof(line), "not growing");
    }
    render_draw_text(138, 80, 0.52f, info->surplus[0] < 0 ? red : label, line);

    // City mood badge right on the food/growth row so tile changes show immediately.
    const char *mood = "Content";
    u32 mood_col = dim;
    if (info->in_disorder) {
        mood = "DISORDER";
        mood_col = red;
    } else if (info->is_unhappy) {
        mood = "UNHAPPY";
        mood_col = orange;
    } else if (info->celebrating) {
        mood = "CELEBRATING";
        mood_col = gold;
    } else if (info->is_happy) {
        mood = "HAPPY";
        mood_col = green;
    }
    render_draw_text_fit(282, 80, 0.52f, 110.0f, mood_col, mood);

    snprintf(line, sizeof(line), "Happy %d", info->happy);
    render_draw_text(8, 102, 0.5f, green, line);
    snprintf(line, sizeof(line), "Content %d", info->content);
    render_draw_text(94, 102, 0.5f, dim, line);
    snprintf(line, sizeof(line), "Unhappy %d", info->unhappy);
    render_draw_text(194, 102, 0.5f, info->unhappy > 0 ? orange : label, line);
    snprintf(line, sizeof(line), "Angry %d", info->angry);
    render_draw_text(296, 102, 0.5f, info->angry > 0 ? red : label, line);

    snprintf(line, sizeof(line), "Building: %s", info->producing[0] ? info->producing : "?");
    render_draw_text_fit(8, 126, 0.58f, 384.0f, white, line);
    snprintf(line, sizeof(line), "%d/%d shields (%d turns)",
             info->shield_stock, info->prod_cost, info->prod_turns);
    render_draw_text(8, 148, 0.52f, dim, line);

    // Garrison: pov units in the city, one per line, highlighting the
    // L/R-cycled garrison_sel entry so "Y: take a unit out" acts on a
    // specific unit, not always the first.
    if (info->garrison_count > 0) {
        snprintf(line, sizeof(line), "In city (%d):", info->garrison_count);
        render_draw_text(8, 166, 0.5f, label, line);

        int window = (garrison_sel / CITY_GARRISON_VISIBLE) * CITY_GARRISON_VISIBLE;
        int shown = info->garrison_count - window;
        if (shown > CITY_GARRISON_VISIBLE) shown = CITY_GARRISON_VISIBLE;
        for (int i = 0; i < shown; i++) {
            int idx = window + i;
            bool sel = (idx == garrison_sel);
            snprintf(line, sizeof(line), "%s%s", sel ? "> " : "  ", info->garrison_names[idx]);
            render_draw_text(82, 166 + i * 10, 0.48f,
                             sel ? C2D_Color32(0xFF, 0xE0, 0x60, 0xFF) : dim, line);
        }
        if (window + shown < info->garrison_count) {
            snprintf(line, sizeof(line), "+%d more", info->garrison_count - (window + shown));
            render_draw_text(82, 166 + shown * 10, 0.43f, label, line);
        }
    } else {
        render_draw_text(8, 166, 0.5f, label, "In city: (no units)");
    }

    render_draw_text(8, 212, 0.48f, label, "Tabs: Build / Citizens / Buildings");
    render_draw_text(8, 228, 0.48f, label,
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

    render_city_tabs(0);

    // NOW/QUEUE toggle sits right below the tabs and clear of the list/footer.
    C2D_DrawRectSolid(CITY_TOGGLE_X, CITY_TOGGLE_Y, 0.0f, CITY_TOGGLE_W, CITY_TOGGLE_H,
                      queue_mode ? C2D_Color32(0x80, 0x60, 0x20, 0xFF)
                                 : C2D_Color32(0x20, 0x60, 0x30, 0xFF));
    render_draw_text(CITY_TOGGLE_X + 8, CITY_TOGGLE_Y + 4, 0.45f, white,
                     queue_mode ? "QUEUE" : "NOW");

    snprintf(line, sizeof(line), "Now: %s (%d/%d, %dt)",
             info->producing[0] ? info->producing : "?",
             info->shield_stock, info->prod_cost, info->prod_turns);
    render_draw_text_fit(8, 35, 0.45f, 214.0f, white, line);
    render_draw_text(8, 59, 0.43f, dim,
                     queue_mode ? "Tap: add to queue ->" : "Tap: build now ->");
    snprintf(line, sizeof(line), "%s (size %d)", info->name[0] ? info->name : "?", info->size);
    render_draw_text_fit(180, 59, 0.43f, 132.0f, C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF), line);
    C2D_DrawRectSolid(0, 82, 0.0f, 320, 1, C2D_Color32(0x40, 0x48, 0x54, 0xFF));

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

    C2D_DrawRectSolid(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y,
                      C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    if (info->can_buy) {
        snprintf(line, sizeof(line), "Buy (%d g)", info->buy_cost);
        render_draw_text(12, PANEL_FOOTER_Y + 6, 0.55f, C2D_Color32(0x60, 0xE0, 0x60, 0xFF), line);
    } else {
        render_draw_text(12, PANEL_FOOTER_Y + 6, 0.55f, dim, "Buy");
    }
    render_draw_text(110, PANEL_FOOTER_Y + 8, 0.42f, dim, "Y: unit out");
    render_draw_text(200, PANEL_FOOTER_Y + 6, 0.55f, white, "Close");
}

// --- Citizens page ----------------------------------------------------------

static const CityTile *find_rel_tile(const CityTilesInfo *info, int dx, int dy)
{
    for (int i = 0; i < info->count; i++) {
        if (info->tiles[i].dx == dx && info->tiles[i].dy == dy) {
            return &info->tiles[i];
        }
    }
    return NULL;
}

static int relief_group(TerrainType terrain)
{
    switch (terrain) {
    case TERRAIN_HILLS:
    case TERRAIN_MOUNTAINS: return 1;
    case TERRAIN_FOREST:
    case TERRAIN_JUNGLE:    return 2;
    default:                return 0;
    }
}

static void draw_tile_yields(int cx, int cy, const CityTile *t, bool compact)
{
    bool dim = (t->status == CITY_TILE_OTHER_CITY || t->status == CITY_TILE_BLOCKED);
    bool worked = (t->status == CITY_TILE_WORKED);
    u32 bg = worked ? C2D_Color32(0x10, 0x34, 0x16, 0xDC)
             : dim  ? C2D_Color32(0x18, 0x18, 0x20, 0xDC)
                    : C2D_Color32(0x0E, 0x12, 0x18, 0xCC);
    u32 cf = dim ? C2D_Color32(0x48, 0x70, 0x48, 0xFF) : C2D_Color32(0x70, 0xF0, 0x70, 0xFF);
    u32 cs = dim ? C2D_Color32(0x80, 0x70, 0x40, 0xFF) : C2D_Color32(0xFF, 0xD8, 0x50, 0xFF);
    u32 ct = dim ? C2D_Color32(0x40, 0x70, 0x80, 0xFF) : C2D_Color32(0x58, 0xE0, 0xFF, 0xFF);

    int w = compact ? 26 : 30;
    int h = compact ? 11 : 12;
    int bx = cx - w / 2;
    int by = cy - h / 2;
    C2D_DrawRectSolid(bx, by, 0.60f, w, h, bg);
    if (worked) {
        C2D_DrawRectSolid(bx, by, 0.61f, w, 1, cf);
        C2D_DrawRectSolid(bx, by + h - 1, 0.61f, w, 1, cf);
    }

    char d[4];
    float sc = compact ? 0.34f : 0.38f;
    int step = compact ? 8 : 9;
    int ty = by + 1;
    snprintf(d, sizeof(d), "%d", t->food);
    render_draw_text_z(bx + 2, ty, 0.65f, sc, cf, d);
    snprintf(d, sizeof(d), "%d", t->shields);
    render_draw_text_z(bx + 2 + step, ty, 0.65f, sc, cs, d);
    snprintf(d, sizeof(d), "%d", t->trade);
    render_draw_text_z(bx + 2 + step * 2, ty, 0.65f, sc, ct, d);
}

static void draw_iso_city_sprite(const CityTilesInfo *tiles, const CityTile *t, int sx, int sy)
{
    int base = ISO_CITY + 10; // city.classical fallback
    int wall_base = ISO_WALL + 10;
    int off_x = 0, off_y = 0;
    for (size_t i = 0; i < sizeof(g_iso_city_styles) / sizeof(g_iso_city_styles[0]); i++) {
        if (strcmp(g_iso_city_styles[i].tag, tiles->city_style) == 0) {
            base = g_iso_city_styles[i].city;
            wall_base = g_iso_city_styles[i].wall;
            off_x = g_iso_city_styles[i].dx;
            off_y = g_iso_city_styles[i].dy;
            break;
        }
    }
    int img_idx = tiles->city_image;
    if (img_idx < 0) img_idx = 0;
    if (img_idx > 4) img_idx = 4;
    int idx = (t->city_walls ? wall_base : base) + img_idx;
    C2D_Image img = C2D_SpriteSheetGetImage(g_isoObjects, idx);
    C2D_DrawImageAt(img, sx + (ISO_TILE_W - img.subtex->width) / 2 + off_x,
                    sy + ISO_TILE_H - img.subtex->height + off_y, 0.20f, NULL, 1.0f, 1.0f);
}

static void iso_tile_screen_pos(const CityTile *t, int *sx, int *sy)
{
    *sx = CITY_MAP_CX - ISO_TILE_W / 2 + (t->dx - t->dy) * (ISO_TILE_W / 2);
    *sy = CITY_MAP_CY_ISO - ISO_TILE_H / 2 + (t->dx + t->dy) * (ISO_TILE_H / 2);
}

static void draw_citizens_iso(const CityTilesInfo *tiles)
{
    static const int DX[4] = { 0, 1, 0, -1 };
    static const int DY[4] = { -1, 0, 1, 0 };

    C2D_ImageTint dim_tint, worked_tint;
    C2D_PlainImageTint(&dim_tint, C2D_Color32(0x38, 0x38, 0x44, 0xFF), 0.72f);
    C2D_PlainImageTint(&worked_tint, C2D_Color32(0x50, 0xFF, 0x70, 0xFF), 1.0f);

    // Draw strictly layer by layer at one depth (0.20f) so alpha-0 sprite corners
    // never write a higher depth that would clip a later tile's terrain.
    for (int i = 0; i < tiles->count; i++) {
        const CityTile *t = &tiles->tiles[i];
        if (t->status == CITY_TILE_OFF) continue;
        int sx, sy;
        iso_tile_screen_pos(t, &sx, &sy);
        bool dim = (t->status == CITY_TILE_OTHER_CITY || t->status == CITY_TILE_BLOCKED);
        const C2D_ImageTint *tint = dim ? &dim_tint : NULL;
        if (t->terrain == TERRAIN_OCEAN) {
            int oidx = ISO_OCEAN + (t->water == WATER_DEEP ? 80 : 40);
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, oidx),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        } else {
            int gidx = ISO_GROUND + t->terrain - TERRAIN_GRASSLAND;
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, gidx),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        }
    }

    for (int i = 0; i < tiles->count; i++) {
        const CityTile *t = &tiles->tiles[i];
        if (t->status == CITY_TILE_OFF) continue;
        int family = -1;
        switch (t->terrain) {
        case TERRAIN_HILLS:     family = ISO_RELIEF_HILLS; break;
        case TERRAIN_MOUNTAINS: family = ISO_RELIEF_MOUNTAINS; break;
        case TERRAIN_FOREST:    family = ISO_RELIEF_FOREST; break;
        case TERRAIN_JUNGLE:    family = ISO_RELIEF_JUNGLE; break;
        default: break;
        }
        if (family < 0) continue;
        int sx, sy;
        iso_tile_screen_pos(t, &sx, &sy);
        bool dim = (t->status == CITY_TILE_OTHER_CITY || t->status == CITY_TILE_BLOCKED);
        const C2D_ImageTint *tint = dim ? &dim_tint : NULL;
        int bits = 0;
        for (int d = 0; d < 4; d++) {
            const CityTile *o = find_rel_tile(tiles, t->dx + DX[d], t->dy + DY[d]);
            if (o && o->status != CITY_TILE_OFF
                && relief_group(o->terrain) == relief_group(t->terrain)) {
                bits |= 1 << d;
            }
        }
        C2D_Image img = C2D_SpriteSheetGetImage(g_isoTerrain, family + bits);
        C2D_DrawImageAt(img, sx + (ISO_TILE_W - img.subtex->width) / 2,
                        sy + ISO_TILE_H - img.subtex->height, 0.20f, tint, 1.0f, 1.0f);
    }

    for (int i = 0; i < tiles->count; i++) {
        const CityTile *t = &tiles->tiles[i];
        if (t->status == CITY_TILE_OFF) continue;
        int sx, sy;
        iso_tile_screen_pos(t, &sx, &sy);
        bool dim = (t->status == CITY_TILE_OTHER_CITY || t->status == CITY_TILE_BLOCKED);
        const C2D_ImageTint *tint = dim ? &dim_tint : NULL;
        if (t->has_river && t->terrain != TERRAIN_OCEAN) {
            int bits = 0;
            for (int d = 0; d < 4; d++) {
                const CityTile *o = find_rel_tile(tiles, t->dx + DX[d], t->dy + DY[d]);
                if (o && o->status != CITY_TILE_OFF
                    && (o->has_river || o->terrain == TERRAIN_OCEAN)) {
                    bits |= 1 << d;
                }
            }
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, ISO_RIVER + bits),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        }
        if (t->has_farmland) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, ISO_FARMLAND),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        } else if (t->has_irrigation) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, ISO_IRRIGATION),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        }
        if (t->has_mine) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoObjects, ISO_MINE),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        }
        if (t->has_rail) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, ISO_RAIL + 8),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        } else if (t->has_road) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, ISO_ROAD + 8),
                            sx, sy, 0.20f, tint, 1.0f, 1.0f);
        }
    }

    for (int i = 0; i < tiles->count; i++) {
        const CityTile *t = &tiles->tiles[i];
        if (t->status == CITY_TILE_OFF) continue;
        int sx, sy;
        iso_tile_screen_pos(t, &sx, &sy);
        if (t->status == CITY_TILE_CENTER) {
            draw_iso_city_sprite(tiles, t, sx, sy);
        } else if (t->status == CITY_TILE_WORKED) {
            C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoObjects, ISO_SELECT),
                            sx, sy, 0.20f, &worked_tint, 1.0f, 1.0f);
        }
    }

    for (int i = 0; i < tiles->count; i++) {
        const CityTile *t = &tiles->tiles[i];
        if (t->status == CITY_TILE_OFF) continue;
        int sx, sy;
        iso_tile_screen_pos(t, &sx, &sy);
        draw_tile_yields(sx + ISO_TILE_W / 2, sy + ISO_TILE_H / 2, t, false);
    }
}

static void draw_citizens_overhead(const CityInfo *info, const CityTilesInfo *tiles)
{
    C2D_ImageTint dim_tint;
    C2D_PlainImageTint(&dim_tint, C2D_Color32(0x38, 0x38, 0x44, 0xFF), 0.72f);

    u32 worked_col = C2D_Color32(0x60, 0xF0, 0x70, 0xFF);
    u32 center_col = owner_color(info->owner);

    for (int i = 0; i < tiles->count; i++) {
        const CityTile *t = &tiles->tiles[i];
        if (t->status == CITY_TILE_OFF) {
            continue;
        }
        int sx = CITY_MAP_CX - OVERHEAD_TILE_PX / 2 + t->dx * OVERHEAD_TILE_PX;
        int sy = CITY_MAP_CY_OVERHEAD - OVERHEAD_TILE_PX / 2 + t->dy * OVERHEAD_TILE_PX;
        bool dim = (t->status == CITY_TILE_OTHER_CITY || t->status == CITY_TILE_BLOCKED);

        render_draw_overhead_terrain(t->terrain, sx, sy, 0.20f, dim ? &dim_tint : NULL);
        if (dim) {
            C2D_DrawRectSolid(sx, sy, 0.30f, OVERHEAD_TILE_PX, OVERHEAD_TILE_PX,
                              C2D_Color32(0x10, 0x10, 0x18, 0x90));
        } else if (t->status == CITY_TILE_CENTER) {
            C2D_DrawRectSolid(sx + 8, sy + 3, 0.40f, 14, 12, center_col);
            render_draw_hollow_rect(sx, sy, OVERHEAD_TILE_PX, OVERHEAD_TILE_PX, 2.0f,
                                    C2D_Color32(0xFF, 0xE0, 0x60, 0xFF));
        } else if (t->status == CITY_TILE_WORKED) {
            render_draw_hollow_rect(sx, sy, OVERHEAD_TILE_PX, OVERHEAD_TILE_PX, 2.0f, worked_col);
        }

        draw_tile_yields(sx + OVERHEAD_TILE_PX / 2, sy + OVERHEAD_TILE_PX - 7, t, true);
    }
}

void render_city_citizens_panel(const CityInfo *info, const CityTilesInfo *tiles,
                                const CitySpecialist *specs, int spec_n)
{
    render_clear_text();
    render_city_tabs(1);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 grey   = C2D_Color32(0x66, 0x6E, 0x78, 0xFF);
    u32 green  = C2D_Color32(0x70, 0xF0, 0x70, 0xFF);
    u32 yellow = C2D_Color32(0xFF, 0xD8, 0x50, 0xFF);
    u32 cyan   = C2D_Color32(0x58, 0xE0, 0xFF, 0xFF);

    C2D_DrawRectSolid(0, CITY_MAP_Y, 0.0f, 320, CITY_MAP_H, C2D_Color32(0x10, 0x14, 0x1C, 0xFF));

    // Tiny legend tucked into the open top corners above the diamond.
    render_draw_text_z(6, CITY_MAP_Y + 2, 0.70f, 0.36f, green, "F");
    render_draw_text_z(14, CITY_MAP_Y + 2, 0.70f, 0.36f, yellow, "S");
    render_draw_text_z(22, CITY_MAP_Y + 2, 0.70f, 0.36f, cyan, "T");
    render_draw_text_z(218, CITY_MAP_Y + 2, 0.70f, 0.34f, dim, "Green:work  Dim:held");

    if (tiles->valid) {
        if (g_view == VIEW_ISO && render_iso_ready()) {
            draw_citizens_iso(tiles);
        } else {
            draw_citizens_overhead(info, tiles);
        }
    }

    // Specialists row.
    C2D_DrawRectSolid(0, CITY_SPEC_Y - 2, 0.0f, 320, CITY_SPEC_H + 4,
                      C2D_Color32(0x18, 0x1E, 0x26, 0xFF));
    if (spec_n > 0) {
        int slot_w = 320 / spec_n;
        for (int i = 0; i < spec_n; i++) {
            const CitySpecialist *s = &specs[i];
            int bx = i * slot_w + 2;
            int bw = slot_w - 4;
            bool active = s->allowed && s->count > 0;
            u32 bg = !s->allowed ? C2D_Color32(0x22, 0x24, 0x28, 0xFF)
                     : active    ? C2D_Color32(0x2E, 0x4E, 0x70, 0xFF)
                                 : C2D_Color32(0x24, 0x2C, 0x36, 0xFF);
            C2D_DrawRectSolid(bx, CITY_SPEC_Y, 0.0f, bw, CITY_SPEC_H, bg);
            if (active) {
                render_draw_hollow_rect(bx, CITY_SPEC_Y, bw, CITY_SPEC_H, 1.0f,
                                        C2D_Color32(0x70, 0xB4, 0xEC, 0xFF));
            }
            char line[40];
            if (s->lux > 0) {
                snprintf(line, sizeof(line), "%.3s:%d (+%dL)", s->name, s->count, s->lux);
            } else if (s->sci > 0) {
                snprintf(line, sizeof(line), "%.3s:%d (+%dS)", s->name, s->count, s->sci);
            } else if (s->gold > 0) {
                snprintf(line, sizeof(line), "%.3s:%d (+%dG)", s->name, s->count, s->gold);
            } else {
                snprintf(line, sizeof(line), "%.3s:%d", s->name, s->count);
            }
            render_draw_text_fit(bx + 6, CITY_SPEC_Y + 6, 0.44f, bw - 10.0f,
                                 !s->allowed ? grey : (active ? white : dim), line);
        }
    }

    C2D_DrawRectSolid(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y,
                      C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    render_draw_text(8, PANEL_FOOTER_Y + 8, 0.40f, dim, "Tile: toggle  City: auto  Spec: next");
    render_draw_text(248, PANEL_FOOTER_Y + 6, 0.52f, white, "Close");
}

// --- Buildings page ---------------------------------------------------------

void render_city_buildings_panel(const CityInfo *info, const CityBuilding *list, int n, int scroll)
{
    render_clear_text();
    render_city_tabs(2);

    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 grey   = C2D_Color32(0x6E, 0x76, 0x80, 0xFF);
    u32 green  = C2D_Color32(0x60, 0xE0, 0x60, 0xFF);
    u32 orange = C2D_Color32(0xFF, 0xB0, 0x48, 0xFF);
    char line[96];

    snprintf(line, sizeof(line), "%s (%d built)", info->name[0] ? info->name : "?", n);
    render_draw_text_fit(8, 34, 0.48f, 170.0f, white, line);
    if (info->did_sell) {
        render_draw_text_fit(8, 52, 0.42f, 304.0f, orange,
                             "Sold this turn (limit: 1 sale per city each turn)");
    } else {
        render_draw_text_fit(8, 52, 0.42f, 304.0f, dim,
                             "Limit: 1 sale per city each turn. Tap to sell.");
    }

    render_draw_text(8, 72, 0.40f, dim, "Building");
    render_draw_text(162, 72, 0.40f, dim, "Upkeep");
    render_draw_text(214, 72, 0.40f, dim, "Sell / Status");
    C2D_DrawRectSolid(0, 86, 0.0f, 320, 1, C2D_Color32(0x40, 0x48, 0x54, 0xFF));

    if (n == 0) {
        render_draw_text(8, PANEL_LIST_Y + 8, 0.48f, dim, "(no buildings yet)");
    } else {
        for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
            int idx = scroll + i;
            if (idx >= n) break;
            const CityBuilding *b = &list[idx];
            float ry = PANEL_LIST_Y + i * PANEL_ROW_H + 2;
            u32 name_col = b->can_sell ? white : grey;
            render_draw_text_fit(8, ry, 0.45f, 150.0f, name_col, b->name);

            if (b->upkeep > 0) {
                snprintf(line, sizeof(line), "%dg", b->upkeep);
            } else {
                snprintf(line, sizeof(line), "-");
            }
            render_draw_text(168, ry, 0.45f, b->can_sell ? dim : grey, line);

            if (b->can_sell) {
                snprintf(line, sizeof(line), "Sell %dg", b->sell_gold);
                render_draw_text_fit(214, ry, 0.45f, 100.0f, green, line);
            } else {
                render_draw_text_fit(214, ry, 0.42f, 100.0f, grey, b->reason);
            }
        }
    }

    C2D_DrawRectSolid(0, PANEL_FOOTER_Y, 0.0f, 320, 240 - PANEL_FOOTER_Y,
                      C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    if (n > PANEL_ROWS_VISIBLE) {
        int end = scroll + PANEL_ROWS_VISIBLE;
        if (end > n) end = n;
        snprintf(line, sizeof(line), "%d-%d of %d", scroll + 1, end, n);
        render_draw_text(12, PANEL_FOOTER_Y + 8, 0.44f, dim, line);
    } else {
        render_draw_text(12, PANEL_FOOTER_Y + 8, 0.44f, dim, "Tap row: sell");
    }
    render_draw_text(200, PANEL_FOOTER_Y + 6, 0.55f, white, "Close");
}
