// Stand-in for ui_lobby.c in tests that only exercise ui_menu.c's other screens.
#include "ui_lobby.h"
#include "multiplayer.h"

void lobby_reset(void) {}
void lobby_open(void) {}
int lobby_input(u32 kDown, u32 kHeld) { (void)kDown; (void)kHeld; return -1; }
void lobby_draw_top(void) {}
void lobby_draw_bottom(void) {}
bool lobby_valid_ip(const char *ip) { (void)ip; return false; }
bool lobby_join_ip(const char *ip) { (void)ip; return false; }

// multiplayer.h
MpState mp_state(void) { return MP_OFF; }
