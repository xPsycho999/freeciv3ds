#ifndef UI_SPACESHIP_H
#define UI_SPACESHIP_H

#include <3ds.h>

void spaceship_open(void);
void spaceship_keys(u32 kDown);
void spaceship_touch(int px, int py);
void spaceship_refresh(void);
void spaceship_draw_top(void);
void spaceship_draw_bottom(void);

#endif // UI_SPACESHIP_H
