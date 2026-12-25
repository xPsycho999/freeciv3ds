#ifndef REMOTE_H
#define REMOTE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "game_loop.h"

// What the host and a guest say to each other during the game (host.c, guest.c). Both
// run the same build, so structs go over the line as they are in memory.
//
// The guest has no engine. The screens read the game through the functions of game_loop.h.
// guest.c answers those: the map from a copy that the host keeps up to date, the rest
// ("queries") from the host. The host remembers the queries of each guest, and sends the
// answer again when it has changed, so that a guest asks only once.

enum {
    MSG_LOBBY,   // see multiplayer.c
    MSG_SEAT,
    MSG_STARTING,
    MSG_WORLD,   // host: RemoteWorld. The map follows
    MSG_TILES,   // host: tiles that have changed
    MSG_STATE,   // host: RemoteState
    MSG_EVENT,   // host: UnitEvent
    MSG_NOTICE,  // host: text for a toast
    MSG_SOUND,   // host: one byte, a SoundID
    MSG_MENU,    // host: three ints, see freeciv_take_menu_request()
    MSG_ANSWER,  // host: int32 slot, int32 result, packed data
    MSG_QUERY,   // guest: int32 slot, RemoteQuery
    MSG_ORDER,   // guest: GameCommand
    MSG_READY,   // guest: ends the turn
};

typedef struct {
    int w, h;
    bool wrap_x, wrap_y;
    int player_id, player_index; // of the guest
} RemoteWorld;

typedef struct {
    bool busy;     // the engine works: ask nothing
    bool complete; // the guest has the whole map
    bool ready;    // the guest has ended the turn
    int  turn;
    int  seconds_left;  // -1 without a limit
    char waits_for[64]; // names, or empty
} RemoteState;

typedef enum {
    Q_NONE,
    Q_ADVICE, Q_BUILDABLES, Q_BUILDINGS, Q_CITY, Q_CITY_TILES, Q_CIV, Q_DIPLO_INFO, Q_DIPLO_STATE,
    Q_FIND_FOUNDER, Q_FIND_OWN_UNIT, Q_FIND_UNIT, Q_GOTO, Q_GOVERNMENTS, Q_MESSAGES, Q_PARADROP,
    Q_PLAYERS, Q_POV, Q_RESEARCHABLE, Q_RESULT, Q_SELECT_UNIT, Q_SPACESHIP, Q_SPACESHIP_PLAYERS,
    Q_SPECIALISTS, Q_TECH_TREE, Q_TILE_DETAILS, Q_TILE_WITH_UNIT, Q_TITLE, Q_TREATY_OPTIONS,
    Q_UNIT_MENU, Q_UNIT_TARGETS, Q_WORKLIST,
    Q_COUNT
} QueryKind;

typedef struct {
    int kind;
    int a, b, c, d;
    UnitMenuItem item; // for Q_UNIT_TARGETS, else zero
} RemoteQuery;

typedef struct { int x, y; } RemoteTile2;
typedef struct { UnitMenuItem row; char why[96]; } RemoteParadrop;
typedef struct { char name[48]; bool ai; int index; } RemotePov;

#define REMOTE_QUERIES    40          // that one guest can have at a time
#define REMOTE_ANSWER_MAX (16 * 1024) // bytes, before packing

// All that the screens can ask about one tile.
typedef struct {
    TileInfo info;
    MinimapTileInfo mini;
    int type, water;
    bool road, rail, maglev, river;
} RemoteMapTile;

RemoteMapTile remote_blank_tile(void); // of a tile that nobody knows

// Packs runs of zeros. Returns 0 if it doesn't fit.
size_t remote_pack(const void *data, size_t size, void *out, size_t max);
// False if the data is broken or does not give exactly size bytes.
bool remote_unpack(const void *packed, size_t packed_size, void *out, size_t size);
// The same, but the size is not known before. Returns -1 if it is broken or over max.
long remote_unpack_some(const void *packed, size_t packed_size, void *out, size_t max);

uint32_t remote_hash(const void *data, size_t size);

#endif // REMOTE_H
