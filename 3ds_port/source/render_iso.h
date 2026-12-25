#ifndef RENDER_ISO_H
#define RENDER_ISO_H

#include <citro2d.h>
#include <stdbool.h>

#include "game_loop.h"
#include "map_anim.h"

// The isometric map, drawn with sprites from Freeciv's amplio2 tileset.
// view.h says where the tiles are.
//
// render_iso.c collects the visible tiles once a frame and hands the same list
// to each layer. Everything is drawn at ISO_Z: the depth test lets a later
// sprite cover an earlier one, so the order of the calls is the only thing that
// decides what is on top.

#define ISO_Z 0.5f

typedef struct {
    int x, y;      // map tile, already wrapped
    int sx, sy;    // top left corner of its 64x32 box on the screen
    TileInfo info; // info.visibility is never 0: unknown tiles are left out
} IsoTile;

#define ISO_MAX_TILES 180

// Function table so the isometric layers can draw from the live game or from
// a standalone scene (menu_scene.c) without calling game functions.
typedef struct {
    void (*get_map_dimensions)(int *w, int *h);
    bool (*map_wraps_x)(void);
    bool (*map_wraps_y)(void);
    void (*get_tile_info)(int x, int y, TileInfo *out);
    void (*get_minimap_tile_info)(int x, int y, MinimapTileInfo *out);
    WaterDepth (*get_tile_water)(int x, int y);
    bool (*has_river_at)(int x, int y);
    bool (*has_road_at)(int x, int y);
    bool (*has_rail_at)(int x, int y);
    bool (*has_maglev_at)(int x, int y);
} IsoSource;

extern C2D_SpriteSheet g_isoTerrain; // gfx/iso_terrain.t3s
extern C2D_SpriteSheet g_isoObjects; // gfx/iso_objects.t3s

// Loads the sprites. Returns false if they are missing.
bool render_iso_init(void);
bool render_iso_ready(void);
void render_iso_deinit(void);

// Selects the data source for the iso layers. NULL restores the live game.
void iso_set_source(const IsoSource *src);
const IsoSource *iso_get_source(void);

void render_iso_map(int cam_x, int cam_y, int sel_x, int sel_y, int armed_unit_id,
                    int goto_x, int goto_y);
// Redraws the last frame collected by render_iso_map() without reading the game.
void render_iso_draw_cached(void);
bool render_iso_has_cache(void);
// For map_anim.c: the visibility of a tile of the last frame (0 if it is not there),
// and a change to it, so that a busy turn can move units on the cached map.
int render_iso_probe(int x, int y);
void render_iso_cache_edit(const MapEdit *e);
void render_iso_forget_cache(void);

// --- The layers, in drawing order. Tiles are in back to front order. ---

// render_iso_terrain.c: ocean, land with soft edges, rivers, hills, mountains,
// forest, jungle.
void iso_draw_terrain(const IsoTile *tiles, int n);
void iso_terrain_save_cache(int n);
void iso_draw_terrain_cached(void);
// render_iso_objects.c: irrigation, roads, mines, resources, huts, pollution,
// borders, fog, the edge to unknown tiles.
void iso_draw_extras(const IsoTile *tiles, int n);
void iso_draw_extras_save(const IsoTile *tiles, int n);
void iso_draw_extras_cached(const IsoTile *tiles, int n);
// render_iso_objects.c: cities, units, the selection and the goto marker.
void iso_draw_pieces(const IsoTile *tiles, int n, int sel_x, int sel_y, int goto_x, int goto_y);
// A unit that map_anim.c moves over the map, above everything else.
void iso_anim_unit(const MapDraw *d);

#endif // RENDER_ISO_H
