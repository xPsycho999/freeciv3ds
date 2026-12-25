// ui_hotseat.h for the tests that link ui_map.c or ui_panels.c and have one person.
#include "ui_hotseat.h"
#include "multiplayer.h"

bool hotseat_end_turn(void) { return false; }
void hotseat_tick(void) {}
void hotseat_reset(void) {}
void handoff_keys(u32 kDown) {}
void handoff_touch(int px, int py) {}
void handoff_refresh(void) {}
void handoff_draw_top(void) {}
void handoff_draw_bottom(void) {}

// multiplayer.h in the same way.
bool mp_end_turn(void) { return false; }
bool mp_playing(void) { return false; }
bool mp_is_guest(void) { return false; }
const char *mp_leave_text(void) { return NULL; }
void mp_status(char *buf, size_t n) { (void)n; buf[0] = '\0'; }
