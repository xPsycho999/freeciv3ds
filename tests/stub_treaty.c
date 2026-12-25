// Minimal ui_treaty.h stubs so tests that only exercise other panels
// (test_unit_menu, test_scores, test_spaceship) can link ui_panels.c unchanged.
#include "ui_treaty.h"

void treaty_open(void) {}
void treaty_keys(u32 kDown) {}
void treaty_touch(int px, int py) {}
void treaty_refresh(void) {}
void treaty_draw_top(void) {}
void treaty_draw_bottom(void) {}
