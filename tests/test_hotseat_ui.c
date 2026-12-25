// Tests who gets the console when, and that nobody sees the map of another person
// (ui_hotseat.c), with stand-ins for the engine and the map.
// scripts/check.sh builds and runs it.

#include <stdio.h>
#include <string.h>

#include "game_loop.h"
#include "render.h"
#include "ui.h"
#include "ui_hotseat.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

UiState ui;

// --- A game with up to four people; player ids are 10, 20... -------------------
static int  s_people, s_turn, s_pov, s_turns_ended;
static bool s_alive[4], s_over;
static int  s_forgets, s_refreshes, s_centered, s_set_calls;

int get_human_count(void) { return s_people; }
int get_game_turn(void) { return s_turn; }
bool map_game_ended(void) { return s_over; }
void get_fallen_humans(char *buf, size_t n) { buf[0] = '\0'; }
bool get_next_human(bool new_turn, HumanInfo *out)
{
    memset(out, 0, sizeof(*out));
    for (int i = new_turn ? 0 : s_pov / 10; i < s_people; i++) {
        if (s_alive[i]) {
            out->player_id = (i + 1) * 10;
            out->number = i + 1;
            return true;
        }
    }
    return false;
}
void freeciv_set_human(int player_id) { s_pov = player_id; s_set_calls++; s_forgets = s_refreshes = 0; }
void fc3ds_server_request_end_turn(void) { s_turns_ended++; }
void open_panel(UiMode mode) { ui.mode = mode; }
void render_forget_map(void) { s_forgets++; }
void map_new_person(bool center) { s_centered = center; }
void map_ignore_touch(void) {}
void map_refresh(void) { s_refreshes++; }
void render_handoff_top(const HumanInfo *next, int turn, const char *fallen) {}
void render_handoff_panel(const HumanInfo *next, bool enabled) {}

static void start(int people)
{
    hotseat_reset();
    memset(&ui, 0, sizeof(ui));
    s_people = people;
    s_turn = 1;
    s_pov = 10;
    s_turns_ended = s_set_calls = 0;
    s_over = false;
    for (int i = 0; i < 4; i++) s_alive[i] = true;
    hotseat_tick();
}

static void confirm(void)
{
    for (int i = 0; i < 40; i++) handoff_refresh();
    handoff_keys(KEY_A);
    handoff_refresh();
}

// A on the map, as map_shortcuts() does it.
static void end_turn(void)
{
    if (!hotseat_end_turn()) fc3ds_server_request_end_turn();
    hotseat_tick();
}

static void test_one_person(void)
{
    start(1);
    CHECK(ui.mode == UI_MAP, "one person gets a handoff");
    end_turn();
    CHECK(s_turns_ended == 1 && ui.mode == UI_MAP, "the turn does not end for one person");
    s_turn = 2;
    hotseat_tick();
    CHECK(ui.mode == UI_MAP && s_set_calls == 0, "a handoff on turn 2");
}

static void test_round(void)
{
    start(3);
    CHECK(ui.mode == UI_HANDOFF, "no handoff at the start");
    handoff_keys(KEY_A);
    handoff_refresh();
    CHECK(ui.mode == UI_HANDOFF && s_set_calls == 0, "a fast second press skips the screen");
    confirm();
    CHECK(ui.mode == UI_MAP && s_pov == 10 && s_centered, "the first person does not start");
    CHECK(s_forgets == 1 && s_refreshes == 1, "old map after the change: %d %d", s_forgets, s_refreshes);

    ui.cam_x = 111; ui.sel_x = 5; ui.unit_id = 77;
    end_turn();
    CHECK(ui.mode == UI_HANDOFF && s_turns_ended == 0 && s_pov == 10, "wrong step after the first person");
    confirm();
    CHECK(s_pov == 20 && s_centered && ui.unit_id == -1 && ui.sel_x == -1, "the second one starts with unit %d", ui.unit_id);
    ui.cam_x = 222; ui.unit_id = 88;
    end_turn();
    confirm();
    CHECK(s_pov == 30, "the third person is %d", s_pov);
    end_turn();
    CHECK(s_turns_ended == 1 && ui.mode == UI_MAP, "the last person does not end the turn");
    hotseat_end_turn(); // impatient, while the AI moves
    s_turn = 2;
    hotseat_tick();
    CHECK(ui.mode == UI_HANDOFF, "no handoff on the new turn");
    confirm();
    CHECK(s_pov == 10 && !s_centered && ui.cam_x == 111 && ui.unit_id == 77 && ui.sel_x == 5,
          "the first person comes back to camera %d, unit %d", ui.cam_x, ui.unit_id);
    hotseat_tick();
    CHECK(ui.mode == UI_MAP, "the press during the AI turn ended the next one");
    end_turn();
    confirm();
    CHECK(s_pov == 20 && ui.cam_x == 222 && ui.unit_id == 88, "the second person comes back to camera %d", ui.cam_x);
}

static void test_fallen(void)
{
    start(3);
    confirm();
    s_alive[1] = false;
    end_turn();
    confirm();
    CHECK(s_pov == 30, "after 10 comes %d, but 20 is out of the game", s_pov);
    end_turn();
    s_alive[0] = false; // in the AI turn
    s_turn = 2;
    hotseat_tick();
    CHECK(ui.mode == UI_MAP && s_pov == 30, "the only one left has to pass the console to himself");
    end_turn();
    CHECK(s_turns_ended == 2 && ui.mode == UI_MAP, "the only one left can't end the turn");
}

static void test_last_seat_falls(void)
{
    start(2);
    confirm();
    end_turn();
    confirm();
    end_turn();
    s_alive[1] = false;
    s_turn = 2;
    hotseat_tick();
    CHECK(ui.mode == UI_HANDOFF, "the console stays with the one who fell");
    confirm();
    CHECK(s_pov == 10, "the console is with %d", s_pov);
}

static void test_game_over(void)
{
    start(2);
    confirm();
    s_over = true;
    s_turn = 2;
    ui.mode = UI_SCORES;
    hotseat_tick();
    CHECK(ui.mode == UI_SCORES, "a handoff over the scores");
}

int main(void)
{
    test_one_person();
    test_round();
    test_fallen();
    test_last_seat_falls();
    test_game_over();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
