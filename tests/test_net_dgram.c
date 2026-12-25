// Tests the reliable stream over datagrams (net_dgram.c) with a simulated radio.
// Covers 0/5/30% loss, duplicates, reordering, delay, silence, junk datagrams,
// radio backpressure, uint32_t clock wrap, and uint16_t sequence wrap.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_dgram.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

// Deterministic xorshift32 PRNG so failures reproduce.
static uint32_t s_rng = 0x12345678u;
static uint32_t rng_next(void)
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
}

#define RADIO_QUEUE 512

typedef struct {
    bool     used;
    uint16_t to;
    uint32_t deliver_ms;
    size_t   len;
    uint8_t  data[NET_DGRAM_MAX_FRAME];
} AirPacket;

typedef struct {
    int       loss_pct;
    int       dup_pct;
    int       delay_min_ms;
    int       delay_max_ms;
    bool      drop_all_to_b;
    bool      busy_toggle;
    bool      busy_flip;
    uint32_t  now_ms;
    uint32_t  dropped;
    uint32_t  duped;
    uint32_t  sent;
    AirPacket air[RADIO_QUEUE];
} Radio;

static bool radio_queue_one(Radio *r, uint16_t to, const void *data, size_t len, uint32_t extra_delay)
{
    int slot = -1;
    for (int i = 0; i < RADIO_QUEUE; i++) {
        if (!r->air[i].used) { slot = i; break; }
    }
    if (slot < 0) {
        r->dropped++;
        return true; // radio accepted and dropped on congestion
    }
    uint32_t span = (uint32_t)(r->delay_max_ms - r->delay_min_ms + 1);
    uint32_t dly = (uint32_t)r->delay_min_ms + (span > 1 ? rng_next() % span : 0) + extra_delay;
    r->air[slot].used = true;
    r->air[slot].to = to;
    r->air[slot].deliver_ms = r->now_ms + dly;
    r->air[slot].len = len;
    memcpy(r->air[slot].data, data, len);
    return true;
}

static bool radio_send(void *ctx, uint16_t to, const void *data, size_t len)
{
    Radio *r = (Radio *)ctx;
    if (r->busy_toggle) {
        r->busy_flip = !r->busy_flip;
        if (r->busy_flip) return false;
    }
    r->sent++;
    if (r->drop_all_to_b && to == 2) {
        r->dropped++;
        return true;
    }
    if ((int)(rng_next() % 100) < r->loss_pct) {
        r->dropped++;
        return true;
    }
    radio_queue_one(r, to, data, len, 0);
    if ((int)(rng_next() % 100) < r->dup_pct) {
        r->duped++;
        // Deliver duplicate with extra delay so it hits out-of-order / past-seq paths.
        radio_queue_one(r, to, data, len, 10 + (rng_next() % 40));
    }
    return true;
}

static void radio_deliver(Radio *r, NetDgram *a, NetDgram *b)
{
    // Shuffle start index so packets with the same deliver_ms arrive reordered.
    int start = (int)(rng_next() % RADIO_QUEUE);
    for (int k = 0; k < RADIO_QUEUE; k++) {
        int i = (start + k) % RADIO_QUEUE;
        AirPacket *p = &r->air[i];
        if (!p->used) continue;
        if ((int32_t)(r->now_ms - p->deliver_ms) < 0) continue;
        uint16_t to = p->to;
        size_t len = p->len;
        uint8_t copy[NET_DGRAM_MAX_FRAME];
        memcpy(copy, p->data, len);
        p->used = false;
        if (to == 1 && a) net_dgram_input(a, copy, len, r->now_ms);
        else if (to == 2 && b) net_dgram_input(b, copy, len, r->now_ms);
    }
}

static void run_transfer_case(const char *label, int loss_pct, int dup_pct,
                              int delay_min, int delay_max, size_t total_bytes, bool wrap_clock)
{
    static Radio r;
    memset(&r, 0, sizeof(r));
    r.loss_pct = loss_pct;
    r.dup_pct = dup_pct;
    r.delay_min_ms = delay_min;
    r.delay_max_ms = delay_max;
    r.now_ms = wrap_clock ? 0xFFFFF800u : 1000u;

    uint32_t start_ms = r.now_ms;
    NetDgram *a = net_dgram_create(2, NET_DGRAM_MAX_FRAME, radio_send, &r);
    NetDgram *b = net_dgram_create(1, NET_DGRAM_MAX_FRAME, radio_send, &r);
    CHECK(a && b, "%s: create", label);

    uint8_t *tx_buf = malloc(total_bytes);
    uint8_t *rx_buf = malloc(total_bytes);
    CHECK(tx_buf && rx_buf, "%s: alloc", label);
    for (size_t i = 0; i < total_bytes; i++) {
        tx_buf[i] = (uint8_t)((i * 131u + 17u) & 0xFFu);
    }

    size_t sent_off = 0, recv_off = 0;
    const uint32_t tick_ms = 4;
    const uint32_t max_ms = 300000;
    bool fin_sent = false;
    while ((recv_off < total_bytes || !net_dgram_peer_closed(b)) && (uint32_t)(r.now_ms - start_ms) < max_ms) {
        if (sent_off < total_bytes) {
            size_t chunk = total_bytes - sent_off;
            if (chunk > 4096) chunk = 4096;
            sent_off += net_dgram_write(a, tx_buf + sent_off, chunk, r.now_ms);
        } else if (!fin_sent) {
            net_dgram_send_fin(a, r.now_ms);
            fin_sent = true;
        }
        net_dgram_poll(a, r.now_ms);
        net_dgram_poll(b, r.now_ms);
        radio_deliver(&r, a, b);
        if (recv_off < total_bytes) {
            recv_off += net_dgram_read(b, rx_buf + recv_off, total_bytes - recv_off);
        } else {
            uint8_t dummy;
            net_dgram_read(b, &dummy, 1); // consume FIN
        }
        r.now_ms += tick_ms;
    }

    uint32_t elapsed_ms = r.now_ms - start_ms;
    bool exact = (recv_off == total_bytes) && memcmp(tx_buf, rx_buf, total_bytes) == 0;
    CHECK(exact, "%s: got %zu/%zu bytes", label, recv_off, total_bytes);
    CHECK(net_dgram_peer_closed(b), "%s: missing FIN", label);

    NetDgramStats sa, sb;
    net_dgram_stats(a, &sa);
    net_dgram_stats(b, &sb);
    double kbps = elapsed_ms > 0 ? ((double)total_bytes / 1024.0) / ((double)elapsed_ms / 1000.0) : 0.0;
    printf("  [%s] %zu B in %u ms (%.1f KB/s), tx=%u resend=%u ack=%u rx_dup=%u srtt=%u rto=%u\n",
           label, total_bytes, elapsed_ms, kbps,
           sa.tx_packets, sa.tx_resends, sb.tx_acks, sb.rx_dups, sa.srtt_ms, sa.rto_ms);

    free(tx_buf);
    free(rx_buf);
    net_dgram_destroy(a);
    net_dgram_destroy(b);
}

static void test_bidirectional_and_busy(void)
{
    static Radio r;
    memset(&r, 0, sizeof(r));
    r.loss_pct = 5;
    r.dup_pct = 10;
    r.delay_min_ms = 2;
    r.delay_max_ms = 20;
    r.busy_toggle = true; // every second send fails with busy
    r.now_ms = 0xFFFFFC00u;

    NetDgram *a = net_dgram_create(2, NET_DGRAM_MAX_FRAME, radio_send, &r);
    NetDgram *b = net_dgram_create(1, NET_DGRAM_MAX_FRAME, radio_send, &r);
    const size_t total = 65536;
    uint8_t *abuf = malloc(total), *bbuf = malloc(total);
    uint8_t *agot = malloc(total), *bgot = malloc(total);
    for (size_t i = 0; i < total; i++) {
        abuf[i] = (uint8_t)(i * 37 + 1);
        bbuf[i] = (uint8_t)(i * 73 + 99);
    }
    size_t as = 0, bs = 0, ar = 0, br = 0;
    for (int tick = 0; tick < 10000 && (ar < total || br < total); tick++) {
        if (as < total) as += net_dgram_write(a, abuf + as, total - as < 1500 ? total - as : 1500, r.now_ms);
        if (bs < total) bs += net_dgram_write(b, bbuf + bs, total - bs < 1500 ? total - bs : 1500, r.now_ms);
        net_dgram_poll(a, r.now_ms);
        net_dgram_poll(b, r.now_ms);
        radio_deliver(&r, a, b);
        if (ar < total) ar += net_dgram_read(a, agot + ar, total - ar);
        if (br < total) br += net_dgram_read(b, bgot + br, total - br);
        r.now_ms += 4;
    }
    size_t bad_a = total, bad_b = total;
    for (size_t i = 0; i < total; i++) {
        if (bad_a == total && agot[i] != bbuf[i]) bad_a = i;
        if (bad_b == total && bgot[i] != abuf[i]) bad_b = i;
    }
    CHECK(ar == total && bad_a == total, "bidir b->a %zu/%zu first_bad=%zu (got %02x want %02x)",
          ar, total, bad_a, bad_a < total ? agot[bad_a] : 0, bad_a < total ? bbuf[bad_a] : 0);
    CHECK(br == total && bad_b == total, "bidir a->b %zu/%zu first_bad=%zu (got %02x want %02x)",
          br, total, bad_b, bad_b < total ? bgot[bad_b] : 0, bad_b < total ? abuf[bad_b] : 0);
    free(abuf); free(bbuf); free(agot); free(bgot);
    net_dgram_destroy(a);
    net_dgram_destroy(b);
}

static void test_junk_and_window_limit(void)
{
    static Radio r;
    memset(&r, 0, sizeof(r));
    NetDgram *a = net_dgram_create(2, NET_DGRAM_MAX_FRAME, radio_send, &r);
    uint8_t junk[NET_DGRAM_MAX_FRAME + 32];
    memset(junk, 0xAA, sizeof(junk));

    CHECK(!net_dgram_input(a, NULL, 10, 0), "null accepted");
    CHECK(!net_dgram_input(a, junk, 0, 0), "empty accepted");
    CHECK(!net_dgram_input(a, junk, NET_DGRAM_HEADER - 1, 0), "short accepted");
    CHECK(!net_dgram_input(a, junk, NET_DGRAM_MAX_FRAME + 1, 0), "oversized accepted");
    CHECK(!net_dgram_input(a, junk, NET_DGRAM_HEADER, 0), "bad magic accepted");

    memcpy(junk, "FC3D", 4);
    junk[4] = 99; // invalid type
    CHECK(!net_dgram_input(a, junk, NET_DGRAM_HEADER, 0), "bad type accepted");

    junk[4] = 2; // ACK with non-zero len
    junk[14] = 4;
    junk[15] = 0;
    CHECK(!net_dgram_input(a, junk, NET_DGRAM_HEADER + 4, 0), "ACK with payload accepted");

    junk[4] = 1; // DATA with mismatched CRC
    junk[14] = 4;
    CHECK(!net_dgram_input(a, junk, NET_DGRAM_HEADER + 4, 0), "bad CRC accepted");

    junk[14] = 250; // DATA declaring more bytes than present
    CHECK(!net_dgram_input(a, junk, NET_DGRAM_HEADER + 10, 0), "truncated DATA accepted");

    NetDgramStats st;
    net_dgram_stats(a, &st);
    CHECK(st.rx_junk == 9 && st.rx_packets == 0, "junk count %u rx %u", st.rx_junk, st.rx_packets);

    // Memory/window bound: writing much more than window * payload must stop accepting.
    size_t max_buf = (NET_DGRAM_WINDOW + 1) * NET_DGRAM_MAX_PAYLOAD;
    uint8_t *big = calloc(1, max_buf + 4096);
    size_t accepted = net_dgram_write(a, big, max_buf + 4096, 0);
    CHECK(accepted == max_buf, "accepted %zu, expected %zu", accepted, max_buf);
    CHECK(net_dgram_write(a, big, 16, 0) == 0, "accepted past window limit");
    free(big);
    net_dgram_destroy(a);
}

static void test_silent_peer_backoff(void)
{
    static Radio r;
    memset(&r, 0, sizeof(r));
    r.drop_all_to_b = true;
    r.now_ms = 0xFFFFFF00u;
    NetDgram *a = net_dgram_create(2, NET_DGRAM_MAX_FRAME, radio_send, &r);
    const char *msg = "hello silence";
    net_dgram_write(a, msg, strlen(msg), r.now_ms);
    for (int i = 0; i < 600; i++) {
        net_dgram_poll(a, r.now_ms);
        r.now_ms += 16; // ~9.6 seconds across UINT32_MAX wrap
    }
    NetDgramStats st;
    net_dgram_stats(a, &st);
    CHECK(net_dgram_pending_send(a) == strlen(msg), "silent peer lost pending bytes");
    CHECK(st.tx_packets == 1 && st.tx_resends >= 5 && st.tx_resends <= 15,
          "unexpected backoff: tx=%u resends=%u", st.tx_packets, st.tx_resends);
    net_dgram_destroy(a);
}

static void test_sequence_wrap(void)
{
    static Radio r;
    memset(&r, 0, sizeof(r));
    r.loss_pct = 0;
    r.dup_pct = 0;
    r.delay_min_ms = 0;
    r.delay_max_ms = 0;
    r.now_ms = 100;

    NetDgram *a = net_dgram_create(2, NET_DGRAM_MAX_FRAME, radio_send, &r);
    NetDgram *b = net_dgram_create(1, NET_DGRAM_MAX_FRAME, radio_send, &r);
    // Flush one 1-byte packet per poll so uint16_t seq wraps past 65535.
    const uint32_t count = 70000;
    uint32_t sent = 0, got = 0, bad = 0;
    uint32_t max_steps = count * 4;
    for (uint32_t step = 0; step < max_steps && got < count; step++) {
        if (sent < count && net_dgram_pending_send(a) < NET_DGRAM_WINDOW) {
            uint8_t byte = (uint8_t)(sent & 0xFFu);
            if (net_dgram_write(a, &byte, 1, r.now_ms) == 1) {
                sent++;
            }
        }
        net_dgram_poll(a, r.now_ms);
        net_dgram_poll(b, r.now_ms);
        radio_deliver(&r, a, b);
        uint8_t buf[64];
        size_t n = net_dgram_read(b, buf, sizeof(buf));
        for (size_t i = 0; i < n; i++) {
            if (buf[i] != (uint8_t)(got & 0xFFu)) bad++;
            got++;
        }
        r.now_ms += 1;
    }
    CHECK(got == count && bad == 0, "seq wrap got %u/%u bad=%u", got, count, bad);
    NetDgramStats sa;
    net_dgram_stats(a, &sa);
    CHECK(sa.tx_packets >= count, "expected >= %u packets for wrap, got %u", count, sa.tx_packets);
    printf("  [seq-wrap] %u packets delivered, 0 bad\n", got);
    net_dgram_destroy(a);
    net_dgram_destroy(b);
}

// The numbers go from 65535 to 0 while the window is full. Each packet in it needs a slot
// of its own.
static void test_full_window_at_wrap(void)
{
    static Radio r;
    static uint8_t block[4096], back[4096];
    memset(&r, 0, sizeof(r));
    r.now_ms = 5000;
    r.delay_min_ms = 1;
    r.delay_max_ms = 1;
    NetDgram *a = net_dgram_create(2, NET_DGRAM_HEADER + 16, radio_send, &r);
    NetDgram *b = net_dgram_create(1, NET_DGRAM_HEADER + 16, radio_send, &r);
    uint32_t sent = 0, got = 0, bad = 0;
    const uint32_t total = 66000u * 16u;
    for (int step = 0; step < 400000 && got < total; step++) {
        if (sent > 65000u * 16u) { // slow and with losses, so that the window fills
            r.loss_pct = 20;
            r.delay_max_ms = 30;
        }
        uint32_t n = total - sent < sizeof(block) ? total - sent : sizeof(block);
        for (uint32_t i = 0; i < n; i++) block[i] = (uint8_t)((sent + i) * 2654435761u >> 24);
        sent += net_dgram_write(a, block, n, r.now_ms);
        net_dgram_poll(a, r.now_ms);
        net_dgram_poll(b, r.now_ms);
        r.now_ms++;
        radio_deliver(&r, a, b);
        size_t k;
        while ((k = net_dgram_read(b, back, sizeof(back))) > 0) {
            for (size_t i = 0; i < k; i++) bad += back[i] != (uint8_t)((got + i) * 2654435761u >> 24);
            got += k;
        }
    }
    CHECK(got == total && bad == 0, "full window at the wrap: got %u of %u, %u bad", got, total, bad);
    net_dgram_destroy(a);
    net_dgram_destroy(b);
}

int main(void)
{
    const size_t one_mb = 1024 * 1024;
    run_transfer_case("0%-loss",  0,  0,  2,  8, one_mb, false);
    run_transfer_case("5%-loss",  5,  5,  2, 16, one_mb, true);
    run_transfer_case("30%-loss", 30, 10, 2, 20, one_mb, true);
    test_bidirectional_and_busy();
    test_junk_and_window_limit();
    test_silent_peer_backoff();
    test_sequence_wrap();
    test_full_window_at_wrap();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
