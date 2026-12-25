// Tests ui_lobby.c (through ui_menu.c) and multiplayer option persistence against
// an in-test stand-in for multiplayer.h. scripts/check.sh runs it.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fc3ds_server.h"
#include "multiplayer.h"
#include "newgame.h"
#include "options.h"
#include "render.h"
#include "render_lobby.h"
#include "save_list.h"
#include "turns.h"
#include "ui.h"
#include "ui_lobby.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

UiState ui;

// --- Input & engine stubs ----------------------------------------------------
static touchPosition s_touch;
void hidTouchRead(touchPosition *t) { *t = s_touch; }
void fc3ds_server_begin_new_game(bool dev, const NewGameConfig *cfg) { (void)dev; (void)cfg; }
void fc3ds_server_begin_load_game(const char *filename) { (void)filename; }
void panel_open_options(bool in_game) { (void)in_game; }
void panel_touch(void) {}
void panel_keys(u32 kDown) { (void)kDown; }
void panel_draw_top(void) {}
void panel_draw_bottom(void) {}
void menu_scene_draw_bottom(bool animate) { (void)animate; }
void render_set_slide(float dx, float z_base) { (void)dx; (void)z_base; }
void render_start_menu(void) {}
void render_start_menu_anim(uint32_t s, bool a, int p) { (void)s; (void)a; (void)p; }
void render_start_top(AudioStatus audio) { (void)audio; }
void render_load_picker(const SaveFile *files, int n, int scroll) { (void)files; (void)n; (void)scroll; }
void render_newgame_top(const NewGameConfig *cfg, int row) { (void)cfg; (void)row; }
void render_newgame_setup(const NewGameConfig *cfg, int row) { (void)cfg; (void)row; }
void render_nation_picker(const NewGameConfig *cfg, int who, int sel, int scroll, int total)
{
    (void)cfg; (void)who; (void)sel; (void)scroll; (void)total;
}

int clamp_scroll(int scroll, int n, int visible)
{
    int max = n > visible ? n - visible : 0;
    return scroll < 0 ? 0 : scroll > max ? max : scroll;
}
int hit_test_scroll_list(int py, int scroll, int n)
{
    int rel_y = py - PANEL_LIST_Y;
    if (rel_y < 0 || rel_y >= PANEL_ROW_H * PANEL_ROWS_VISIBLE) return -1;
    int row = scroll + rel_y / PANEL_ROW_H;
    return row < n ? row : -1;
}

static SaveFile s_saves[3] = {
    { .filename = "save1.sav.gz" },
    { .filename = "save2.sav.gz" },
    { .filename = "save3.sav.gz" },
};
static bool s_saves_ready = true;
static int s_save_list_starts, s_save_list_waits;
void save_list_start(void) { s_save_list_starts++; }
void save_list_wait(void) { s_save_list_waits++; }
const SaveFile *save_list_get(int *count)
{
    *count = s_saves_ready ? 3 : 0;
    return s_saves_ready ? s_saves : NULL;
}

// --- Render capture stubs ----------------------------------------------------
typedef enum {
    SCR_NONE = 0,
    SCR_CHOOSE,
    SCR_JOIN,
    SCR_LOBBY_HOST,
    SCR_LOBBY_GUEST,
    SCR_NATIONS,
    SCR_SAVES,
    SCR_CONFIRM_LEAVE,
    SCR_STARTING,
    SCR_FAILED,
} DrawnScreen;

static DrawnScreen s_drawn;
static MpNetwork s_drawn_net;
static int s_drawn_sel, s_drawn_scroll, s_drawn_tab, s_drawn_count;
static bool s_drawn_joining, s_drawn_can_start;
static char s_drawn_err[96];
static bool (*s_last_taken_cb)(int nation, void *ctx);
static void *s_last_taken_ctx;

void render_nation_picker_ex(const char *title, bool (*is_taken)(int nation, void *ctx),
                             void *ctx, int selected, int scroll, int total)
{
    (void)title; (void)total;
    s_drawn = SCR_NATIONS;
    s_drawn_sel = selected;
    s_drawn_scroll = scroll;
    s_last_taken_cb = is_taken;
    s_last_taken_ctx = ctx;
}
void render_lobby_choose_top(MpNetwork net, int sel, const char *err)
{
    (void)net; (void)sel; (void)err;
}
void render_lobby_choose(MpNetwork net, int sel, const char *err)
{
    s_drawn = SCR_CHOOSE;
    s_drawn_net = net;
    s_drawn_sel = sel;
    snprintf(s_drawn_err, sizeof(s_drawn_err), "%s", err ? err : "");
}
void render_lobby_join_top(MpNetwork net, const NetHost *hosts, int count,
                           int sel, bool joining, const char *addr_err)
{
    (void)net; (void)hosts; (void)count; (void)sel; (void)joining; (void)addr_err;
}
void render_lobby_join(MpNetwork net, const NetHost *hosts, int count,
                       int sel, int scroll, bool joining, const char *addr_err)
{
    (void)hosts;
    s_drawn = SCR_JOIN;
    s_drawn_net = net;
    s_drawn_count = count;
    s_drawn_sel = sel;
    s_drawn_scroll = scroll;
    s_drawn_joining = joining;
    snprintf(s_drawn_err, sizeof(s_drawn_err), "%s", addr_err ? addr_err : "");
}
void render_lobby_top(const MpLobby *lobby, bool can_start) { (void)lobby; (void)can_start; }
void render_lobby_host(const MpLobby *lobby, int tab, int sel, bool can_start)
{
    (void)lobby;
    s_drawn = SCR_LOBBY_HOST;
    s_drawn_tab = tab;
    s_drawn_sel = sel;
    s_drawn_can_start = can_start;
}
void render_lobby_guest(const MpLobby *lobby, int sel)
{
    (void)lobby;
    s_drawn = SCR_LOBBY_GUEST;
    s_drawn_sel = sel;
}
void render_lobby_saves(const SaveFile *files, int n, int scroll, const char *cur)
{
    (void)files; (void)cur;
    s_drawn = SCR_SAVES;
    s_drawn_count = n;
    s_drawn_scroll = scroll;
}
void render_lobby_confirm_leave(int guest_count)
{
    s_drawn = SCR_CONFIRM_LEAVE;
    s_drawn_count = guest_count;
}
void render_lobby_starting_top(const MpLobby *lobby) { (void)lobby; }
void render_lobby_starting(void) { s_drawn = SCR_STARTING; }
void render_lobby_failed_top(const char *err) { (void)err; }
void render_lobby_failed(const char *err)
{
    s_drawn = SCR_FAILED;
    snprintf(s_drawn_err, sizeof(s_drawn_err), "%s", err ? err : "");
}

// --- Stand-in for multiplayer.h ----------------------------------------------
static MpState s_mp_state;
static char s_mp_error[96];
static MpLobby s_mp_lobby;
static NetHost s_mp_hosts[LOBBY_MAX_HOSTS];
static int s_mp_host_count;
static int s_host_calls, s_search_calls, s_join_calls, s_join_ip_calls, s_leave_calls;
static int s_set_nation_calls, s_set_ready_calls, s_set_game_calls, s_set_save_calls, s_start_calls;
static char s_last_joined_ip[16];
static NetHost s_last_joined_host;

static void mp_stub_reset(void)
{
    s_mp_state = MP_OFF;
    s_mp_error[0] = '\0';
    memset(&s_mp_lobby, 0, sizeof(s_mp_lobby));
    newgame_defaults(&s_mp_lobby.game);
    s_mp_host_count = 0;
    s_host_calls = s_search_calls = s_join_calls = s_join_ip_calls = s_leave_calls = 0;
    s_set_nation_calls = s_set_ready_calls = s_set_game_calls = s_set_save_calls = s_start_calls = 0;
    s_last_joined_ip[0] = '\0';
}

static int me_seat_idx(void)
{
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (s_mp_lobby.seats[i].taken && s_mp_lobby.seats[i].me) return i;
    }
    return -1;
}

MpState mp_state(void) { return s_mp_state; }
const char *mp_error(void) { return s_mp_error; }
const MpLobby *mp_lobby(void) { return &s_mp_lobby; }

bool mp_host(MpNetwork network)
{
    s_host_calls++;
    s_mp_state = MP_LOBBY;
    memset(&s_mp_lobby, 0, sizeof(s_mp_lobby));
    s_mp_lobby.host = true;
    s_mp_lobby.network = network;
    if (network == NET_WLAN) strcpy(s_mp_lobby.address, "192.168.0.42");
    newgame_defaults(&s_mp_lobby.game);
    s_mp_lobby.seats[0] = (MpSeat){ .taken = true, .ready = true, .me = true, .nation = 0, .name = "Host3DS" };
    return true;
}

bool mp_search(MpNetwork network)
{
    s_search_calls++;
    s_mp_state = MP_SEARCHING;
    s_mp_lobby.network = network;
    return true;
}

int mp_hosts(NetHost *out, int max)
{
    int n = s_mp_host_count < max ? s_mp_host_count : max;
    for (int i = 0; i < n; i++) out[i] = s_mp_hosts[i];
    return n;
}

bool mp_join(const NetHost *host)
{
    s_join_calls++;
    s_last_joined_host = *host;
    s_mp_state = MP_JOINING;
    return true;
}

bool mp_join_address(const char *ip)
{
    s_join_ip_calls++;
    snprintf(s_last_joined_ip, sizeof(s_last_joined_ip), "%s", ip);
    s_mp_state = MP_JOINING;
    return true;
}

void mp_leave(void)
{
    s_leave_calls++;
    s_mp_state = MP_OFF;
}

void mp_set_nation(int nation)
{
    s_set_nation_calls++;
    int me = me_seat_idx();
    if (me < 0) return;
    if (nation > 0) {
        for (int i = 0; i < MP_MAX_SEATS; i++) {
            if (i != me && s_mp_lobby.seats[i].taken && s_mp_lobby.seats[i].nation == nation) {
                return;
            }
        }
    }
    s_mp_lobby.seats[me].nation = nation;
}

void mp_set_ready(bool ready)
{
    s_set_ready_calls++;
    int me = me_seat_idx();
    if (me > 0) s_mp_lobby.seats[me].ready = ready;
}

void mp_set_game(const NewGameConfig *game, const TurnRules *rules)
{
    s_set_game_calls++;
    if (game) s_mp_lobby.game = *game;
    if (rules) s_mp_lobby.rules = *rules;
}

void mp_set_save(const char *filename)
{
    s_set_save_calls++;
    snprintf(s_mp_lobby.save, sizeof(s_mp_lobby.save), "%s", filename ? filename : "");
}

bool mp_can_start(void)
{
    int guests = 0;
    for (int i = 1; i < MP_MAX_SEATS; i++) {
        if (s_mp_lobby.seats[i].taken) {
            guests++;
            if (!s_mp_lobby.seats[i].ready) return false;
        }
    }
    return s_mp_lobby.host && guests > 0;
}

bool mp_start(void)
{
    if (!mp_can_start()) return false;
    s_start_calls++;
    s_mp_state = MP_STARTING;
    return true;
}

void mp_poll(uint32_t now_ms) { (void)now_ms; }

// --- Test helpers ------------------------------------------------------------
static void draw(void)
{
    s_drawn = SCR_NONE;
    menu_draw_top(AUDIO_OK);
    menu_draw_bottom();
}

static bool tap(int px, int py)
{
    s_touch = (touchPosition){ .px = px, .py = py };
    bool started = menu_input(KEY_TOUCH, KEY_TOUCH);
    draw();
    return started;
}

static bool press(u32 kDown)
{
    bool started = menu_input(kDown, 0);
    draw();
    return started;
}

static void open_mp_from_start(void)
{
    g_options.mp_turns = 0;
    g_options.mp_limit_s = 0;
    g_options.mp_wait_s = 0;
    g_options.mp_network = NET_WLAN;
    mp_stub_reset();
    menu_reset();
    tap(STARTMENU_BTN_X + 10, STARTMENU_MP_Y + 10);
}

// --- Tests -------------------------------------------------------------------
static void test_choose_and_network(void)
{
    open_mp_from_start();
    CHECK(s_drawn == SCR_CHOOSE, "did not open choose screen (%d)", s_drawn);
    CHECK(s_drawn_net == NET_WLAN, "default network should be Wi-Fi");

    // Toggle network with touch.
    tap(LOBBY_CHOOSE_X + 20, LOBBY_CHOOSE_NET_Y + 10);
    CHECK(s_drawn_net == NET_LOCAL && g_options.mp_network == NET_LOCAL, "tap did not switch to local");

    // Toggle back with key.
    press(KEY_DLEFT);
    CHECK(s_drawn_net == NET_WLAN && g_options.mp_network == NET_WLAN, "left did not switch to Wi-Fi");

    // B returns to start menu (doesn't crash, next tap on MP re-opens choose).
    press(KEY_B);
    tap(STARTMENU_BTN_X + 10, STARTMENU_MP_Y + 10);
    CHECK(s_drawn == SCR_CHOOSE, "re-opening MP failed after B");

    // Back footer returns to start menu.
    tap(250, PANEL_FOOTER_Y + 10);
    tap(STARTMENU_BTN_X + 10, STARTMENU_MP_Y + 10);
    CHECK(s_drawn == SCR_CHOOSE, "re-opening MP failed after Back footer");
}

static void test_ip_validation(void)
{
    CHECK(lobby_valid_ip("192.168.0.5"), "valid IP rejected");
    CHECK(lobby_valid_ip("10.0.0.1"), "valid 10.x IP rejected");
    CHECK(lobby_valid_ip("172.16.254.254"), "valid 172.16 IP rejected");
    CHECK(!lobby_valid_ip(NULL), "NULL accepted");
    CHECK(!lobby_valid_ip(""), "empty accepted");
    CHECK(!lobby_valid_ip("192.168.0"), "3 octets accepted");
    CHECK(!lobby_valid_ip("192.168.0.5.1"), "5 octets accepted");
    CHECK(!lobby_valid_ip("256.0.0.1"), "256 accepted");
    CHECK(!lobby_valid_ip("192.168.01.5"), "leading zero accepted");
    CHECK(!lobby_valid_ip("192.168.0.a"), "alpha accepted");
    CHECK(!lobby_valid_ip("192.168..5"), "empty octet accepted");
    CHECK(!lobby_valid_ip(" 192.168.0.5"), "leading space accepted");
    CHECK(!lobby_valid_ip("192.168.0.5 "), "trailing space accepted");
    CHECK(!lobby_valid_ip("0.0.0.0"), "0.0.0.0 accepted");
    CHECK(!lobby_valid_ip("255.255.255.255"), "broadcast accepted");

    open_mp_from_start();
    tap(LOBBY_CHOOSE_X + 20, LOBBY_CHOOSE_JOIN_Y + 10);
    CHECK(!lobby_join_ip("999.1.2.3") && s_join_ip_calls == 0, "bad IP reached mp_join_address");
    draw();
    CHECK(s_drawn == SCR_JOIN && s_drawn_err[0] != '\0', "bad IP showed no error");
    CHECK(lobby_join_ip("192.168.0.55") && s_join_ip_calls == 1
          && !strcmp(s_last_joined_ip, "192.168.0.55"),
          "valid IP did not call mp_join_address");
    draw();
    CHECK(s_drawn == SCR_JOIN && s_drawn_joining, "did not show joining state");
}

static void test_join_list(void)
{
    open_mp_from_start();
    tap(LOBBY_CHOOSE_X + 20, LOBBY_CHOOSE_JOIN_Y + 10);
    CHECK(s_search_calls == 1 && s_drawn == SCR_JOIN && s_drawn_count == 0, "empty search wrong");

    // 8 hosts appear, host 0 has another version.
    s_mp_host_count = 8;
    for (int i = 0; i < 8; i++) {
        snprintf(s_mp_hosts[i].ip, sizeof(s_mp_hosts[i].ip), "192.168.0.%d", 10 + i);
        snprintf(s_mp_hosts[i].name, sizeof(s_mp_hosts[i].name), "Console %d", i + 1);
        s_mp_hosts[i].port = NET_PORT;
        s_mp_hosts[i].same_build = (i != 0);
    }
    draw();
    CHECK(s_drawn_count == 8, "host list did not refresh (%d)", s_drawn_count);

    // Host 0 (other version) cannot be chosen by touch or A.
    tap(100, LOBBY_JOIN_LIST_Y + 10);
    CHECK(s_join_calls == 0, "joined host with other version by tap");
    press(KEY_A);
    CHECK(s_join_calls == 0, "joined host with other version by A");

    // Scroll down with R (page of 4), then select host 4 (index 4).
    press(KEY_R);
    CHECK(s_drawn_sel == 4 && s_drawn_scroll == 1, "R scroll wrong: sel=%d scroll=%d",
          s_drawn_sel, s_drawn_scroll);

    // Host list shrinks from 8 to 2: cursor and scroll clamp safely.
    s_mp_host_count = 2;
    draw();
    CHECK(s_drawn_count == 2 && s_drawn_sel <= 2 && s_drawn_scroll == 0,
          "shrink clamp wrong: count=%d sel=%d scroll=%d", s_drawn_count, s_drawn_sel, s_drawn_scroll);

    // Tap host 1 (same_build == true) -> joins.
    tap(100, LOBBY_JOIN_LIST_Y + LOBBY_JOIN_ROW_H + 10);
    CHECK(s_join_calls == 1 && !strcmp(s_last_joined_host.ip, "192.168.0.11"),
          "did not join valid host");
    CHECK(s_drawn == SCR_JOIN && s_drawn_joining, "did not enter joining view");

    // Tapping during joining does nothing; B leaves back to Choose.
    tap(100, LOBBY_JOIN_LIST_Y + LOBBY_JOIN_ROW_H + 10);
    CHECK(s_join_calls == 1, "tap during joining called mp_join again");
    press(KEY_B);
    CHECK(s_leave_calls == 1 && s_drawn == SCR_CHOOSE, "B during joining did not return to choose");
}

static void test_host_flow_and_race(void)
{
    open_mp_from_start();
    // Pre-set saved turn rules to verify they are pushed on lobby entry.
    g_options.mp_turns = 1;
    g_options.mp_limit_s = 60;
    g_options.mp_wait_s = 10;

    tap(LOBBY_CHOOSE_X + 20, LOBBY_CHOOSE_HOST_Y + 10);
    CHECK(s_host_calls == 1 && s_drawn == SCR_LOBBY_HOST, "did not enter host lobby");
    CHECK(s_mp_lobby.rules.alternate && s_mp_lobby.rules.limit_s == 60 && s_mp_lobby.rules.wait_s == 10,
          "saved turn rules were not applied when hosting");
    CHECK(!s_drawn_can_start, "can_start should be false with no guests");

    // Start does nothing with no guests.
    tap(LOBBY_START_X + 10, LOBBY_START_Y + 10);
    CHECK(s_start_calls == 0, "started without guests");

    // Step Opponents, Difficulty, Map size, Land on Game tab.
    int opp0 = s_mp_lobby.game.opponents;
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_GAME_OPPONENTS * LOBBY_HOST_GAME_ROW_H + 5);
    CHECK(s_mp_lobby.game.opponents != opp0, "opponents did not step");
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_GAME_DIFFICULTY * LOBBY_HOST_GAME_ROW_H + 5);
    CHECK(s_mp_lobby.game.difficulty == NEWGAME_DIFF_NORMAL, "difficulty did not step");
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_GAME_MAP_SIZE * LOBBY_HOST_GAME_ROW_H + 5);
    CHECK(s_mp_lobby.game.map_size == NEWGAME_SIZE_LARGE, "map size did not step");
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_GAME_LAND * LOBBY_HOST_GAME_ROW_H + 5);
    CHECK(s_mp_lobby.game.land == NEWGAME_LAND_ISLANDS, "land did not step");

    // Host opens Nation picker; guest joins and takes nation 5 at the same moment.
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_GAME_NATION * LOBBY_HOST_GAME_ROW_H + 5);
    CHECK(s_drawn == SCR_NATIONS, "host nation picker did not open");
    for (int i = 0; i < 5; i++) press(KEY_DDOWN);
    CHECK(s_drawn_sel == 5, "nation sel=%d", s_drawn_sel);

    s_mp_lobby.seats[1] = (MpSeat){ .taken = true, .ready = false, .me = false, .nation = 5, .name = "GuestOne" };
    draw();
    CHECK(s_last_taken_cb && s_last_taken_cb(5, s_last_taken_ctx), "nation 5 not marked taken");
    press(KEY_A);
    CHECK(s_drawn == SCR_NATIONS && s_mp_lobby.seats[0].nation == 0,
          "host picked nation taken concurrently by guest");

    // Pick nation 6 instead.
    press(KEY_DDOWN);
    press(KEY_A);
    CHECK(s_drawn == SCR_LOBBY_HOST && s_mp_lobby.seats[0].nation == 6,
          "host did not pick nation 6");

    // Switch to Rules tab via R key.
    press(KEY_R);
    CHECK(s_drawn_tab == LOBBY_TAB_RULES, "R did not switch to Rules tab");
    // Unit rest is disabled while alternate is true.
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_RULE_WAIT * LOBBY_HOST_RULE_ROW_H + 5);
    CHECK(s_mp_lobby.rules.wait_s == 10, "unit rest stepped while alternate");
    // Toggle turns back to Together, then step Unit rest.
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_RULE_TURNS * LOBBY_HOST_RULE_ROW_H + 5);
    CHECK(!s_mp_lobby.rules.alternate && g_options.mp_turns == 0, "turns did not toggle and persist");
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_RULE_WAIT * LOBBY_HOST_RULE_ROW_H + 5);
    CHECK(s_mp_lobby.rules.wait_s == 20 && g_options.mp_wait_s == 20, "wait did not step and persist");

    // Open Saved game picker: first frame asks the background thread, next input reads it.
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_RULE_SAVE * LOBBY_HOST_RULE_ROW_H + 5);
    CHECK(s_drawn == SCR_SAVES && s_drawn_count < 0, "save picker did not open (%d, %d)", s_drawn, s_drawn_count);
    press(0);
    CHECK(s_drawn == SCR_SAVES && s_drawn_count == 3, "save picker did not load list (%d)", s_drawn_count);
    tap(100, PANEL_LIST_Y + 2 * PANEL_ROW_H + 5);
    CHECK(s_drawn == SCR_LOBBY_HOST && !strcmp(s_mp_lobby.save, "save2.sav.gz"),
          "save not chosen (%s)", s_mp_lobby.save);

    // On Game tab, new-game rows must ignore taps while a save is selected.
    tap(LOBBY_TAB_GAME_X + 10, LOBBY_TAB_Y + 10);
    int opp_saved = s_mp_lobby.game.opponents;
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_GAME_OPPONENTS * LOBBY_HOST_GAME_ROW_H + 5);
    CHECK(s_mp_lobby.game.opponents == opp_saved, "opponents stepped while save selected");

    // Clear save back to New game (row 0).
    tap(LOBBY_TAB_RULES_X + 10, LOBBY_TAB_Y + 10);
    tap(100, LOBBY_HOST_LIST_Y + LOBBY_RULE_SAVE * LOBBY_HOST_RULE_ROW_H + 5);
    tap(100, PANEL_LIST_Y + 5);
    CHECK(s_mp_lobby.save[0] == '\0', "New game row did not clear save");

    // Full 4-seat lobby.
    s_mp_lobby.seats[2] = (MpSeat){ .taken = true, .ready = true, .me = false, .nation = 9, .name = "GuestTwo" };
    s_mp_lobby.seats[3] = (MpSeat){ .taken = true, .ready = true, .me = false, .nation = 12, .name = "GuestThree" };
    draw();
    CHECK(!s_drawn_can_start, "can_start true while seat 1 not ready");
    s_mp_lobby.seats[1].ready = true;
    draw();
    CHECK(s_drawn_can_start, "can_start false when all 3 guests ready");

    // Leaving as host with guests asks first.
    press(KEY_B);
    CHECK(s_drawn == SCR_CONFIRM_LEAVE && s_drawn_count == 3, "host leave did not ask");
    tap(DIPLO_NO_X + 20, DIPLO_YESNO_Y + 20);
    CHECK(s_drawn == SCR_LOBBY_HOST && s_leave_calls == 0, "No left the lobby");

    // Start game -> MP_STARTING -> MP_PLAYING returns true.
    s_save_list_waits = 0;
    tap(LOBBY_START_X + 10, LOBBY_START_Y + 10);
    CHECK(s_start_calls == 1 && s_drawn == SCR_STARTING, "did not enter starting screen");
    s_mp_state = MP_PLAYING;
    CHECK(press(0), "MP_PLAYING did not return true from menu_input");
    CHECK(s_save_list_waits >= 1, "save_list_wait not called before play");
}

static void test_guest_and_leave(void)
{
    open_mp_from_start();
    s_mp_state = MP_LOBBY;
    memset(&s_mp_lobby, 0, sizeof(s_mp_lobby));
    s_mp_lobby.host = false;
    s_mp_lobby.network = NET_WLAN;
    strcpy(s_mp_lobby.address, "192.168.0.42");
    newgame_defaults(&s_mp_lobby.game);
    s_mp_lobby.seats[0] = (MpSeat){ .taken = true, .ready = true, .me = false, .nation = 4, .name = "Host3DS" };
    s_mp_lobby.seats[1] = (MpSeat){ .taken = true, .ready = false, .me = true, .nation = 0, .name = "Guest3DS" };
    draw();
    CHECK(s_drawn == SCR_LOBBY_GUEST, "did not enter guest lobby");

    // Guest tries to pick host's nation (4) -> blocked.
    tap(LOBBY_GUEST_X + 20, LOBBY_GUEST_NATION_Y + 20);
    CHECK(s_drawn == SCR_NATIONS, "guest nation picker did not open");
    for (int i = 0; i < 4; i++) press(KEY_DDOWN);
    press(KEY_A);
    CHECK(s_drawn == SCR_NATIONS && s_mp_lobby.seats[1].nation == 0,
          "guest picked host's nation");
    press(KEY_DUP);
    press(KEY_A);
    CHECK(s_drawn == SCR_LOBBY_GUEST && s_mp_lobby.seats[1].nation == 3,
          "guest did not pick nation 3");

    // Toggle Ready via touch and A.
    tap(LOBBY_GUEST_X + 20, LOBBY_GUEST_READY_Y + 20);
    CHECK(s_mp_lobby.seats[1].ready, "tap Ready failed");
    press(KEY_A);
    CHECK(!s_mp_lobby.seats[1].ready, "A Ready toggle failed");

    // Guest leaves immediately without confirmation.
    press(KEY_B);
    CHECK(s_leave_calls == 1 && s_drawn == SCR_CHOOSE, "guest B did not leave at once");

    // Host with NO guests leaves immediately without confirmation.
    s_leave_calls = 0;
    mp_host(NET_WLAN);
    draw();
    CHECK(s_drawn == SCR_LOBBY_HOST, "host lobby not drawn");
    press(KEY_B);
    CHECK(s_leave_calls == 1 && s_drawn == SCR_CHOOSE, "solo host B asked or failed to leave");
}

static void test_failure_in_every_screen(void)
{
    const char *msg = "The host left the lobby.";
    // Fail from Choose, Join, Joining, Host Lobby, Nation Picker, Save Picker, Confirm Leave, Starting.
    for (int step = 0; step < 8; step++) {
        open_mp_from_start();
        if (step == 1) {
            tap(LOBBY_CHOOSE_X + 20, LOBBY_CHOOSE_JOIN_Y + 10);
        } else if (step == 2) {
            s_mp_state = MP_JOINING;
            draw();
        } else if (step >= 3 && step <= 6) {
            tap(LOBBY_CHOOSE_X + 20, LOBBY_CHOOSE_HOST_Y + 10);
            s_mp_lobby.seats[1] = (MpSeat){ .taken = true, .me = false, .name = "G1" };
            if (step == 4) tap(100, LOBBY_HOST_LIST_Y + LOBBY_GAME_NATION * LOBBY_HOST_GAME_ROW_H + 5);
            if (step == 5) {
                press(KEY_R);
                tap(100, LOBBY_HOST_LIST_Y + LOBBY_RULE_SAVE * LOBBY_HOST_RULE_ROW_H + 5);
            }
            if (step == 6) press(KEY_B); // confirm leave
        } else if (step == 7) {
            s_mp_state = MP_STARTING;
            draw();
        }
        s_mp_state = MP_FAILED;
        snprintf(s_mp_error, sizeof(s_mp_error), "%s", msg);
        draw();
        CHECK(s_drawn == SCR_FAILED && !strcmp(s_drawn_err, msg),
              "step %d: did not show failed screen (%d, '%s')", step, s_drawn, s_drawn_err);
        if (step % 2 == 0) {
            tap(LOBBY_ERR_BTN_X + 20, LOBBY_ERR_BTN_Y + 10);
        } else {
            press(KEY_B);
        }
        CHECK(s_leave_calls == 1 && s_drawn == SCR_CHOOSE,
              "step %d: Back from error did not reset to Choose", step);
    }
}

static void test_options_persistence(void)
{
    const char *path = "/tmp/test_lobby_options.txt";
    Options o;

    remove(path);
    options_load_from(path, &o);
    CHECK(o.mp_turns == 0 && o.mp_limit_s == 0 && o.mp_wait_s == 0 && o.mp_network == NET_WLAN,
          "bad defaults: turns=%d limit=%d wait=%d net=%d",
          o.mp_turns, o.mp_limit_s, o.mp_wait_s, o.mp_network);

    o.mp_turns = 1;
    o.mp_limit_s = 120;
    o.mp_wait_s = 20;
    o.mp_network = NET_LOCAL;
    CHECK(options_save_to(path, &o), "options_save_to failed");
    options_load_from(path, &o);
    CHECK(o.mp_turns == 1 && o.mp_limit_s == 120 && o.mp_wait_s == 20 && o.mp_network == NET_LOCAL,
          "round-trip mismatch: turns=%d limit=%d wait=%d net=%d",
          o.mp_turns, o.mp_limit_s, o.mp_wait_s, o.mp_network);

    // Invalid step values and wait > 2/3 of limit are corrected by turn_rules_check().
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL, "cannot write test file");
    if (f) {
        fputs("mp_turns=7\nmp_limit=45\nmp_wait=30\nmp_network=bogus\n", f);
        fclose(f);
    }
    options_load_from(path, &o);
    CHECK(o.mp_turns == 0 && o.mp_limit_s == 0 && o.mp_wait_s == 30 && o.mp_network == NET_WLAN,
          "invalid values: turns=%d limit=%d wait=%d net=%d",
          o.mp_turns, o.mp_limit_s, o.mp_wait_s, o.mp_network);

    f = fopen(path, "wb");
    if (f) {
        fputs("mp_limit=30\nmp_wait=30\n", f);
        fclose(f);
    }
    options_load_from(path, &o);
    CHECK(o.mp_limit_s == 30 && o.mp_wait_s == 20,
          "wait not clamped to 2/3 of 30: limit=%d wait=%d", o.mp_limit_s, o.mp_wait_s);

    // Out-of-range / trailing garbage rejected.
    f = fopen(path, "wb");
    if (f) {
        fputs("mp_turns=-1\nmp_limit=120x\nmp_wait=999\nmp_network=2\n", f);
        fclose(f);
    }
    options_load_from(path, &o);
    CHECK(o.mp_turns == 0 && o.mp_limit_s == 0 && o.mp_wait_s == 0 && o.mp_network == NET_WLAN,
          "garbage values accepted: turns=%d limit=%d wait=%d net=%d",
          o.mp_turns, o.mp_limit_s, o.mp_wait_s, o.mp_network);
    remove(path);
}

int main(void)
{
    test_choose_and_network();
    test_ip_validation();
    test_join_list();
    test_host_flow_and_race();
    test_guest_and_leave();
    test_failure_in_every_screen();
    test_options_persistence();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
