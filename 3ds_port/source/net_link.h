#ifndef NET_LINK_H
#define NET_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Messages between consoles in one network, over TCP. One console is the host, up to
// three guests join it. Nothing here waits: net_poll() does what is possible now, once
// a frame on the main thread. It knows nothing about the game.

#define NET_PORT        5556
#define NET_SEARCH_PORT 5557
#define NET_MAX_PEERS   3
#define NET_MAX_MESSAGE (32 * 1024) // bytes in one message
#define NET_BUILD_LEN   32
#define NET_NAME_LEN    24

typedef enum {
    NET_PEER_NONE,
    NET_PEER_CONNECTING, // until both have the same build
    NET_PEER_READY,
    NET_PEER_LOST,       // see net_peer_error(); net_forget_peer() frees the place
} NetPeerState;

typedef struct NetLink NetLink;

// build: both sides must have the same text, because they exchange structs as they
// are in memory. name: shown to the others. NULL if there is no network or memory.
NetLink *net_host_open(const char *build, const char *name, int port);
// The guest has one peer, number 0, which is the host. ip is like "192.168.0.5".
NetLink *net_join(const char *build, const char *name, const char *ip, int port);
void net_close(NetLink *link);

// now_ms: any clock that runs forward.
void net_poll(NetLink *link, uint32_t now_ms);

NetPeerState net_peer_state(const NetLink *link, int peer);
const char *net_peer_name(const NetLink *link, int peer);
const char *net_peer_error(const NetLink *link, int peer); // short text for the player
void net_forget_peer(NetLink *link, int peer);

// Queues a message. type is 0 to 255. False if the peer isn't ready or the queue is
// full: try again in a later frame.
bool net_send(NetLink *link, int peer, int type, const void *data, size_t size);
// The next message of any peer. data stays valid until the next call for this link.
bool net_receive(NetLink *link, int *peer, int *type, const void **data, size_t *size);

// --- Finding a host ---
typedef struct {
    char ip[16];
    char name[NET_NAME_LEN];
    int  port;
    bool same_build;
    uint32_t seen_ms;
} NetHost;

typedef struct NetSearch NetSearch;
NetSearch *net_search_open(const char *build, int port);
int net_search_poll(NetSearch *search, uint32_t now_ms, NetHost *out, int max);
void net_search_close(NetSearch *search);
// The host calls this each frame while guests may join. It sends one packet a second to
// address, such as "255.255.255.255".
void net_announce(NetLink *host, const char *address, int port, uint32_t now_ms);

#endif // NET_LINK_H
