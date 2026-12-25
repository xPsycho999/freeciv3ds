#ifndef GUEST_H
#define GUEST_H

#include "net_link.h"
#include "remote.h"

// The guest's side of the game: answers the functions in remote_calls.h without an
// engine. See remote.h. All of it runs on the main thread.

// The host has the game and shows it to us. False without memory.
bool guest_begin(NetLink *link, const RemoteWorld *world);
void guest_end(void);
bool guest_on(void);

// A message of the host. False if it is broken.
bool guest_message(int type, const void *data, size_t size);
void guest_poll(void); // every frame

const RemoteState *guest_state(void);

#endif // GUEST_H
