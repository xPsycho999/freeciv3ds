#ifndef RENDER_ANIM_H
#define RENDER_ANIM_H

#include <citro2d.h>

#include "map_anim.h"

// Draws what map_anim.c lists on top of the map, for both views. It reads no
// game state, so the busy frames can call it.
//
// Everything is above the live map, which goes up to z 0.75, and below the buttons
// and the turn banner, which start at 0.9. In the order of these values.
#define ANIM_Z_UNIT       0.800f
#define ANIM_Z_FLAG       0.801f
#define ANIM_Z_FRONT      0.803f
#define ANIM_Z_FRONT_FLAG 0.804f
#define ANIM_Z_EXPLOSION  0.810f
#define ANIM_Z_LABEL      0.820f

// Draws one unit: the view knows its sprite.
typedef void (*AnimUnitFn)(const MapDraw *d);

// Draws the units with `unit`, and the explosions and labels. At most
// ANIM_MAX_OBJECTS sprites and rectangles more than the map has without it.
#define ANIM_MAX_OBJECTS 60
void render_anim_draw(int cam_x, int cam_y, AnimUnitFn unit);

// A colour with the alpha of an animation.
u32 render_anim_alpha(u32 color, float alpha);

// What map_anim_tick() needs: asks the cache of the current view, and puts edits
// into it.
const MapAnimHooks *render_anim_hooks(void);

#endif // RENDER_ANIM_H
