#include "view.h"

ViewMode g_view = VIEW_ISO;

#define HALF_W (ISO_TILE_W / 2)
#define HALF_H (ISO_TILE_H / 2)

static int floor_div(int a, int b)
{
    int q = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

void view_tile_to_world(int x, int y, int *wx, int *wy)
{
    if (g_view == VIEW_ISO) {
        *wx = (x - y) * HALF_W - HALF_W;
        *wy = (x + y) * HALF_H;
    } else {
        *wx = x * OVERHEAD_TILE_PX;
        *wy = y * OVERHEAD_TILE_PX;
    }
}

void view_world_to_tile(int wx, int wy, int *x, int *y)
{
    if (g_view == VIEW_ISO) {
        // Solves view_tile_to_world() for x and y. The tile's top corner is in
        // the middle of its box. ISO_TILE_W is twice ISO_TILE_H.
        *x = floor_div(wx + 2 * wy, ISO_TILE_W);
        *y = floor_div(2 * wy - wx, ISO_TILE_W);
    } else {
        *x = floor_div(wx, OVERHEAD_TILE_PX);
        *y = floor_div(wy, OVERHEAD_TILE_PX);
    }
}

void view_center_camera(int x, int y, int *cam_x, int *cam_y)
{
    int w = g_view == VIEW_ISO ? ISO_TILE_W : OVERHEAD_TILE_PX;
    int h = g_view == VIEW_ISO ? ISO_TILE_H : OVERHEAD_TILE_PX;
    view_tile_to_world(x, y, cam_x, cam_y);
    *cam_x += w / 2 - 160;
    *cam_y += h / 2 - 120;
}

bool view_wrap(int *v, int size, bool wraps)
{
    if (wraps && size > 0) {
        *v = ((*v % size) + size) % size;
    }
    return *v >= 0 && *v < size;
}

MoveDir view_dpad_to_map_dir(MoveDir pressed, bool by_map)
{
    return g_view == VIEW_ISO && !by_map ? (MoveDir)((pressed + 7) % 8) : pressed;
}

void view_iso_visible(int cam_x, int cam_y, int w, int h, int overhang,
                      ViewTileFn visit, void *ctx)
{
    // x + y is constant along a row of diamonds, x - y along a column.
    int first_row = floor_div(cam_y - ISO_TILE_H, HALF_H) + 1;
    int last_row = floor_div(cam_y + h + overhang - 1, HALF_H);
    int first_col = floor_div(cam_x - HALF_W, HALF_W) + 1;
    int last_col = floor_div(cam_x + w + HALF_W - 1, HALF_W);
    for (int row = first_row; row <= last_row; row++) {
        for (int col = first_col; col <= last_col; col++) {
            if ((row + col) & 1) {
                continue; // no tile there: x and y would not be whole numbers
            }
            visit((row + col) / 2, (row - col) / 2, col * HALF_W - HALF_W - cam_x,
                  row * HALF_H - cam_y, ctx);
        }
    }
}
