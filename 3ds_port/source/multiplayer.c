#include "multiplayer.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fc3ds_server.h"
#include "game_loop.h"
#include "guest.h"
#include "host.h"
#include "save_list.h"

// Two consoles with the same file have the same text here.
#define BUILD         __DATE__ " " __TIME__
#define EVERYBODY     "255.255.255.255"
#define SHORT_STEP    6 // frames. A step that ends sooner is not worth a message

static MpState    s_state = MP_OFF;
static MpNetwork  s_network;
static NetLink   *s_link;
static NetSearch *s_search;
static MpLobby    s_lobby;
static char       s_name[NET_NAME_LEN] = "Player";
static char       s_error[80];
static uint32_t   s_now;

// Only on the host. Guest g of the link has seat g + 1.
static Turns       s_turns;
static int         s_turn;
static int         s_player_of[MP_MAX_SEATS]; // player number, -1 without one
static bool        s_wants_game[NET_MAX_PEERS];
static uint32_t    s_lobby_hash[NET_MAX_PEERS];
static RemoteState s_sent_state[NET_MAX_PEERS];
static unsigned    s_steps;
static int         s_busy_frames;

typedef struct { int nation; bool ready; } SeatWish;

void mp_set_name(const char *name)
{
    if (name && name[0]) snprintf(s_name, sizeof(s_name), "%s", name);
}

MpState mp_state(void) { return s_state; }
const char *mp_error(void) { return s_error; }
const MpLobby *mp_lobby(void) { return &s_lobby; }
bool mp_playing(void) { return s_state == MP_PLAYING; }
bool mp_is_guest(void) { return s_state == MP_PLAYING && !s_lobby.host; }

const char *mp_leave_text(void)
{
    if (s_state != MP_PLAYING) return NULL;
    return s_lobby.host ? "It ends for the others too. The autosave stays here."
                        : "The others play on. You can join them again.";
}

static void close_all(void)
{
    if (s_lobby.host && s_state == MP_PLAYING) {
        host_drop_all();
        freeciv_set_turn_rules(-1, 0);
    }
    guest_end();
    net_close(s_link);
    if (s_search) net_search_close(s_search);
    s_link = NULL;
    s_search = NULL;
}

static void fail(const char *why)
{
    char text[sizeof(s_error)];
    snprintf(text, sizeof(text), "%s", why); // why can be inside the link
    printf("multiplayer: state %d ends: %s\n", s_state, text);
    close_all();
    memcpy(s_error, text, sizeof(s_error));
    s_state = MP_FAILED;
}

void mp_leave(void)
{
    close_all();
    memset(&s_lobby, 0, sizeof(s_lobby));
    s_error[0] = '\0';
    s_state = MP_OFF;
}

#ifndef __3DS__ // a PC has no local wireless
NetLink *net_local_host_open(const char *build, const char *name) { (void)build; (void)name; return NULL; }
NetLink *net_local_join(const char *build, const char *name, const NetHost *host) { (void)build; (void)name; (void)host; return NULL; }
NetSearch *net_local_search_open(const char *build) { (void)build; return NULL; }
#endif

static bool no_network(void)
{
    fail(s_network == NET_WLAN ? "No network. Is Wi-Fi on?" : "Local wireless does not start");
    return false;
}

// --- Getting together -----------------------------------------------------------

bool mp_host(MpNetwork network)
{
    mp_leave();
    s_network = network;
    s_link = network == NET_WLAN ? net_host_open(BUILD, s_name, NET_PORT) : net_local_host_open(BUILD, s_name);
    if (!s_link) {
        return no_network();
    }
    s_lobby.host = true;
    s_lobby.network = network;
    if (network == NET_WLAN) {
        struct in_addr own = { .s_addr = (in_addr_t)gethostid() }; // on the 3DS that is the address
        snprintf(s_lobby.address, sizeof(s_lobby.address), "%s", inet_ntoa(own));
    }
    newgame_defaults(&s_lobby.game);
    s_lobby.seats[0] = (MpSeat){ .taken = true, .ready = true };
    memcpy(s_lobby.seats[0].name, s_name, sizeof(s_name));
    memset(s_lobby_hash, 0, sizeof(s_lobby_hash));
    memset(s_wants_game, 0, sizeof(s_wants_game));
    s_state = MP_LOBBY;
    return true;
}

bool mp_search(MpNetwork network)
{
    mp_leave();
    s_network = network;
    s_search = network == NET_WLAN ? net_search_open(BUILD, NET_SEARCH_PORT) : net_local_search_open(BUILD);
    if (!s_search) {
        return no_network();
    }
    s_state = MP_SEARCHING;
    return true;
}

int mp_hosts(NetHost *out, int max)
{
    return s_search ? net_search_poll(s_search, s_now, out, max) : 0;
}

static bool joining(MpNetwork network, NetLink *link)
{
    s_network = network;
    s_link = link;
    if (!link) {
        fail("This address does not work");
        return false;
    }
    s_state = MP_JOINING;
    return true;
}

bool mp_join(const NetHost *host)
{
    NetHost h = *host; // it can be a part of the search, which ends now
    mp_leave();
    return joining(h.local ? NET_LOCAL : NET_WLAN,
                   h.local ? net_local_join(BUILD, s_name, &h) : net_join(BUILD, s_name, h.ip, h.port));
}

bool mp_join_address(const char *ip)
{
    mp_leave();
    return joining(NET_WLAN, net_join(BUILD, s_name, ip, NET_PORT));
}

// --- In the lobby ---------------------------------------------------------------

static bool nation_is_free(int seat, int nation)
{
    if (nation < 0 || nation > newgame_nation_count()) {
        return false;
    }
    for (int i = 0; nation > 0 && i < MP_MAX_SEATS; i++) {
        if (i != seat && s_lobby.seats[i].taken && s_lobby.seats[i].nation == nation) return false;
    }
    return true;
}

static int own_seat(void)
{
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (s_lobby.seats[i].me) return i;
    }
    return 0;
}

static void send_wish(int nation, bool ready)
{
    SeatWish wish;
    memset(&wish, 0, sizeof(wish));
    wish.nation = nation;
    wish.ready = ready;
    net_send(s_link, 0, MSG_SEAT, &wish, sizeof(wish));
}

void mp_set_nation(int nation)
{
    if (s_state != MP_LOBBY || !nation_is_free(own_seat(), nation)) {
        return;
    }
    if (s_lobby.host) s_lobby.seats[0].nation = nation;
    else send_wish(nation, s_lobby.seats[own_seat()].ready);
}

void mp_set_ready(bool ready)
{
    if (s_state == MP_LOBBY && !s_lobby.host) send_wish(s_lobby.seats[own_seat()].nation, ready);
}

// Keeps what the seats say: how many people play, and their nations.
static void fit_game(void)
{
    NewGameConfig *g = &s_lobby.game;
    g->humans = 0;
    memset(g->nation, 0, sizeof(g->nation));
    memset(g->name, 0, sizeof(g->name));
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (s_lobby.seats[i].taken) {
            snprintf(g->name[g->humans], sizeof(g->name[0]), "%s", s_lobby.seats[i].name);
            g->nation[g->humans++] = s_lobby.seats[i].nation;
        }
    }
    if (g->opponents < newgame_min_opponents(g)) g->opponents = newgame_min_opponents(g);
    if (g->opponents > newgame_max_opponents(g)) g->opponents = newgame_max_opponents(g);
}

void mp_set_game(const NewGameConfig *game, const TurnRules *rules)
{
    if (s_state == MP_LOBBY && s_lobby.host) {
        s_lobby.game = *game;
        s_lobby.rules = *rules;
        turn_rules_check(&s_lobby.rules);
        fit_game();
    }
}

void mp_set_save(const char *filename)
{
    if (s_state == MP_LOBBY && s_lobby.host) {
        snprintf(s_lobby.save, sizeof(s_lobby.save), "%s", filename);
    }
}

bool mp_can_start(void)
{
    int guests = 0;
    for (int i = 1; i < MP_MAX_SEATS; i++) {
        if (s_lobby.seats[i].taken && !s_lobby.seats[i].ready) return false;
        guests += s_lobby.seats[i].taken;
    }
    return s_state == MP_LOBBY && s_lobby.host && guests > 0;
}

bool mp_start(void)
{
    if (!mp_can_start()) {
        return false;
    }
    fit_game();
    save_list_wait();
    if (s_lobby.save[0]) fc3ds_server_begin_load_game(s_lobby.save);
    else fc3ds_server_begin_new_game(false, &s_lobby.game);
    for (int g = 0; g < NET_MAX_PEERS; g++) net_send(s_link, g, MSG_STARTING, NULL, 0);
    s_state = MP_STARTING;
    return true;
}

// Sends the lobby to each guest who has an old one.
static void send_lobby(void)
{
    for (int g = 0; g < NET_MAX_PEERS; g++) {
        if (net_peer_state(s_link, g) != NET_PEER_READY) {
            s_lobby_hash[g] = 0;
            continue;
        }
        MpLobby copy = s_lobby;
        copy.host = false;
        for (int i = 0; i < MP_MAX_SEATS; i++) copy.seats[i].me = i == g + 1;
        uint32_t hash = remote_hash(&copy, sizeof(copy));
        if (hash != s_lobby_hash[g] && net_send(s_link, g, MSG_LOBBY, &copy, sizeof(copy))) {
            s_lobby_hash[g] = hash;
        }
    }
}

static void lobby_message(int guest, int type, const void *data, size_t size)
{
    SeatWish wish;
    MpSeat *seat = &s_lobby.seats[guest + 1];
    if (type != MSG_SEAT || size != sizeof(wish) || !seat->taken) {
        return;
    }
    memcpy(&wish, data, sizeof(wish));
    if (nation_is_free(guest + 1, wish.nation)) seat->nation = wish.nation;
    seat->ready = *(const uint8_t *)&wish.ready != 0; // any byte can come
    s_lobby_hash[guest] = 0; // an answer in any case, else the guest still shows the wish
}

static void lobby_seats(void)
{
    for (int g = 0; g < NET_MAX_PEERS; g++) {
        MpSeat *seat = &s_lobby.seats[g + 1];
        NetPeerState peer = net_peer_state(s_link, g);
        if (peer == NET_PEER_LOST) {
            memset(seat, 0, sizeof(*seat));
            net_forget_peer(s_link, g);
        } else if (peer == NET_PEER_READY && !seat->taken) {
            memset(seat, 0, sizeof(*seat));
            seat->taken = true;
            snprintf(seat->name, sizeof(seat->name), "%s", net_peer_name(s_link, g));
        }
    }
    fit_game();
}

// --- The game on the host -------------------------------------------------------

static void begin_turn(void)
{
    int ids[MP_MAX_SEATS], n = 0;
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (s_player_of[i] >= 0 && is_human_alive(s_player_of[i])) ids[n++] = s_player_of[i];
    }
    s_turn = get_game_turn();
    turns_begin(&s_turns, &s_lobby.rules, ids, n, s_now);
}

// The engine is ready: gives each seat a player.
static void begin_game(void)
{
    int ids[MP_MAX_SEATS];
    int people = get_human_ids(ids, MP_MAX_SEATS), next = 0;
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        s_player_of[i] = s_lobby.seats[i].taken && next < people ? ids[next++] : -1;
        if (i > 0) s_wants_game[i - 1] = s_player_of[i] >= 0;
    }
    // A saved game can have more people than there are consoles now. Somebody can still
    // join and play them. Until then nobody waits for them.
    for (int i = 1; i < MP_MAX_SEATS && next < people; i++) {
        if (s_player_of[i] < 0 && !s_lobby.seats[i].taken) s_player_of[i] = ids[next++];
    }
    freeciv_set_human(s_player_of[0]);
    memset(&s_turns, 0, sizeof(s_turns));
    memset(s_sent_state, 0, sizeof(s_sent_state));
    begin_turn();
    s_steps = fc3ds_server_steps();
    s_busy_frames = 0;
    s_state = MP_PLAYING;
}

static void names_that_are_missing(char *buf, size_t n)
{
    size_t len = 0;
    buf[0] = '\0';
    for (int i = 0; i < s_turns.count; i++) {
        const TurnPerson *p = &s_turns.who[i];
        int current = turns_current(&s_turns);
        if (p->away || p->ready || (current >= 0 && current != p->player_id)) {
            continue;
        }
        for (int seat = 0; seat < MP_MAX_SEATS && len < n; seat++) {
            if (s_player_of[seat] == p->player_id) {
                len += snprintf(buf + len, n - len, "%s%s", len ? ", " : "", s_lobby.seats[seat].name);
            }
        }
    }
}

static RemoteState state_for(int seat, bool busy)
{
    RemoteState st;
    memset(&st, 0, sizeof(st)); // it is compared as a whole
    st.busy = busy;
    st.turn = s_turn;
    st.ready = !turns_may_order(&s_turns, s_player_of[seat]) || turns_is_ready(&s_turns, s_player_of[seat]);
    st.seconds_left = turns_seconds_left(&s_turns, s_now);
    names_that_are_missing(st.waits_for, sizeof(st.waits_for));
    return st;
}

static void game_seats(bool busy)
{
    for (int g = 0; g < NET_MAX_PEERS; g++) {
        NetPeerState peer = net_peer_state(s_link, g);
        MpSeat *seat = &s_lobby.seats[g + 1];
        if (peer == NET_PEER_LOST && !busy) {
            printf("multiplayer: %s is gone: %s\n", seat->name, net_peer_error(s_link, g));
            host_drop_guest(g);
            net_forget_peer(s_link, g);
            seat->taken = s_wants_game[g] = false;
            turns_set_away(&s_turns, s_player_of[g + 1], true, s_now);
        } else if (peer == NET_PEER_READY && !seat->taken) {
            // Somebody comes back, or takes the place of one who left.
            seat->taken = true;
            snprintf(seat->name, sizeof(seat->name), "%s", net_peer_name(s_link, g));
            s_wants_game[g] = s_player_of[g + 1] >= 0;
        }
        if (s_wants_game[g] && !busy && host_add_guest(s_link, g, s_player_of[g + 1])) {
            s_wants_game[g] = false;
            memset(&s_sent_state[g], 0xFF, sizeof(s_sent_state[g]));
            turns_set_away(&s_turns, s_player_of[g + 1], false, s_now);
        }
    }
}

static void host_game(void)
{
    bool busy = fc3ds_server_is_busy();
    unsigned steps = fc3ds_server_steps();
    bool stepped = !busy && steps != s_steps;
    if (!busy) s_steps = steps;
    s_busy_frames = busy ? s_busy_frames + 1 : 0;

    if (!busy && get_game_turn() != s_turn) begin_turn();
    game_seats(busy);
    int peer, type;
    const void *data;
    size_t size;
    while (!busy && net_receive(s_link, &peer, &type, &data, &size)) {
        int player = s_player_of[peer + 1];
        if (type == MSG_READY) turns_set_ready(&s_turns, player, s_now);
        else if (type != MSG_SEAT) host_message(s_link, peer, type, data, size);
    }
    if (!busy) {
        freeciv_set_turn_rules(turns_current(&s_turns), turn_unit_wait(&s_lobby.rules));
        if (!fc3ds_server_has_work() && turns_poll(&s_turns, s_now)) fc3ds_server_request_end_turn();
    }
    for (int g = 0; g < NET_MAX_PEERS; g++) {
        if (net_peer_state(s_link, g) != NET_PEER_READY || s_player_of[g + 1] < 0) {
            continue;
        }
        RemoteState st = state_for(g + 1, s_busy_frames > SHORT_STEP);
        if (memcmp(&st, &s_sent_state[g], sizeof(st)) != 0) {
            host_send_state(s_link, g, &st);
            s_sent_state[g] = st;
        }
    }
    host_poll(s_link, busy, stepped);
}

static void poll_host(void)
{
    if (s_state == MP_PLAYING) {
        host_game();
        return;
    }
    int peer, type;
    const void *data;
    size_t size;
    while (net_receive(s_link, &peer, &type, &data, &size)) {
        if (s_state == MP_LOBBY) lobby_message(peer, type, data, size);
    }
    if (s_state == MP_LOBBY) {
        lobby_seats();
        send_lobby();
        if (s_network == NET_WLAN) net_announce(s_link, EVERYBODY, NET_SEARCH_PORT, s_now);
    } else if (s_state == MP_STARTING && fc3ds_server_is_ready() && !fc3ds_server_is_busy()) {
        begin_game();
    }
}

// --- The guest --------------------------------------------------------------------

static bool take_message(int type, const void *data, size_t size)
{
    if (type == MSG_LOBBY && size == sizeof(s_lobby)) {
        memcpy(&s_lobby, data, size);
        for (int i = 0; i < MP_MAX_SEATS; i++) s_lobby.seats[i].name[NET_NAME_LEN - 1] = '\0';
        s_lobby.save[sizeof(s_lobby.save) - 1] = s_lobby.address[sizeof(s_lobby.address) - 1] = '\0';
        s_state = MP_LOBBY;
        return true;
    }
    if (type == MSG_STARTING) {
        s_state = MP_STARTING;
        return true;
    }
    if (type == MSG_WORLD && size == sizeof(RemoteWorld)) {
        RemoteWorld world;
        memcpy(&world, data, size);
        if (!guest_begin(s_link, &world)) return false;
        s_state = MP_PLAYING;
        return true;
    }
    return guest_message(type, data, size);
}

static void poll_guest(void)
{
    int peer, type;
    const void *data;
    size_t size;
    while (net_receive(s_link, &peer, &type, &data, &size)) {
        if (!take_message(type, data, size)) {
            fail("The host sent something wrong");
            return;
        }
    }
    if (net_peer_state(s_link, 0) == NET_PEER_LOST) {
        fail(net_peer_error(s_link, 0));
    }
}

void mp_wait_for(const bool *done, int max_ms)
{
    for (int ms = 0; ms < max_ms && !*done && s_link; ms++) {
        net_poll(s_link, s_now);
        poll_guest();
        if (!*done) usleep(1000);
        s_now++;
    }
}

void mp_poll(uint32_t now_ms)
{
    // mp_wait_for() counts by itself and can be a little ahead. A step back would look
    // like a very long silence, and end the connection.
    if ((int32_t)(now_ms - s_now) > 0 || s_state == MP_OFF) s_now = now_ms;
    if (!s_link) {
        return;
    }
    net_poll(s_link, s_now);
    if (s_lobby.host) {
        poll_host();
    } else {
        poll_guest();
        guest_poll();
    }
    if (s_link) net_poll(s_link, s_now); // what was queued above goes out in this frame
}

// --- In the game --------------------------------------------------------------------

bool mp_end_turn(void)
{
    if (s_state != MP_PLAYING) {
        return false;
    }
    if (s_lobby.host) turns_set_ready(&s_turns, s_player_of[0], s_now);
    else net_send(s_link, 0, MSG_READY, NULL, 0);
    return true;
}

void mp_status(char *buf, size_t n)
{
    buf[0] = '\0';
    if (s_state != MP_PLAYING) {
        return;
    }
    RemoteState st = s_lobby.host ? state_for(0, false) : *guest_state();
    char time[16] = "";
    if (st.seconds_left >= 0) {
        snprintf(time, sizeof(time), "%d:%02d", st.seconds_left / 60 % 100, st.seconds_left % 60);
    }
    if (st.ready && st.waits_for[0]) {
        snprintf(buf, n, "Waiting for %s%s%s", st.waits_for, time[0] ? "  " : "", time);
    } else if (time[0]) {
        snprintf(buf, n, "%s left", time);
    }
}
