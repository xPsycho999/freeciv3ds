#ifndef UI_TREATY_H
#define UI_TREATY_H

#include <3ds.h>

void treaty_open(void);
void treaty_keys(u32 kDown);
void treaty_touch(int px, int py);
void treaty_refresh(void);
void treaty_draw_top(void);
void treaty_draw_bottom(void);

#endif // UI_TREATY_H
