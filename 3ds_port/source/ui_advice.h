#ifndef UI_ADVICE_H
#define UI_ADVICE_H

#include <3ds.h>
#include <stdbool.h>

// Advisor panel (UI_ADVICE) and the map badge. Engine reads happen only while
// the server is parked (advice_tick_refresh(), advice_refresh(), advice_touch()).

#define MAX_ADVICE            64
#define ADVICE_REFRESH_FRAMES 30 // at most twice a second at 60 fps

void advice_reset(void);
void advice_mark_dirty(void);
void advice_open(void);
void advice_tick_refresh(int turn, bool on_map);

bool advice_badge_visible(bool banner_showing);
bool advice_badge_hit(int px, int py);
void advice_draw_badge(bool banner_showing);

void advice_keys(u32 kDown);
void advice_touch(int px, int py);
void advice_refresh(void);
void advice_draw_top(void);
void advice_draw_bottom(void);

#endif // UI_ADVICE_H
