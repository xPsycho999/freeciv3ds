#ifndef UI_HOTSEAT_H
#define UI_HOTSEAT_H

#include <3ds.h>
#include <stdbool.h>

// Several people play at one console, one after the other. Between two of them the
// screen UI_HANDOFF shows only who is next, so that nobody sees the map of another.

// Ends the turn of the person at the console. False if there is only one person:
// then the caller ends the turn of the game. May be called while the server is busy.
bool hotseat_end_turn(void);
void hotseat_tick(void);  // every frame before the touch input, only while the server is parked
void hotseat_reset(void); // forget the last game

// The screen between two people, for the table in ui_panels.c.
void handoff_keys(u32 kDown);
void handoff_touch(int px, int py);
void handoff_refresh(void);
void handoff_draw_top(void);
void handoff_draw_bottom(void);

#endif // UI_HOTSEAT_H
