#include "menu_scene.h"

#include <string.h>

#include "ui_anim.h"
#include "view.h"

// Tall mountains reach above their diamond box.
#define SCENE_OVERHANG 16

// Handcrafted 16x16 torus map: sea with deep water and coast, forest, hills,
// mountains, a river flowing to the sea, roads linking cities, ships and units.
// Characters: ~ ocean, g grassland, p plains, h hills, f forest, m mountains, d desert.
static const char *const TERRAIN_MAP[MENU_SCENE_H] = {
    "~~~~~~gggg~~~~~~", // 0
    "~~~~~ghmhgf~~~~~", // 1
    "~~~~ghhhgggf~~~~", // 2
    "~~~~gggggfg~~~~~", // 3
    "~~~~~~ggggf~~~g~", // 4
    "~~~~gggggggffgg~", // 5
    "~~~ghfgggggggh~~", // 6
    "~~ghmhgggggggg~~", // 7
    "~~gfgggggggggg~~", // 8
    "~~~fggggggggg~~~", // 9
    "~~~ggggggggg~~~~", // 10
    "~~~~ggfgggg~~~g~", // 11
    "~~~~~fgggg~~~gf~", // 12
    "~~~~~~ggg~~~ff~~", // 13
    "~~~~~~~g~~~fgg~~", // 14
    "~~~~~~gg~~~~f~~~", // 15
};

// River channel winding from the central hills to the southern and eastern bays.
static const char *const RIVER_MAP[MENU_SCENE_H] = {
    "................", // 0
    "................", // 1
    ".......r........", // 2
    ".......r........", // 3
    ".......r........", // 4
    "......rr........", // 5
    "......r.........", // 6
    "......r.........", // 7
    ".......r........", // 8
    ".......rr.......", // 9
    "........rr......", // 10
    ".........r......", // 11
    ".........r......", // 12
    "................", // 13
    "................", // 14
    "................", // 15
};

// Road network linking the cities.
static const char *const ROAD_MAP[MENU_SCENE_H] = {
    "................", // 0
    "................", // 1
    "................", // 2
    "................", // 3
    "................", // 4
    "........o.......", // 5
    ".......oo.......", // 6
    ".......o........", // 7
    ".......oo.......", // 8
    ".....ooo.o......", // 9
    "....o.....o.....", // 10
    "................", // 11
    "................", // 12
    "................", // 13
    "................", // 14
    "................", // 15
};

// Landmarks: cities, ships and units.
typedef struct {
    int x, y;
    int owner;
    const char *city_name;
    const char *city_style;
    int city_image;
    bool city_walls;
    const char *unit_name;
} ScenePiece;

static const ScenePiece PIECES[] = {
    // Cities
    {  7,  8, 0, "Aurelia",  "city.classical", 2, true,  NULL },
    { 10, 10, 0, "Portus",   "city.classical", 1, false, NULL },
    {  9,  5, 1, "Silvanus", "city.european",  1, true,  NULL },
    // Units on land
    {  5,  9, 0, NULL, NULL, 0, false, "Horsemen" },
    {  8,  7, 0, NULL, NULL, 0, false, "Legion" },
    {  6, 10, 0, NULL, NULL, 0, false, "Settlers" },
    { 11,  6, 1, NULL, NULL, 0, false, "Archers" },
    {  4,  7, 0, NULL, NULL, 0, false, "Warriors" },
    // Ships on coastal sea
    { 13,  9, 0, NULL, NULL, 0, false, "Caravel" },
    {  2, 11, 1, NULL, NULL, 0, false, "Trireme" },
    { 14,  3, 0, NULL, NULL, 0, false, "Trireme" },
};
#define PIECE_COUNT ((int)(sizeof(PIECES) / sizeof(PIECES[0])))

typedef struct { int x, y; const char *tag; } SceneResource;
static const SceneResource RESOURCES[] = {
    {  4, 10, "ts.wheat" },
    { 12, 11, "ts.fish" },
    {  1,  9, "ts.fish" },
    {  5,  1, "ts.forest_game" },
};
#define RESOURCE_COUNT ((int)(sizeof(RESOURCES) / sizeof(RESOURCES[0])))

static IsoTile s_scene_tiles[ISO_MAX_TILES];

static int wrap_coord(int v, int size)
{
    int r = v % size;
    return r < 0 ? r + size : r;
}

static TerrainType terrain_at(int x, int y)
{
    x = wrap_coord(x, MENU_SCENE_W);
    y = wrap_coord(y, MENU_SCENE_H);
    switch (TERRAIN_MAP[y][x]) {
    case 'g': return TERRAIN_GRASSLAND;
    case 'p': return TERRAIN_PLAINS;
    case 'd': return TERRAIN_DESERT;
    case 'h': return TERRAIN_HILLS;
    case 'f': return TERRAIN_FOREST;
    case 'm': return TERRAIN_MOUNTAINS;
    default:  return TERRAIN_OCEAN;
    }
}

static bool scene_river(int x, int y)
{
    x = wrap_coord(x, MENU_SCENE_W);
    y = wrap_coord(y, MENU_SCENE_H);
    return RIVER_MAP[y][x] == 'r' && terrain_at(x, y) != TERRAIN_OCEAN;
}

static bool scene_road(int x, int y)
{
    x = wrap_coord(x, MENU_SCENE_W);
    y = wrap_coord(y, MENU_SCENE_H);
    if (terrain_at(x, y) == TERRAIN_OCEAN) {
        return false;
    }
    if (ROAD_MAP[y][x] == 'o') {
        return true;
    }
    for (int i = 0; i < PIECE_COUNT; i++) {
        if (PIECES[i].city_name && PIECES[i].x == x && PIECES[i].y == y) {
            return true;
        }
    }
    return false;
}

static bool scene_rail(int x, int y)   { (void)x; (void)y; return false; }
static bool scene_maglev(int x, int y) { (void)x; (void)y; return false; }
static bool scene_wraps_x(void)        { return true; }
static bool scene_wraps_y(void)        { return true; }

static void scene_dims(int *w, int *h)
{
    *w = MENU_SCENE_W;
    *h = MENU_SCENE_H;
}

static WaterDepth scene_water(int x, int y)
{
    x = wrap_coord(x, MENU_SCENE_W);
    y = wrap_coord(y, MENU_SCENE_H);
    if (terrain_at(x, y) != TERRAIN_OCEAN) {
        return WATER_NONE;
    }
    // Any adjacent land tile (8-way) makes this coastal shallow water.
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            if (terrain_at(x + dx, y + dy) != TERRAIN_OCEAN) {
                return WATER_SHALLOW;
            }
        }
    }
    return WATER_DEEP;
}

static int tile_owner_at(int x, int y)
{
    (void)x;
    (void)y;
    // Omit territory border zigzags on the title scene so the atlas stays calm
    // and well under the per-frame sprite budget.
    return -1;
}

static void scene_tile_info(int x, int y, TileInfo *out)
{
    x = wrap_coord(x, MENU_SCENE_W);
    y = wrap_coord(y, MENU_SCENE_H);
    memset(out, 0, sizeof(*out));
    out->terrain = terrain_at(x, y);
    out->unit_owner = -1;
    out->unit_id = -1;
    out->city_owner = -1;
    out->city_id = -1;
    out->tile_owner = tile_owner_at(x, y);
    out->visibility = 2; // always fully visible
    out->darkness_idx = 0;
    out->has_river = scene_river(x, y);
    out->has_road = scene_road(x, y);

    if (out->tile_owner >= 0) {
        out->border_n = (tile_owner_at(x, y - 1) != out->tile_owner);
        out->border_e = (tile_owner_at(x + 1, y) != out->tile_owner);
        out->border_s = (tile_owner_at(x, y + 1) != out->tile_owner);
        out->border_w = (tile_owner_at(x - 1, y) != out->tile_owner);
    }

    // Light farmland near the capital along the river.
    if ((x == 6 && y == 9) || (x == 8 && y == 9)) {
        out->has_irrigation = true;
    }

    for (int i = 0; i < RESOURCE_COUNT; i++) {
        if (RESOURCES[i].x == x && RESOURCES[i].y == y) {
            strncpy(out->resource_tag, RESOURCES[i].tag, sizeof(out->resource_tag) - 1);
            break;
        }
    }

    for (int i = 0; i < PIECE_COUNT; i++) {
        if (PIECES[i].x != x || PIECES[i].y != y) {
            continue;
        }
        if (PIECES[i].city_name) {
            out->city_owner = PIECES[i].owner;
            out->city_id = i + 1;
            out->city_size = PIECES[i].city_walls ? 5 : 3;
            out->city_image = PIECES[i].city_image;
            out->city_walls = PIECES[i].city_walls;
            strncpy(out->city_name, PIECES[i].city_name, sizeof(out->city_name) - 1);
            strncpy(out->city_style, PIECES[i].city_style, sizeof(out->city_style) - 1);
        } else if (PIECES[i].unit_name) {
            out->unit_owner = PIECES[i].owner;
            out->unit_id = 100 + i;
            out->num_units = 1;
            strncpy(out->unit_name, PIECES[i].unit_name, sizeof(out->unit_name) - 1);
        }
    }
}

static void scene_minimap_info(int x, int y, MinimapTileInfo *out)
{
    x = wrap_coord(x, MENU_SCENE_W);
    y = wrap_coord(y, MENU_SCENE_H);
    out->terrain = terrain_at(x, y);
    out->visibility = 2;
    out->unit_owner = -1;
    out->city_owner = -1;
    for (int i = 0; i < PIECE_COUNT; i++) {
        if (PIECES[i].x == x && PIECES[i].y == y) {
            if (PIECES[i].city_name) out->city_owner = PIECES[i].owner;
            else if (PIECES[i].unit_name) out->unit_owner = PIECES[i].owner;
        }
    }
}

static const IsoSource s_scene_source = {
    .get_map_dimensions = scene_dims,
    .map_wraps_x = scene_wraps_x,
    .map_wraps_y = scene_wraps_y,
    .get_tile_info = scene_tile_info,
    .get_minimap_tile_info = scene_minimap_info,
    .get_tile_water = scene_water,
    .has_river_at = scene_river,
    .has_road_at = scene_road,
    .has_rail_at = scene_rail,
    .has_maglev_at = scene_maglev,
};

const IsoSource *menu_scene_source(void)
{
    return &s_scene_source;
}

void menu_scene_camera(uint32_t frame, bool animate, int *cam_x, int *cam_y)
{
    // Base offset centers tile (8, 8) on the 400x240 top screen.
    // Tile (8, 8) box center in world coords: (0, 272).
    const int base_x = -200;
    const int base_y = 152;
    if (!animate) {
        *cam_x = base_x;
        *cam_y = base_y;
        return;
    }
    uint32_t f = frame % MENU_SCENE_PERIOD_FRAMES;
    // Integer steps keep GPU_NEAREST pixel art crisp with no shimmer.
    // At f = 2048: dx = 1024 == PERIOD_X, dy = 512 == PERIOD_Y -> exact repeat.
    int dx = (int)((f / 2) % MENU_SCENE_PERIOD_X);
    int dy = (int)((f / 4) % MENU_SCENE_PERIOD_Y);
    *cam_x = base_x + dx;
    *cam_y = base_y + dy;
}

static void draw_fallback_bg(int w, int h)
{
    u32 base = C2D_Color32(0x14, 0x1C, 0x28, 0xFF);
    u32 line = C2D_Color32(0x1E, 0x2C, 0x40, 0xFF);
    u32 trim = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    C2D_DrawRectSolid(0, 0, 0.0f, w, h, base);
    for (int y = 24; y < h; y += 24) {
        C2D_DrawRectSolid(0, y, 0.01f, w, 1, line);
    }
    for (int x = 32; x < w; x += 32) {
        C2D_DrawRectSolid(x, 0, 0.01f, 1, h, line);
    }
    C2D_DrawRectSolid(0, 0, 0.02f, w, 2, trim);
    C2D_DrawRectSolid(0, h - 2, 0.02f, w, 2, trim);
}

typedef struct { int n; } SceneCollect;

static void collect_scene(int x, int y, int sx, int sy, void *ctx)
{
    SceneCollect *c = ctx;
    if (c->n >= ISO_MAX_TILES) {
        return;
    }
    int wx = wrap_coord(x, MENU_SCENE_W);
    int wy = wrap_coord(y, MENU_SCENE_H);
    IsoTile *t = &s_scene_tiles[c->n];
    scene_tile_info(wx, wy, &t->info);
    t->x = wx;
    t->y = wy;
    t->sx = sx;
    t->sy = sy;
    c->n++;
}

void menu_scene_draw(int w, int h, int cam_x, int cam_y, bool full_detail, u32 scrim_color)
{
    if (!render_iso_ready()) {
        draw_fallback_bg(w, h);
        return;
    }
    const IsoSource *prev = iso_get_source();
    iso_set_source(&s_scene_source);

    SceneCollect c = { .n = 0 };
    view_iso_visible(cam_x, cam_y, w, h, SCENE_OVERHANG, collect_scene, &c);
    iso_draw_terrain(s_scene_tiles, c.n);
    if (full_detail) {
        iso_draw_extras(s_scene_tiles, c.n);
        iso_draw_pieces(s_scene_tiles, c.n, -1, -1, -1, -1);
    }

    iso_set_source(prev);

    if ((scrim_color >> 24) > 0) {
        C2D_DrawRectSolid(0, 0, 0.6f, w, h, scrim_color);
    }
}

void menu_scene_draw_top(bool animate)
{
    int cam_x, cam_y;
    menu_scene_camera(ui_anim_frame(), animate, &cam_x, &cam_y);
    menu_scene_draw(400, 240, cam_x, cam_y, true, 0);
}

void menu_scene_draw_bottom(bool animate)
{
    int cam_x, cam_y;
    menu_scene_camera(ui_anim_frame(), animate, &cam_x, &cam_y);
    // Offset slightly so the bottom screen continues the atlas calmly.
    menu_scene_draw(320, 240, cam_x + 40, cam_y + 120, false, C2D_Color32(0x10, 0x18, 0x24, 0xCC));
}
