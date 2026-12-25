#include "render_iso.h"

#include <string.h>

#include "iso_sprites.h"
#include "view.h"

// Cells around the visible tiles, indexed by their offset from each other. They
// are not wrapped, so that neighbours are plain +1 and -1 on every map. The
// screen needs about 20 cells each way.
#define GRID 32
#define MARGIN 2

typedef enum { CELL_UNREAD, CELL_OFF_MAP, CELL_UNKNOWN, CELL_KNOWN } CellState;

typedef struct {
    u8 state, terrain, water, river;
    u8 corner_done;  // the ocean sprite at this tile's lower corner is drawn
    u8 spilled;      // an ocean sprite reaches into this cell, which has no map
} Cell;

static Cell s_grid[GRID][GRID];
static u8 s_gx[ISO_MAX_TILES], s_gy[ISO_MAX_TILES];

// What turns a cell back into a map tile and a screen position.
static int s_x0, s_y0, s_sx0, s_sy0, s_map_w, s_map_h;

// Saved live-map terrain grid so busy frames redraw with zero game reads.
// Kept separate from s_grid so menu_scene.c can use iso_draw_terrain() freely.
typedef struct {
    Cell grid[GRID][GRID];
    u8 gx[ISO_MAX_TILES], gy[ISO_MAX_TILES];
    int n, x0, y0, sx0, sy0, map_w, map_h;
    int tile_sx[ISO_MAX_TILES], tile_sy[ISO_MAX_TILES];
} TerrainCache;
static TerrainCache s_cache;
static bool s_in_cache = false;

// The four edge neighbours, in the order of the blend and outlet sprites and of
// the nesw bits.
static const int DX[4] = { 0, 1, 0, -1 };
static const int DY[4] = { -1, 0, 1, 0 };
// Where the 32x16 blend quarter of each of them lies in the 64x32 box.
static const int QX[4] = { 32, 32, 0, 0 };
static const int QY[4] = { 0, 16, 16, 0 };

static void draw(int index, int x, int y)
{
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_isoTerrain, index), x, y, ISO_Z, NULL, 1.0f, 1.0f);
}

static void cell_pos(int gx, int gy, int *sx, int *sy)
{
    *sx = s_sx0 + (gx - gy) * (ISO_TILE_W / 2);
    *sy = s_sy0 + (gx + gy) * (ISO_TILE_H / 2);
}

// Reads a tile that is not in the list, the first time it is asked for.
static Cell *cell(int gx, int gy)
{
    Cell *c = &s_grid[gy][gx];
    if (c->state != CELL_UNREAD) {
        return c;
    }
    if (s_in_cache) {
        c->state = CELL_OFF_MAP;
        return c;
    }
    const IsoSource *src = iso_get_source();
    int x = s_x0 + gx, y = s_y0 + gy;
    bool on_x = view_wrap(&x, s_map_w, src->map_wraps_x());
    bool on_y = view_wrap(&y, s_map_h, src->map_wraps_y());
    if (!on_x || !on_y) {
        c->state = CELL_OFF_MAP;
        return c;
    }
    MinimapTileInfo info;
    src->get_minimap_tile_info(x, y, &info);
    if (info.visibility == 0) {
        c->state = CELL_UNKNOWN; // and nothing else, so nothing can leak
        return c;
    }
    c->state = CELL_KNOWN;
    c->terrain = info.terrain;
    c->water = info.terrain == TERRAIN_OCEAN ? src->get_tile_water(x, y) : WATER_NONE;
    c->river = src->has_river_at(x, y);
    return c;
}

// Places the listed tiles in the grid.
static void fill_grid(const IsoTile *tiles, int n)
{
    const IsoSource *src = iso_get_source();
    static signed char dx[ISO_MAX_TILES], dy[ISO_MAX_TILES];
    int min_x = 0, min_y = 0;
    for (int i = 0; i < n; i++) {
        // From the screen position, because x and y jump at the seam.
        int col = (tiles[i].sx - tiles[0].sx) / (ISO_TILE_W / 2);
        int row = (tiles[i].sy - tiles[0].sy) / (ISO_TILE_H / 2);
        dx[i] = (row + col) / 2;
        dy[i] = (row - col) / 2;
        if (dx[i] < min_x) min_x = dx[i];
        if (dy[i] < min_y) min_y = dy[i];
    }

    int ax = MARGIN - min_x, ay = MARGIN - min_y; // the cell of tiles[0]
    s_x0 = tiles[0].x - ax;
    s_y0 = tiles[0].y - ay;
    s_sx0 = tiles[0].sx - (ax - ay) * (ISO_TILE_W / 2);
    s_sy0 = tiles[0].sy - (ax + ay) * (ISO_TILE_H / 2);
    src->get_map_dimensions(&s_map_w, &s_map_h);

    memset(s_grid, 0, sizeof(s_grid));
    for (int i = 0; i < n; i++) {
        s_gx[i] = ax + dx[i];
        s_gy[i] = ay + dy[i];
        s_cache.tile_sx[i] = tiles[i].sx;
        s_cache.tile_sy[i] = tiles[i].sy;
        Cell *c = &s_grid[s_gy[i]][s_gx[i]];
        c->state = CELL_KNOWN;
        c->terrain = tiles[i].info.terrain;
        c->water = c->terrain == TERRAIN_OCEAN ? src->get_tile_water(tiles[i].x, tiles[i].y)
                                               : WATER_NONE;
        c->river = tiles[i].info.has_river;
    }
}

// The ocean sprite on the lower corner of the cell (gx, gy). `self` is the depth
// of the water tile that needs it, used where a neighbour is unknown.
static void draw_corner(int gx, int gy, int self)
{
    Cell *c = &s_grid[gy][gx];
    if (c->corner_done) {
        return;
    }
    c->corner_done = 1;

    // n, e, s, w of the corner.
    static const int ox[4] = { 0, 1, 1, 0 }, oy[4] = { 0, 0, 1, 1 };
    int index = 0;
    for (int i = 0; i < 4; i++) {
        Cell *o = cell(gx + ox[i], gy + oy[i]);
        if (o->state != CELL_KNOWN) {
            o->spilled = 1;
        }
        index = index * 3 + (o->state == CELL_KNOWN ? o->water : self);
    }
    int sx, sy;
    cell_pos(gx, gy, &sx, &sy);
    draw(ISO_OCEAN + index, sx, sy + ISO_TILE_H / 2);
}

static void draw_ocean(int n)
{
    for (int i = 0; i < n; i++) {
        int gx = s_gx[i], gy = s_gy[i];
        int water = s_grid[gy][gx].water;
        if (water == WATER_NONE) {
            continue;
        }
        draw_corner(gx - 1, gy - 1, water); // top
        draw_corner(gx, gy - 1, water);     // right
        draw_corner(gx - 1, gy, water);     // left
        draw_corner(gx, gy, water);         // bottom
    }

    // The sea ends where the known map ends: paint over what reaches further,
    // in the colour main.c clears the bottom screen with.
    C2D_Image diamond = C2D_SpriteSheetGetImage(g_isoTerrain, ISO_GROUND);
    C2D_ImageTint blank;
    C2D_PlainImageTint(&blank, C2D_Color32(0x10, 0x10, 0x10, 0xFF), 1.0f);
    for (int gy = 0; gy < GRID; gy++) {
        for (int gx = 0; gx < GRID; gx++) {
            if (s_grid[gy][gx].spilled) {
                int sx, sy;
                cell_pos(gx, gy, &sx, &sy);
                C2D_DrawImageAt(diamond, sx, sy, ISO_Z, &blank, 1.0f, 1.0f);
            }
        }
    }
}

// Land, with the neighbours' ground dithered over the edges. Both sides of an
// edge do this, as in Freeciv's fill_terrain_sprite_blending().
static void draw_land_xy(const int *sx_arr, const int *sy_arr, int n)
{
    for (int i = 0; i < n; i++) {
        int gx = s_gx[i], gy = s_gy[i];
        int terrain = s_grid[gy][gx].terrain;
        if (terrain == TERRAIN_OCEAN) {
            continue;
        }
        // The ground and blend families start at grassland, the first land.
        draw(ISO_GROUND + terrain - TERRAIN_GRASSLAND, sx_arr[i], sy_arr[i]);
        for (int d = 0; d < 4; d++) {
            const Cell *o = cell(gx + DX[d], gy + DY[d]);
            if (o->state == CELL_KNOWN && o->terrain != TERRAIN_OCEAN && o->terrain != terrain) {
                draw(ISO_BLEND + (o->terrain - TERRAIN_GRASSLAND) * 4 + d,
                     sx_arr[i] + QX[d], sy_arr[i] + QY[d]);
            }
        }
    }
}

// Like Freeciv, a river joins other rivers and the sea, and shows its mouth on
// the water tile.
static void draw_rivers_xy(const int *sx_arr, const int *sy_arr, int n)
{
    for (int i = 0; i < n; i++) {
        int gx = s_gx[i], gy = s_gy[i];
        const Cell *c = &s_grid[gy][gx];
        if (c->terrain == TERRAIN_OCEAN) {
            for (int d = 0; d < 4; d++) {
                const Cell *o = cell(gx + DX[d], gy + DY[d]);
                if (o->state == CELL_KNOWN && o->river) {
                    draw(ISO_OUTLET + d, sx_arr[i], sy_arr[i]);
                }
            }
        } else if (c->river) {
            int bits = 0;
            for (int d = 0; d < 4; d++) {
                const Cell *o = cell(gx + DX[d], gy + DY[d]);
                if (o->state == CELL_KNOWN && (o->river || o->terrain == TERRAIN_OCEAN)) {
                    bits |= 1 << d;
                }
            }
            draw(ISO_RIVER + bits, sx_arr[i], sy_arr[i]);
        }
    }
}

// The terrain that joins up with `terrain` in amplio2.tilespec's match types.
static int relief_group(int terrain)
{
    switch (terrain) {
    case TERRAIN_HILLS:
    case TERRAIN_MOUNTAINS: return 1;
    case TERRAIN_FOREST:
    case TERRAIN_JUNGLE:    return 2;
    default:                return 0;
    }
}

static void draw_relief_xy(const int *sx_arr, const int *sy_arr, int n)
{
    for (int i = 0; i < n; i++) {
        int gx = s_gx[i], gy = s_gy[i];
        int terrain = s_grid[gy][gx].terrain;
        int family;
        switch (terrain) {
        case TERRAIN_HILLS:     family = ISO_RELIEF_HILLS; break;
        case TERRAIN_MOUNTAINS: family = ISO_RELIEF_MOUNTAINS; break;
        case TERRAIN_FOREST:    family = ISO_RELIEF_FOREST; break;
        case TERRAIN_JUNGLE:    family = ISO_RELIEF_JUNGLE; break;
        default:                continue;
        }
        int bits = 0;
        for (int d = 0; d < 4; d++) {
            const Cell *o = cell(gx + DX[d], gy + DY[d]);
            // An unknown neighbour counts as more of the same.
            if (o->state == CELL_UNKNOWN
                || (o->state == CELL_KNOWN && relief_group(o->terrain) == relief_group(terrain))) {
                bits |= 1 << d;
            }
        }
        C2D_Image img = C2D_SpriteSheetGetImage(g_isoTerrain, family + bits);
        C2D_DrawImageAt(img, sx_arr[i] + (ISO_TILE_W - img.subtex->width) / 2,
                        sy_arr[i] + ISO_TILE_H - img.subtex->height, ISO_Z, NULL, 1.0f, 1.0f);
    }
}

void iso_draw_terrain(const IsoTile *tiles, int n)
{
    if (n == 0) {
        return;
    }
    s_in_cache = false;
    fill_grid(tiles, n);
    draw_ocean(n);
    draw_land_xy(s_cache.tile_sx, s_cache.tile_sy, n);
    draw_relief_xy(s_cache.tile_sx, s_cache.tile_sy, n);
    draw_rivers_xy(s_cache.tile_sx, s_cache.tile_sy, n); // over the hills, as in Freeciv, or they would vanish
}

void iso_terrain_save_cache(int n)
{
    if (n <= 0) {
        s_cache.n = 0;
        return;
    }
    memcpy(s_cache.grid, s_grid, sizeof(s_grid));
    memcpy(s_cache.gx, s_gx, sizeof(s_gx));
    memcpy(s_cache.gy, s_gy, sizeof(s_gy));
    s_cache.n = n;
    s_cache.x0 = s_x0;
    s_cache.y0 = s_y0;
    s_cache.sx0 = s_sx0;
    s_cache.sy0 = s_sy0;
    s_cache.map_w = s_map_w;
    s_cache.map_h = s_map_h;
}

void iso_draw_terrain_cached(void)
{
    if (s_cache.n <= 0) {
        return;
    }
    memcpy(s_grid, s_cache.grid, sizeof(s_grid));
    for (int gy = 0; gy < GRID; gy++) {
        for (int gx = 0; gx < GRID; gx++) {
            s_grid[gy][gx].corner_done = 0;
            s_grid[gy][gx].spilled = 0;
        }
    }
    memcpy(s_gx, s_cache.gx, sizeof(s_gx));
    memcpy(s_gy, s_cache.gy, sizeof(s_gy));
    s_x0 = s_cache.x0;
    s_y0 = s_cache.y0;
    s_sx0 = s_cache.sx0;
    s_sy0 = s_cache.sy0;
    s_map_w = s_cache.map_w;
    s_map_h = s_cache.map_h;

    s_in_cache = true;
    draw_ocean(s_cache.n);
    draw_land_xy(s_cache.tile_sx, s_cache.tile_sy, s_cache.n);
    draw_relief_xy(s_cache.tile_sx, s_cache.tile_sy, s_cache.n);
    draw_rivers_xy(s_cache.tile_sx, s_cache.tile_sy, s_cache.n);
    s_in_cache = false;
}
