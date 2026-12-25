#ifndef HOST_H
#define HOST_H

#include "net_link.h"
#include "remote.h"

// The host's side of the game: shows it to the guests and takes their orders. See
// remote.h. A guest is named by its number in the link (0 to NET_MAX_PEERS - 1).

// Starts to show the game to a guest who plays player_id: all of the map, then the changes.
// Also for one who comes back. Only while the server is parked. False without memory.
bool host_add_guest(NetLink *link, int guest, int player_id);
void host_drop_guest(int guest);
void host_drop_all(void);

// A message of a guest, only while the server is parked. False if it is broken.
bool host_message(NetLink *link, int guest, int type, const void *data, size_t size);

// Every frame. After the engine has done something (stepped), sends what is new.
void host_poll(NetLink *link, bool busy, bool stepped);

// Goes to the guest once the guest has all that came before it.
void host_send_state(NetLink *link, int guest, const RemoteState *state);

#endif // HOST_H
