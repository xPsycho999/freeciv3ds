#ifndef VIEW_H
#define VIEW_H

#include <stdbool.h>

#include "game_loop.h"

// Where map tiles are on the bottom screen, for the overhead and the isometric
// view. Pure arithmetic: no drawing and no Freeciv state, so that
// tests/test_view.c can check it on a PC.
//
// Both views show the same square map. World pixels are the camera's space:
// screen = world - (cam_x, cam_y). Tile coordinates here are not wrapped. A
// caller wraps them with view_wrap() before it reads the map.

typedef enum { VIEW_OVERHEAD, VIEW_ISO } ViewMode;
extern ViewMode g_view;

#define OVERHEAD_TILE_PX 30

// An isometric tile is a diamond in a 64x32 box. +x goes down and right, +y goes
// down and left, so map north is up and right on the screen.
#define ISO_TILE_W 64
#define ISO_TILE_H 32

// The top left corner of the tile's box in world pixels.
void view_tile_to_world(int x, int y, int *wx, int *wy);
// The tile under a world pixel.
void view_world_to_tile(int wx, int wy, int *x, int *y);
// The camera position that puts the tile in the middle of the bottom screen.
void view_center_camera(int x, int y, int *cam_x, int *cam_y);

// Brings a coordinate into [0, size) on an axis that wraps. Returns false if it
// is off the map on an axis that doesn't.
bool view_wrap(int *v, int size, bool wraps);

// The map direction for a D-Pad press. The isometric view is turned by 45
// degrees, so there are two ways to read the D-Pad in it:
// by_map true:  up is north on the map, which is up and right on the screen. A
//               straight press moves over an edge of the diamond.
// by_map false: up is up on the screen, which is north-west on the map.
// In the overhead view both are the same.
MoveDir view_dpad_to_map_dir(MoveDir pressed, bool by_map);

// Calls visit() for every tile whose box, extended upwards by `overhang` pixels
// for tall sprites, touches a w x h screen. Isometric view only. The order is
// back to front, so drawing in this order overlaps correctly.
// sx, sy is the top left corner of the tile's box on the screen.
typedef void (*ViewTileFn)(int x, int y, int sx, int sy, void *ctx);
void view_iso_visible(int cam_x, int cam_y, int w, int h, int overhang,
                      ViewTileFn visit, void *ctx);

#endif // VIEW_H
