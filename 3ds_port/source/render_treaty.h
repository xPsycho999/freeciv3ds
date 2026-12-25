#ifndef RENDER_TREATY_H
#define RENDER_TREATY_H

#include <citro2d.h>
#include "game_loop.h"

// Diplomacy stages (one UI_DIPLOMACY mode, five internal stages).
#define TREATY_STAGE_PLAYERS  1
#define TREATY_STAGE_TREATY   2
#define TREATY_STAGE_QUESTION 3
#define TREATY_STAGE_ADD      4
#define TREATY_STAGE_GOLD     5

// Stage 1: player picker (7 rows x 24 px = 168 px, y=36..203).
#define TREATY_PLAYER_LIST_Y  36
#define TREATY_PLAYER_ROWS    7
#define TREATY_ROW_H          24

// Stage 2: treaty editor.
// Header cancel-pact button reuses DIPLO_CANCEL_BTN_* from render.h.
#define TREATY_PACT_Y         33
#define TREATY_PACT_H         24
#define TREATY_ADD_BTN_Y      61
#define TREATY_ADD_BTN_H      24
#define TREATY_ADD_SELF_X     4
#define TREATY_ADD_OTHER_X    162
#define TREATY_ADD_BTN_W      154
#define TREATY_CLAUSE_Y       89
#define TREATY_CLAUSE_ROWS    5
#define TREATY_SCROLL_BTN_X   292
#define TREATY_SCROLL_BTN_W   24

// Stage 4: add clause picker (6 rows x 24 px = 144 px, y=48..191).
#define TREATY_OPT_Y          48
#define TREATY_OPT_ROWS       6
#define TREATY_OPT_ADD_X      4
#define TREATY_OPT_ADD_W      86
#define TREATY_OPT_UP_X       96
#define TREATY_OPT_DOWN_X     164
#define TREATY_OPT_NAV_W      62
#define TREATY_OPT_BACK_X     232
#define TREATY_OPT_BACK_W     84

// Stage 5: gold amount picker.
#define TREATY_GOLD_ROW1_Y    94
#define TREATY_GOLD_ROW2_Y    138
#define TREATY_GOLD_BTN_H     36
#define TREATY_GOLD_R1_X0     8
#define TREATY_GOLD_R1_W      73
#define TREATY_GOLD_R1_GAP    4
#define TREATY_GOLD_R2_X0     8
#define TREATY_GOLD_R2_W      98
#define TREATY_GOLD_R2_GAP    5
#define TREATY_GOLD_ADD_X     8
#define TREATY_GOLD_ADD_W     192
#define TREATY_GOLD_BACK_X    206
#define TREATY_GOLD_BACK_W    106

// Shared treaty panel snapshot for render_treaty_panel() and render_treaty_top().
typedef struct {
    int                 stage;
    const char         *counterpart_name;
    const PlayerOption *players;
    int                 player_count;
    int                 player_scroll;
    const DiploInfo    *diplo;
    const DiploState   *state;
    const TreatyOption *pacts;
    int                 pact_count;
    const int          *clause_order; // indices into diplo->clauses, grouped by giver
    int                 clause_scroll;
    ClauseGiver         add_giver;
    const TreatyOption *options;
    int                 option_count;
    int                 option_scroll;
    int                 option_sel;
    int                 gold_amount;
    int                 gold_max;
} TreatyView;

void render_treaty_top(const TreatyView *view);
void render_treaty_panel(const TreatyView *view);

#endif // RENDER_TREATY_H
