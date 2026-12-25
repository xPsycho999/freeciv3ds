#include "render_iso.h"

#include <stdio.h>

#include "view.h"

// A mountain is taller than its tile and reaches into the rows above.
#define OVERHANG 16

C2D_SpriteSheet g_isoTerrain;
C2D_SpriteSheet g_isoObjects;

static IsoTile s_tiles[ISO_MAX_TILES];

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
}

static void collect(int x, int y, int sx, int sy, void *ctx)
{
    Collect *c = ctx;
    bool on_x = view_wrap(&x, c->map_w, map_wraps_x());
    bool on_y = view_wrap(&y, c->map_h, map_wraps_y());
    if (!on_x || !on_y || c->n >= ISO_MAX_TILES) {
        return;
    }
    IsoTile *t = &s_tiles[c->n];
    get_tile_info(x, y, &t->info);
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
    Collect c = { .sel_x = sel_x, .sel_y = sel_y, .armed_unit_id = armed_unit_id };
    get_map_dimensions(&c.map_w, &c.map_h);
    view_iso_visible(cam_x, cam_y, 320, 240, OVERHANG, collect, &c);
    iso_draw_terrain(s_tiles, c.n);
    iso_draw_extras(s_tiles, c.n);
    iso_draw_pieces(s_tiles, c.n, sel_x, sel_y, goto_x, goto_y);
}
