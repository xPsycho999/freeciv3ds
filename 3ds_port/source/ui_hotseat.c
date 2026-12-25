#include "ui_hotseat.h"

#include <string.h>

#include "fc3ds_server.h"
#include "game_loop.h"
#include "render.h"
#include "ui.h"

// A quick second press of A must not skip the screen.
#define HANDOFF_DELAY 30 // half a second

// Where each person left the map.
typedef struct {
    bool known;
    int  cam_x, cam_y, sel_x, sel_y, unit_id;
} Seat;

static Seat      s_seats[MAX_HUMANS];
static bool      s_several = false;  // more than one person, as of the last tick
static bool      s_ended = false;    // A was pressed
static int       s_turn = 0;         // the turn of the last tick
static int       s_player_id = -1;   // who has the console, -1 before the first screen
static int       s_number = 0;
static HumanInfo s_next;
static char      s_fallen[64] = "";
static int       s_wait = 0;
static bool      s_ready = false;    // the next person has confirmed

void hotseat_reset(void)
{
    memset(s_seats, 0, sizeof(s_seats));
    s_several = s_ended = s_ready = false;
    s_turn = s_number = s_wait = 0;
    s_player_id = -1;
}

bool hotseat_end_turn(void)
{
    s_ended = s_several;
    return s_several;
}

static Seat *seat_of(int number)
{
    return number >= 1 && number <= MAX_HUMANS ? &s_seats[number - 1] : NULL;
}

static void show_handoff(const HumanInfo *next)
{
    if (next->player_id == s_player_id) {
        return; // the only one left
    }
    Seat *seat = seat_of(s_number);
    if (seat) {
        *seat = (Seat){ true, ui.cam_x, ui.cam_y, ui.sel_x, ui.sel_y, ui.unit_id };
    }
    s_next = *next;
    get_fallen_humans(s_fallen, sizeof(s_fallen));
    s_wait = HANDOFF_DELAY;
    s_ready = false;
    ui.tap = TAP_SELECTS;
    open_panel(UI_HANDOFF);
}

void hotseat_tick(void)
{
    s_several = get_human_count() > 1;
    int turn = get_game_turn();
    if (!s_several || turn <= 0 || ui.mode == UI_HANDOFF || map_game_ended()) {
        s_ended = false;
        return;
    }
    HumanInfo next;
    if (turn != s_turn) {
        s_turn = turn;
        if (get_next_human(true, &next)) show_handoff(&next);
    } else if (s_ended) {
        if (get_next_human(false, &next)) {
            show_handoff(&next);
        } else {
            fc3ds_server_request_end_turn();
        }
    }
    s_ended = false; // also if it was pressed while the AI moved
}

void handoff_keys(u32 kDown)
{
    if (s_wait == 0 && (kDown & KEY_A)) s_ready = true;
}

void handoff_touch(int px, int py)
{
    if (s_wait == 0 && px >= HANDOFF_BTN_X && px < HANDOFF_BTN_X + HANDOFF_BTN_W
        && py >= HANDOFF_BTN_Y && py < HANDOFF_BTN_Y + HANDOFF_BTN_H) {
        s_ready = true;
    }
}

void handoff_refresh(void)
{
    if (s_wait > 0) s_wait--;
    if (!s_ready) {
        return;
    }
    s_ready = false;
    s_player_id = s_next.player_id;
    s_number = s_next.number;
    freeciv_set_human(s_player_id);
    render_forget_map();

    const Seat *seat = seat_of(s_number);
    bool known = seat && seat->known;
    ui.mode = UI_MAP;
    ui.unit_id = known ? seat->unit_id : -1;
    ui.sel_x = known ? seat->sel_x : -1;
    ui.sel_y = known ? seat->sel_y : -1;
    if (known) {
        ui.cam_x = seat->cam_x;
        ui.cam_y = seat->cam_y;
    }
    map_new_person(!known);
    map_ignore_touch(); // the tap on Ready
    map_refresh();      // the frame that follows must not show what the last person saw
}

void handoff_draw_top(void)
{
    render_handoff_top(&s_next, s_turn, s_fallen);
}

void handoff_draw_bottom(void)
{
    render_handoff_panel(&s_next, s_wait == 0);
}
