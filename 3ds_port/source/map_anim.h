#ifndef MAP_ANIM_H
#define MAP_ANIM_H

#include <stdbool.h>

#include "game_loop.h"

// Units that glide over the map and fights that can be seen. This file decides
// what moves where and when. render_anim.c and the two map views draw it.
//
// It reads the game only through freeciv_take_unit_event(), which is safe at
// any time. Everything else it needs, it gets from the caller, so the busy
// frames can use it too. Main thread only. No allocation.
//
// Tiles are native map tiles. Time is the frame clock of ui_anim.c.

#define MAP_ANIM_SLOTS 10

// Frames at 60 per second.
#define MAP_ANIM_GLIDE_FRAMES   9   // 150 ms for one move
#define MAP_ANIM_GLIDE_MIN      5   // when more moves of the unit wait
#define MAP_ANIM_LUNGE_FRAMES   12  // 200 ms, there and back
#define MAP_ANIM_HIT_FRAME      6   // the blow lands in the middle of the lunge
#define MAP_ANIM_EXPLODE_STEP   3   // frames for each picture of the explosion
#define MAP_ANIM_EXPLODE_PICS   5   // explosions.png has five
#define MAP_ANIM_FADE_FRAMES    18  // 300 ms for the loser
#define MAP_ANIM_LABEL_FRAMES   42  // 700 ms, from the blow
#define MAP_ANIM_FIGHT_FRAMES   (MAP_ANIM_HIT_FRAME + MAP_ANIM_LABEL_FRAMES) // 800 ms

// A change to the cached map, for the frames while the server is busy: the
// cache keeps the units where they were when the turn began.
typedef enum { MAP_EDIT_LEAVE, MAP_EDIT_ARRIVE } MapEditType;
typedef struct {
    MapEditType type;
    int         x, y;
    int         id, owner;
    char        name[48];
} MapEdit;

typedef struct {
    // 2 for a tile that is seen, 1 for fog, 0 for unknown or not on the screen.
    // NULL means that every tile is seen.
    int (*visibility)(int x, int y);
    // Applies an edit to the cache of the map view. NULL ignores edits.
    void (*edit)(const MapEdit *e);
} MapAnimHooks;

// Drops everything. For a new game and for a change of the map view.
void map_anim_reset(void);

// The size of the map, for the seam, and the player who looks. Call it when the
// game may be read.
void map_anim_set_world(int map_w, int map_h, bool wraps_x, bool wraps_y, int pov);

// Once a frame, also while the server is busy. Takes the events and moves the
// animations on. anim_on false: no motion, but the label after a fight stays.
// show false (a panel covers the map): the events are taken and dropped.
void map_anim_tick(bool anim_on, bool show, const MapAnimHooks *hooks);

// True while anything runs, so that the map can skip its checks.
bool map_anim_active(void);

// True while an animation draws this unit by itself. The map does not draw it
// on its tile then.
bool map_anim_hides(int unit_id);

// The tile as it is while its top unit may be on its way: counts the hidden
// ones out. Returns the number of units left to show, and puts false in *show_top
// if the top unit is drawn by an animation.
int map_anim_units_left(int num_units, int top_id, bool *show_top);

// Puts an edit into one tile of the cache.
void map_edit_apply(TileInfo *info, const MapEdit *e);

typedef enum { MAP_DRAW_UNIT, MAP_DRAW_EXPLOSION, MAP_DRAW_LABEL } MapDrawKind;
typedef enum { MAP_LABEL_NEUTRAL, MAP_LABEL_WIN, MAP_LABEL_LOSS } MapLabelTone;
typedef struct {
    MapDrawKind kind;
    float       x, y;   // top left corner of the tile's 64x32 box, or of its 30x30 square
    float       alpha;  // 0 to 1
    bool        front;  // MAP_DRAW_UNIT: lunging attacker goes above the defender and its flag
    int         owner;  // MAP_DRAW_UNIT
    const char *name;   // MAP_DRAW_UNIT, as in TileInfo.unit_name
    int         frame;  // MAP_DRAW_EXPLOSION: 0 to MAP_ANIM_EXPLODE_PICS - 1
    int         hp;     // MAP_DRAW_LABEL
    MapLabelTone tone;  // MAP_DRAW_LABEL
    float       rise;   // MAP_DRAW_LABEL: pixels up, from 0
} MapDraw;

// What to draw now, back to front. cam_x and cam_y are the camera of the
// current view, g_view says which one it is. Returns the number written.
int map_anim_draw_list(int cam_x, int cam_y, MapDraw *out, int max);

#endif // MAP_ANIM_H
