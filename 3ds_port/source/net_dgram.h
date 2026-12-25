#ifndef NET_DGRAM_H
#define NET_DGRAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Reliable, ordered byte stream over unreliable datagrams (such as 3DS UDS frames).
// Pure C with no platform or 3DS headers. Nothing blocks: time enters as now_ms and
// may wrap around UINT32_MAX.

#define NET_DGRAM_MAX_FRAME   1478 // matches UDS_DATAFRAME_MAXSIZE (0x5C6)
#define NET_DGRAM_HEADER      20
#define NET_DGRAM_MAX_PAYLOAD (NET_DGRAM_MAX_FRAME - NET_DGRAM_HEADER)
// Packets in flight. The SACK bitmask has room for 32. It must divide 65536, or two packets
// of one window get the same slot when their numbers wrap.
#define NET_DGRAM_WINDOW      32

typedef struct NetDgram NetDgram;

// Sends one datagram to node. Returns true if accepted by the radio, false if busy.
typedef bool (*NetDgramSendFn)(void *ctx, uint16_t node, const void *data, size_t size);

typedef struct {
    uint32_t tx_packets;
    uint32_t tx_resends;
    uint32_t tx_acks;
    uint32_t rx_packets;
    uint32_t rx_dups;
    uint32_t rx_junk;
    uint32_t srtt_ms;
    uint32_t rto_ms;
} NetDgramStats;

// max_frame is clamped to [NET_DGRAM_HEADER + 16, NET_DGRAM_MAX_FRAME].
NetDgram *net_dgram_create(uint16_t node, size_t max_frame, NetDgramSendFn send_fn, void *send_ctx);
void net_dgram_destroy(NetDgram *d);

// Feeds one received datagram from the radio into this stream.
// Returns true if the datagram was valid (even if it was a duplicate or ACK).
bool net_dgram_input(NetDgram *d, const void *data, size_t size, uint32_t now_ms);

// Queues bytes into the outgoing stream. Returns the number of bytes accepted (0..size).
size_t net_dgram_write(NetDgram *d, const void *data, size_t size, uint32_t now_ms);

// Copies available in-order bytes into dst. Returns the number of bytes copied (0..size).
size_t net_dgram_read(NetDgram *d, void *dst, size_t size);

// Flushes staged bytes, sends new packets inside the window, resends timed-out packets,
// and sends pending ACKs. Call once per frame or tick.
void net_dgram_poll(NetDgram *d, uint32_t now_ms);

// Signals end-of-stream to the peer (queues a reliable FIN packet).
void net_dgram_send_fin(NetDgram *d, uint32_t now_ms);

// True once a FIN from the peer has arrived in order and all earlier bytes were read.
bool net_dgram_peer_closed(const NetDgram *d);

// Bytes queued or in flight waiting for acknowledgment.
size_t net_dgram_pending_send(const NetDgram *d);

// True if at least one in-order byte is ready for net_dgram_read().
bool net_dgram_has_rx(const NetDgram *d);

// True if any outgoing packet is still waiting to be sent or acknowledged (including FIN).
bool net_dgram_has_tx(const NetDgram *d);

void net_dgram_stats(const NetDgram *d, NetDgramStats *out);

#endif // NET_DGRAM_H
