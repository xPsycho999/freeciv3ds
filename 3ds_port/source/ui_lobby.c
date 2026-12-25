#include "ui_lobby.h"

#include <stdio.h>
#include <string.h>

#include "multiplayer.h"
#include "newgame.h"
#include "options.h"
#include "render.h"
#include "render_lobby.h"
#include "save_list.h"
#include "turns.h"
#include "ui.h"

_Static_assert(NET_WLAN == 0 && NET_LOCAL == 1, "options.txt assumes NET_WLAN=0, NET_LOCAL=1");

typedef enum {
    LOBBY_SUB_MAIN = 0,     // Choose, Join, Lobby, Starting, or Failed from mp_state()
    LOBBY_SUB_NATIONS,      // Shared nation picker inside MP_LOBBY
    LOBBY_SUB_SAVES,        // Host saved game picker inside MP_LOBBY
    LOBBY_SUB_CONFIRM_LEAVE // Host leave prompt when guests are connected
} LobbySub;

static LobbySub     s_sub = LOBBY_SUB_MAIN;
static int          s_choose_sel = 0; // 0: Host, 1: Join, 2: Network
static char         s_choose_err[64] = "";

static NetHost      s_hosts[LOBBY_MAX_HOSTS];
static int          s_host_count = 0;
static int          s_join_sel = 0;
static int          s_join_scroll = 0;
static char         s_addr_err[64] = "";
static char         s_last_ip[16] = "192.168.0.";

static int          s_host_tab = LOBBY_TAB_GAME;
static int          s_host_row = 0;
static int          s_guest_row = 1; // Ready is highlighted first for a guest
static bool         s_was_lobby = false;
static bool         s_need_push_rules = false;

static NationPicker s_nation_picker = { 0, 0 };
static const SaveFile *s_files = NULL;
static int          s_file_count = 0;
static int          s_save_scroll = 0;

static MpNetwork current_network(void)
{
    return g_options.mp_network == NET_LOCAL ? NET_LOCAL : NET_WLAN;
}

static void toggle_network(void)
{
    g_options.mp_network = (current_network() == NET_WLAN) ? NET_LOCAL : NET_WLAN;
    options_save();
    s_choose_err[0] = '\0';
}

static int count_taken_seats(const MpLobby *lobby)
{
    int n = 0;
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken) n++;
    }
    return n;
}

static int count_guests(const MpLobby *lobby)
{
    int n = 0;
    for (int i = 1; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken) n++;
    }
    return n;
}

static int my_nation_in(const MpLobby *lobby)
{
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken && lobby->seats[i].me) {
            return lobby->seats[i].nation;
        }
    }
    return 0;
}

static bool my_ready_in(const MpLobby *lobby)
{
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken && lobby->seats[i].me) {
            return lobby->seats[i].ready;
        }
    }
    return false;
}

static bool lobby_nation_taken_cb(int nation, void *ctx)
{
    (void)ctx;
    if (nation <= 0 || mp_state() != MP_LOBBY) {
        return false;
    }
    const MpLobby *lobby = mp_lobby();
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken && !lobby->seats[i].me && lobby->seats[i].nation == nation) {
            return true;
        }
    }
    return false;
}

bool lobby_valid_ip(const char *ip)
{
    if (!ip || !ip[0]) {
        return false;
    }
    int octets[4] = { 0, 0, 0, 0 };
    const char *p = ip;
    for (int i = 0; i < 4; i++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        if (*p == '0' && p[1] >= '0' && p[1] <= '9') {
            return false; // no leading zeros
        }
        int val = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            val = val * 10 + (*p - '0');
            digits++;
            if (digits > 3 || val > 255) {
                return false;
            }
            p++;
        }
        octets[i] = val;
        if (i < 3) {
            if (*p != '.') return false;
            p++;
        }
    }
    if (*p != '\0') {
        return false;
    }
    if (octets[0] == 0 && octets[1] == 0 && octets[2] == 0 && octets[3] == 0) {
        return false;
    }
    if (octets[0] == 255 && octets[1] == 255 && octets[2] == 255 && octets[3] == 255) {
        return false;
    }
    return true;
}

bool lobby_join_ip(const char *ip)
{
    if (!lobby_valid_ip(ip)) {
        snprintf(s_addr_err, sizeof(s_addr_err), "Invalid address. Use e.g. 192.168.0.5.");
        return false;
    }
    snprintf(s_last_ip, sizeof(s_last_ip), "%s", ip);
    s_addr_err[0] = '\0';
    if (!mp_join_address(ip)) {
        if (mp_state() != MP_FAILED) {
            snprintf(s_addr_err, sizeof(s_addr_err), "Could not join that address.");
        }
        return false;
    }
    return true;
}

#ifdef __3DS__
static bool ask_ip_swkbd(char *out, size_t outsz)
{
    static SwkbdState kb;
    swkbdInit(&kb, SWKBD_TYPE_NUMPAD, 2, 15);
    swkbdSetNumpadKeys(&kb, '.', 0);
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    swkbdSetInitialText(&kb, s_last_ip);
    swkbdSetHintText(&kb, "Host IP (e.g. 192.168.0.5)");
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, "Cancel", false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "Join", true);
    return swkbdInputText(&kb, out, outsz) == SWKBD_BUTTON_RIGHT;
}
#endif

static void open_address_input(void)
{
#ifdef __3DS__
    char buf[16];
    snprintf(buf, sizeof(buf), "%s", s_last_ip);
    if (ask_ip_swkbd(buf, sizeof(buf))) {
        lobby_join_ip(buf);
    }
#else
    snprintf(s_addr_err, sizeof(s_addr_err), "Address input needs the 3DS keyboard.");
#endif
}

static void refresh_hosts(void)
{
    int n = mp_hosts(s_hosts, LOBBY_MAX_HOSTS);
    if (n < 0) n = 0;
    if (n > LOBBY_MAX_HOSTS) n = LOBBY_MAX_HOSTS;
    s_host_count = n;

    int max_sel = (current_network() == NET_WLAN) ? n : (n > 0 ? n - 1 : 0);
    if (s_join_sel < 0) s_join_sel = 0;
    if (s_join_sel > max_sel) s_join_sel = max_sel;

    if (s_join_sel < s_host_count) {
        if (s_join_sel < s_join_scroll) s_join_scroll = s_join_sel;
        if (s_join_sel >= s_join_scroll + LOBBY_JOIN_ROWS) {
            s_join_scroll = s_join_sel - LOBBY_JOIN_ROWS + 1;
        }
    }
    s_join_scroll = clamp_scroll(s_join_scroll, s_host_count, LOBBY_JOIN_ROWS);
}

static int host_row_count(int tab)
{
    return tab == LOBBY_TAB_RULES ? LOBBY_RULE_COUNT : LOBBY_GAME_COUNT;
}

static void clamp_host_cursor(void)
{
    if (s_host_tab != LOBBY_TAB_RULES) s_host_tab = LOBBY_TAB_GAME;
    int max_row = host_row_count(s_host_tab); // index max_row is Start
    if (s_host_row < 0) s_host_row = 0;
    if (s_host_row > max_row) s_host_row = max_row;
}

static void sync_rules_to_options(const TurnRules *rules)
{
    g_options.mp_turns = rules->alternate ? 1 : 0;
    g_options.mp_limit_s = rules->limit_s;
    g_options.mp_wait_s = rules->wait_s;
    options_save();
}

static void load_rules_from_options(TurnRules *rules)
{
    rules->alternate = g_options.mp_turns != 0;
    rules->limit_s = g_options.mp_limit_s;
    rules->wait_s = g_options.mp_wait_s;
    turn_rules_check(rules);
}

static void sync_lobby_entry(MpState st)
{
    if (st == MP_LOBBY) {
        if (!s_was_lobby) {
            s_was_lobby = true;
            s_sub = LOBBY_SUB_MAIN;
            s_host_tab = LOBBY_TAB_GAME;
            s_host_row = 0;
            s_guest_row = 1;
            const MpLobby *lobby = mp_lobby();
            if (lobby->host && s_need_push_rules) {
                NewGameConfig game = lobby->game;
                TurnRules rules = lobby->rules;
                load_rules_from_options(&rules);
                mp_set_game(&game, &rules);
                s_need_push_rules = false;
            }
        }
    } else {
        s_was_lobby = false;
        s_sub = LOBBY_SUB_MAIN;
    }
}

void lobby_reset(void)
{
    s_sub = LOBBY_SUB_MAIN;
    s_choose_sel = 0;
    s_choose_err[0] = '\0';
    s_host_count = 0;
    s_join_sel = 0;
    s_join_scroll = 0;
    s_addr_err[0] = '\0';
    s_host_tab = LOBBY_TAB_GAME;
    s_host_row = 0;
    s_guest_row = 1;
    s_was_lobby = false;
    s_need_push_rules = false;
    s_files = NULL;
    s_file_count = 0;
    s_save_scroll = 0;
}

void lobby_open(void)
{
    s_sub = LOBBY_SUB_MAIN;
    s_choose_err[0] = '\0';
    s_addr_err[0] = '\0';
    s_join_sel = 0;
    s_join_scroll = 0;
    sync_lobby_entry(mp_state());
}

static void start_host(void)
{
    s_choose_err[0] = '\0';
    s_need_push_rules = true;
    if (!mp_host(current_network())) {
        s_need_push_rules = false;
        if (mp_state() != MP_FAILED) {
            snprintf(s_choose_err, sizeof(s_choose_err), "Could not open a lobby.");
        }
    }
}

static void start_search(void)
{
    s_choose_err[0] = '\0';
    s_addr_err[0] = '\0';
    s_host_count = 0;
    s_join_sel = 0;
    s_join_scroll = 0;
    if (!mp_search(current_network())) {
        if (mp_state() != MP_FAILED) {
            snprintf(s_choose_err, sizeof(s_choose_err), "Could not search for hosts.");
        }
    }
}

static void request_leave(const MpLobby *lobby)
{
    if (lobby->host && count_guests(lobby) > 0) {
        s_sub = LOBBY_SUB_CONFIRM_LEAVE;
    } else {
        mp_leave();
        s_sub = LOBBY_SUB_MAIN;
    }
}

static void open_save_picker(void)
{
    save_list_start();
    s_files = NULL;
    s_file_count = 0;
    s_save_scroll = 0;
    s_sub = LOBBY_SUB_SAVES;
}

static void host_step_game(const MpLobby *lobby, int row, int delta)
{
    if (lobby->save[0] != '\0') {
        return; // new-game settings are disabled while a save is chosen
    }
    static const NewGameRow MAP[LOBBY_GAME_COUNT] = {
        NEWGAME_ROW_NATION,
        NEWGAME_ROW_OPPONENTS,
        NEWGAME_ROW_DIFFICULTY,
        NEWGAME_ROW_MAP_SIZE,
        NEWGAME_ROW_LAND,
    };
    if (row < LOBBY_GAME_OPPONENTS || row >= LOBBY_GAME_COUNT) {
        return;
    }
    NewGameConfig game = lobby->game;
    TurnRules rules = lobby->rules;
    game.humans = count_taken_seats(lobby);
    if (game.humans < 1) game.humans = 1;
    newgame_step_row(&game, MAP[row], delta);
    mp_set_game(&game, &rules);
}

static void host_step_rule(const MpLobby *lobby, int row, int delta)
{
    if (row < TURN_ROW_ORDER || row >= TURN_ROW_COUNT) {
        return;
    }
    if (row == TURN_ROW_WAIT && lobby->rules.alternate) {
        return;
    }
    NewGameConfig game = lobby->game;
    TurnRules rules = lobby->rules;
    turn_step_row(&rules, (TurnRow)row, delta);
    sync_rules_to_options(&rules);
    mp_set_game(&game, &rules);
}

static void host_activate_start(void)
{
    if (mp_can_start()) {
        save_list_wait();
        mp_start();
    }
}

// --- Input per state ---------------------------------------------------------

static int input_choose(u32 kDown, u32 kHeld)
{
    if (kDown & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (t.py >= PANEL_FOOTER_Y) {
            return -1;
        }
        if (t.px >= LOBBY_CHOOSE_X && t.px < LOBBY_CHOOSE_X + LOBBY_CHOOSE_W) {
            if (t.py >= LOBBY_CHOOSE_HOST_Y && t.py < LOBBY_CHOOSE_HOST_Y + LOBBY_CHOOSE_H) {
                s_choose_sel = 0;
                start_host();
            } else if (t.py >= LOBBY_CHOOSE_JOIN_Y && t.py < LOBBY_CHOOSE_JOIN_Y + LOBBY_CHOOSE_H) {
                s_choose_sel = 1;
                start_search();
            } else if (t.py >= LOBBY_CHOOSE_NET_Y && t.py < LOBBY_CHOOSE_NET_Y + LOBBY_CHOOSE_H) {
                s_choose_sel = 2;
                toggle_network();
            }
        }
        return 0;
    }
    (void)kHeld;
    if (kDown & KEY_DUP)   s_choose_sel = (s_choose_sel + 2) % 3;
    if (kDown & KEY_DDOWN) s_choose_sel = (s_choose_sel + 1) % 3;
    if (s_choose_sel == 2 && (kDown & (KEY_DLEFT | KEY_DRIGHT))) {
        toggle_network();
    }
    if (kDown & (KEY_A | KEY_X)) {
        if (s_choose_sel == 0) start_host();
        else if (s_choose_sel == 1) start_search();
        else toggle_network();
    }
    if (kDown & KEY_B) {
        return -1;
    }
    return 0;
}

static void input_join(u32 kDown, bool joining)
{
    if (!joining) {
        refresh_hosts();
    }
    if (kDown & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (t.py >= PANEL_FOOTER_Y) {
            mp_leave();
            return;
        }
        if (joining) {
            return;
        }
        if (current_network() == NET_WLAN
            && t.px >= LOBBY_JOIN_ADDR_X && t.px < LOBBY_JOIN_ADDR_X + LOBBY_JOIN_ADDR_W
            && t.py >= LOBBY_JOIN_ADDR_Y && t.py < LOBBY_JOIN_ADDR_Y + LOBBY_JOIN_ADDR_H) {
            s_join_sel = s_host_count;
            open_address_input();
            return;
        }
        int rel_y = t.py - LOBBY_JOIN_LIST_Y;
        if (rel_y >= 0 && rel_y < LOBBY_JOIN_ROW_H * LOBBY_JOIN_ROWS) {
            int idx = s_join_scroll + rel_y / LOBBY_JOIN_ROW_H;
            if (idx >= 0 && idx < s_host_count) {
                s_join_sel = idx;
                if (s_hosts[idx].same_build) {
                    s_addr_err[0] = '\0';
                    mp_join(&s_hosts[idx]);
                }
            }
        }
        return;
    }
    if (kDown & KEY_B) {
        mp_leave();
        return;
    }
    if (joining) {
        return;
    }
    int total_items = s_host_count + (current_network() == NET_WLAN ? 1 : 0);
    if (total_items > 0) {
        if (kDown & KEY_DUP)   s_join_sel--;
        if (kDown & KEY_DDOWN) s_join_sel++;
        if (kDown & KEY_L)     s_join_sel -= LOBBY_JOIN_ROWS;
        if (kDown & KEY_R)     s_join_sel += LOBBY_JOIN_ROWS;
        if (s_join_sel < 0) s_join_sel = 0;
        if (s_join_sel >= total_items) s_join_sel = total_items - 1;
        if (s_join_sel < s_host_count) {
            if (s_join_sel < s_join_scroll) s_join_scroll = s_join_sel;
            if (s_join_sel >= s_join_scroll + LOBBY_JOIN_ROWS) {
                s_join_scroll = s_join_sel - LOBBY_JOIN_ROWS + 1;
            }
        }
        s_join_scroll = clamp_scroll(s_join_scroll, s_host_count, LOBBY_JOIN_ROWS);
    }
    if (kDown & (KEY_A | KEY_X)) {
        if (current_network() == NET_WLAN && s_join_sel == s_host_count) {
            open_address_input();
        } else if (s_join_sel >= 0 && s_join_sel < s_host_count && s_hosts[s_join_sel].same_build) {
            s_addr_err[0] = '\0';
            mp_join(&s_hosts[s_join_sel]);
        }
    }
}

static void input_host(const MpLobby *lobby, u32 kDown)
{
    clamp_host_cursor();
    int count = host_row_count(s_host_tab);

    if (kDown & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (t.py >= PANEL_FOOTER_Y) {
            request_leave(lobby);
            return;
        }
        if (t.py >= LOBBY_TAB_Y && t.py < LOBBY_TAB_Y + LOBBY_TAB_H) {
            if (t.px >= LOBBY_TAB_GAME_X && t.px < LOBBY_TAB_GAME_X + LOBBY_TAB_W) {
                s_host_tab = LOBBY_TAB_GAME;
                s_host_row = 0;
            } else if (t.px >= LOBBY_TAB_RULES_X && t.px < LOBBY_TAB_RULES_X + LOBBY_TAB_W) {
                s_host_tab = LOBBY_TAB_RULES;
                s_host_row = 0;
            }
            return;
        }
        if (t.px >= LOBBY_START_X && t.px < LOBBY_START_X + LOBBY_START_W
            && t.py >= LOBBY_START_Y && t.py < LOBBY_START_Y + LOBBY_START_H) {
            s_host_row = count;
            host_activate_start();
            return;
        }
        int row_h = (s_host_tab == LOBBY_TAB_RULES) ? LOBBY_HOST_RULE_ROW_H : LOBBY_HOST_GAME_ROW_H;
        int rel_y = t.py - LOBBY_HOST_LIST_Y;
        if (rel_y >= 0 && rel_y < row_h * count) {
            int row = rel_y / row_h;
            s_host_row = row;
            if (s_host_tab == LOBBY_TAB_GAME) {
                if (row == LOBBY_GAME_NATION) {
                    nation_picker_open(&s_nation_picker, my_nation_in(lobby));
                    s_sub = LOBBY_SUB_NATIONS;
                } else {
                    host_step_game(lobby, row, +1);
                }
            } else {
                if (row == LOBBY_RULE_SAVE) {
                    open_save_picker();
                } else {
                    host_step_rule(lobby, row, +1);
                }
            }
        }
        return;
    }

    if (kDown & KEY_B) {
        request_leave(lobby);
        return;
    }
    if (kDown & (KEY_L | KEY_R)) {
        s_host_tab = (s_host_tab == LOBBY_TAB_GAME) ? LOBBY_TAB_RULES : LOBBY_TAB_GAME;
        s_host_row = 0;
        return;
    }
    if (kDown & KEY_DUP) {
        s_host_row = (s_host_row + count) % (count + 1);
    }
    if (kDown & KEY_DDOWN) {
        s_host_row = (s_host_row + 1) % (count + 1);
    }
    if (s_host_row == count) {
        if (kDown & KEY_A) {
            host_activate_start();
        }
        return;
    }
    if (s_host_tab == LOBBY_TAB_GAME) {
        if (s_host_row == LOBBY_GAME_NATION) {
            if (kDown & (KEY_A | KEY_X | KEY_DLEFT | KEY_DRIGHT)) {
                nation_picker_open(&s_nation_picker, my_nation_in(lobby));
                s_sub = LOBBY_SUB_NATIONS;
            }
        } else {
            if (kDown & KEY_DLEFT)  host_step_game(lobby, s_host_row, -1);
            if (kDown & (KEY_DRIGHT | KEY_A | KEY_X)) host_step_game(lobby, s_host_row, +1);
        }
    } else {
        if (s_host_row == LOBBY_RULE_SAVE) {
            if (kDown & (KEY_A | KEY_X | KEY_DLEFT | KEY_DRIGHT)) {
                open_save_picker();
            }
        } else {
            if (kDown & KEY_DLEFT)  host_step_rule(lobby, s_host_row, -1);
            if (kDown & (KEY_DRIGHT | KEY_A | KEY_X)) host_step_rule(lobby, s_host_row, +1);
        }
    }
}

static void input_guest(const MpLobby *lobby, u32 kDown)
{
    if (kDown & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (t.py >= PANEL_FOOTER_Y) {
            request_leave(lobby);
            return;
        }
        if (t.px >= LOBBY_GUEST_X && t.px < LOBBY_GUEST_X + LOBBY_GUEST_W) {
            if (t.py >= LOBBY_GUEST_NATION_Y && t.py < LOBBY_GUEST_NATION_Y + LOBBY_GUEST_NATION_H) {
                s_guest_row = 0;
                nation_picker_open(&s_nation_picker, my_nation_in(lobby));
                s_sub = LOBBY_SUB_NATIONS;
            } else if (t.py >= LOBBY_GUEST_READY_Y && t.py < LOBBY_GUEST_READY_Y + LOBBY_GUEST_READY_H) {
                s_guest_row = 1;
                mp_set_ready(!my_ready_in(lobby));
            }
        }
        return;
    }
    if (kDown & KEY_B) {
        request_leave(lobby);
        return;
    }
    if (kDown & (KEY_DUP | KEY_DDOWN)) {
        s_guest_row = 1 - s_guest_row;
    }
    if (kDown & KEY_X) {
        s_guest_row = 0;
        nation_picker_open(&s_nation_picker, my_nation_in(lobby));
        s_sub = LOBBY_SUB_NATIONS;
        return;
    }
    if (kDown & KEY_A) {
        if (s_guest_row == 0) {
            nation_picker_open(&s_nation_picker, my_nation_in(lobby));
            s_sub = LOBBY_SUB_NATIONS;
        } else {
            mp_set_ready(!my_ready_in(lobby));
        }
    }
}

static void input_saves(u32 kDown)
{
    if (!s_files) {
        s_files = save_list_get(&s_file_count);
    }
    int total = 1 + (s_files ? s_file_count : 0);
    if (kDown & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (t.py >= PANEL_FOOTER_Y) {
            s_sub = LOBBY_SUB_MAIN;
            return;
        }
        int row = hit_test_scroll_list(t.py, s_save_scroll, total);
        if (row == 0) {
            mp_set_save("");
            s_sub = LOBBY_SUB_MAIN;
        } else if (row > 0 && s_files) {
            mp_set_save(s_files[row - 1].filename);
            s_sub = LOBBY_SUB_MAIN;
        }
        return;
    }
    if (kDown & KEY_DUP)   s_save_scroll--;
    if (kDown & KEY_DDOWN) s_save_scroll++;
    if (kDown & KEY_L)     s_save_scroll -= PANEL_ROWS_VISIBLE;
    if (kDown & KEY_R)     s_save_scroll += PANEL_ROWS_VISIBLE;
    s_save_scroll = clamp_scroll(s_save_scroll, total, PANEL_ROWS_VISIBLE);
    if (kDown & KEY_B) {
        s_sub = LOBBY_SUB_MAIN;
    }
}

static void input_confirm_leave(u32 kDown)
{
    if (kDown & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (t.py >= PANEL_FOOTER_Y) {
            s_sub = LOBBY_SUB_MAIN;
            return;
        }
        if (t.py >= DIPLO_YESNO_Y && t.py < DIPLO_YESNO_Y + DIPLO_YESNO_H) {
            if (t.px >= DIPLO_YES_X && t.px < DIPLO_YES_X + DIPLO_YESNO_W) {
                mp_leave();
                s_sub = LOBBY_SUB_MAIN;
            } else if (t.px >= DIPLO_NO_X && t.px < DIPLO_NO_X + DIPLO_YESNO_W) {
                s_sub = LOBBY_SUB_MAIN;
            }
        }
        return;
    }
    if (kDown & KEY_A) {
        mp_leave();
        s_sub = LOBBY_SUB_MAIN;
    } else if (kDown & KEY_B) {
        s_sub = LOBBY_SUB_MAIN;
    }
}

int lobby_input(u32 kDown, u32 kHeld)
{
    MpState st = mp_state();
    sync_lobby_entry(st);

    if (st == MP_PLAYING) {
        save_list_wait();
        return 1;
    }
    if (st == MP_FAILED) {
        if (kDown & KEY_TOUCH) {
            touchPosition t;
            hidTouchRead(&t);
            if (t.px >= LOBBY_ERR_BTN_X && t.px < LOBBY_ERR_BTN_X + LOBBY_ERR_BTN_W
                && t.py >= LOBBY_ERR_BTN_Y && t.py < LOBBY_ERR_BTN_Y + LOBBY_ERR_BTN_H) {
                mp_leave();
            }
        } else if (kDown & (KEY_A | KEY_B)) {
            mp_leave();
        }
        return 0;
    }
    if (st == MP_STARTING) {
        if (kDown & KEY_TOUCH) {
            touchPosition t;
            hidTouchRead(&t);
            if (t.py >= PANEL_FOOTER_Y) {
                mp_leave();
            }
        } else if (kDown & KEY_B) {
            mp_leave();
        }
        return 0;
    }
    if (st == MP_OFF) {
        return input_choose(kDown, kHeld);
    }
    if (st == MP_SEARCHING || st == MP_JOINING) {
        input_join(kDown, st == MP_JOINING);
        return 0;
    }

    // MP_LOBBY
    const MpLobby *lobby = mp_lobby();
    if (s_sub == LOBBY_SUB_NATIONS) {
        int nation = 0;
        int res = 0;
        if (kDown & KEY_TOUCH) {
            touchPosition t;
            hidTouchRead(&t);
            res = nation_picker_touch(&s_nation_picker, t.py, lobby_nation_taken_cb, NULL, &nation);
        } else {
            res = nation_picker_keys(&s_nation_picker, kDown, lobby_nation_taken_cb, NULL, &nation);
        }
        if (res == 1) {
            mp_set_nation(nation);
            s_sub = LOBBY_SUB_MAIN;
        } else if (res < 0) {
            s_sub = LOBBY_SUB_MAIN;
        }
        return 0;
    }
    if (s_sub == LOBBY_SUB_SAVES && lobby->host) {
        input_saves(kDown);
        return 0;
    }
    if (s_sub == LOBBY_SUB_CONFIRM_LEAVE) {
        input_confirm_leave(kDown);
        return 0;
    }
    if (lobby->host) {
        input_host(lobby, kDown);
    } else {
        input_guest(lobby, kDown);
    }
    return 0;
}

void lobby_draw_top(void)
{
    MpState st = mp_state();
    sync_lobby_entry(st);

    if (st == MP_FAILED) {
        render_lobby_failed_top(mp_error());
    } else if (st == MP_STARTING) {
        render_lobby_starting_top(mp_lobby());
    } else if (st == MP_OFF) {
        render_lobby_choose_top(current_network(), s_choose_sel, s_choose_err);
    } else if (st == MP_SEARCHING || st == MP_JOINING) {
        if (st == MP_SEARCHING) {
            refresh_hosts();
        }
        render_lobby_join_top(current_network(), s_hosts, s_host_count,
                              s_join_sel, st == MP_JOINING, s_addr_err);
    } else {
        const MpLobby *lobby = mp_lobby();
        render_lobby_top(lobby, mp_can_start());
    }
}

void lobby_draw_bottom(void)
{
    MpState st = mp_state();
    sync_lobby_entry(st);

    if (st == MP_FAILED) {
        render_lobby_failed(mp_error());
    } else if (st == MP_STARTING) {
        render_lobby_starting();
    } else if (st == MP_OFF) {
        render_lobby_choose(current_network(), s_choose_sel, s_choose_err);
    } else if (st == MP_SEARCHING || st == MP_JOINING) {
        if (st == MP_SEARCHING) {
            refresh_hosts();
        }
        render_lobby_join(current_network(), s_hosts, s_host_count,
                          s_join_sel, s_join_scroll, st == MP_JOINING, s_addr_err);
    } else {
        const MpLobby *lobby = mp_lobby();
        if (s_sub == LOBBY_SUB_NATIONS) {
            render_nation_picker_ex("Choose Nation", lobby_nation_taken_cb, NULL,
                                    s_nation_picker.sel, s_nation_picker.scroll,
                                    newgame_nation_count() + 1);
        } else if (s_sub == LOBBY_SUB_SAVES && lobby->host) {
            render_lobby_saves(s_files, s_files ? s_file_count : -1, s_save_scroll, lobby->save);
        } else if (s_sub == LOBBY_SUB_CONFIRM_LEAVE) {
            render_lobby_confirm_leave(count_guests(lobby));
        } else if (lobby->host) {
            clamp_host_cursor();
            render_lobby_host(lobby, s_host_tab, s_host_row, mp_can_start());
        } else {
            render_lobby_guest(lobby, s_guest_row);
        }
    }
}
