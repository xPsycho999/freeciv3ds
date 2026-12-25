// Rewrites the running game so that a few screens show nearly everything the
// map renderers have to draw.
#pragma once

#define SHOWCASE_SCENES 3

typedef struct {
    const char *name;
    int x, y;    // tile to centre on
    int unit_id; // unit to select, or -1
} Scene;

// Returns false, after saying why, if the map is too small.
bool showcase_setup(Scene scenes[SHOWCASE_SCENES]);
