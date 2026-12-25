// Plays with multiplayer.c, host.c and guest.c: the host has the engine, and the guest is a
// program of its own without one. Over a second line the guest asks the host for the truth,
// and compares each answer and each tile with it.

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "events.h"

#include "advice.h"
#include "audio.h"
#include "fc3ds_server.h"
#include "guest.h"
#include "host.h"
#include "multiplayer.h"
#include "save_list.h"
#include "test_remote.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); fflush(stdout); } \
} while (0)

static int      s_line = -1; // to the other program
static pid_t    s_child;
static char     s_script[] = "/tmp/fc3ds_remote.serv";
static bool     s_begun, s_end_turn, s_ready, s_parked;
static unsigned s_step_count;
static const char *s_base;

// --- What fc3ds_server.c does on the console ---
void fc3ds_server_begin_new_game(bool dev, const NewGameConfig *cfg)
{
    (void)dev;
    s_begun = true;
    CHECK(newgame_write_script(cfg, s_base, s_script), "no script");
}
void fc3ds_server_begin_load_game(const char *filename) { (void)filename; }
bool fc3ds_server_is_ready(void) { return s_ready; }
bool fc3ds_server_is_busy(void) { return !s_parked; }
void fc3ds_server_request_end_turn(void) { s_end_turn = true; }
unsigned fc3ds_server_steps(void) { return s_step_count; }
static bool s_work;
bool fc3ds_server_has_work(void) { return s_work || s_end_turn; }
void remote_test_work(void) { s_work = true; } // from fc3ds_server_mark_work_pending()
void save_list_wait(void) {}

// --- audio.c ---
static int s_heard, s_heard_here; // cities: from the host, and the own ones of the host
void audio_play(SoundID id) { s_heard += id == SOUND_COMPLETE; }
SoundID audio_sound_for(int type, int a, int b) { (void)a; (void)b; return type == E_CITY_BUILD ? SOUND_COMPLETE : SOUND_FOOT; }
void fc3ds_queue_audio_event(int type, int a, int b) { (void)a; (void)b; s_heard_here += type == E_CITY_BUILD; }

// The linker redirects only calls from other files, see remote_calls.h.
bool __wrap_fc3ds_server_is_busy(void);
#define fc3ds_server_is_busy __wrap_fc3ds_server_is_busy

static uint32_t now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

// --- The truth ---
enum { ASK_TILE = Q_COUNT, ASK_MINI, ASK_MISC, ASK_READY, ASK_BREAK, ASK_BYE };

typedef struct { int result, size; uint8_t bytes[REMOTE_ANSWER_MAX]; } Truth;
typedef struct { int type, water, road, rail, maglev, river; } Misc;

// The same functions as a screen calls them. On the host they are the real ones.
static void run_query(const RemoteQuery *q, Truth *t)
{
    memset(t, 0, sizeof(*t));
    void *o = t->bytes;
#define L(type, call) { type *out = o; int max = q->d; t->result = call; t->size = t->result > 0 ? t->result * sizeof(type) : 0; } break
#define S(type, call) { type *out = o; call; t->size = sizeof(type); } break
    switch (q->kind) {
    case Q_ADVICE: L(Advice, get_advice(out, max));
    case Q_BUILDABLES: L(BuildOption, get_city_buildables(q->a, out, max));
    case Q_BUILDINGS: L(CityBuilding, get_city_buildings(q->a, out, max));
    case Q_GOVERNMENTS: L(GovOption, get_governments(out, max));
    case Q_MESSAGES: L(MessageLine, get_message_lines(out, max));
    case Q_PLAYERS: L(PlayerOption, get_other_players(out, max));
    case Q_RESEARCHABLE: L(TechOption, get_researchable(out, max));
    case Q_SPACESHIP_PLAYERS: L(int, get_spaceship_players(out, max));
    case Q_SPECIALISTS: L(CitySpecialist, get_city_specialists(q->a, out, max));
    case Q_TECH_TREE: L(TechNode, get_tech_tree(out, max));
    case Q_TREATY_OPTIONS: L(TreatyOption, get_treaty_options(q->a, (ClauseGiver)q->b, out, max));
    case Q_UNIT_MENU: L(UnitMenuItem, get_unit_menu(q->a, q->b, q->c, out, max));
    case Q_UNIT_TARGETS: L(UnitMenuItem, get_unit_menu_targets(q->a, &q->item, out, max));
    case Q_WORKLIST: L(WorklistEntry, get_city_worklist(q->a, out, max));
    case Q_CITY: S(CityInfo, get_city_info(q->a, out));
    case Q_CITY_TILES: S(CityTilesInfo, get_city_tiles(q->a, out));
    case Q_CIV: S(CivInfo, get_civ_info(out));
    case Q_DIPLO_INFO: S(DiploInfo, get_diplo_info(q->a, out));
    case Q_DIPLO_STATE: S(DiploState, get_diplo_state(q->a, out));
    case Q_RESULT: S(GameResult, get_game_result(out));
    case Q_SPACESHIP: S(SpaceshipInfo, get_spaceship(q->a, out));
    case Q_TILE_DETAILS: S(TileDetails, get_tile_details(q->a, q->b, out));
    case Q_TILE_WITH_UNIT: S(TileInfo, (get_tile_info(q->a, q->b, out), tile_info_show_unit(out, q->a, q->b, q->c)));
    case Q_TITLE: get_person_title(o, 64); t->size = 64; break;
    case Q_POV: S(RemotePov, t->result = get_pov_summary(out->name, sizeof(out->name), &out->ai, &out->index));
    case Q_PARADROP: S(RemoteParadrop, t->result = get_paradrop_row(q->a, q->b, q->c, &out->row, out->why, sizeof(out->why)));
    case Q_FIND_UNIT: S(RemoteTile2, t->result = find_unit_tile_by_id(q->a, &out->x, &out->y));
    case Q_FIND_OWN_UNIT: S(RemoteTile2, t->result = find_pov_unit_tile(&out->x, &out->y));
    case Q_GOTO: S(RemoteTile2, t->result = get_unit_goto_tile(q->a, &out->x, &out->y));
    case Q_FIND_FOUNDER: t->result = select_founder_on_tile(q->a, q->b); break;
    case Q_SELECT_UNIT: t->result = select_pov_unit_on_tile(q->a, q->b, q->c, q->d); break;
    case ASK_TILE: S(TileInfo, get_tile_info(q->a, q->b, out));
    case ASK_MINI: S(MinimapTileInfo, get_minimap_tile_info(q->a, q->b, out));
    case ASK_MISC: S(Misc, (*out = (Misc){ get_tile_type(q->a, q->b), get_tile_water(q->a, q->b), has_road_at(q->a, q->b),
                              has_rail_at(q->a, q->b), has_maglev_at(q->a, q->b), has_river_at(q->a, q->b) }));
    }
}

static void write_all(const void *data, size_t n)
{
    for (size_t i = 0; i < n;) {
        ssize_t k = write(s_line, (const char *)data + i, n - i);
        if (k <= 0) _exit(3);
        i += k;
    }
}

static bool read_all(void *data, size_t n)
{
    for (size_t i = 0; i < n;) {
        ssize_t k = read(s_line, (char *)data + i, n - i);
        if (k <= 0) return false;
        i += k;
    }
    return true;
}

// ============================== The guest ==============================

static void frame(void)
{
    mp_poll(now());
    usleep(1000);
}

// The condition can take something away, so it must not be asked again after a yes.
#define WAIT_FOR(cond, ms) ({ \
    uint32_t end_ms = now() + (ms); \
    bool yes; \
    while (!(yes = (cond)) && (int32_t)(end_ms - now()) > 0) frame(); \
    yes; \
})

static void truth(const RemoteQuery *q, Truth *t)
{
    write_all(q, sizeof(*q));
    int head[2];
    if (!read_all(head, sizeof(head))) _exit(3);
    memset(t, 0, sizeof(*t));
    t->result = head[0];
    t->size = head[1];
    if (!read_all(t->bytes, t->size)) _exit(3);
}

static RemoteQuery make(int kind, int a, int b, int c, int d)
{
    RemoteQuery q;
    memset(&q, 0, sizeof(q));
    q.kind = kind; q.a = a; q.b = b; q.c = c; q.d = d;
    return q;
}

static Truth s_got, s_want;

// The guest is right as soon as it has heard of the last change.
static bool compare(RemoteQuery q)
{
    truth(&q, &s_want);
    uint32_t end = now() + 1500;
    do {
        run_query(&q, &s_got);
        if (s_got.result == s_want.result && !memcmp(s_got.bytes, s_want.bytes, s_want.size)) return true;
        frame();
    } while ((int32_t)(end - now()) > 0);
    return false;
}

static int s_known;

static void compare_map(const char *when)
{
    int w, h, wrong = 0;
    get_map_dimensions(&w, &h);
    s_known = 0;
    CHECK(mp_playing(), "%s: the game is gone, state %d: %s", when, mp_state(), mp_error());
    if (!mp_playing()) _exit(1);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            Truth want, mini, misc;
            RemoteQuery q = make(ASK_TILE, x, y, 0, 0);
            truth(&q, &want);
            const TileInfo *real = (const TileInfo *)want.bytes;
            TileInfo expect = *real, got;
            get_tile_info(x, y, &got);
            if (real->visibility == 0) {
                wrong += got.visibility != 0 || got.unit_id >= 0 || got.city_id >= 0 || got.darkness_idx != real->darkness_idx;
                continue;
            }
            s_known++;
            if (real->visibility == 1) { // no spying in the fog
                expect.unit_owner = expect.unit_id = -1;
                expect.num_units = 0;
                memset(expect.unit_name, 0, sizeof(expect.unit_name));
                expect.city_occupied = false;
            }
            q.kind = ASK_MINI;
            truth(&q, &mini);
            q.kind = ASK_MISC;
            truth(&q, &misc);
            Truth own_mini, own_misc;
            run_query(&q, &own_misc);
            q.kind = ASK_MINI;
            run_query(&q, &own_mini);
            bool same = !memcmp(&got, &expect, sizeof(got)) && !memcmp(mini.bytes, own_mini.bytes, mini.size)
                        && !memcmp(misc.bytes, own_misc.bytes, misc.size);
            if (!same && !wrong) printf("  first wrong tile %d,%d: %s %d units, %s %d units\n", x, y,
                                        got.unit_name, got.num_units, expect.unit_name, expect.num_units);
            wrong += !same;
        }
    }
    CHECK(wrong == 0 && s_known > 20, "%s: %d of %d tiles are wrong, %d known", when, wrong, w * h, s_known);
}

static void settle(void) // until no change is on its way
{
    for (int i = 0; i < 60; i++) frame();
}

static void compare_all(const char *when, int unit, int city, int x, int y)
{
    int other[8] = { 0 };
    PlayerOption players[8];
    int n = get_other_players(players, 8);
    for (int i = 0; i < n; i++) other[i] = players[i].player_id;
    RemoteQuery q[] = {
        make(Q_ADVICE, 0, 0, 0, 64), make(Q_CIV, 0, 0, 0, 0), make(Q_FIND_FOUNDER, x, y, 0, 0), make(Q_FIND_OWN_UNIT, 0, 0, 0, 0),
        make(Q_FIND_UNIT, unit, 0, 0, 0), make(Q_FIND_UNIT, 99999, 0, 0, 0), make(Q_GOTO, unit, 0, 0, 0), make(Q_GOVERNMENTS, 0, 0, 0, 16),
        make(Q_MESSAGES, 0, 0, 0, 200), make(Q_MESSAGES, 0, 0, 0, 3), make(Q_PARADROP, unit, x + 1, y, 0), make(Q_PLAYERS, 0, 0, 0, 32),
        make(Q_POV, 0, 0, 0, 0), make(Q_RESEARCHABLE, 0, 0, 0, 100), make(Q_RESULT, 0, 0, 0, 0), make(Q_SELECT_UNIT, x, y, unit, 1),
        make(Q_SELECT_UNIT, x, y, -1, 0), make(Q_SPACESHIP_PLAYERS, 0, 0, 0, 16), make(Q_TECH_TREE, 0, 0, 0, 100),
        make(Q_TILE_DETAILS, x, y, 0, 0), make(Q_TILE_WITH_UNIT, x, y, unit, 0), make(Q_TITLE, 0, 0, 0, 0), make(Q_UNIT_MENU, unit, x, y, 24),
        make(Q_DIPLO_INFO, other[0], 0, 0, 0), make(Q_DIPLO_STATE, other[0], 0, 0, 0), make(Q_DIPLO_STATE, other[n > 1], 0, 0, 0),
        make(Q_TREATY_OPTIONS, other[0], CLAUSE_FROM_SELF, 0, 100), make(Q_SPACESHIP, other[0], 0, 0, 0),
        make(Q_CITY, city, 0, 0, 0), make(Q_CITY_TILES, city, 0, 0, 0), make(Q_BUILDABLES, city, 0, 0, 200), make(Q_BUILDINGS, city, 0, 0, 100),
        make(Q_SPECIALISTS, city, 0, 0, 8), make(Q_WORKLIST, city, 0, 0, 64),
    };
    // More questions than there is room for at once, so that some are asked again.
    for (size_t i = 0; i < sizeof(q) / sizeof(q[0]); i++) {
        CHECK(compare(q[i]), "%s: query %d(%d, %d) gives %d, not %d", when, q[i].kind, q[i].a, q[i].b, s_got.result, s_want.result);
    }
}

static bool guest_ends_turn(void)
{
    int turn = get_game_turn();
    mp_end_turn();
    return WAIT_FOR(get_game_turn() == turn + 1 && !fc3ds_server_is_busy(), 20000);
}

static int own_city(int *cx, int *cy)
{
    int w, h;
    get_map_dimensions(&w, &h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            TileInfo t;
            get_tile_info(x, y, &t);
            if (t.city_id >= 0 && is_pov_unit_owner(t.city_owner)) { *cx = x; *cy = y; return t.city_id; }
        }
    }
    return -1;
}

static void guest_joins(void)
{
    uint32_t end = now() + 5000;
    do { // the host may open later than we ask
        mp_join_address("127.0.0.1");
        WAIT_FOR(mp_state() != MP_JOINING, 1000);
    } while (mp_state() == MP_FAILED && (int32_t)(end - now()) > 0);
}

static void guest_main(void)
{
    char text[80];
    mp_set_name("Ben");
    guest_joins();
    CHECK(mp_state() == MP_LOBBY, "state %d: %s", mp_state(), mp_error());
    const MpLobby *l = mp_lobby();
    CHECK(!l->host && l->seats[1].me && !l->seats[0].me && !strcmp(l->seats[0].name, "Anna") && !strcmp(l->seats[1].name, "Ben"),
          "wrong seats: \"%s\" and \"%s\"", l->seats[0].name, l->seats[1].name);
    int romans = newgame_find_nation("Roman");
    CHECK(WAIT_FOR(l->seats[0].nation == romans && l->rules.limit_s == 600, 3000), "the choices of the host are missing");
    mp_set_nation(romans);
    mp_set_nation(newgame_find_nation("English"));
    CHECK(WAIT_FOR(l->seats[1].nation == newgame_find_nation("English"), 3000), "nation %d", l->seats[1].nation);
    mp_set_ready(true);
    CHECK(WAIT_FOR(mp_state() == MP_STARTING, 5000), "the host does not start");
    CHECK(WAIT_FOR(mp_playing() && !fc3ds_server_is_busy(), 30000), "no game, state %d %s", mp_state(), mp_error());
    if (s_failures) return;

    int x, y, w, h, unit, city = -1;
    PlayerOption others[8];
    CHECK(get_other_players(others, 8) == 3 && !strcmp(others[0].name, "Anna"), "the host is called \"%s\"", others[0].name);
    get_map_dimensions(&w, &h);
    CHECK(get_game_turn() == 1 && w * h > 500 && !game_map_is_empty(), "turn %d, map %dx%d", get_game_turn(), w, h);
    CHECK(find_pov_unit_tile(&x, &y), "no unit");
    unit = select_founder_on_tile(x, y);
    CHECK(unit > 0, "no founder on %d,%d", x, y);
    settle();
    compare_map("start");
    compare_all("start", unit, -1, x, y);
    mp_status(text, sizeof(text));
    CHECK(strstr(text, "left") && strstr(text, ":"), "status \"%s\"", text);

    // Orders, and what comes back.
    freeciv_request_unit_action(unit, UNIT_ACTION_CONTEXT);
    CHECK(WAIT_FOR((city = own_city(&x, &y)) >= 0, 3000), "no city");
    CHECK(s_heard == 1, "%d sounds for the new city", s_heard);
    int second = select_founder_on_tile(x, y);
    CHECK(second > 0 && second != unit, "founder %d after %d", second, unit);
    freeciv_request_unit_action(second, UNIT_ACTION_CONTEXT);
    CHECK(WAIT_FOR(freeciv_take_action_notice(text, sizeof(text)), 1000) && strstr(text, "already a city"), "notice \"%s\"", text);
    freeciv_request_save_game("x");
    CHECK(freeciv_take_action_notice(text, sizeof(text)) && strstr(text, "host"), "a guest saves the game");
    int mover = -1, mx = 0, my = 0;
    UnitEvent ev = { 0 };
    for (int turn = 0; turn < 5; turn++) {
        settle();
        compare_map("turn");
        compare_all("turn", mover > 0 ? mover : unit, city, x, y);
        // Every unit goes somewhere: by steps, or with a route.
        for (int i = 0; i < 6; i++) {
            if (!find_pov_unit_tile(&mx, &my)) break;
            mover = select_pov_unit_on_tile(mx, my, mover, true);
            while (freeciv_take_unit_event(&ev)) {}
            if (i % 3 == 2) freeciv_request_unit_goto(mover, (mx + 3) % w, my);
            else freeciv_request_unit_move(mover, (MoveDir)((turn * 3 + i) % 8));
            frame();
            if (WAIT_FOR(freeciv_take_unit_event(&ev), 40)) {
                CHECK(ev.unit.x >= 0 && ev.unit.x < w && ev.type == UNIT_EVENT_MOVE, "a wrong event");
            }
        }
        CHECK(guest_ends_turn(), "turn %d does not end", turn);
    }
    BuildOption options[200];
    int n = get_city_buildables(city, options, 200);
    CHECK(n > 3, "%d things to build", n);
    freeciv_request_city_worklist_append(city, options[1].kind, options[1].value);
    settle();
    compare_all("worklist", unit, city, x, y);
    compare_map("end");

    // Away for some time. The turns of the host go on, and then the game is there again.
    int before = get_game_turn();
    mp_leave();
    CHECK(!guest_on() && mp_state() == MP_OFF && get_game_turn() == 0, "still in the game");
    RemoteQuery q = make(ASK_READY, before, 0, 0, 0);
    truth(&q, &s_want);
    CHECK(s_want.result == before + 1, "the host waits for a console that is gone, turn %d", s_want.result);
    guest_joins();
    CHECK(WAIT_FOR(mp_playing() && !fc3ds_server_is_busy(), 10000), "can't come back, state %d %s", mp_state(), mp_error());
    CHECK(get_game_turn() == before + 1, "back in turn %d", get_game_turn());
    settle();
    compare_map("back");
    compare_all("back", unit, city, x, y);

    // Nonsense in both directions, then the end.
    q.kind = ASK_BREAK;
    truth(&q, &s_want);
    CHECK(s_want.result == 0, "the host has %d problems with nonsense", s_want.result);
    srand(2);
    for (int i = 0; i < 20000; i++) {
        uint8_t junk[200];
        size_t size = rand() % sizeof(junk);
        for (size_t k = 0; k < size; k++) junk[k] = rand() % (i % 2 ? 256 : 4);
        guest_message(MSG_TILES + rand() % 7, junk, size);
    }
    q.kind = ASK_BYE;
    write_all(&q, sizeof(q));
    CHECK(WAIT_FOR(mp_state() == MP_FAILED, 5000) && mp_error()[0], "the guest does not see that the host left");
    CHECK(!guest_on() && game_map_is_empty(), "still a game");
}

// =============================== The host ===============================

const char *remote_test_lobby(const char *base_script)
{
    int pair[2];
    s_base = base_script;
    signal(SIGPIPE, SIG_IGN);
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) exit(1);
    s_child = fork();
    s_line = pair[s_child == 0];
    close(pair[s_child != 0]);
    if (s_child == 0) {
        guest_main();
        printf("  guest: %d checks, %d failed, %d tiles known\n", s_checks, s_failures, s_known);
        fflush(stdout);
        _exit(s_failures != 0);
    }
    mp_set_name("Anna");
    CHECK(mp_host(NET_WLAN), "no host: %s", mp_error());
    CHECK(!mp_can_start(), "starts alone");
    mp_set_nation(newgame_find_nation("Roman"));
    NewGameConfig cfg = mp_lobby()->game;
    cfg.opponents = 2;
    cfg.map_size = NEWGAME_SIZE_SMALL;
    TurnRules rules = { .limit_s = 600 };
    mp_set_game(&cfg, &rules);
    uint32_t end = now() + 10000;
    while (!mp_start() && (int32_t)(end - now()) > 0) frame();
    CHECK(s_begun && mp_lobby()->game.humans == 2 && mp_lobby()->game.opponents == 2, "no start");
    if (!s_begun) exit(1);
    return s_script;
}

static int s_guest_player;

static int nonsense(void)
{
    static const int BAD[] = { -2147483647, -1, 0, 1, 7, 101, 255, 99999, 2147483647 };
    int problems = 0;
    uint8_t msg[sizeof(int32_t) + sizeof(RemoteQuery)];
    for (int i = 0; i < 20000; i++) {
        int32_t slot = i % REMOTE_QUERIES;
        RemoteQuery q = make(1 + i % (Q_COUNT - 1), BAD[rand() % 9], BAD[rand() % 9], BAD[rand() % 9], BAD[rand() % 9]);
        if (i % 3) q.a = rand() % 300; // units and cities of others
        q.item.command = BAD[rand() % 9];
        q.item.target = BAD[rand() % 9];
        q.item.sub_target = BAD[rand() % 9];
        memcpy(msg, &slot, sizeof(slot));
        memcpy(msg + sizeof(slot), &q, sizeof(q));
        problems += !host_message(NULL, 0, MSG_QUERY, msg, sizeof(msg));
    }
    int32_t slot = REMOTE_QUERIES;
    memcpy(msg, &slot, sizeof(slot));
    problems += host_message(NULL, 0, MSG_QUERY, msg, sizeof(msg)) || host_message(NULL, 0, MSG_QUERY, msg, 7)
                || host_message(NULL, 0, 77, msg, 7) || host_message(NULL, 0, MSG_ORDER, msg, 3);
    return problems;
}

// Answers the guest on the second line. Returns false after the last question.
static int s_away_turn = -1; // the guest has left in this turn, and waits for the next

static bool tell_truth(void)
{
    static Truth t;
    static RemoteQuery q;
    if (s_away_turn >= 0) {
        if (get_game_turn() <= s_away_turn) return true;
        int head[2] = { get_game_turn(), 0 };
        s_away_turn = -1;
        write_all(head, sizeof(head));
        return true;
    }
    if (recv(s_line, &q, sizeof(q), MSG_PEEK | MSG_DONTWAIT) != sizeof(q)) {
        return true;
    }
    read_all(&q, sizeof(q));
    if (q.kind == ASK_BYE) return false;
    if (q.kind == ASK_READY) {
        s_away_turn = q.a; // the host can be one turn further already
        return true;
    }
    int own = get_pov_player_id();
    if (q.kind == ASK_BREAK) {
        memset(&t, 0, sizeof(t));
        t.result = nonsense();
        CHECK(get_pov_player_id() == own, "nonsense changes the player of the host");
    } else {
        freeciv_look_as(s_guest_player);
        run_query(&q, &t);
        freeciv_look_as(own);
    }
    write_all(&t, 2 * sizeof(int));
    write_all(t.bytes, t.size);
    return true;
}

bool remote_test_parked(void (*process_orders)(void))
{
    int ids[4];
    s_ready = s_parked = true;
    if (get_human_ids(ids, 4) > 1) s_guest_player = ids[1];
    CHECK(s_heard_here == 0, "the host hears the city of the guest");
    for (;;) {
        for (int i = 0; i < 200 && s_line >= 0; i++) { // the many questions about tiles
            int status = 1;
            bool gone = waitpid(s_child, &status, WNOHANG) == s_child; // it has given up
            if (gone || !tell_truth()) {
                mp_leave();
                if (!gone) waitpid(s_child, &status, 0);
                CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the guest failed, status %x", status);
                printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
                fflush(stdout);
                _exit(s_failures != 0);
            }
        }
        frame();
        CHECK(mp_playing(), "the host is not in the game");
        CHECK(get_pov_player_id() == ids[0], "the host looks at the game as player %d", get_pov_player_id());
        // Ready at once, but without the guest only when the test wants it.
        if (mp_lobby()->seats[1].taken || get_game_turn() == s_away_turn) mp_end_turn();
        if (s_work) {
            s_work = false;
            process_orders();
            s_step_count++;
        }
        if (s_end_turn) {
            s_end_turn = false;
            s_step_count++;
            s_parked = false;
            return true;
        }
    }
}
