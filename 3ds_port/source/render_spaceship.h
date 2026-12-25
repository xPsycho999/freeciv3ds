#ifndef RENDER_SPACESHIP_H
#define RENDER_SPACESHIP_H

#include <stdbool.h>
#include "game_loop.h"

// Header button on the Scores panel that opens UI_SPACESHIP.
#define SCORES_SHIP_BTN_X  226
#define SCORES_SHIP_BTN_W   88

// Spaceship panel touch rectangles (bottom screen, 320x240).
#define SPACESHIP_PREV_X   244
#define SPACESHIP_PREV_W    32
#define SPACESHIP_NEXT_X   280
#define SPACESHIP_NEXT_W    32
#define SPACESHIP_LAUNCH_X   8
#define SPACESHIP_LAUNCH_W 148
#define SPACESHIP_CLOSE_X  180

void render_spaceship_top(const SpaceshipInfo *ship, int player_idx, int player_count);
void render_spaceship_panel(const SpaceshipInfo *ship, int player_idx, int player_count,
                            bool asking);

#endif // RENDER_SPACESHIP_H
