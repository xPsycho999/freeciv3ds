// Tests the messages between consoles (net_link.c) with real sockets on this PC.
// scripts/check.sh builds and runs it.

#include <arpa/inet.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net_link.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

#define PORT 25556
static uint32_t s_now = 0xFFFFF000u; // runs over during the test

static void run(NetLink *a, NetLink *b, NetLink *c, int frames)
{
    for (int i = 0; i < frames; i++) {
        if (a) net_poll(a, s_now);
        if (b) net_poll(b, s_now);
        if (c) net_poll(c, s_now);
        s_now += 16;
        usleep(200);
    }
}

static int raw_connection(void)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = inet_addr("127.0.0.1") };
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(connect(fd, (struct sockaddr *)&a, sizeof(a)) == 0, "no connection");
    s_now += 250; // the host looks for guests four times a second
    return fd;
}

static void test_messages(void)
{
    NetLink *host = net_host_open("b1", "Anna", PORT);
    CHECK(host, "no host");
    NetLink *g1 = net_join("b1", "Ben", "127.0.0.1", PORT);
    run(host, g1, NULL, 20);
    NetLink *g2 = net_join("b1", "Cleo", "127.0.0.1", PORT);
    run(host, g1, g2, 20);
    CHECK(net_peer_state(host, 0) == NET_PEER_READY && net_peer_state(host, 1) == NET_PEER_READY
          && net_peer_state(host, 2) == NET_PEER_NONE, "the host has wrong guests");
    CHECK(!strcmp(net_peer_name(host, 0), "Ben") && !strcmp(net_peer_name(host, 1), "Cleo")
          && !strcmp(net_peer_name(g1, 0), "Anna"), "wrong names");

    // Much more than fits into a socket or a queue, in both directions at once.
    static uint8_t big[NET_MAX_MESSAGE];
    int peer, type, sent[2] = { 0, 0 }, got_host = 0, got_guest = 0, bad = 0;
    const void *data;
    size_t size;
    for (int frame = 0; frame < 4000 && (got_host < 100 || got_guest < 100); frame++) {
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
    CHECK(got_host == 100 && got_guest == 100 && !bad, "got %d and %d messages, %d wrong", got_host, got_guest, bad);
    CHECK(!net_receive(g2, &peer, &type, &data, &size), "a message for one guest went to another");
    CHECK(!net_send(host, 2, 1, NULL, 0) && !net_send(host, 0, 300, NULL, 0)
          && !net_send(host, 0, 1, big, NET_MAX_MESSAGE + 1), "sent the impossible");

    // Silence is no reason to part, because of the signs of life.
    for (int i = 0; i < 40; i++) { s_now += 1000; run(host, g1, g2, 2); }
    CHECK(net_peer_state(host, 0) == NET_PEER_READY && net_peer_state(g1, 0) == NET_PEER_READY, "parted in silence");

    // The last words of a guest arrive, then the place is free for the next one.
    net_send(g1, 0, 42, "bye", 3);
    net_poll(g1, s_now);
    net_close(g1);
    run(host, g2, NULL, 5);
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST && net_peer_error(host, 0)[0], "the host does not see that a guest left");
    CHECK(net_receive(host, &peer, &type, &data, &size) && type == 42 && size == 3, "the last message is lost");
    net_forget_peer(host, 0);
    g1 = net_join("b1", "Ben", "127.0.0.1", PORT);
    run(host, g1, g2, 20);
    CHECK(net_peer_state(host, 0) == NET_PEER_READY && net_peer_state(host, 1) == NET_PEER_READY, "Ben can't come back");

    // A guest that hangs, as with an empty battery.
    for (int i = 0; i < 32; i++) { s_now += 1000; run(host, g2, NULL, 2); }
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST && net_peer_state(host, 1) == NET_PEER_READY, "wrong guest is lost");
    net_close(host);
    run(g2, NULL, NULL, 5);
    CHECK(net_peer_state(g2, 0) == NET_PEER_LOST, "the guest does not see that the host left");
    net_close(g1);
    net_close(g2);
}

static void test_refused(void)
{
    NetLink *host = net_host_open("b1", "Anna", PORT);
    NetLink *old = net_join("b0", "Ben", "127.0.0.1", PORT);
    run(host, old, NULL, 20);
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST && strstr(net_peer_error(host, 0), "version"), "host: \"%s\"", net_peer_error(host, 0));
    CHECK(net_peer_state(old, 0) == NET_PEER_LOST && strstr(net_peer_error(old, 0), "version"), "guest: \"%s\"", net_peer_error(old, 0));
    net_close(old);
    net_forget_peer(host, 0);

    // Somebody else on this port, slow or silent ones, and a broken line.
    int fd = raw_connection();
    CHECK(send(fd, "GET / HTTP/1.1\r\n", 16, 0) == 16, "send");
    run(host, NULL, NULL, 5);
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST, "a browser may play");
    close(fd);
    net_forget_peer(host, 0);
    fd = raw_connection();
    run(host, NULL, NULL, 5);
    CHECK(net_peer_state(host, 0) == NET_PEER_CONNECTING, "no place for a slow guest");
    s_now += 9000;
    run(host, NULL, NULL, 2);
    CHECK(net_peer_state(host, 0) == NET_PEER_LOST, "a silent guest keeps the place");
    close(fd);
    net_forget_peer(host, 0);

    srand(1);
    for (int round = 0; round < 200; round++) {
        uint8_t junk[600];
        memset(junk, 0, sizeof(junk));
        memcpy(junk, "FC3DSNETb1", 10);
        for (size_t i = 64; i < sizeof(junk); i++) junk[i] = rand() % (round % 2 ? 256 : 3);
        fd = raw_connection();
        send(fd, junk, 64 + rand() % 536, MSG_NOSIGNAL);
        run(host, NULL, NULL, 2);
        int peer, type, n = 0;
        const void *data;
        size_t size;
        while (net_receive(host, &peer, &type, &data, &size)) {
            CHECK(size <= NET_MAX_MESSAGE && type >= 0 && type < 255 && ++n < 1000, "junk gives a message of %zu", size);
        }
        close(fd);
        run(host, NULL, NULL, 1);
        for (int i = 0; i < NET_MAX_PEERS; i++) net_forget_peer(host, i);
    }
    net_close(host);

    NetLink *nobody = net_join("b1", "Ben", "127.0.0.1", PORT);
    run(nobody, NULL, NULL, 5);
    CHECK(net_peer_state(nobody, 0) == NET_PEER_LOST && net_peer_error(nobody, 0)[0], "joined nobody");
    net_close(nobody);
    CHECK(!net_join("b1", "Ben", "not an address", PORT), "joined nonsense");
}

static void test_full(void)
{
    NetLink *host = net_host_open("b1", "Anna", PORT), *g[4];
    for (int i = 0; i < 4; i++) {
        g[i] = net_join("b1", "G", "127.0.0.1", PORT);
        run(host, g[i], NULL, 25);
    }
    CHECK(net_peer_state(g[2], 0) == NET_PEER_READY && net_peer_state(g[3], 0) == NET_PEER_LOST, "wrong number of places");
    for (int i = 0; i < 4; i++) net_close(g[i]);
    net_close(host);
}

static void test_search(void)
{
    NetLink *host = net_host_open("b1", "Anna", PORT);
    NetSearch *s = net_search_open("b1", PORT + 1), *other = NULL;
    NetHost found[4];
    CHECK(net_search_poll(s, s_now, found, 4) == 0, "found a host that is not there");
    net_announce(host, "127.255.255.255", PORT + 1, s_now);
    usleep(2000);
    int n = net_search_poll(s, s_now, found, 4);
    CHECK(n == 1 && !strcmp(found[0].name, "Anna") && found[0].port == PORT && found[0].same_build
          && !strncmp(found[0].ip, "127.", 4), "found %d hosts", n);
    net_announce(host, "127.255.255.255", PORT + 1, s_now + 5); // too early
    net_announce(host, "127.255.255.255", PORT + 1, s_now + 1500);
    usleep(2000);
    CHECK(net_search_poll(s, s_now + 1500, found, 4) == 1, "the same host twice");
    CHECK(net_search_poll(s, s_now + 9000, found, 4) == 0, "the host is gone, but still in the list");
    net_search_close(s);
    other = net_search_open("b2", PORT + 1);
    net_announce(host, "127.255.255.255", PORT + 1, s_now + 9000);
    usleep(2000);
    CHECK(net_search_poll(other, s_now + 9000, found, 4) == 1 && !found[0].same_build, "another version looks the same");
    net_search_close(other);
    net_close(host);
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN); // the console has no signals
    test_messages();
    test_refused();
    test_full();
    test_search();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
