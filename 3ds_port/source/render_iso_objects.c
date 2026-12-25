#include "render_iso.h"

#include <stdio.h>
#include <string.h>

#include "iso_sprites.h"
#include "map_anim.h"
#include "render.h"
#include "render_anim.h"
#include "view.h"

static void draw(C2D_SpriteSheet sheet, int idx, int x, int y, const C2D_ImageTint *tint)
{
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(sheet, idx), x, y, ISO_Z, tint, 1.0f, 1.0f);
}

// A 64x32 sprite, or a taller one that shares the box's bottom edge.
static void draw_ground(int idx, const IsoTile *t)
{
    draw(g_isoTerrain, idx, t->sx, t->sy, NULL);
}

static void draw_object(int idx, const IsoTile *t)
{
    draw(g_isoObjects, idx, t->sx, t->sy, NULL);
}

static void draw_tall(int idx, const IsoTile *t, const C2D_ImageTint *tint)
{
    C2D_Image img = C2D_SpriteSheetGetImage(g_isoObjects, idx);
    C2D_DrawImageAt(img, t->sx, t->sy + ISO_TILE_H - img.subtex->height, ISO_Z, tint, 1.0f, 1.0f);
}

// Says once per name that the sprite tables lack it.
static void log_missing(const char *what, const char *name)
{
    static char seen[16][48];
    static int n;
    for (int i = 0; i < n; i++) {
        if (!strncmp(seen[i], name, sizeof(seen[i]) - 1)) {
            return;
        }
    }
    if (n < 16) {
        snprintf(seen[n++], sizeof(seen[0]), "%s", name);
        printf("No isometric sprite for %s \"%s\"\n", what, name);
    }
}

// --- Roads ------------------------------------------------------------------

enum { ROAD = 1, RAIL = 2, MAGLEV = 4 };

// Where the listed tiles are on the screen, so that a neighbour is found
// without reading it again. The tiles' boxes lie on a 32x16 grid.
#define GRID_COLS 18
#define GRID_ROWS 24
static const IsoTile *s_grid[GRID_ROWS][GRID_COLS];
static int s_phase_x, s_phase_y;
// Cached road/rail/maglev/city neighbor states for busy-frame redraws.
static u8 s_nb_cache[ISO_MAX_TILES][8];

static int grid_col(int sx) { return (sx - s_phase_x) / 32 + 3; }
static int grid_row(int sy) { return (sy - s_phase_y) / 16 + 4; }

static const IsoTile *grid_at(int sx, int sy)
{
    int col = grid_col(sx), row = grid_row(sy);
    if (col < 0 || col >= GRID_COLS || row < 0 || row >= GRID_ROWS) {
        return NULL;
    }
    return s_grid[row][col];
}

static void fill_grid(const IsoTile *tiles, int n)
{
    memset(s_grid, 0, sizeof(s_grid));
    if (n <= 0) {
        return;
    }
    s_phase_x = ((tiles[0].sx % 32) + 32) % 32;
    s_phase_y = ((tiles[0].sy % 16) + 16) % 16;
    for (int i = 0; i < n; i++) {
        int col = grid_col(tiles[i].sx), row = grid_row(tiles[i].sy);
        if (col >= 0 && col < GRID_COLS && row >= 0 && row < GRID_ROWS) {
            s_grid[row][col] = &tiles[i];
        }
    }
}

// Rail runs on a road and maglev on rail, so a tile has the lower kinds too.
static int road_kinds(bool road, bool rail, bool maglev)
{
    if (maglev) return ROAD | RAIL | MAGLEV;
    if (rail) return ROAD | RAIL;
    return road ? ROAD : 0;
}

// Map direction dx, dy from t: what is there to connect to.
static void neighbour(const IsoTile *t, int dx, int dy, int *kinds, bool *city)
{
    const IsoTile *nb = grid_at(t->sx + (dx - dy) * ISO_TILE_W / 2,
                                t->sy + (dx + dy) * ISO_TILE_H / 2);
    if (nb) {
        *kinds = road_kinds(nb->info.has_road, nb->info.has_rail, nb->info.has_maglev);
        *city = nb->info.city_owner >= 0;
        return;
    }
    // Off the screen, or unknown: an unknown tile must not show its road.
    const IsoSource *src = iso_get_source();
    int x = t->x + dx, y = t->y + dy;
    MinimapTileInfo info;
    src->get_minimap_tile_info(x, y, &info);
    *kinds = 0;
    *city = false;
    if (info.visibility != 0) {
        *kinds = road_kinds(src->has_road_at(x, y), src->has_rail_at(x, y), src->has_maglev_at(x, y));
        *city = info.city_owner >= 0;
    }
}

static void draw_roads(const IsoTile *t, int tile_idx, bool save_nb, bool use_cache)
{
    // n, ne, e, se, s, sw, w, nw, as the sprites are ordered.
    static const int DX[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    static const int DY[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    static const int FIRST[3] = { ISO_ROAD, ISO_RAIL, ISO_MAGLEV };

    int mine = road_kinds(t->info.has_road, t->info.has_rail, t->info.has_maglev);
    bool city = t->info.city_owner >= 0;
    if (!mine && !city) {
        return;
    }

    // One bit per direction for each kind; a direction shows only the best one.
    unsigned dirs[3] = { 0 };
    for (int d = 0; d < 8; d++) {
        int theirs;
        bool their_city;
        if (use_cache && tile_idx >= 0 && tile_idx < ISO_MAX_TILES) {
            u8 v = s_nb_cache[tile_idx][d];
            theirs = v & 7;
            their_city = (v & 8) != 0;
        } else {
            neighbour(t, DX[d], DY[d], &theirs, &their_city);
            if (save_nb && tile_idx >= 0 && tile_idx < ISO_MAX_TILES) {
                s_nb_cache[tile_idx][d] = (u8)((theirs & 7) | (their_city ? 8 : 0));
            }
        }
        // A city joins whatever the other side has.
        int both = (city ? theirs : mine) & (their_city ? mine : theirs);
        if (city && their_city) {
            both = mine & theirs;
        }
        if (both & MAGLEV) dirs[2] |= 1u << d;
        else if (both & RAIL) dirs[1] |= 1u << d;
        else if (both & ROAD) dirs[0] |= 1u << d;
    }

    if (!(dirs[0] | dirs[1] | dirs[2])) {
        if (!city) {
            draw_ground(FIRST[mine & MAGLEV ? 2 : mine & RAIL ? 1 : 0] + 8, t);
        }
        return;
    }
    for (int k = 0; k < 3; k++) {
        for (int d = 0; d < 8; d++) {
            if (dirs[k] & (1u << d)) {
                draw_ground(FIRST[k] + d, t);
            }
        }
    }
}

// --- The other extras -------------------------------------------------------

static int resource_sprite(const char *tag)
{
    for (size_t i = 0; i < sizeof(g_iso_resources) / sizeof(g_iso_resources[0]); i++) {
        if (!strcmp(tag, g_iso_resources[i].tag)) {
            return g_iso_resources[i].index;
        }
    }
    log_missing("resource", tag);
    return ISO_RESOURCE + 15; // ts.grassland_resources, a small shield
}

static void draw_works(const IsoTile *t)
{
    const TileInfo *info = &t->info;
    if (info->has_fortress) draw_tall(ISO_FORTRESS_BG, t, NULL);
    if (info->has_oil_well) {
        draw_object(info->terrain == TERRAIN_OCEAN ? ISO_OIL_RIG : ISO_OIL_MINE, t);
    } else if (info->has_mine) {
        draw_object(ISO_MINE, t);
    }
    if (info->resource_tag[0]) draw_object(resource_sprite(info->resource_tag), t);
    if (info->has_airbase) draw_tall(ISO_AIRBASE_MG, t, NULL);
    if (info->has_buoy) draw_tall(ISO_BUOY_MG, t, NULL);
    if (info->has_village) draw_object(ISO_VILLAGE, t);
    if (info->has_ruins) draw_tall(ISO_RUINS_MG, t, NULL);
    if (info->has_pollution) draw_object(ISO_POLLUTION, t);
    if (info->has_fallout) draw_object(ISO_FALLOUT, t);
}

static void draw_borders(const IsoTile *t)
{
    const TileInfo *info = &t->info;
    if (info->tile_owner < 0) {
        return;
    }
    const bool side[4] = { info->border_n, info->border_e, info->border_s, info->border_w };
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, owner_color(info->tile_owner), 1.0f);
    for (int i = 0; i < 4; i++) {
        if (side[i]) {
            draw(g_isoObjects, ISO_BORDER + i, t->sx, t->sy, &tint);
        }
    }
}

static void draw_sight(const IsoTile *t)
{
    // The quarter of the box at the n, e, s and w side.
    static const int QX[4] = { 32, 32, 0, 0 };
    static const int QY[4] = { 0, 16, 16, 0 };

    if (t->info.visibility == 1) {
        draw_ground(ISO_FOG, t);
    }
    for (int i = 0; i < 4; i++) {
        if (t->info.darkness_idx & (1 << i)) {
            draw(g_isoTerrain, ISO_DARK + i, t->sx + QX[i], t->sy + QY[i], NULL);
        }
    }
}

static void draw_extras_impl(const IsoTile *tiles, int n, bool save_nb, bool use_cache)
{
    fill_grid(tiles, n);
    for (int i = 0; i < n; i++) {
        if (tiles[i].info.has_farmland) {
            draw_ground(ISO_FARMLAND, &tiles[i]);
        } else if (tiles[i].info.has_irrigation) {
            draw_ground(ISO_IRRIGATION, &tiles[i]);
        }
    }
    for (int i = 0; i < n; i++) draw_roads(&tiles[i], i, save_nb, use_cache);
    for (int i = 0; i < n; i++) draw_works(&tiles[i]);
    for (int i = 0; i < n; i++) draw_borders(&tiles[i]);
    for (int i = 0; i < n; i++) draw_sight(&tiles[i]);
}

void iso_draw_extras(const IsoTile *tiles, int n)
{
    draw_extras_impl(tiles, n, false, false);
}

void iso_draw_extras_save(const IsoTile *tiles, int n)
{
    draw_extras_impl(tiles, n, true, false);
}

void iso_draw_extras_cached(const IsoTile *tiles, int n)
{
    draw_extras_impl(tiles, n, false, true);
}

// --- Text -------------------------------------------------------------------

// Parsing text is slow, so a city's label is parsed once and kept until the
// cache is full. One screen holds far fewer cities than the cache.
#define LABELS 48
#define LABEL_GLYPHS 1024
#define TEXT_SCALE 0.4f
#define TEXT_H 12 // a line of the system font at TEXT_SCALE

typedef struct {
    char str[56];
    C2D_Text text;
    float width;
} Label;

static C2D_TextBuf s_labelBuf, s_digitBuf;
static Label s_labels[LABELS];
static int s_num_labels;
static C2D_Text s_digits[10];
static float s_digit_w[10];

// Once, at the first frame that draws the map.
static void init_text(void)
{
    if (s_labelBuf) {
        return;
    }
    s_labelBuf = C2D_TextBufNew(LABEL_GLYPHS);
    s_digitBuf = C2D_TextBufNew(16);
    for (int i = 0; i < 10; i++) {
        const char str[2] = { (char)('0' + i), '\0' };
        C2D_TextParse(&s_digits[i], s_digitBuf, str);
        C2D_TextOptimize(&s_digits[i]);
        C2D_TextGetDimensions(&s_digits[i], TEXT_SCALE, TEXT_SCALE, &s_digit_w[i], NULL);
    }
}

static const Label *get_label(const char *str)
{
    for (int i = 0; i < s_num_labels; i++) {
        if (!strcmp(s_labels[i].str, str)) {
            return &s_labels[i];
        }
    }
    for (int attempt = 0; attempt < 2; attempt++) {
        if (s_num_labels < LABELS) {
            Label *l = &s_labels[s_num_labels];
            const char *end = C2D_TextParse(&l->text, s_labelBuf, str);
            if (!*end) {
                snprintf(l->str, sizeof(l->str), "%s", str);
                C2D_TextOptimize(&l->text);
                C2D_TextGetDimensions(&l->text, TEXT_SCALE, TEXT_SCALE, &l->width, NULL);
                s_num_labels++;
                return l;
            }
        }
        // Full. Text that was already drawn this frame stays on the screen.
        C2D_TextBufClear(s_labelBuf);
        s_num_labels = 0;
    }
    return NULL;
}

static void text_strip(float x, float y, float w)
{
    C2D_DrawRectSolid(x, y, ISO_Z, w, TEXT_H, C2D_Color32(0, 0, 0, 0xB0));
}

static void draw_string(const C2D_Text *text, float x, float y)
{
    C2D_DrawText(text, C2D_WithColor, x, y, ISO_Z, TEXT_SCALE, TEXT_SCALE,
                 C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
}

// A number up to 99, from the parsed digits.
static void draw_count(int count, int x, int y)
{
    if (count > 99) count = 99;
    int tens = count / 10, ones = count % 10;
    float w = s_digit_w[ones] + (tens ? s_digit_w[tens] : 0);
    text_strip(x, y, w + 2);
    float tx = x + 1;
    if (tens) {
        draw_string(&s_digits[tens], tx, y);
        tx += s_digit_w[tens];
    }
    draw_string(&s_digits[ones], tx, y);
}

// --- Cities and units -------------------------------------------------------

static void draw_flag(int x, int y, int owner)
{
    u32 black = C2D_Color32(0, 0, 0, 0xFF);
    C2D_DrawRectSolid(x, y, ISO_Z, 11, 8, black);
    C2D_DrawRectSolid(x + 1, y + 1, ISO_Z, 9, 6, owner_color(owner));
    C2D_DrawRectSolid(x, y + 8, ISO_Z, 2, 6, black); // the pole
}

static const IsoCityStyle *city_style(const char *tag)
{
    const IsoCityStyle *european = &g_iso_city_styles[0];
    for (size_t i = 0; i < sizeof(g_iso_city_styles) / sizeof(g_iso_city_styles[0]); i++) {
        if (!strcmp(tag, g_iso_city_styles[i].tag)) {
            return &g_iso_city_styles[i];
        }
        if (!strcmp(g_iso_city_styles[i].tag, "city.european")) {
            european = &g_iso_city_styles[i];
        }
    }
    log_missing("city style", tag);
    return european;
}

static void draw_city(const IsoTile *t)
{
    const TileInfo *info = &t->info;
    const IsoCityStyle *style = city_style(info->city_style);
    int image = info->city_image < 0 ? 0 : info->city_image > 4 ? 4 : info->city_image;
    int idx = (info->city_walls ? style->wall : style->city) + image;
    C2D_Image img = C2D_SpriteSheetGetImage(g_isoObjects, idx);
    draw(g_isoObjects, idx, t->sx + (ISO_TILE_W - img.subtex->width) / 2 + style->dx,
         t->sy + ISO_TILE_H - img.subtex->height + style->dy, NULL);

    draw_flag(t->sx + 6, t->sy - 8, info->city_owner);

    // Units inside are not known under fog.
    if (info->visibility == 2 && info->city_occupied) {
        // The sprite is a small gray wall in the top left corner of its box:
        // move it over the roofs, on a light plate.
        C2D_DrawRectSolid(t->sx + 17, t->sy - 7, ISO_Z, 32, 8,
                          C2D_Color32(0xFF, 0xF0, 0x30, 0xFF));
        draw(g_isoObjects, ISO_OCCUPIED, t->sx + 17, t->sy - 6, NULL);
    }
}

static void draw_city_label(const IsoTile *t)
{
    char str[sizeof(t->info.city_name) + 8];
    snprintf(str, sizeof(str), "%s %d", t->info.city_name, t->info.city_size);
    const Label *label = get_label(str);
    if (!label) {
        return;
    }
    float x = t->sx + (int)(ISO_TILE_W - label->width) / 2;
    int y = t->sy + ISO_TILE_H - 3;
    text_strip(x - 2, y, label->width + 4);
    draw_string(&label->text, x, y);
}

static const IsoUnitSprite *unit_sprite(const char *rule)
{
    for (size_t i = 0; i < sizeof(g_iso_units) / sizeof(g_iso_units[0]); i++) {
        if (!strcmp(rule, g_iso_units[i].rule)) {
            return &g_iso_units[i];
        }
    }
    log_missing("unit", rule);
    return &g_iso_units[3]; // Warriors
}

static void draw_unit(const IsoTile *t)
{
    const IsoUnitSprite *u = unit_sprite(t->info.unit_name);
    C2D_Image img = C2D_SpriteSheetGetImage(g_isoObjects, u->index);
    draw(g_isoObjects, u->index, t->sx + (ISO_TILE_W - img.subtex->width) / 2 + u->dx,
         t->sy + ISO_TILE_H - img.subtex->height + u->dy, NULL);
    draw_flag(t->sx + 10, t->sy - 4, t->info.unit_owner);
}

// The same as draw_unit(), at a place between two tiles and maybe fading.
void iso_anim_unit(const MapDraw *d)
{
    const IsoUnitSprite *u = unit_sprite(d->name);
    C2D_Image img = C2D_SpriteSheetGetImage(g_isoObjects, u->index);
    int bx = (int)(d->x + 0.5f), by = (int)(d->y + 0.5f);
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, d->alpha);
    float z = d->front ? ANIM_Z_FRONT : ANIM_Z_UNIT;
    float zf = d->front ? ANIM_Z_FRONT_FLAG : ANIM_Z_FLAG;
    C2D_DrawImageAt(img, bx + (ISO_TILE_W - img.subtex->width) / 2 + u->dx,
                    by + ISO_TILE_H - img.subtex->height + u->dy, z,
                    d->alpha < 1.0f ? &tint : NULL, 1.0f, 1.0f);
    u32 black = render_anim_alpha(C2D_Color32(0, 0, 0, 0xFF), d->alpha);
    int fx = bx + 10, fy = by - 4;
    C2D_DrawRectSolid(fx, fy, zf, 11, 8, black);
    C2D_DrawRectSolid(fx + 1, fy + 1, zf + 0.0005f, 9, 6, render_anim_alpha(owner_color(d->owner), d->alpha));
    C2D_DrawRectSolid(fx, fy + 8, zf, 2, 6, black);
}

void iso_draw_pieces(const IsoTile *tiles, int n, int sel_x, int sel_y, int goto_x, int goto_y)
{
    init_text();
    for (int i = 0; i < n; i++) {
        const IsoTile *t = &tiles[i];
        const TileInfo *info = &t->info;
        bool city = info->city_owner >= 0;
        bool unit = !city && info->visibility == 2 && info->unit_owner >= 0;
        // A unit that an animation draws itself is not drawn here too.
        int units = info->num_units;
        if (unit && map_anim_active()) {
            bool show_top;
            units = map_anim_units_left(info->num_units, info->unit_id, &show_top);
            unit = show_top;
        }

        if (t->x == sel_x && t->y == sel_y) {
            draw_object(ISO_SELECT, t);
        }
        if (city) {
            draw_city(t);
        } else if (unit) {
            draw_unit(t);
        }
        if (info->has_fortress && !city) {
            C2D_ImageTint fog;
            C2D_PlainImageTint(&fog, C2D_Color32(0, 0, 0, 0xFF), 0.4f);
            draw_tall(ISO_FORTRESS_FG, t, info->visibility == 1 ? &fog : NULL);
        }
        if (unit && units > 1) {
            // Beside the flag: a city name one row up ends above this.
            draw_count(units, t->sx + 22, t->sy - 5);
        }
        if (t->x == goto_x && t->y == goto_y) {
            draw_object(ISO_GOTO, t);
        }
    }
    // After all pieces, so that nothing in the rows in front covers a name.
    for (int i = 0; i < n; i++) {
        if (tiles[i].info.city_owner >= 0) {
            draw_city_label(&tiles[i]);
        }
    }
}
