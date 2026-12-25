#ifndef UI_LOBBY_H
#define UI_LOBBY_H

#include <3ds.h>
#include <stdbool.h>

// Multiplayer lobby screens, called by ui_menu.c while the user is in Multiplayer.
// Reads mp_lobby() fresh every frame and keeps no pointers into it.
// Nothing here reads Freeciv game state or calls mp_poll().

void lobby_reset(void);
void lobby_open(void);

// Returns:
//   0: stay in the multiplayer lobby
//  -1: go back to the start menu
//   1: MP_PLAYING, start the game now
int  lobby_input(u32 kDown, u32 kHeld);
void lobby_draw_top(void);
void lobby_draw_bottom(void);

// Strict IPv4 validation (four decimal octets 0..255, no leading zeros, no 0.0.0.0
// or 255.255.255.255). Used before calling mp_join_address().
bool lobby_valid_ip(const char *ip);
bool lobby_join_ip(const char *ip);

#endif // UI_LOBBY_H
