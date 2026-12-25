// ui_advice.h for tests that link ui_map.c or ui_panels.c without the advisor.
#include "ui_advice.h"

void advice_reset(void) {}
void advice_mark_dirty(void) {}
void advice_open(void) {}
void advice_tick_refresh(int turn, bool on_map) { (void)turn; (void)on_map; }
bool advice_badge_visible(bool banner_showing) { (void)banner_showing; return false; }
bool advice_badge_hit(int px, int py) { (void)px; (void)py; return false; }
int g_badge_draws; // for test_ui_map.c
void advice_draw_badge(bool banner_showing) { (void)banner_showing; g_badge_draws++; }
void advice_keys(u32 kDown) { (void)kDown; }
void advice_touch(int px, int py) { (void)px; (void)py; }
void advice_refresh(void) {}
void advice_draw_top(void) {}
void advice_draw_bottom(void) {}
