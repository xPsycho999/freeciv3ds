#ifndef NET_LINK_INTERNAL_H
#define NET_LINK_INTERNAL_H

#include "net_link.h"

// Internal transport interface shared by net_uds.c (3DS) and the simulated radio test.
// All calls must be non-blocking.

typedef enum {
    NET_RADIO_PENDING = 0, // still starting or connecting
    NET_RADIO_READY,       // hosting or connected; ready for datagrams
    NET_RADIO_FAILED,      // fatal failure; state() sets err_out
} NetRadioState;

typedef struct NetRadio NetRadio;

typedef struct {
    // Returns current radio state. If NET_RADIO_FAILED, sets *err_out to a short message.
    NetRadioState (*state)(NetRadio *r, uint32_t now_ms, const char **err_out);
    // Host only: returns a newly joined node ID (> 0), or 0 if none waiting.
    uint16_t (*accept_node)(NetRadio *r);
    // Guest only: returns the host node ID once READY, else 0.
    uint16_t (*host_node)(NetRadio *r);
    // True once the given node has left the wireless network.
    bool (*node_left)(NetRadio *r, uint16_t node);
    // Sends one datagram to dst_node. Returns true if accepted, false if busy.
    bool (*send)(NetRadio *r, uint16_t dst_node, const void *data, size_t size);
    // Receives one datagram into buf (up to cap bytes). Returns 0 if none available.
    size_t (*recv)(NetRadio *r, uint16_t *src_node, void *buf, size_t cap);
    // Optional (host): disconnects a node when its peer slot is dropped.
    void (*eject_node)(NetRadio *r, uint16_t node);
    // Optional (host): blocks or allows new clients when peer slots are full.
    void (*set_accept_blocked)(NetRadio *r, bool blocked);
    // Closes and frees the radio context.
    void (*close)(NetRadio *r);
} NetRadioOps;

typedef struct NetRadioSearch NetRadioSearch;

typedef struct {
    int (*poll)(NetRadioSearch *s, uint32_t now_ms, NetHost *out, int max);
    void (*close)(NetRadioSearch *s);
} NetRadioSearchOps;

// Takes ownership of radio on success; on NULL return the caller must close radio.
NetLink *net_link_open_radio(bool host, const char *build, const char *name,
                             NetRadio *radio, const NetRadioOps *ops);

// Takes ownership of rs on success; on NULL return the caller must close rs.
NetSearch *net_search_open_radio(const char *build,
                                 NetRadioSearch *rs, const NetRadioSearchOps *ops);

#endif // NET_LINK_INTERNAL_H
