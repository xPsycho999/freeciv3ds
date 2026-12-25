#include "ui_treaty.h"

#include <stdio.h>
#include <string.h>

#include "game_loop.h"
#include "render.h"
#include "render_treaty.h"
#include "ui.h"

#define MAX_DIPL_PLAYERS      32
#define TREATY_QUESTION_DELAY 20
#define TREATY_MAX_PACTS      4

static int          s_stage = TREATY_STAGE_PLAYERS;
static PlayerOption s_players[MAX_DIPL_PLAYERS];
static int          s_player_count = 0;
static int          s_other_id = -1;
static char         s_other_name[48] = "";
static DiploInfo    s_treaty;
static DiploState   s_state;
static TreatyOption s_pacts[TREATY_MAX_PACTS];
static int          s_pact_count = 0;
static int          s_clause_order[DIPLO_MAX_CLAUSES];
static int          s_clause_scroll = 0;
static int          s_question_to = -1;
static int          s_question_wait = 0;
static bool         s_meeting_seen = false;

// Stage 4 (Add clause list) and Stage 5 (Gold picker).
static ClauseGiver  s_add_giver = CLAUSE_FROM_SELF;
static TreatyOption s_options[MAX_TREATY_OPTIONS];
static int          s_option_count = 0;
static int          s_option_scroll = 0;
static int          s_option_sel = 0;
static int          s_gold_amount = 0;
static int          s_gold_max = 0;

static void close_panel(void)
{
    ui.mode = UI_MAP;
}

static void build_clause_order(void)
{
    // Group: pacts first, then what you give, then what they give.
    static const ClauseGiver ORDER[3] = {
        CLAUSE_FROM_BOTH, CLAUSE_FROM_SELF, CLAUSE_FROM_OTHER
    };
    int n = 0;
    for (int g = 0; g < 3; g++) {
        for (int i = 0; i < s_treaty.clause_count; i++) {
            if (s_treaty.clauses[i].giver == ORDER[g]) {
                s_clause_order[n++] = i;
            }
        }
    }
    // Safety fallback if a clause somehow carries another value.
    for (int i = 0; i < s_treaty.clause_count && n < DIPLO_MAX_CLAUSES; i++) {
        bool seen = false;
        for (int j = 0; j < n; j++) {
            if (s_clause_order[j] == i) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            s_clause_order[n++] = i;
        }
    }
}

static void clamp_option_sel(void)
{
    if (s_option_count <= 0) {
        s_option_sel = 0;
        s_option_scroll = 0;
        return;
    }
    if (s_option_sel < 0) s_option_sel = 0;
    if (s_option_sel >= s_option_count) s_option_sel = s_option_count - 1;
    if (s_option_sel < s_option_scroll) s_option_scroll = s_option_sel;
    if (s_option_sel >= s_option_scroll + TREATY_OPT_ROWS) {
        s_option_scroll = s_option_sel - TREATY_OPT_ROWS + 1;
    }
    s_option_scroll = clamp_scroll(s_option_scroll, s_option_count, TREATY_OPT_ROWS);
}

static void open_add_list(ClauseGiver giver)
{
    s_add_giver = giver;
    s_option_scroll = 0;
    s_option_sel = 0;
    s_option_count = get_treaty_options(s_other_id, giver, s_options, MAX_TREATY_OPTIONS);
    s_stage = TREATY_STAGE_ADD;
}

static void choose_option(int idx)
{
    if (idx < 0 || idx >= s_option_count) {
        return;
    }
    const TreatyOption *opt = &s_options[idx];
    if (!opt->selectable) {
        return;
    }
    if (opt->is_gold) {
        s_gold_max = opt->value > 0 ? opt->value : 0;
        s_gold_amount = s_gold_max < 50 ? s_gold_max : 50;
        s_stage = TREATY_STAGE_GOLD;
        return;
    }
    freeciv_request_diplomacy_add_clause(s_other_id, opt->giver, opt->type, opt->value);
    s_stage = TREATY_STAGE_TREATY;
}

static void adjust_gold(int delta)
{
    int next = s_gold_amount + delta;
    if (next < 0) next = 0;
    if (next > s_gold_max) next = s_gold_max;
    s_gold_amount = next;
}

static void confirm_gold(void)
{
    if (s_gold_amount <= 0 || s_gold_max <= 0) {
        return;
    }
    int val = s_gold_amount > s_gold_max ? s_gold_max : s_gold_amount;
    freeciv_request_diplomacy_add_clause(s_other_id, s_add_giver, DIPLO_CLAUSE_GOLD, val);
    s_stage = TREATY_STAGE_TREATY;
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

// B and Close. A treaty of two people stays if one of them has accepted: the other
// one answers on their turn. Cancel takes it back or refuses it.
static void leave_treaty(void)
{
    bool waits = s_state.human && s_treaty.clause_count > 0
                 && (s_treaty.accept_self || s_treaty.accept_other);
    if (!waits) {
        freeciv_request_diplomacy_cancel(s_other_id);
    }
    close_panel();
}

void treaty_open(void)
{
    s_stage = TREATY_STAGE_PLAYERS;
    s_clause_scroll = 0;
    s_option_scroll = 0;
    s_option_sel = 0;
    s_question_to = -1;
    s_question_wait = 0;
    s_meeting_seen = false;
    s_pact_count = 0;
    s_option_count = 0;
    s_gold_amount = 0;
    s_gold_max = 0;
}

void treaty_keys(u32 kDown)
{
    if (s_stage == TREATY_STAGE_QUESTION) {
        if (kDown & KEY_B) s_stage = TREATY_STAGE_TREATY;
        return;
    }
    if (s_stage == TREATY_STAGE_ADD) {
        if (kDown & KEY_DUP)   { s_option_sel--; clamp_option_sel(); }
        if (kDown & KEY_DDOWN) { s_option_sel++; clamp_option_sel(); }
        if (kDown & KEY_A)     { choose_option(s_option_sel); }
        if (kDown & KEY_B)     { s_stage = TREATY_STAGE_TREATY; }
        return;
    }
    if (s_stage == TREATY_STAGE_GOLD) {
        if (kDown & KEY_DLEFT)  adjust_gold(-10);
        if (kDown & KEY_DRIGHT) adjust_gold(10);
        if (kDown & KEY_DDOWN)  adjust_gold(-100);
        if (kDown & KEY_DUP)    adjust_gold(100);
        if (kDown & KEY_L)      s_gold_amount = 0;
        if (kDown & KEY_R)      s_gold_amount = s_gold_max;
        if (kDown & KEY_A)      confirm_gold();
        if (kDown & KEY_B)      s_stage = TREATY_STAGE_ADD;
        return;
    }
    if (s_stage == TREATY_STAGE_TREATY) {
        if (kDown & KEY_DUP)   s_clause_scroll--;
        if (kDown & KEY_DDOWN) s_clause_scroll++;
        if (kDown & KEY_B) leave_treaty();
        return;
    }
    // Stage 1: player picker.
    if (kDown & KEY_DUP)   ui.scroll--;
    if (kDown & KEY_DDOWN) ui.scroll++;
    if (kDown & KEY_B)     close_panel();
}

static void touch_players(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        if (s_player_count > TREATY_PLAYER_ROWS && px >= 6 && px < 66) {
            ui.scroll -= TREATY_PLAYER_ROWS;
        } else if (s_player_count > TREATY_PLAYER_ROWS && px >= 72 && px < 132) {
            ui.scroll += TREATY_PLAYER_ROWS;
        } else if (px >= DIPLO_FOOTER_SPLIT2) {
            close_panel();
        } else if (s_player_count <= TREATY_PLAYER_ROWS) {
            close_panel();
        }
        return;
    }
    int rel_y = py - TREATY_PLAYER_LIST_Y;
    if (rel_y >= 0 && rel_y < TREATY_PLAYER_ROWS * TREATY_ROW_H) {
        int row = ui.scroll + rel_y / TREATY_ROW_H;
        if (row >= 0 && row < s_player_count) {
            s_other_id = s_players[row].player_id;
            snprintf(s_other_name, sizeof(s_other_name), "%s", s_players[row].name);
            freeciv_request_diplomacy_init(s_other_id);
            s_stage = TREATY_STAGE_TREATY;
            s_clause_scroll = 0;
            s_meeting_seen = false;
        }
    }
}

static void touch_treaty(int px, int py)
{
    if (px >= DIPLO_CANCEL_BTN_X && px < DIPLO_CANCEL_BTN_X + DIPLO_CANCEL_BTN_W
        && py >= DIPLO_CANCEL_BTN_Y && py < DIPLO_CANCEL_BTN_Y + DIPLO_CANCEL_BTN_H) {
        if (s_state.cancel == CANCEL_ALLOWED) {
            s_question_to = s_state.cancel_state;
            s_question_wait = TREATY_QUESTION_DELAY;
            s_stage = TREATY_STAGE_QUESTION;
        }
        return;
    }
    if (py >= TREATY_PACT_Y && py < TREATY_PACT_Y + TREATY_PACT_H && s_pact_count > 0) {
        int gap = 4;
        int total_w = 312;
        int btn_w = (total_w - gap * (s_pact_count - 1)) / s_pact_count;
        for (int i = 0; i < s_pact_count; i++) {
            int bx = 4 + i * (btn_w + gap);
            if (px >= bx && px < bx + btn_w) {
                freeciv_request_diplomacy_add_clause(
                    s_other_id, CLAUSE_FROM_BOTH, s_pacts[i].type, s_pacts[i].value);
                return;
            }
        }
        return;
    }
    if (py >= TREATY_ADD_BTN_Y && py < TREATY_ADD_BTN_Y + TREATY_ADD_BTN_H) {
        if (px >= TREATY_ADD_SELF_X && px < TREATY_ADD_SELF_X + TREATY_ADD_BTN_W) {
            open_add_list(CLAUSE_FROM_SELF);
        } else if (px >= TREATY_ADD_OTHER_X && px < TREATY_ADD_OTHER_X + TREATY_ADD_BTN_W) {
            open_add_list(CLAUSE_FROM_OTHER);
        }
        return;
    }
    if (py >= PANEL_FOOTER_Y) {
        if (px < DIPLO_FOOTER_SPLIT1) {
            freeciv_request_diplomacy_accept(s_other_id);
            return;
        }
        if (px < DIPLO_FOOTER_SPLIT2) {
            freeciv_request_diplomacy_cancel(s_other_id);
            s_stage = TREATY_STAGE_PLAYERS;
            ui.scroll = 0;
        } else {
            leave_treaty();
        }
        return;
    }
    int rel_y = py - TREATY_CLAUSE_Y;
    if (rel_y >= 0 && rel_y < TREATY_CLAUSE_ROWS * TREATY_ROW_H) {
        if (s_treaty.clause_count > TREATY_CLAUSE_ROWS && px >= TREATY_SCROLL_BTN_X) {
            int mid = TREATY_CLAUSE_Y + (TREATY_CLAUSE_ROWS * TREATY_ROW_H) / 2;
            s_clause_scroll += (py < mid) ? -1 : 1;
            s_clause_scroll = clamp_scroll(s_clause_scroll, s_treaty.clause_count, TREATY_CLAUSE_ROWS);
            return;
        }
        int row = s_clause_scroll + rel_y / TREATY_ROW_H;
        if (row >= 0 && row < s_treaty.clause_count) {
            int idx = s_clause_order[row];
            const ClauseInfo *c = &s_treaty.clauses[idx];
            freeciv_request_diplomacy_remove_clause(s_other_id, c->giver, c->type, c->value);
        }
    }
}

static void touch_question(int px, int py)
{
    if (s_question_wait > 0) {
        return;
    }
    int hit = hit_test_yesno(px, py);
    if (hit < 0) {
        s_stage = TREATY_STAGE_TREATY;
    } else if (hit > 0) {
        get_diplo_state(s_other_id, &s_state);
        if (s_state.cancel == CANCEL_ALLOWED && s_state.cancel_state == s_question_to) {
            freeciv_request_diplomacy_cancel_pact(s_other_id);
            close_panel();
        } else {
            s_stage = TREATY_STAGE_TREATY;
        }
    }
}

static void touch_add(int px, int py)
{
    if (py >= PANEL_FOOTER_Y) {
        if (px >= TREATY_OPT_ADD_X && px < TREATY_OPT_ADD_X + TREATY_OPT_ADD_W) {
            choose_option(s_option_sel);
        } else if (s_option_count > TREATY_OPT_ROWS
                   && px >= TREATY_OPT_UP_X && px < TREATY_OPT_UP_X + TREATY_OPT_NAV_W) {
            s_option_scroll -= TREATY_OPT_ROWS;
            s_option_scroll = clamp_scroll(s_option_scroll, s_option_count, TREATY_OPT_ROWS);
            if (s_option_sel >= s_option_scroll + TREATY_OPT_ROWS) {
                s_option_sel = s_option_scroll + TREATY_OPT_ROWS - 1;
            }
        } else if (s_option_count > TREATY_OPT_ROWS
                   && px >= TREATY_OPT_DOWN_X && px < TREATY_OPT_DOWN_X + TREATY_OPT_NAV_W) {
            s_option_scroll += TREATY_OPT_ROWS;
            s_option_scroll = clamp_scroll(s_option_scroll, s_option_count, TREATY_OPT_ROWS);
            if (s_option_sel < s_option_scroll) {
                s_option_sel = s_option_scroll;
            }
        } else if (px >= TREATY_OPT_BACK_X) {
            s_stage = TREATY_STAGE_TREATY;
        }
        return;
    }
    int rel_y = py - TREATY_OPT_Y;
    if (rel_y >= 0 && rel_y < TREATY_OPT_ROWS * TREATY_ROW_H) {
        int row = s_option_scroll + rel_y / TREATY_ROW_H;
        if (row >= 0 && row < s_option_count) {
            s_option_sel = row;
            choose_option(row);
        }
    }
}

static void touch_gold(int px, int py)
{
    if (py >= TREATY_GOLD_ROW1_Y && py < TREATY_GOLD_ROW1_Y + TREATY_GOLD_BTN_H) {
        static const int DELTAS[4] = { -100, -10, 10, 100 };
        for (int i = 0; i < 4; i++) {
            int bx = TREATY_GOLD_R1_X0 + i * (TREATY_GOLD_R1_W + TREATY_GOLD_R1_GAP);
            if (px >= bx && px < bx + TREATY_GOLD_R1_W) {
                adjust_gold(DELTAS[i]);
                return;
            }
        }
        return;
    }
    if (py >= TREATY_GOLD_ROW2_Y && py < TREATY_GOLD_ROW2_Y + TREATY_GOLD_BTN_H) {
        for (int i = 0; i < 3; i++) {
            int bx = TREATY_GOLD_R2_X0 + i * (TREATY_GOLD_R2_W + TREATY_GOLD_R2_GAP);
            if (px >= bx && px < bx + TREATY_GOLD_R2_W) {
                if (i == 0) s_gold_amount = 0;
                else if (i == 1) s_gold_amount = s_gold_max / 2;
                else s_gold_amount = s_gold_max;
                return;
            }
        }
        return;
    }
    if (py >= PANEL_FOOTER_Y) {
        if (px >= TREATY_GOLD_ADD_X && px < TREATY_GOLD_ADD_X + TREATY_GOLD_ADD_W) {
            confirm_gold();
        } else if (px >= TREATY_GOLD_BACK_X) {
            s_stage = TREATY_STAGE_ADD;
        }
    }
}

void treaty_touch(int px, int py)
{
    switch (s_stage) {
    case TREATY_STAGE_PLAYERS:  touch_players(px, py);  break;
    case TREATY_STAGE_TREATY:   touch_treaty(px, py);   break;
    case TREATY_STAGE_QUESTION: touch_question(px, py); break;
    case TREATY_STAGE_ADD:      touch_add(px, py);      break;
    case TREATY_STAGE_GOLD:     touch_gold(px, py);     break;
    default: break;
    }
}

void treaty_refresh(void)
{
    if (s_stage == TREATY_STAGE_PLAYERS) {
        s_player_count = get_other_players(s_players, MAX_DIPL_PLAYERS);
        ui.scroll = clamp_scroll(ui.scroll, s_player_count, TREATY_PLAYER_ROWS);
        return;
    }
    if (s_question_wait > 0) {
        s_question_wait--;
    }
    get_diplo_info(s_other_id, &s_treaty);
    get_diplo_state(s_other_id, &s_state);
    if (s_stage == TREATY_STAGE_QUESTION) {
        if (s_state.cancel != CANCEL_ALLOWED || s_state.cancel_state != s_question_to) {
            s_stage = TREATY_STAGE_TREATY;
        }
        return;
    }
    if (s_treaty.active) {
        s_meeting_seen = true;
    } else if (s_meeting_seen) {
        close_panel();
        return;
    }
    build_clause_order();
    s_clause_scroll = clamp_scroll(s_clause_scroll, s_treaty.clause_count, TREATY_CLAUSE_ROWS);
    s_pact_count = get_treaty_options(s_other_id, CLAUSE_FROM_BOTH, s_pacts, TREATY_MAX_PACTS);
    if (s_stage == TREATY_STAGE_ADD || s_stage == TREATY_STAGE_GOLD) {
        s_option_count = get_treaty_options(s_other_id, s_add_giver, s_options, MAX_TREATY_OPTIONS);
        clamp_option_sel();
    }
    if (s_stage == TREATY_STAGE_GOLD) {
        int new_max = 0;
        for (int i = 0; i < s_option_count; i++) {
            if (s_options[i].selectable && s_options[i].is_gold) {
                new_max = s_options[i].value;
                break;
            }
        }
        s_gold_max = new_max;
        if (s_gold_amount > s_gold_max) s_gold_amount = s_gold_max;
    }
}

static TreatyView make_view(void)
{
    return (TreatyView){
        .stage = s_stage,
        .counterpart_name = s_other_name,
        .players = s_players,
        .player_count = s_player_count,
        .player_scroll = ui.scroll,
        .diplo = &s_treaty,
        .state = &s_state,
        .pacts = s_pacts,
        .pact_count = s_pact_count,
        .clause_order = s_clause_order,
        .clause_scroll = s_clause_scroll,
        .add_giver = s_add_giver,
        .options = s_options,
        .option_count = s_option_count,
        .option_scroll = s_option_scroll,
        .option_sel = s_option_sel,
        .gold_amount = s_gold_amount,
        .gold_max = s_gold_max,
    };
}

void treaty_draw_top(void)
{
    TreatyView view = make_view();
    render_treaty_top(&view);
}

void treaty_draw_bottom(void)
{
    TreatyView view = make_view();
    render_treaty_panel(&view);
}
