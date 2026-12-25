#ifndef MENU_SCENE_INCLUDED_H
#define MENU_SCENE_INCLUDED_H

#include <stdbool.h>
#include <stdint.h>

#include "render_iso.h"

// Standalone, seamlessly tiling isometric atlas landscape for the start menu
// and world-generation loading screen. Never calls any Freeciv game function.

#define MENU_SCENE_W             16
#define MENU_SCENE_H             16
#define MENU_SCENE_PERIOD_X      (MENU_SCENE_W * 64)   // 1024 px
#define MENU_SCENE_PERIOD_Y      (MENU_SCENE_H * 32)   // 512 px
#define MENU_SCENE_PERIOD_FRAMES 2048                  // ~34 s at 60 fps

// Camera position for the given animation frame. Wraps cleanly after
// MENU_SCENE_PERIOD_FRAMES so the scene returns to its exact starting point.
void menu_scene_camera(uint32_t frame, bool animate, int *cam_x, int *cam_y);

// Draws the scene into a w x h screen at (cam_x, cam_y).
// full_detail draws terrain, extras, cities and units; false draws terrain only.
// If scrim_color has non-zero alpha, draws a translucent tint at z = 0.6f.
// Falls back to a quiet atlas pattern if isometric sprites are missing.
void menu_scene_draw(int w, int h, int cam_x, int cam_y, bool full_detail, u32 scrim_color);

// Convenience wrappers for the 3DS top (400x240) and bottom (320x240) screens.
void menu_scene_draw_top(bool animate);
void menu_scene_draw_bottom(bool animate);

// Exposed for unit tests to verify seam wrapping and tile validity.
const IsoSource *menu_scene_source(void);

#endif // MENU_SCENE_INCLUDED_H
