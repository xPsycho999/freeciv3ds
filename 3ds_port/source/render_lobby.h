#ifndef RENDER_LOBBY_H
#define RENDER_LOBBY_H

#include <stdbool.h>
#include "game_loop.h"
#include "multiplayer.h"

// Shared layout constants for ui_lobby.c hit-testing and render_lobby.c drawing.

// Choose screen (Host / Join / Network)
#define LOBBY_CHOOSE_X       20
#define LOBBY_CHOOSE_W       280
#define LOBBY_CHOOSE_H       44
#define LOBBY_CHOOSE_HOST_Y  44
#define LOBBY_CHOOSE_JOIN_Y  98
#define LOBBY_CHOOSE_NET_Y   152

// Join screen (host list + Wi-Fi address button)
#define LOBBY_MAX_HOSTS      16
#define LOBBY_JOIN_LIST_Y    50
#define LOBBY_JOIN_ROW_H     28
#define LOBBY_JOIN_ROWS      4
#define LOBBY_JOIN_ADDR_X    60
#define LOBBY_JOIN_ADDR_W    200
#define LOBBY_JOIN_ADDR_Y    174
#define LOBBY_JOIN_ADDR_H    30

// Lobby screen: host tabs
#define LOBBY_TAB_GAME       0
#define LOBBY_TAB_RULES      1
#define LOBBY_TAB_Y          33
#define LOBBY_TAB_H          22
#define LOBBY_TAB_GAME_X     6
#define LOBBY_TAB_RULES_X    164
#define LOBBY_TAB_W          150

// Lobby screen: host rows per tab
typedef enum {
    LOBBY_GAME_NATION = 0,
    LOBBY_GAME_OPPONENTS,
    LOBBY_GAME_DIFFICULTY,
    LOBBY_GAME_MAP_SIZE,
    LOBBY_GAME_LAND,
    LOBBY_GAME_COUNT
} LobbyGameRow;

typedef enum {
    LOBBY_RULE_TURNS = 0,
    LOBBY_RULE_LIMIT,
    LOBBY_RULE_WAIT,
    LOBBY_RULE_SAVE,
    LOBBY_RULE_COUNT
} LobbyRuleRow;

#define LOBBY_HOST_LIST_Y     60
#define LOBBY_HOST_GAME_ROW_H 22
#define LOBBY_HOST_RULE_ROW_H 25
#define LOBBY_START_X         60
#define LOBBY_START_W         200
#define LOBBY_START_Y         173
#define LOBBY_START_H         32

// Lobby screen: guest controls
#define LOBBY_GUEST_X         20
#define LOBBY_GUEST_W         280
#define LOBBY_GUEST_NATION_Y  54
#define LOBBY_GUEST_NATION_H  54
#define LOBBY_GUEST_READY_Y   124
#define LOBBY_GUEST_READY_H   58

// Failed screen: single Back button
#define LOBBY_ERR_BTN_X       60
#define LOBBY_ERR_BTN_W       200
#define LOBBY_ERR_BTN_Y       152
#define LOBBY_ERR_BTN_H       40

void render_lobby_choose_top(MpNetwork network, int selected, const char *err);
void render_lobby_choose(MpNetwork network, int selected, const char *err);

void render_lobby_join_top(MpNetwork network, const NetHost *hosts, int count,
                           int selected, bool joining, const char *addr_err);
void render_lobby_join(MpNetwork network, const NetHost *hosts, int count,
                       int selected, int scroll, bool joining, const char *addr_err);

void render_lobby_top(const MpLobby *lobby, bool can_start);
void render_lobby_host(const MpLobby *lobby, int tab, int selected, bool can_start);
void render_lobby_guest(const MpLobby *lobby, int selected);
void render_lobby_saves(const SaveFile *files, int n, int scroll, const char *current_save);
void render_lobby_confirm_leave(int guest_count);

void render_lobby_starting_top(const MpLobby *lobby);
void render_lobby_starting(void);

void render_lobby_failed_top(const char *error);
void render_lobby_failed(const char *error);

#endif // RENDER_LOBBY_H
