#include "net_dgram.h"

#include <stdlib.h>
#include <string.h>

// Wire header (20 bytes, explicit little-endian):
//   0..3   magic "FC3D"
//   4      type  (1 = DATA, 2 = ACK, 3 = FIN)
//   5      flags (0)
//   6..7   seq   (uint16_t packet sequence number for DATA/FIN)
//   8..9   ack   (uint16_t next expected sequence number from sender)
//   10..13 sack  (uint32_t bit i set when ack + 1 + i is buffered)
//   14..15 len   (uint16_t payload length; 0 for ACK/FIN)
//   16..19 crc32 (IEEE CRC-32 over bytes 0..15 and payload)

#define DG_MAGIC_0 'F'
#define DG_MAGIC_1 'C'
#define DG_MAGIC_2 '3'
#define DG_MAGIC_3 'D'

#define DG_TYPE_DATA 1
#define DG_TYPE_ACK  2
#define DG_TYPE_FIN  3

#define DG_RTO_MIN_MS  40u
#define DG_RTO_INIT_MS 120u
#define DG_RTO_MAX_MS  1500u
#define DG_ACK_DELAY_MS 10u

typedef struct {
    bool     used;
    bool     acked;
    bool     fin;
    uint16_t seq;
    uint16_t len;
    uint8_t  retries;
    uint32_t sent_ms;
    uint32_t first_sent_ms;
    bool     ever_sent;
    uint8_t  data[NET_DGRAM_MAX_PAYLOAD];
} SendSlot;

typedef struct {
    bool     used;
    bool     fin;
    uint16_t seq;
    uint16_t len;
    uint16_t off;
    uint8_t  data[NET_DGRAM_MAX_PAYLOAD];
} RecvSlot;

struct NetDgram {
    uint16_t       node;
    size_t         max_payload;
    NetDgramSendFn send_fn;
    void          *send_ctx;

    uint16_t send_base;   // oldest unacknowledged seq
    uint16_t send_next;   // next seq to assign
    uint16_t recv_next;   // next in-order seq expected from peer

    // Small staging buffer coalesces back-to-back writes into one datagram.
    uint8_t  stage[NET_DGRAM_MAX_PAYLOAD];
    size_t   stage_len;
    bool     fin_queued;
    bool     fin_sent;
    bool     peer_fin_seen;

    // Delayed/immediate ACK tracking.
    bool     ack_pending;
    bool     ack_immediate;
    uint8_t  ack_rx_count;
    uint32_t ack_first_ms;

    // Integer RTT estimator (RFC 6298 scaled: srtt = 1x, rttvar = 1x).
    bool     rtt_init;
    uint32_t srtt_ms;
    uint32_t rttvar_ms;
    uint32_t rto_ms;

    SendSlot tx[NET_DGRAM_WINDOW];
    RecvSlot rx[NET_DGRAM_WINDOW];
    uint8_t  wire[NET_DGRAM_MAX_FRAME];

    NetDgramStats stats;
};

_Static_assert(65536 % NET_DGRAM_WINDOW == 0 && NET_DGRAM_WINDOW <= 32, "see NET_DGRAM_WINDOW");

static inline int32_t seq_diff(uint16_t a, uint16_t b)
{
    return (int32_t)(int16_t)(a - b);
}

static inline void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static inline uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static inline uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc;
}

static uint32_t packet_crc(const uint8_t *hdr, const uint8_t *payload, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    crc = crc32_update(crc, hdr, 16);
    if (len > 0) {
        crc = crc32_update(crc, payload, len);
    }
    return ~crc;
}

static uint32_t build_sack(const NetDgram *d)
{
    uint32_t mask = 0;
    for (int i = 0; i < NET_DGRAM_WINDOW - 1; i++) {
        uint16_t s = (uint16_t)(d->recv_next + 1 + i);
        const RecvSlot *r = &d->rx[s % NET_DGRAM_WINDOW];
        if (r->used && r->seq == s) {
            mask |= (1u << i);
        }
    }
    return mask;
}

static bool send_raw(NetDgram *d, uint8_t type, uint16_t seq, const uint8_t *payload, size_t len)
{
    if (!d->send_fn || len > d->max_payload) {
        return false;
    }
    uint8_t *w = d->wire;
    w[0] = DG_MAGIC_0;
    w[1] = DG_MAGIC_1;
    w[2] = DG_MAGIC_2;
    w[3] = DG_MAGIC_3;
    w[4] = type;
    w[5] = 0;
    put_u16(w + 6, seq);
    put_u16(w + 8, d->recv_next);
    put_u32(w + 10, build_sack(d));
    put_u16(w + 14, (uint16_t)len);
    uint32_t crc = packet_crc(w, payload, len);
    put_u32(w + 16, crc);
    if (len > 0) {
        memcpy(w + NET_DGRAM_HEADER, payload, len);
    }
    return d->send_fn(d->send_ctx, d->node, w, NET_DGRAM_HEADER + len);
}

static void note_rtt(NetDgram *d, uint32_t sample_ms)
{
    if (sample_ms > 5000u) {
        sample_ms = 5000u;
    }
    if (!d->rtt_init) {
        d->rtt_init = true;
        d->srtt_ms = sample_ms;
        d->rttvar_ms = sample_ms / 2u;
    } else {
        int32_t err = (int32_t)sample_ms - (int32_t)d->srtt_ms;
        uint32_t abs_err = err < 0 ? (uint32_t)(-err) : (uint32_t)err;
        d->rttvar_ms = (3u * d->rttvar_ms + abs_err) / 4u;
        d->srtt_ms = (7u * d->srtt_ms + sample_ms) / 8u;
    }
    uint32_t rto = d->srtt_ms + 4u * d->rttvar_ms + 16u;
    if (rto < DG_RTO_MIN_MS) rto = DG_RTO_MIN_MS;
    if (rto > DG_RTO_MAX_MS) rto = DG_RTO_MAX_MS;
    d->rto_ms = rto;
    d->stats.srtt_ms = d->srtt_ms;
    d->stats.rto_ms = d->rto_ms;
}

static uint32_t slot_rto(const NetDgram *d, const SendSlot *s)
{
    uint32_t shift = s->retries > 3 ? 3u : s->retries;
    uint32_t rto = d->rto_ms << shift;
    return rto > DG_RTO_MAX_MS ? DG_RTO_MAX_MS : rto;
}

static int tx_in_flight(const NetDgram *d)
{
    return seq_diff(d->send_next, d->send_base);
}

static void mark_ack_needed(NetDgram *d, uint32_t now_ms, bool immediate)
{
    if (!d->ack_pending) {
        d->ack_pending = true;
        d->ack_first_ms = now_ms;
    }
    if (immediate) {
        d->ack_immediate = true;
    }
}

static void clear_ack_state(NetDgram *d)
{
    d->ack_pending = false;
    d->ack_immediate = false;
    d->ack_rx_count = 0;
}

static void enqueue_slot(NetDgram *d, const uint8_t *data, size_t len, bool fin)
{
    uint16_t seq = d->send_next;
    SendSlot *s = &d->tx[seq % NET_DGRAM_WINDOW];
    s->used = true;
    s->acked = false;
    s->fin = fin;
    s->seq = seq;
    s->len = (uint16_t)len;
    s->retries = 0;
    s->ever_sent = false;
    if (len > 0) {
        memcpy(s->data, data, len);
    }
    d->send_next = (uint16_t)(seq + 1);
}

static void flush_stage(NetDgram *d)
{
    if (d->stage_len > 0 && tx_in_flight(d) < NET_DGRAM_WINDOW) {
        enqueue_slot(d, d->stage, d->stage_len, false);
        d->stage_len = 0;
    }
    if (d->fin_queued && !d->fin_sent && d->stage_len == 0 && tx_in_flight(d) < NET_DGRAM_WINDOW) {
        enqueue_slot(d, NULL, 0, true);
        d->fin_sent = true;
    }
}

static void send_pending_ack(NetDgram *d, uint32_t now_ms, bool force)
{
    if (!d->ack_pending) {
        return;
    }
    bool due = force || d->ack_immediate || d->ack_rx_count >= 2
               || (uint32_t)(now_ms - d->ack_first_ms) >= DG_ACK_DELAY_MS;
    if (!due) {
        return;
    }
    if (send_raw(d, DG_TYPE_ACK, d->send_next, NULL, 0)) {
        d->stats.tx_acks++;
        clear_ack_state(d);
    }
}

static void handle_ack(NetDgram *d, uint16_t ack, uint32_t sack, uint32_t now_ms)
{
    int32_t in_flight = tx_in_flight(d);
    int32_t adv = seq_diff(ack, d->send_base);
    if (adv > 0 && adv <= in_flight) {
        for (int32_t i = 0; i < adv; i++) {
            uint16_t seq = (uint16_t)(d->send_base + i);
            SendSlot *s = &d->tx[seq % NET_DGRAM_WINDOW];
            if (s->used && s->seq == seq) {
                if (s->ever_sent && !s->acked && s->retries == 0) {
                    note_rtt(d, (uint32_t)(now_ms - s->first_sent_ms));
                }
                s->used = false;
                s->acked = false;
            }
        }
        d->send_base = ack;
        in_flight = tx_in_flight(d);
    } else if (adv < 0) {
        return; // stale ACK
    }

    // Apply SACK bits relative to the peer's cumulative ack.
    uint32_t highest_sacked = 0;
    int32_t highest_offset = -1;
    for (int i = 0; i < 32; i++) {
        if (!((sack >> i) & 1u)) {
            continue;
        }
        uint16_t seq = (uint16_t)(ack + 1 + i);
        int32_t rel = seq_diff(seq, d->send_base);
        if (rel < 0 || rel >= in_flight) {
            continue;
        }
        SendSlot *s = &d->tx[seq % NET_DGRAM_WINDOW];
        if (s->used && s->seq == seq && !s->acked) {
            if (s->ever_sent && s->retries == 0) {
                note_rtt(d, (uint32_t)(now_ms - s->first_sent_ms));
            }
            s->acked = true;
        }
        highest_sacked++;
        if (rel > highest_offset) {
            highest_offset = rel;
        }
    }

    // Fast retransmit: if at least two later packets were SACKed, resend un-ACKed gaps
    // that have been in flight briefly (avoids spurious resends on minor reordering).
    if (highest_sacked >= 2 && highest_offset > 0) {
        uint32_t min_wait = d->rtt_init ? (d->srtt_ms + 2u * d->rttvar_ms) : 30u;
        if (min_wait < 20u) {
            min_wait = 20u;
        }
        if (min_wait > 60u) {
            min_wait = 60u;
        }
        for (int32_t i = 0; i < highest_offset; i++) {
            uint16_t seq = (uint16_t)(d->send_base + i);
            SendSlot *s = &d->tx[seq % NET_DGRAM_WINDOW];
            if (!s->used || s->acked || !s->ever_sent) {
                continue;
            }
            if ((uint32_t)(now_ms - s->sent_ms) < min_wait) {
                continue;
            }
            uint8_t type = s->fin ? DG_TYPE_FIN : DG_TYPE_DATA;
            if (!send_raw(d, type, s->seq, s->data, s->len)) {
                break;
            }
            s->sent_ms = now_ms;
            if (s->retries < 255) {
                s->retries++;
            }
            d->stats.tx_resends++;
            clear_ack_state(d);
        }
    }
}

NetDgram *net_dgram_create(uint16_t node, size_t max_frame, NetDgramSendFn send_fn, void *send_ctx)
{
    if (max_frame < NET_DGRAM_HEADER + 16) {
        max_frame = NET_DGRAM_HEADER + 16;
    }
    if (max_frame > NET_DGRAM_MAX_FRAME) {
        max_frame = NET_DGRAM_MAX_FRAME;
    }
    NetDgram *d = calloc(1, sizeof(*d));
    if (!d) {
        return NULL;
    }
    d->node = node;
    d->max_payload = max_frame - NET_DGRAM_HEADER;
    d->send_fn = send_fn;
    d->send_ctx = send_ctx;
    d->srtt_ms = DG_RTO_INIT_MS / 2u;
    d->rttvar_ms = DG_RTO_INIT_MS / 4u;
    d->rto_ms = DG_RTO_INIT_MS;
    d->stats.srtt_ms = d->srtt_ms;
    d->stats.rto_ms = d->rto_ms;
    return d;
}

void net_dgram_destroy(NetDgram *d)
{
    free(d);
}

bool net_dgram_input(NetDgram *d, const void *data, size_t size, uint32_t now_ms)
{
    if (!d || !data || size < NET_DGRAM_HEADER || size > NET_DGRAM_MAX_FRAME) {
        if (d) d->stats.rx_junk++;
        return false;
    }
    const uint8_t *w = (const uint8_t *)data;
    if (w[0] != DG_MAGIC_0 || w[1] != DG_MAGIC_1 || w[2] != DG_MAGIC_2 || w[3] != DG_MAGIC_3) {
        d->stats.rx_junk++;
        return false;
    }
    uint8_t type = w[4];
    if (type != DG_TYPE_DATA && type != DG_TYPE_ACK && type != DG_TYPE_FIN) {
        d->stats.rx_junk++;
        return false;
    }
    uint16_t seq = get_u16(w + 6);
    uint16_t ack = get_u16(w + 8);
    uint32_t sack = get_u32(w + 10);
    uint16_t len = get_u16(w + 14);
    uint32_t want_crc = get_u32(w + 16);
    if (size != (size_t)NET_DGRAM_HEADER + len || len > d->max_payload) {
        d->stats.rx_junk++;
        return false;
    }
    if ((type == DG_TYPE_ACK || type == DG_TYPE_FIN) && len != 0) {
        d->stats.rx_junk++;
        return false;
    }
    const uint8_t *payload = w + NET_DGRAM_HEADER;
    if (packet_crc(w, payload, len) != want_crc) {
        d->stats.rx_junk++;
        return false;
    }

    if (type == DG_TYPE_ACK) {
        handle_ack(d, ack, sack, now_ms);
        return true;
    }

    // Store DATA/FIN before handle_ack() so a fast-retransmit send_fn may safely
    // reuse the caller's receive buffer.
    int32_t diff = seq_diff(seq, d->recv_next);
    if (diff < 0 || diff >= NET_DGRAM_WINDOW) {
        d->stats.rx_dups++;
        mark_ack_needed(d, now_ms, true);
        handle_ack(d, ack, sack, now_ms);
        return true;
    }

    RecvSlot *r = &d->rx[seq % NET_DGRAM_WINDOW];
    if (r->used && r->seq == seq) {
        d->stats.rx_dups++;
        mark_ack_needed(d, now_ms, true);
        handle_ack(d, ack, sack, now_ms);
        return true;
    }
    r->used = true;
    r->fin = (type == DG_TYPE_FIN);
    r->seq = seq;
    r->len = len;
    r->off = 0;
    if (len > 0) {
        memcpy(r->data, payload, len);
    }
    d->stats.rx_packets++;
    d->ack_rx_count++;
    if (diff > 0 || type == DG_TYPE_FIN) {
        mark_ack_needed(d, now_ms, true);
    } else {
        mark_ack_needed(d, now_ms, false);
    }
    handle_ack(d, ack, sack, now_ms);
    return true;
}

size_t net_dgram_write(NetDgram *d, const void *data, size_t size, uint32_t now_ms)
{
    (void)now_ms;
    if (!d || d->fin_queued || (!data && size > 0)) {
        return 0;
    }
    const uint8_t *src = (const uint8_t *)data;
    size_t written = 0;
    while (written < size) {
        size_t room = d->max_payload - d->stage_len;
        if (room == 0) {
            if (tx_in_flight(d) >= NET_DGRAM_WINDOW) {
                break;
            }
            flush_stage(d);
            room = d->max_payload;
        }
        size_t chunk = size - written;
        if (chunk > room) {
            chunk = room;
        }
        memcpy(d->stage + d->stage_len, src + written, chunk);
        d->stage_len += chunk;
        written += chunk;
        if (d->stage_len == d->max_payload && tx_in_flight(d) < NET_DGRAM_WINDOW) {
            flush_stage(d);
        }
    }
    return written;
}

size_t net_dgram_read(NetDgram *d, void *dst, size_t size)
{
    if (!d || !dst || size == 0) {
        return 0;
    }
    uint8_t *out = (uint8_t *)dst;
    size_t total = 0;
    while (total < size) {
        RecvSlot *r = &d->rx[d->recv_next % NET_DGRAM_WINDOW];
        if (!r->used || r->seq != d->recv_next) {
            break;
        }
        if (r->fin) {
            d->peer_fin_seen = true;
            r->used = false;
            d->recv_next = (uint16_t)(d->recv_next + 1);
            d->ack_pending = true;
            d->ack_immediate = true;
            break;
        }
        size_t avail = r->len - r->off;
        size_t take = size - total;
        if (take > avail) {
            take = avail;
        }
        memcpy(out + total, r->data + r->off, take);
        r->off = (uint16_t)(r->off + take);
        total += take;
        if (r->off == r->len) {
            r->used = false;
            d->recv_next = (uint16_t)(d->recv_next + 1);
            // ACK promptly once we advance recv_next so the sender slides its window.
            d->ack_pending = true;
        }
    }
    return total;
}

void net_dgram_poll(NetDgram *d, uint32_t now_ms)
{
    if (!d) {
        return;
    }
    flush_stage(d);

    int32_t in_flight = tx_in_flight(d);
    // First send new packets that have never been transmitted.
    for (int32_t i = 0; i < in_flight; i++) {
        uint16_t seq = (uint16_t)(d->send_base + i);
        SendSlot *s = &d->tx[seq % NET_DGRAM_WINDOW];
        if (!s->used || s->acked || s->ever_sent) {
            continue;
        }
        uint8_t type = s->fin ? DG_TYPE_FIN : DG_TYPE_DATA;
        if (!send_raw(d, type, s->seq, s->data, s->len)) {
            return; // radio busy; retry next frame
        }
        s->ever_sent = true;
        s->sent_ms = now_ms;
        s->first_sent_ms = now_ms;
        d->stats.tx_packets++;
        clear_ack_state(d);
    }

    // Resend any un-ACKed packet whose retransmission timer expired.
    for (int32_t i = 0; i < in_flight; i++) {
        uint16_t seq = (uint16_t)(d->send_base + i);
        SendSlot *s = &d->tx[seq % NET_DGRAM_WINDOW];
        if (!s->used || s->acked || !s->ever_sent) {
            continue;
        }
        if ((uint32_t)(now_ms - s->sent_ms) < slot_rto(d, s)) {
            continue;
        }
        uint8_t type = s->fin ? DG_TYPE_FIN : DG_TYPE_DATA;
        if (!send_raw(d, type, s->seq, s->data, s->len)) {
            return;
        }
        s->sent_ms = now_ms;
        if (s->retries < 255) {
            s->retries++;
        }
        d->stats.tx_resends++;
        clear_ack_state(d);
    }

    send_pending_ack(d, now_ms, false);
}

void net_dgram_send_fin(NetDgram *d, uint32_t now_ms)
{
    if (!d || d->fin_queued) {
        return;
    }
    d->fin_queued = true;
    flush_stage(d);
    net_dgram_poll(d, now_ms);
}

bool net_dgram_peer_closed(const NetDgram *d)
{
    return d ? d->peer_fin_seen : false;
}

size_t net_dgram_pending_send(const NetDgram *d)
{
    if (!d) {
        return 0;
    }
    size_t total = d->stage_len;
    int32_t in_flight = tx_in_flight(d);
    for (int32_t i = 0; i < in_flight; i++) {
        uint16_t seq = (uint16_t)(d->send_base + i);
        const SendSlot *s = &d->tx[seq % NET_DGRAM_WINDOW];
        if (s->used && !s->acked && !s->fin) {
            total += s->len;
        }
    }
    return total;
}

bool net_dgram_has_rx(const NetDgram *d)
{
    if (!d) {
        return false;
    }
    const RecvSlot *r = &d->rx[d->recv_next % NET_DGRAM_WINDOW];
    return r->used && r->seq == d->recv_next && !r->fin;
}

bool net_dgram_has_tx(const NetDgram *d)
{
    if (!d) {
        return false;
    }
    return d->stage_len > 0 || (d->fin_queued && !d->fin_sent) || tx_in_flight(d) > 0;
}

void net_dgram_stats(const NetDgram *d, NetDgramStats *out)
{
    if (!d || !out) {
        return;
    }
    *out = d->stats;
}
