#include "ui_spaceship.h"

#include "game_loop.h"
#include "render.h"
#include "render_spaceship.h"
#include "ui.h"

// Frames in which the launch question ignores taps (matches QUESTION_DELAY in ui_panels.c).
#define SPACESHIP_QUESTION_DELAY 20

static SpaceshipInfo s_ship;
static int  s_players[SPACESHIP_MAX_PLAYERS];
static int  s_player_count = 0;
static int  s_player_idx = 0;
static int  s_player_id = -1;
static bool s_asking = false;
static int  s_question_wait = 0;

static void cycle_player(int delta)
{
    if (s_player_count <= 1) {
        return;
    }
    s_player_idx = (s_player_idx + delta + s_player_count) % s_player_count;
    s_player_id = s_players[s_player_idx];
    s_asking = false;
}

static int hit_test_yesno(int px, int py)
{
    if (py < DIPLO_YESNO_Y || py >= DIPLO_YESNO_Y + DIPLO_YESNO_H) {
        return 0;
    }
    if (px >= DIPLO_YES_X && px < DIPLO_YES_X + DIPLO_YESNO_W) return 1;
    if (px >= DIPLO_NO_X && px < DIPLO_NO_X + DIPLO_YESNO_W)   return -1;
    return 0;
}

void spaceship_open(void)
{
    s_player_idx = 0;
    s_player_id = -1;
    s_asking = false;
    s_question_wait = 0;
}

void spaceship_keys(u32 kDown)
{
    if (s_asking) {
        if (kDown & KEY_B) {
            s_asking = false;
        }
        return;
    }
    if (kDown & KEY_B) {
        open_panel(UI_SCORES);
    } else if (kDown & (KEY_DLEFT | KEY_L)) {
        cycle_player(-1);
    } else if (kDown & (KEY_DRIGHT | KEY_R)) {
        cycle_player(1);
    } else if ((kDown & KEY_X) && s_ship.is_self && s_ship.can_launch) {
        s_asking = true;
        s_question_wait = SPACESHIP_QUESTION_DELAY;
    }
}

void spaceship_touch(int px, int py)
{
    if (s_asking) {
        if (s_question_wait > 0) {
            return;
        }
        int hit = hit_test_yesno(px, py);
        if (hit == 1) {
            SpaceshipInfo fresh;
            get_spaceship(s_ship.player_id, &fresh);
            if (fresh.is_self && fresh.can_launch) {
                freeciv_request_spaceship_launch();
            }
            s_asking = false;
        } else if (hit == -1) {
            s_asking = false;
        }
        return;
    }

    if (py < PANEL_HEADER_H && s_player_count > 1) {
        if (px >= SPACESHIP_PREV_X && px < SPACESHIP_PREV_X + SPACESHIP_PREV_W) {
            cycle_player(-1);
        } else if (px >= SPACESHIP_NEXT_X && px < SPACESHIP_NEXT_X + SPACESHIP_NEXT_W) {
            cycle_player(1);
        }
        return;
    }

    if (py >= PANEL_FOOTER_Y) {
        if (px >= SPACESHIP_CLOSE_X) {
            open_panel(UI_SCORES);
        } else if (s_ship.is_self && s_ship.can_launch
                   && px >= SPACESHIP_LAUNCH_X && px < SPACESHIP_LAUNCH_X + SPACESHIP_LAUNCH_W) {
            s_asking = true;
            s_question_wait = SPACESHIP_QUESTION_DELAY;
        }
    }
}

void spaceship_refresh(void)
{
    if (s_question_wait > 0) {
        s_question_wait--;
    }
    s_player_count = get_spaceship_players(s_players, SPACESHIP_MAX_PLAYERS);
    if (s_player_count <= 0) {
        s_player_idx = 0;
        s_player_id = -1;
        s_asking = false;
        return;
    }
    int found = -1;
    if (s_player_id >= 0) {
        for (int i = 0; i < s_player_count; i++) {
            if (s_players[i] == s_player_id) {
                found = i;
                break;
            }
        }
    }
    s_player_idx = (found >= 0) ? found : 0;
    s_player_id = s_players[s_player_idx];
    get_spaceship(s_player_id, &s_ship);
    if (s_asking && (!s_ship.is_self || !s_ship.can_launch)) {
        s_asking = false;
    }
}

void spaceship_draw_top(void)
{
    render_spaceship_top(&s_ship, s_player_idx, s_player_count);
}

void spaceship_draw_bottom(void)
{
    render_spaceship_panel(&s_ship, s_player_idx, s_player_count, s_asking);
}
