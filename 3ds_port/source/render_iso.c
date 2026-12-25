#include "render_iso.h"

#include <stdio.h>

#include "render_anim.h"
#include "view.h"

// A mountain is taller than its tile and reaches into the rows above.
#define OVERHANG 16

C2D_SpriteSheet g_isoTerrain;
C2D_SpriteSheet g_isoObjects;

static IsoTile s_tiles[ISO_MAX_TILES];
static int s_last_n = 0;
static int s_last_sel_x = -1, s_last_sel_y = -1;
static int s_last_goto_x = -1, s_last_goto_y = -1;
static int s_last_cam_x, s_last_cam_y;
static bool s_have_cache = false;

static const IsoSource s_game_source = {
    .get_map_dimensions = get_map_dimensions,
    .map_wraps_x = map_wraps_x,
    .map_wraps_y = map_wraps_y,
    .get_tile_info = get_tile_info,
    .get_minimap_tile_info = get_minimap_tile_info,
    .get_tile_water = get_tile_water,
    .has_river_at = has_river_at,
    .has_road_at = has_road_at,
    .has_rail_at = has_rail_at,
    .has_maglev_at = has_maglev_at,
};
static const IsoSource *s_source = &s_game_source;

void iso_set_source(const IsoSource *src)
{
    s_source = src ? src : &s_game_source;
}

const IsoSource *iso_get_source(void)
{
    return s_source ? s_source : &s_game_source;
}

typedef struct { int n, map_w, map_h, sel_x, sel_y, armed_unit_id; } Collect;

static C2D_SpriteSheet load_sheet(const char *path)
{
    C2D_SpriteSheet sheet = C2D_SpriteSheetLoad(path);
    if (!sheet) {
        printf("Failed to load %s\n", path);
        return NULL;
    }
    // See main.c: filtering draws a white halo around the sprites.
    C2D_Image img = C2D_SpriteSheetGetImage(sheet, 0);
    if (img.tex) {
        C3D_TexSetFilter(img.tex, GPU_NEAREST, GPU_NEAREST);
    }
    return sheet;
}

bool render_iso_init(void)
{
    g_isoTerrain = load_sheet("romfs:/gfx/iso_terrain.t3x");
    g_isoObjects = load_sheet("romfs:/gfx/iso_objects.t3x");
    return render_iso_ready();
}

bool render_iso_ready(void)
{
    return g_isoTerrain && g_isoObjects;
}

void render_iso_deinit(void)
{
    if (g_isoTerrain) C2D_SpriteSheetFree(g_isoTerrain);
    if (g_isoObjects) C2D_SpriteSheetFree(g_isoObjects);
    g_isoTerrain = g_isoObjects = NULL;
    s_have_cache = false;
}

void render_iso_forget_cache(void)
{
    s_have_cache = false;
    s_last_n = 0;
}

bool render_iso_has_cache(void)
{
    return s_have_cache;
}

static void collect(int x, int y, int sx, int sy, void *ctx)
{
    Collect *c = ctx;
    const IsoSource *src = iso_get_source();
    bool on_x = view_wrap(&x, c->map_w, src->map_wraps_x());
    bool on_y = view_wrap(&y, c->map_h, src->map_wraps_y());
    if (!on_x || !on_y || c->n >= ISO_MAX_TILES) {
        return;
    }
    IsoTile *t = &s_tiles[c->n];
    src->get_tile_info(x, y, &t->info);
    if (t->info.visibility == 0) {
        return;
    }
    if (x == c->sel_x && y == c->sel_y) {
        tile_info_show_unit(&t->info, x, y, c->armed_unit_id);
    }
    t->x = x;
    t->y = y;
    t->sx = sx;
    t->sy = sy;
    c->n++;
}

void render_iso_map(int cam_x, int cam_y, int sel_x, int sel_y, int armed_unit_id,
                    int goto_x, int goto_y)
{
    iso_set_source(NULL);
    Collect c = { .sel_x = sel_x, .sel_y = sel_y, .armed_unit_id = armed_unit_id };
    iso_get_source()->get_map_dimensions(&c.map_w, &c.map_h);
    view_iso_visible(cam_x, cam_y, 320, 240, OVERHANG, collect, &c);
    iso_draw_terrain(s_tiles, c.n);
    iso_terrain_save_cache(c.n);
    iso_draw_extras_save(s_tiles, c.n);
    iso_draw_pieces(s_tiles, c.n, sel_x, sel_y, goto_x, goto_y);
    render_anim_draw(cam_x, cam_y, iso_anim_unit);

    s_last_cam_x = cam_x;
    s_last_cam_y = cam_y;
    s_last_n = c.n;
    s_last_sel_x = sel_x;
    s_last_sel_y = sel_y;
    s_last_goto_x = goto_x;
    s_last_goto_y = goto_y;
    s_have_cache = true;
}

void render_iso_draw_cached(void)
{
    if (!s_have_cache || s_last_n <= 0) {
        return;
    }
    iso_draw_terrain_cached();
    iso_draw_extras_cached(s_tiles, s_last_n);
    iso_draw_pieces(s_tiles, s_last_n, s_last_sel_x, s_last_sel_y,
                    s_last_goto_x, s_last_goto_y);
    render_anim_draw(s_last_cam_x, s_last_cam_y, iso_anim_unit);
}

static IsoTile *find_tile(int x, int y)
{
    for (int i = 0; i < s_last_n; i++) {
        if (s_tiles[i].x == x && s_tiles[i].y == y) {
            return &s_tiles[i];
        }
    }
    return NULL;
}

int render_iso_probe(int x, int y)
{
    const IsoTile *t = s_have_cache ? find_tile(x, y) : NULL;
    return t ? t->info.visibility : 0;
}

void render_iso_cache_edit(const MapEdit *e)
{
    IsoTile *t = s_have_cache ? find_tile(e->x, e->y) : NULL;
    if (t) {
        map_edit_apply(&t->info, e);
    }
}
