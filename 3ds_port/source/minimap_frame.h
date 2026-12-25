#ifndef MINIMAP_FRAME_H
#define MINIMAP_FRAME_H

#include <math.h>
#include <stdbool.h>

#include "view.h"

// The frame that shows the bottom screen on the minimap, in the isometric view.
// Pure arithmetic: no drawing, so that tests/test_client.c can check it on a PC.
// render.c draws the lines.

typedef struct {
    float x1, y1, x2, y2;
} FrameLine;

#define FRAME_MAX_LINES 64

// The tile position of a world pixel, as floats. This is view_world_to_tile()
// in view.c without the floor. A tile is the square [x, x+1) x [y, y+1), so the
// floor of this position is the tile that view.c picks.
static inline void minimap_iso_tile(float wx, float wy, float *x, float *y)
{
    *x = (wx + 2.0f * wy) / ISO_TILE_W;
    *y = (2.0f * wy - wx) / ISO_TILE_W;
}

// Clips the line to the rectangle [0, w] x [0, h] (Liang-Barsky). False if
// nothing of it is inside.
static inline bool minimap_clip(FrameLine *l, float w, float h)
{
    float dx = l->x2 - l->x1, dy = l->y2 - l->y1;
    const float p[4] = { -dx, dx, -dy, dy };
    const float q[4] = { l->x1, w - l->x1, l->y1, h - l->y1 };
    float t0 = 0.0f, t1 = 1.0f;
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0.0f) {
            if (q[i] < 0.0f) {
                return false; // parallel to this edge, and outside it
            }
            continue;
        }
        float t = q[i] / p[i];
        if (p[i] < 0.0f) {
            if (t > t1) return false;
            if (t > t0) t0 = t;
        } else {
            if (t < t0) return false;
            if (t < t1) t1 = t;
        }
    }
    float x1 = l->x1, y1 = l->y1;
    l->x1 = x1 + t0 * dx;
    l->y1 = y1 + t0 * dy;
    l->x2 = x1 + t1 * dx;
    l->y2 = y1 + t1 * dy;
    return true;
}

// The four edges of the bottom screen. corner[] holds its corners in tile
// coordinates, in the order top left, top right, bottom right, bottom left.
// On a wrapping axis, an edge that leaves the map on one side is drawn again
// where it comes back on the other side. Every line is clipped to the map.
// Returns how many lines were written, at most max.
static inline int minimap_frame(const float corner[4][2], float map_w, float map_h,
                                bool wrap_x, bool wrap_y, FrameLine *out, int max)
{
    if (map_w <= 0.0f || map_h <= 0.0f) {
        return 0;
    }
    int n = 0;
    for (int e = 0; e < 4; e++) {
        const float *a = corner[e], *b = corner[(e + 1) % 4];
        // Copies of the map to draw the edge in: shift k moves it by k maps.
        int kx0 = 0, kx1 = 0, ky0 = 0, ky1 = 0;
        if (wrap_x) {
            kx0 = (int)floorf(fminf(a[0], b[0]) / map_w);
            kx1 = (int)floorf(fmaxf(a[0], b[0]) / map_w);
        }
        if (wrap_y) {
            ky0 = (int)floorf(fminf(a[1], b[1]) / map_h);
            ky1 = (int)floorf(fmaxf(a[1], b[1]) / map_h);
        }
        for (int kx = kx0; kx <= kx1; kx++) {
            for (int ky = ky0; ky <= ky1; ky++) {
                FrameLine l = { a[0] - kx * map_w, a[1] - ky * map_h,
                                b[0] - kx * map_w, b[1] - ky * map_h };
                if (n < max && minimap_clip(&l, map_w, map_h)) {
                    out[n++] = l;
                }
            }
        }
    }
    return n;
}

#endif // MINIMAP_FRAME_H
