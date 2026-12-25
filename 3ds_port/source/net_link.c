#include "net_link.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

// A frame is 4 bytes of size, 1 byte of type, then the data. All consoles and PCs
// that run this are little-endian.
#define HEADER        5
#define QUEUE_SIZE    (128 * 1024)
#define HELLO_MAGIC   "FC3DSNET"
#define PING_MS       2000  // a sign of life if there is nothing else to send
#define LOST_MS       10000
#define JOIN_MS       8000
#define ANNOUNCE_MS   1000
#define HOST_GONE_MS  4000  // an announced host that has gone quiet

// Hello is the first thing on the line in both directions, without a frame.
typedef struct {
    char magic[8];
    char build[NET_BUILD_LEN];
    char name[NET_NAME_LEN];
} Hello;

typedef struct {
    NetPeerState state;
    int      fd;
    bool     connected; // the TCP connection stands
    bool     has_hello;
    char     name[NET_NAME_LEN];
    char     error[40];
    uint32_t start_ms, heard_ms, sent_ms;
    bool     timed; // the times above are set
    uint8_t *in, *out;
    size_t   in_len, out_len;
    size_t   in_taken; // of the message that net_receive() has given out
} Peer;

struct NetLink {
    bool host;
    int  listen_fd, announce_fd;
    int  port, peers;
    uint32_t announced_ms;
    bool announced;
    int  next; // peers take turns in net_receive()
    char build[NET_BUILD_LEN], name[NET_NAME_LEN];
    Peer peer[NET_MAX_PEERS];
};

struct NetSearch {
    int  fd;
    char build[NET_BUILD_LEN];
    NetHost hosts[8];
    int  count;
};

typedef struct {
    Hello hello;
    int32_t port;
} Announcement;

static void copy_text(char *dst, size_t size, const char *src)
{
    memset(dst, 0, size); // no leftovers of the memory go over the network
    snprintf(dst, size, "%s", src ? src : "");
}

static bool set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

static bool would_wait(void)
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EALREADY
           || errno == EINTR;
}

static struct sockaddr_in address_of(const char *ip, int port)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = ip ? inet_addr(ip) : htonl(INADDR_ANY);
    return a;
}

static void free_peer(Peer *p)
{
    if (p->fd >= 0) {
        close(p->fd);
    }
    free(p->in);
    free(p->out);
    memset(p, 0, sizeof(*p));
    p->fd = -1;
}

static void lose_peer(Peer *p, const char *why)
{
    if (p->state == NET_PEER_LOST) {
        return;
    }
    p->state = NET_PEER_LOST;
    copy_text(p->error, sizeof(p->error), why);
    if (p->fd >= 0) {
        close(p->fd);
        p->fd = -1;
    }
}

static Hello make_hello(const char *build, const char *name)
{
    Hello h;
    memcpy(h.magic, HELLO_MAGIC, sizeof(h.magic));
    copy_text(h.build, sizeof(h.build), build);
    copy_text(h.name, sizeof(h.name), name);
    return h;
}

static bool start_peer(NetLink *link, Peer *p, int fd, bool connected)
{
    memset(p, 0, sizeof(*p));
    p->fd = fd;
    p->in = malloc(QUEUE_SIZE);
    p->out = malloc(QUEUE_SIZE);
    if (!p->in || !p->out || !set_nonblocking(fd)) {
        free_peer(p);
        return false;
    }
    p->state = NET_PEER_CONNECTING;
    p->connected = connected;
    Hello h = make_hello(link->build, link->name);
    memcpy(p->out, &h, sizeof(h));
    p->out_len = sizeof(h);
    return true;
}

static NetLink *new_link(const char *build, const char *name)
{
    NetLink *link = calloc(1, sizeof(*link));
    if (link) {
        link->listen_fd = link->announce_fd = -1;
        for (int i = 0; i < NET_MAX_PEERS; i++) link->peer[i].fd = -1;
        copy_text(link->build, sizeof(link->build), build);
        copy_text(link->name, sizeof(link->name), name);
    }
    return link;
}

NetLink *net_host_open(const char *build, const char *name, int port)
{
    NetLink *link = new_link(build, name);
    if (!link) {
        return NULL;
    }
    link->host = true;
    link->port = port;
    link->peers = NET_MAX_PEERS;
    link->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = address_of(NULL, port);
    int yes = 1;
    if (link->listen_fd >= 0) {
        // Else the port stays taken for a while after the last game.
        setsockopt(link->listen_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    }
    if (link->listen_fd < 0 || bind(link->listen_fd, (struct sockaddr *)&a, sizeof(a)) != 0
        || listen(link->listen_fd, NET_MAX_PEERS) != 0 || !set_nonblocking(link->listen_fd)) {
        net_close(link);
        return NULL;
    }
    return link;
}

NetLink *net_join(const char *build, const char *name, const char *ip, int port)
{
    NetLink *link = new_link(build, name);
    if (!link) {
        return NULL;
    }
    link->peers = 1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0 || inet_addr(ip) == INADDR_NONE || !start_peer(link, &link->peer[0], fd, false)) {
        if (fd >= 0 && link->peer[0].fd != fd) close(fd);
        net_close(link);
        return NULL;
    }
    struct sockaddr_in a = address_of(ip, port);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) == 0) {
        link->peer[0].connected = true;
    } else if (!would_wait()) {
        lose_peer(&link->peer[0], "No answer from this address");
    }
    return link;
}

void net_close(NetLink *link)
{
    if (!link) {
        return;
    }
    for (int i = 0; i < NET_MAX_PEERS; i++) free_peer(&link->peer[i]);
    if (link->listen_fd >= 0) close(link->listen_fd);
    if (link->announce_fd >= 0) close(link->announce_fd);
    free(link);
}

static void accept_guests(NetLink *link)
{
    for (;;) {
        int fd = accept(link->listen_fd, NULL, NULL);
        if (fd < 0) {
            return;
        }
        int i = 0;
        while (i < link->peers && link->peer[i].state != NET_PEER_NONE) i++;
        if (i == link->peers || !start_peer(link, &link->peer[i], fd, true)) {
            if (i == link->peers) close(fd); // full
        }
    }
}

static void send_queue(Peer *p, uint32_t now_ms)
{
    while (p->out_len > 0) {
        ssize_t n = send(p->fd, p->out, p->out_len, 0);
        if (n <= 0) {
            // Before the connection stands, some systems say "not connected".
            if (n < 0 && (would_wait() || (!p->connected && errno == ENOTCONN))) return;
            lose_peer(p, p->connected ? "The connection was lost" : "No answer from this address");
            return;
        }
        p->connected = true;
        p->sent_ms = now_ms;
        p->out_len -= n;
        memmove(p->out, p->out + n, p->out_len);
    }
}

static void drop_taken(Peer *p)
{
    if (p->in_taken > 0) {
        p->in_len -= p->in_taken;
        memmove(p->in, p->in + p->in_taken, p->in_len);
        p->in_taken = 0;
    }
}

static void read_hello(const NetLink *link, Peer *p)
{
    Hello h;
    size_t check = p->in_len < sizeof(h.magic) ? p->in_len : sizeof(h.magic);
    if (memcmp(p->in, HELLO_MAGIC, check) != 0) {
        lose_peer(p, "That is not Freeciv 3DS");
        return;
    }
    if (p->in_len < sizeof(h)) {
        return;
    }
    memcpy(&h, p->in, sizeof(h));
    p->in_len -= sizeof(h);
    memmove(p->in, p->in + sizeof(h), p->in_len);
    h.name[sizeof(h.name) - 1] = '\0';
    copy_text(p->name, sizeof(p->name), h.name);
    if (memcmp(h.build, link->build, sizeof(h.build)) != 0) {
        lose_peer(p, "The other console has another version");
        return;
    }
    p->has_hello = true;
    p->state = NET_PEER_READY;
}

static void receive_data(const NetLink *link, Peer *p, uint32_t now_ms)
{
    drop_taken(p);
    while (p->in_len < QUEUE_SIZE) {
        ssize_t n = recv(p->fd, p->in + p->in_len, QUEUE_SIZE - p->in_len, 0);
        if (n < 0) {
            if (would_wait() || (!p->connected && errno == ENOTCONN)) break;
            lose_peer(p, p->connected ? "The connection was lost" : "No answer from this address");
            return;
        }
        if (n == 0) {
            // A message that came before the end is still worth reading: for another
            // version the reason is in the hello.
            if (!p->has_hello && p->in_len > 0) read_hello(link, p);
            lose_peer(p, "The other console has left");
            return;
        }
        p->connected = true;
        p->heard_ms = now_ms;
        p->in_len += n;
    }
    if (!p->has_hello && p->in_len > 0) {
        read_hello(link, p);
    }
}

void net_poll(NetLink *link, uint32_t now_ms)
{
    if (link->listen_fd >= 0) {
        accept_guests(link);
    }
    for (int i = 0; i < link->peers; i++) {
        Peer *p = &link->peer[i];
        if (p->state != NET_PEER_CONNECTING && p->state != NET_PEER_READY) {
            continue;
        }
        if (!p->timed) {
            p->start_ms = p->heard_ms = p->sent_ms = now_ms;
            p->timed = true;
        }
        if (p->state == NET_PEER_READY && now_ms - p->sent_ms >= PING_MS && p->out_len == 0) {
            memset(p->out, 0, HEADER); // an empty message of type 0
            p->out_len = HEADER;
        }
        // Send first: a peer that is refused should still get the hello.
        send_queue(p, now_ms);
        if (p->state != NET_PEER_LOST) {
            receive_data(link, p, now_ms);
        }
        if (p->state == NET_PEER_CONNECTING && now_ms - p->start_ms >= JOIN_MS) {
            lose_peer(p, "No answer from this address");
        } else if (p->state == NET_PEER_READY && now_ms - p->heard_ms >= LOST_MS) {
            lose_peer(p, "The connection was lost");
        }
    }
}

static const Peer *peer_at(const NetLink *link, int peer)
{
    return link && peer >= 0 && peer < link->peers ? &link->peer[peer] : NULL;
}

NetPeerState net_peer_state(const NetLink *link, int peer)
{
    const Peer *p = peer_at(link, peer);
    return p ? p->state : NET_PEER_NONE;
}

const char *net_peer_name(const NetLink *link, int peer)
{
    const Peer *p = peer_at(link, peer);
    return p ? p->name : "";
}

const char *net_peer_error(const NetLink *link, int peer)
{
    const Peer *p = peer_at(link, peer);
    return p ? p->error : "";
}

void net_forget_peer(NetLink *link, int peer)
{
    if (peer_at(link, peer)) {
        free_peer(&link->peer[peer]);
    }
}

// Type 0 is the sign of life, so the types of the caller go out one higher.
bool net_send(NetLink *link, int peer, int type, const void *data, size_t size)
{
    if (net_peer_state(link, peer) != NET_PEER_READY || type < 0 || type > 254 || size > NET_MAX_MESSAGE) {
        return false;
    }
    Peer *p = &link->peer[peer];
    if (p->out_len + HEADER + size > QUEUE_SIZE) {
        return false;
    }
    uint32_t len = (uint32_t)size;
    memcpy(p->out + p->out_len, &len, sizeof(len));
    p->out[p->out_len + 4] = (uint8_t)(type + 1);
    if (size > 0) {
        memcpy(p->out + p->out_len + HEADER, data, size);
    }
    p->out_len += HEADER + size;
    return true;
}

bool net_receive(NetLink *link, int *peer, int *type, const void **data, size_t *size)
{
    for (int i = 0; i < link->peers; i++) {
        drop_taken(&link->peer[i]);
    }
    for (int k = 0; k < link->peers; k++) {
        int i = (link->next + k) % link->peers;
        Peer *p = &link->peer[i];
        // Also from a peer that has just left: these came before.
        while (p->has_hello && p->in_len >= HEADER) {
            uint32_t len;
            memcpy(&len, p->in, sizeof(len));
            int t = p->in[4];
            if (len > NET_MAX_MESSAGE) {
                p->in_len = 0;
                lose_peer(p, "The connection is broken");
                break;
            }
            if (p->in_len < HEADER + len) {
                break;
            }
            p->in_taken = HEADER + len;
            if (t == 0) {
                drop_taken(p);
                continue;
            }
            *peer = i;
            *type = t - 1;
            *data = p->in + HEADER;
            *size = len;
            link->next = (i + 1) % link->peers;
            return true;
        }
    }
    return false;
}

// --- Finding a host -----------------------------------------------------------

void net_announce(NetLink *host, const char *address, int port, uint32_t now_ms)
{
    if (host->announced && now_ms - host->announced_ms < ANNOUNCE_MS) {
        return;
    }
    host->announced = true;
    host->announced_ms = now_ms;
    if (host->announce_fd < 0) {
        int yes = 1;
        host->announce_fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (host->announce_fd < 0) {
            return;
        }
        setsockopt(host->announce_fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
        set_nonblocking(host->announce_fd);
    }
    Announcement msg = { make_hello(host->build, host->name), host->port };
    struct sockaddr_in a = address_of(address, port);
    sendto(host->announce_fd, &msg, sizeof(msg), 0, (struct sockaddr *)&a, sizeof(a));
}

NetSearch *net_search_open(const char *build, int port)
{
    NetSearch *s = calloc(1, sizeof(*s));
    if (!s) {
        return NULL;
    }
    copy_text(s->build, sizeof(s->build), build);
    s->fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a = address_of(NULL, port);
    if (s->fd < 0 || bind(s->fd, (struct sockaddr *)&a, sizeof(a)) != 0 || !set_nonblocking(s->fd)) {
        net_search_close(s);
        return NULL;
    }
    return s;
}

int net_search_poll(NetSearch *s, uint32_t now_ms, NetHost *out, int max)
{
    Announcement msg;
    struct sockaddr_in from;
    socklen_t from_len = sizeof(from);
    // A few each frame, so that a flood can't stop the console.
    for (int k = 0; k < 16; k++) {
        ssize_t got = recvfrom(s->fd, &msg, sizeof(msg), 0, (struct sockaddr *)&from, &from_len);
        if (got < 0) {
            break;
        }
        if (got != sizeof(msg) || memcmp(msg.hello.magic, HELLO_MAGIC, sizeof(msg.hello.magic)) != 0
            || msg.port <= 0 || msg.port > 65535) {
            continue;
        }
        NetHost h;
        memset(&h, 0, sizeof(h));
        msg.hello.name[NET_NAME_LEN - 1] = '\0';
        snprintf(h.ip, sizeof(h.ip), "%s", inet_ntoa(from.sin_addr));
        snprintf(h.name, sizeof(h.name), "%s", msg.hello.name);
        h.port = msg.port;
        h.same_build = memcmp(msg.hello.build, s->build, sizeof(s->build)) == 0;
        h.seen_ms = now_ms;
        int i = 0;
        while (i < s->count && (strcmp(s->hosts[i].ip, h.ip) != 0 || s->hosts[i].port != h.port)) i++;
        if (i == (int)(sizeof(s->hosts) / sizeof(s->hosts[0]))) {
            continue;
        }
        s->hosts[i] = h;
        if (i == s->count) s->count++;
    }
    for (int i = 0; i < s->count; i++) {
        if (now_ms - s->hosts[i].seen_ms >= HOST_GONE_MS) {
            memmove(&s->hosts[i], &s->hosts[i + 1], (s->count - i - 1) * sizeof(s->hosts[0]));
            s->count--;
            i--;
        }
    }
    int n = s->count < max ? s->count : max;
    memcpy(out, s->hosts, n * sizeof(out[0]));
    return n;
}

void net_search_close(NetSearch *s)
{
    if (s) {
        if (s->fd >= 0) close(s->fd);
        free(s);
    }
}
