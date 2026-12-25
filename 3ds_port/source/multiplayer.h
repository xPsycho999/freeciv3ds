#ifndef MULTIPLAYER_H
#define MULTIPLAYER_H

#include <stdbool.h>
#include <stdint.h>

#include "net_link.h"
#include "newgame.h"
#include "turns.h"

// A game on several consoles, from the lobby to the end. One console is the host: it has
// the game and the rules. The guests show it and send their orders. Everything here is for
// the main thread, and nothing waits.

#define MP_MAX_SEATS (NET_MAX_PEERS + 1)

typedef enum {
    MP_OFF,
    MP_SEARCHING, // mp_hosts() has what was found so far
    MP_JOINING,
    MP_LOBBY,
    MP_STARTING,  // the host makes or loads the game
    MP_PLAYING,
    MP_FAILED,    // mp_error() says why. mp_leave() ends it
} MpState;

// NET_WLAN: through a router. NET_LOCAL: directly from console to console. Not tested on
// real consoles yet, so the player must read "experimental" next to it.
typedef enum { NET_WLAN, NET_LOCAL } MpNetwork;

typedef struct {
    bool taken;
    bool ready;   // the host is always ready
    bool me;
    int  nation;  // as in newgame.h, 0 is random
    char name[NET_NAME_LEN];
} MpSeat;

// What everybody in the lobby sees. Seat 0 is the host.
typedef struct {
    bool          host;      // this console is the host
    MpNetwork     network;
    char          address[16]; // of the host, to type in at the guest. Empty if NET_LOCAL
    NewGameConfig game;      // humans and nation[] follow the seats
    TurnRules     rules;
    char          save[64];  // the name of a saved game to go on with, or empty
    MpSeat        seats[MP_MAX_SEATS];
} MpLobby;

void mp_set_name(const char *name); // of this console, once at the start of the program

MpState mp_state(void);
const char *mp_error(void);   // one short sentence for the player
const MpLobby *mp_lobby(void); // valid from MP_LOBBY on

// --- Getting together ---
bool mp_host(MpNetwork network);
bool mp_search(MpNetwork network);
int  mp_hosts(NetHost *out, int max);
bool mp_join(const NetHost *host);
bool mp_join_address(const char *ip); // if the search finds nothing. NET_WLAN only
void mp_leave(void);                  // from any state, back to MP_OFF

// --- In the lobby ---
void mp_set_nation(int nation); // no effect if somebody has it already
void mp_set_ready(bool ready);  // guests
// Only the host. People and their nations in game are ignored: the seats say that.
void mp_set_game(const NewGameConfig *game, const TurnRules *rules);
void mp_set_save(const char *filename); // "" for a new game
bool mp_can_start(void);                // at least one guest, and all of them ready
bool mp_start(void);

// Every frame, from the start of the program.
void mp_poll(uint32_t now_ms);

// --- In the game ---
bool mp_playing(void);  // also on the host
bool mp_is_guest(void); // in a game that another console runs
const char *mp_leave_text(void); // what it means to leave now, or NULL without such a game
bool mp_end_turn(void); // this person is ready. False if it is not such a game
// What the player waits for and the time that is left, or empty.
void mp_status(char *buf, size_t n);
// Lets the network work until *done is true, for guest.c.
void mp_wait_for(const bool *done, int max_ms);

#endif // MULTIPLAYER_H
