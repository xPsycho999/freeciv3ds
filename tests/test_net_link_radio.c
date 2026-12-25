// Tests net_link.c's shared message, hello, keepalive, timeout, refusal, and slot
// logic over the radio adapter (net_link_open_radio) with 5% packet loss.
// Keeps tests/test_net_link.c unchanged.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_dgram.h"
#include "net_link_internal.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

static uint32_t s_rng = 0x9E3779B9u;
static uint32_t rng_next(void)
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
}

#define MAX_NODES 8
#define AIR_CAP   512

typedef struct {
    bool     used;
    uint16_t src;
    uint16_t dst;
    uint32_t deliver_ms;
    size_t   len;
    uint8_t  data[NET_DGRAM_MAX_FRAME];
} AirFrame;

typedef struct {
    int      loss_pct;
    int      dup_pct;
    uint32_t now_ms;
    AirFrame air[AIR_CAP];
    bool     node_active[MAX_NODES];
    bool     node_left_for_host[MAX_NODES];
    bool     node_pending_for_host[MAX_NODES];
    bool     host_gone;
    bool     host_open;
    bool     accept_blocked;
    uint16_t next_node_id;
} SimHub;

struct NetRadio {
    SimHub  *hub;
    bool     is_host;
    uint16_t my_node;
    bool     connected;
    bool     closed;
};

static SimHub s_hub;

static void hub_reset(int loss_pct, int dup_pct)
{
    memset(&s_hub, 0, sizeof(s_hub));
    s_hub.loss_pct = loss_pct;
    s_hub.dup_pct = dup_pct;
    s_hub.now_ms = 0xFFFFF000u; // wraps during test
    s_hub.next_node_id = 2;
}

static void hub_enqueue(SimHub *h, uint16_t src, uint16_t dst, const void *data, size_t len, uint32_t extra_ms)
{
    for (int i = 0; i < AIR_CAP; i++) {
        if (!h->air[i].used) {
            h->air[i].used = true;
            h->air[i].src = src;
            h->air[i].dst = dst;
            h->air[i].deliver_ms = h->now_ms + 2u + (rng_next() % 10u) + extra_ms;
            h->air[i].len = len;
            memcpy(h->air[i].data, data, len);
            return;
        }
    }
}

static NetRadioState sim_state(NetRadio *r, uint32_t now_ms, const char **err_out)
{
    (void)now_ms;
    if (r->closed) {
        if (err_out) *err_out = "Closed";
        return NET_RADIO_FAILED;
    }
    if (r->is_host) return NET_RADIO_READY;
    if (!r->hub->host_open) {
        if (err_out) *err_out = "Could not join this console";
        return NET_RADIO_FAILED;
    }
    return r->connected ? NET_RADIO_READY : NET_RADIO_PENDING;
}

static uint16_t sim_accept_node(NetRadio *r)
{
    if (!r->is_host) return 0;
    for (int i = 2; i < MAX_NODES; i++) {
        if (r->hub->node_pending_for_host[i]) {
            r->hub->node_pending_for_host[i] = false;
            return (uint16_t)i;
        }
    }
    return 0;
}

static uint16_t sim_host_node(NetRadio *r)
{
    return r->is_host ? 0 : 1;
}

static bool sim_node_left(NetRadio *r, uint16_t node)
{
    if (r->is_host) {
        return node < MAX_NODES && r->hub->node_left_for_host[node];
    }
    return r->hub->host_gone;
}

static bool sim_send(NetRadio *r, uint16_t dst, const void *data, size_t len)
{
    SimHub *h = r->hub;
    if (r->closed || len > NET_DGRAM_MAX_FRAME) return false;
    if ((int)(rng_next() % 100) < h->loss_pct) {
        return true; // dropped on the air
    }
    hub_enqueue(h, r->my_node, dst, data, len, 0);
    if ((int)(rng_next() % 100) < h->dup_pct) {
        hub_enqueue(h, r->my_node, dst, data, len, 12);
    }
    return true;
}

static size_t sim_recv(NetRadio *r, uint16_t *src, void *buf, size_t cap)
{
    SimHub *h = r->hub;
    for (int i = 0; i < AIR_CAP; i++) {
        AirFrame *f = &h->air[i];
        if (!f->used || f->dst != r->my_node) continue;
        if ((int32_t)(h->now_ms - f->deliver_ms) < 0) continue;
        size_t n = f->len < cap ? f->len : cap;
        memcpy(buf, f->data, n);
        *src = f->src;
        f->used = false;
        return n;
    }
    return 0;
}

static void sim_eject_node(NetRadio *r, uint16_t node)
{
    if (r->is_host && node < MAX_NODES) {
        r->hub->node_active[node] = false;
        r->hub->node_left_for_host[node] = true;
    }
}

static void sim_set_accept_blocked(NetRadio *r, bool blocked)
{
    if (r->is_host) r->hub->accept_blocked = blocked;
}

static void sim_close(NetRadio *r)
{
    if (r->is_host) {
        r->hub->host_open = false;
        r->hub->host_gone = true;
    } else if (r->my_node < MAX_NODES) {
        r->hub->node_active[r->my_node] = false;
        r->hub->node_left_for_host[r->my_node] = true;
    }
    r->closed = true;
    free(r);
}

static const NetRadioOps s_ops = {
    .state = sim_state,
    .accept_node = sim_accept_node,
    .host_node = sim_host_node,
    .node_left = sim_node_left,
    .send = sim_send,
    .recv = sim_recv,
    .eject_node = sim_eject_node,
    .set_accept_blocked = sim_set_accept_blocked,
    .close = sim_close,
};

static NetLink *open_sim_host(const char *build, const char *name)
{
    NetRadio *r = calloc(1, sizeof(*r));
    r->hub = &s_hub;
    r->is_host = true;
    r->my_node = 1;
    r->connected = true;
    s_hub.host_open = true;
    s_hub.host_gone = false;
    s_hub.node_active[1] = true;
    NetLink *l = net_link_open_radio(true, build, name, r, &s_ops);
    if (!l) free(r);
    return l;
}

static NetLink *open_sim_guest(const char *build, const char *name)
{
    NetRadio *r = calloc(1, sizeof(*r));
    r->hub = &s_hub;
    r->is_host = false;
    if (s_hub.host_open && !s_hub.accept_blocked) {
        uint16_t id = s_hub.next_node_id++;
        if (id >= MAX_NODES) id = 2;
        r->my_node = id;
        r->connected = true;
        s_hub.node_active[id] = true;
        s_hub.node_left_for_host[id] = false;
        s_hub.node_pending_for_host[id] = true;
    } else {
        r->closed = true;
    }
    NetLink *l = net_link_open_radio(false, build, name, r, &s_ops);
    if (!l) free(r);
    return l;
}

static void run(NetLink *a, NetLink *b, NetLink *c, int frames)
{
    for (int i = 0; i < frames; i++) {
        if (a) net_poll(a, s_hub.now_ms);
        if (b) net_poll(b, s_hub.now_ms);
        if (c) net_poll(c, s_hub.now_ms);
        s_hub.now_ms += 16;
    }
}

static void test_messages_5pct_loss(void)
{
    hub_reset(5, 5);
    NetLink *host = open_sim_host("b1", "Anna");
    CHECK(host != NULL, "no host");
    NetLink *g1 = open_sim_guest("b1", "Ben");
    run(host, g1, NULL, 40);
    NetLink *g2 = open_sim_guest("b1", "Cleo");
    run(host, g1, g2, 40);

    CHECK(net_peer_state(host, 0) == NET_PEER_READY && net_peer_state(host, 1) == NET_PEER_READY
          && net_peer_state(host, 2) == NET_PEER_NONE, "host has wrong guests");
    CHECK(!strcmp(net_peer_name(host, 0), "Ben") && !strcmp(net_peer_name(host, 1), "Cleo")
          && !strcmp(net_peer_name(g1, 0), "Anna"), "wrong names");

    // Same 100-message bidirectional stress test as test_net_link.c, over 5% loss.
    static uint8_t big[NET_MAX_MESSAGE];
    int peer, type, sent[2] = { 0, 0 }, got_host = 0, got_guest = 0, bad = 0;
    const void *data;
    size_t size;
    for (int frame = 0; frame < 6000 && (got_host < 100 || got_guest < 100); frame++) {
        for (int side = 0; side < 2; side++) {
            size_t n = (sent[side] * 7919) % (NET_MAX_MESSAGE + 1);
            memset(big, sent[side], n);
            if (sent[side] < 100 && net_send(side ? g1 : host, 0, sent[side], big, n)) sent[side]++;
        }
        run(host, g1, g2, 1);
        for (int side = 0; side < 2; side++) {
            int *got = side ? &got_guest : &got_host;
            while (net_receive(side ? g1 : host, &peer, &type, &data, &size)) {
                bool ok = type == *got && size == (size_t)((*got * 7919) % (NET_MAX_MESSAGE + 1)) && peer == 0;
                for (size_t i = 0; ok && i < size; i++) ok = ((const uint8_t *)data)[i] == (uint8_t)*got;
                bad += !ok;
                ++*got;
            }
        }
    }
    CHECK(got_host == 100 && got_guest == 100 && !bad,
          "5%% loss got %d and %d messages, %d wrong", got_host, got_guest, bad);
    CHECK(!net_receive(g2, &peer, &type, &data, &size), "message went to wrong guest");
    CHECK(!net_send(host, 2, 1, NULL, 0) && !net_send(host, 0, 300, NULL, 0)
          && !net_send(host, 0, 1, big, NET_MAX_MESSAGE + 1), "sent the impossible");

    // Silence is no reason to part, because of the signs of life.
    for (int i = 0; i < 40; i++) { s_hub.now_ms += 1000; run(host, g1, g2, 10); }
    CHECK(net_peer_state(host, 0) == NET_PEER_READY && net_peer_state(g1, 0) == NET_PEER_READY,
          "parted in silence");

    // Last message arrives on clean leave, then slot is reusable.
    // Note: over a lossy radio we pump a few frames before closing g1 when simulating
    // a clean goodbye; in the worst case packet loss on the final close cannot be resent.
    net_send(g1, 0, 42, "bye", 3);
    run(host, g1, g2, 10);
    net_close(g1);
    run(host, g2, NULL, 10);
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST && net_peer_error(host, 0)[0],
          "host did not see guest leave");
    CHECK(net_receive(host, &peer, &type, &data, &size) && type == 42 && size == 3,
          "last message lost");
    net_forget_peer(host, 0);
    g1 = open_sim_guest("b1", "Ben");
    run(host, g1, g2, 40);
    CHECK(net_peer_state(host, 0) == NET_PEER_READY && net_peer_state(host, 1) == NET_PEER_READY,
          "Ben could not come back");

    // A guest that hangs (stops polling) times out.
    for (int i = 0; i < 32; i++) { s_hub.now_ms += 1000; run(host, g2, NULL, 2); }
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST && net_peer_state(host, 1) == NET_PEER_READY,
          "wrong guest timed out");
    net_close(host);
    run(g2, NULL, NULL, 5);
    CHECK(net_peer_state(g2, 0) == NET_PEER_LOST, "guest did not see host leave");
    net_close(g1);
    net_close(g2);
}

static void test_refused_and_full_radio(void)
{
    hub_reset(0, 0);
    NetLink *host = open_sim_host("b1", "Anna");
    NetLink *old = open_sim_guest("b0", "Ben");
    run(host, old, NULL, 20);
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST && strstr(net_peer_error(host, 0), "version"),
          "host: \"%s\"", net_peer_error(host, 0));
    CHECK(net_peer_state(old, 0) == NET_PEER_LOST && strstr(net_peer_error(old, 0), "version"),
          "guest: \"%s\"", net_peer_error(old, 0));
    net_close(old);
    net_forget_peer(host, 0);

    NetLink *g[4];
    for (int i = 0; i < 4; i++) {
        g[i] = open_sim_guest("b1", "G");
        run(host, g[i], NULL, 20);
    }
    CHECK(net_peer_state(g[2], 0) == NET_PEER_READY && net_peer_state(g[3], 0) == NET_PEER_LOST,
          "wrong number of places");
    for (int i = 0; i < 4; i++) net_close(g[i]);
    net_close(host);
}

int main(void)
{
    test_messages_5pct_loss();
    test_refused_and_full_radio();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
