// Tests the treaty UI state machine (ui_treaty.c) with stubs for the engine
// and renderer. Covers all 5 stages: player picker, treaty editor, cancel
// question, Add clause list, and Gold amount picker.
// scripts/check.sh builds and runs it.

#include <stdio.h>
#include <string.h>

#include "game_loop.h"
#include "render.h"
#include "render_treaty.h"
#include "ui.h"
#include "ui_treaty.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

UiState ui;

// --- Stub state --------------------------------------------------------------
static PlayerOption s_players[8];
static int          s_player_n;
static DiploInfo    s_diplo;
static DiploState   s_state;
static TreatyOption s_opts_self[MAX_TREATY_OPTIONS];
static int          s_opts_self_n;
static TreatyOption s_opts_other[MAX_TREATY_OPTIONS];
static int          s_opts_other_n;
static TreatyOption s_opts_pacts[4];
static int          s_opts_pacts_n;

static int          s_init_calls, s_init_id;
static int          s_cancel_calls;
static int          s_accept_calls;
static int          s_cancel_pact_calls;
static int          s_add_calls, s_add_type, s_add_val;
static ClauseGiver  s_add_giver;
static int          s_rem_calls, s_rem_type, s_rem_val;
static ClauseGiver  s_rem_giver;

static TreatyView   s_last_view;
static bool         s_drew_panel, s_drew_top;
static int          s_last_order[DIPLO_MAX_CLAUSES];

// --- Game stubs --------------------------------------------------------------
int get_other_players(PlayerOption *out, int max)
{
    int n = s_player_n < max ? s_player_n : max;
    for (int i = 0; i < n; i++) out[i] = s_players[i];
    return n;
}
void get_diplo_info(int counterpart_id, DiploInfo *out)
{
    *out = s_diplo;
    out->counterpart_id = counterpart_id;
}
void get_diplo_state(int counterpart_id, DiploState *out)
{
    *out = s_state;
}
int get_treaty_options(int counterpart_id, ClauseGiver giver, TreatyOption *out, int max)
{
    const TreatyOption *src = s_opts_self;
    int src_n = s_opts_self_n;
    if (giver == CLAUSE_FROM_OTHER) { src = s_opts_other; src_n = s_opts_other_n; }
    if (giver == CLAUSE_FROM_BOTH)  { src = s_opts_pacts; src_n = s_opts_pacts_n; }
    int n = src_n < max ? src_n : max;
    for (int i = 0; i < n; i++) out[i] = src[i];
    return n;
}
void freeciv_request_diplomacy_init(int cid) { s_init_calls++; s_init_id = cid; }
void freeciv_request_diplomacy_cancel(int cid) { s_cancel_calls++; }
void freeciv_request_diplomacy_accept(int cid) { s_accept_calls++; }
void freeciv_request_diplomacy_cancel_pact(int cid) { s_cancel_pact_calls++; }
void freeciv_request_diplomacy_add_clause(int cid, ClauseGiver g, int t, int v)
{
    s_add_calls++; s_add_giver = g; s_add_type = t; s_add_val = v;
}
void freeciv_request_diplomacy_remove_clause(int cid, ClauseGiver g, int t, int v)
{
    s_rem_calls++; s_rem_giver = g; s_rem_type = t; s_rem_val = v;
}
// --- ui.h / render stubs -----------------------------------------------------
int clamp_scroll(int scroll, int n, int visible)
{
    int max = n > visible ? n - visible : 0;
    return scroll < 0 ? 0 : scroll > max ? max : scroll;
}
void render_treaty_top(const TreatyView *view)
{
    s_drew_top = true;
    s_last_view = *view;
}
void render_treaty_panel(const TreatyView *view)
{
    s_drew_panel = true;
    s_last_view = *view;
    if (view->clause_order && view->diplo) {
        for (int i = 0; i < view->diplo->clause_count; i++) {
            s_last_order[i] = view->clause_order[i];
        }
    }
}

// --- Helpers -----------------------------------------------------------------
static TreatyOption make_opt(ClauseGiver g, int type, int val, bool is_gold, bool sel, const char *text)
{
    TreatyOption o;
    memset(&o, 0, sizeof(o));
    o.giver = g;
    o.type = type;
    o.value = val;
    o.is_gold = is_gold;
    o.selectable = sel;
    snprintf(o.text, sizeof(o.text), "%s", text);
    return o;
}

static void reset(void)
{
    memset(&ui, 0, sizeof(ui));
    ui.mode = UI_DIPLOMACY;
    memset(&s_diplo, 0, sizeof(s_diplo));
    memset(&s_state, 0, sizeof(s_state));
    s_players[0] = (PlayerOption){ .player_id = 3, .diplstate = 1 };
    snprintf(s_players[0].name, sizeof(s_players[0].name), "Bismarck");
    s_player_n = 1;
    s_diplo.active = true;
    s_state.state = 1; // war
    s_state.cancel = CANCEL_NOT_POSSIBLE;
    s_state.cancel_state = 1;
    s_opts_self_n = s_opts_other_n = s_opts_pacts_n = 0;
    s_init_calls = s_cancel_calls = s_accept_calls = s_cancel_pact_calls = 0;
    s_add_calls = s_rem_calls = 0;
    s_drew_panel = s_drew_top = false;
    treaty_open();
}

static void step(void)
{
    treaty_refresh();
    s_drew_panel = s_drew_top = false;
    treaty_draw_top();
    treaty_draw_bottom();
}

static void tap(int px, int py)
{
    treaty_touch(px, py);
    step();
}

static void key(u32 k)
{
    treaty_keys(k);
    step();
}

static void open_meeting(void)
{
    step();
    CHECK(s_last_view.stage == TREATY_STAGE_PLAYERS, "should start in players stage");
    tap(50, TREATY_PLAYER_LIST_Y + 5);
    CHECK(s_init_calls == 1 && s_init_id == 3, "did not init meeting with id 3");
    CHECK(s_last_view.stage == TREATY_STAGE_TREATY, "did not enter treaty stage");
}

// --- Tests -------------------------------------------------------------------
static void test_add_list_scroll_and_back(void)
{
    reset();
    s_opts_self[0] = make_opt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_EMBASSY, 0, false, true, "Embassy");
    s_opts_self[1] = make_opt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 120, true, true, "Gold");
    for (int i = 0; i < 8; i++) {
        char name[32];
        snprintf(name, sizeof(name), "Tech %d", i);
        s_opts_self[2 + i] = make_opt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_ADVANCE, 10 + i, false, true, name);
    }
    s_opts_self_n = 10;
    open_meeting();

    // Tap "+ You give...".
    tap(TREATY_ADD_SELF_X + 20, TREATY_ADD_BTN_Y + 10);
    CHECK(s_last_view.stage == TREATY_STAGE_ADD, "did not open add list");
    CHECK(s_last_view.add_giver == CLAUSE_FROM_SELF, "wrong giver");
    CHECK(s_last_view.option_sel == 0 && s_last_view.option_scroll == 0, "sel/scroll not reset");

    // D-Pad down 7 times: sel=7, scroll=2 (6 visible rows: 2..7).
    for (int i = 0; i < 7; i++) key(KEY_DDOWN);
    CHECK(s_last_view.option_sel == 7 && s_last_view.option_scroll == 2,
          "sel=%d scroll=%d", s_last_view.option_sel, s_last_view.option_scroll);

    // B goes back to treaty stage, NOT out of meeting!
    key(KEY_B);
    CHECK(ui.mode == UI_DIPLOMACY && s_last_view.stage == TREATY_STAGE_TREATY,
          "B in add list should return to treaty");
    CHECK(s_cancel_calls == 0, "B in add list must not cancel meeting");

    // Reopen, move down 2 (Tech 0), press A to add -> back to treaty.
    tap(TREATY_ADD_SELF_X + 20, TREATY_ADD_BTN_Y + 10);
    key(KEY_DDOWN);
    key(KEY_DDOWN);
    key(KEY_A);
    CHECK(s_add_calls == 1 && s_add_giver == CLAUSE_FROM_SELF
          && s_add_type == DIPLO_CLAUSE_ADVANCE && s_add_val == 10,
          "A added wrong clause (calls=%d type=%d val=%d)", s_add_calls, s_add_type, s_add_val);
    CHECK(s_last_view.stage == TREATY_STAGE_TREATY, "adding tech should return to treaty");

    // Info-only row in "They give" must not be sent.
    s_add_calls = 0;
    s_opts_other[0] = make_opt(CLAUSE_FROM_OTHER, -1, 0, false, false, "You need an embassy to see their gold");
    s_opts_other_n = 1;
    tap(TREATY_ADD_OTHER_X + 20, TREATY_ADD_BTN_Y + 10);
    CHECK(s_last_view.stage == TREATY_STAGE_ADD && s_last_view.add_giver == CLAUSE_FROM_OTHER,
          "did not open other add list");
    tap(40, TREATY_OPT_Y + 10);
    CHECK(s_add_calls == 0 && s_last_view.stage == TREATY_STAGE_ADD, "tapping info row sent clause");
    key(KEY_A);
    CHECK(s_add_calls == 0 && s_last_view.stage == TREATY_STAGE_ADD, "A on info row sent clause");
}

static void test_gold_picker(void)
{
    reset();
    s_opts_other[0] = make_opt(CLAUSE_FROM_OTHER, DIPLO_CLAUSE_GOLD, 135, true, true, "Gold");
    s_opts_other_n = 1;
    open_meeting();

    tap(TREATY_ADD_OTHER_X + 20, TREATY_ADD_BTN_Y + 10);
    tap(40, TREATY_OPT_Y + 10);
    CHECK(s_last_view.stage == TREATY_STAGE_GOLD, "tapping gold did not open picker");
    CHECK(s_last_view.gold_max == 135, "gold_max=%d", s_last_view.gold_max);

    // Row 2: All (3rd button).
    int all_x = TREATY_GOLD_R2_X0 + 2 * (TREATY_GOLD_R2_W + TREATY_GOLD_R2_GAP) + 20;
    tap(all_x, TREATY_GOLD_ROW2_Y + 10);
    CHECK(s_last_view.gold_amount == 135, "All gave %d", s_last_view.gold_amount);

    // +100 clamps at max (135).
    int p100_x = TREATY_GOLD_R1_X0 + 3 * (TREATY_GOLD_R1_W + TREATY_GOLD_R1_GAP) + 20;
    tap(p100_x, TREATY_GOLD_ROW1_Y + 10);
    CHECK(s_last_view.gold_amount == 135, "+100 exceeded max: %d", s_last_view.gold_amount);

    // -100 -> 35.
    int m100_x = TREATY_GOLD_R1_X0 + 20;
    tap(m100_x, TREATY_GOLD_ROW1_Y + 10);
    CHECK(s_last_view.gold_amount == 35, "-100 gave %d", s_last_view.gold_amount);

    // -10 -> 25, +10 -> 35.
    int m10_x = TREATY_GOLD_R1_X0 + 1 * (TREATY_GOLD_R1_W + TREATY_GOLD_R1_GAP) + 20;
    int p10_x = TREATY_GOLD_R1_X0 + 2 * (TREATY_GOLD_R1_W + TREATY_GOLD_R1_GAP) + 20;
    tap(m10_x, TREATY_GOLD_ROW1_Y + 10);
    CHECK(s_last_view.gold_amount == 25, "-10 gave %d", s_last_view.gold_amount);
    tap(p10_x, TREATY_GOLD_ROW1_Y + 10);
    CHECK(s_last_view.gold_amount == 35, "+10 gave %d", s_last_view.gold_amount);

    // 0 clears, and Add does nothing at 0.
    tap(TREATY_GOLD_R2_X0 + 20, TREATY_GOLD_ROW2_Y + 10);
    CHECK(s_last_view.gold_amount == 0, "0 gave %d", s_last_view.gold_amount);
    tap(TREATY_GOLD_ADD_X + 20, PANEL_FOOTER_Y + 10);
    CHECK(s_add_calls == 0 && s_last_view.stage == TREATY_STAGE_GOLD, "added 0 gold");

    // B returns to Add list.
    key(KEY_B);
    CHECK(s_last_view.stage == TREATY_STAGE_ADD, "B in gold should go back to add list");

    // Reopen, shrink gold_max while open -> amount clamps!
    tap(40, TREATY_OPT_Y + 10);
    tap(all_x, TREATY_GOLD_ROW2_Y + 10);
    s_opts_other[0].value = 40;
    step();
    CHECK(s_last_view.gold_amount == 40 && s_last_view.gold_max == 40,
          "gold did not clamp on refresh: %d/%d", s_last_view.gold_amount, s_last_view.gold_max);

    // Confirm sends 40 from other and returns to treaty.
    tap(TREATY_GOLD_ADD_X + 20, PANEL_FOOTER_Y + 10);
    CHECK(s_add_calls == 1 && s_add_giver == CLAUSE_FROM_OTHER
          && s_add_type == DIPLO_CLAUSE_GOLD && s_add_val == 40,
          "gold add mismatch: g=%d t=%d v=%d", s_add_giver, s_add_type, s_add_val);
    CHECK(s_last_view.stage == TREATY_STAGE_TREATY, "confirm gold should return to treaty");
}

static void test_clause_grouping_and_remove(void)
{
    reset();
    // Put clauses in unsorted order: self, other, pact.
    s_diplo.clause_count = 3;
    s_diplo.clauses[0] = (ClauseInfo){ .type = DIPLO_CLAUSE_GOLD, .value = 50, .giver = CLAUSE_FROM_SELF };
    s_diplo.clauses[1] = (ClauseInfo){ .type = DIPLO_CLAUSE_ADVANCE, .value = 7, .giver = CLAUSE_FROM_OTHER };
    s_diplo.clauses[2] = (ClauseInfo){ .type = DIPLO_CLAUSE_PEACE, .value = 0, .giver = CLAUSE_FROM_BOTH };
    s_opts_pacts[0] = make_opt(CLAUSE_FROM_BOTH, DIPLO_CLAUSE_CEASEFIRE, 0, false, true, "Ceasefire");
    s_opts_pacts_n = 1;
    open_meeting();

    // Grouped order: pact (2), self (0), other (1).
    CHECK(s_last_order[0] == 2 && s_last_order[1] == 0 && s_last_order[2] == 1,
          "order=%d,%d,%d", s_last_order[0], s_last_order[1], s_last_order[2]);

    // Tap row 0 -> removes pact with CLAUSE_FROM_BOTH.
    tap(50, TREATY_CLAUSE_Y + 5);
    CHECK(s_rem_calls == 1 && s_rem_giver == CLAUSE_FROM_BOTH && s_rem_type == DIPLO_CLAUSE_PEACE,
          "row 0 remove mismatch");

    // Tap row 2 -> removes other's tech with CLAUSE_FROM_OTHER.
    tap(50, TREATY_CLAUSE_Y + 2 * TREATY_ROW_H + 5);
    CHECK(s_rem_calls == 2 && s_rem_giver == CLAUSE_FROM_OTHER
          && s_rem_type == DIPLO_CLAUSE_ADVANCE && s_rem_val == 7,
          "row 2 remove mismatch");

    // Tap direct pact button (Ceasefire).
    tap(40, TREATY_PACT_Y + 10);
    CHECK(s_add_calls == 1 && s_add_giver == CLAUSE_FROM_BOTH && s_add_type == DIPLO_CLAUSE_CEASEFIRE,
          "direct pact button failed");

    // Footer: Accept, Cancel, Close.
    tap(40, PANEL_FOOTER_Y + 10);
    CHECK(s_accept_calls == 1, "Accept not called");
    tap(DIPLO_FOOTER_SPLIT1 + 20, PANEL_FOOTER_Y + 10);
    CHECK(s_cancel_calls == 1 && s_last_view.stage == TREATY_STAGE_PLAYERS, "Cancel should go to players");
}

static void test_meeting_ended_and_question(void)
{
    reset();
    s_opts_self[0] = make_opt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 100, true, true, "Gold");
    s_opts_self_n = 1;
    open_meeting();

    // Open Add list, then other side ends meeting -> closes to map.
    tap(TREATY_ADD_SELF_X + 20, TREATY_ADD_BTN_Y + 10);
    CHECK(s_last_view.stage == TREATY_STAGE_ADD, "expected add stage");
    s_diplo.active = false;
    step();
    CHECK(ui.mode == UI_MAP, "add stage stayed open after meeting ended");

    // Same when Gold picker is open.
    reset();
    s_opts_self[0] = make_opt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 100, true, true, "Gold");
    s_opts_self_n = 1;
    open_meeting();
    tap(TREATY_ADD_SELF_X + 20, TREATY_ADD_BTN_Y + 10);
    tap(40, TREATY_OPT_Y + 10);
    CHECK(s_last_view.stage == TREATY_STAGE_GOLD, "expected gold stage");
    s_diplo.active = false;
    step();
    CHECK(ui.mode == UI_MAP, "gold stage stayed open after meeting ended");

    // Red button question obeys delay and only cancels on Yes.
    reset();
    s_state.state = 3; // peace
    s_state.cancel = CANCEL_ALLOWED;
    s_state.cancel_state = 1; // war
    open_meeting();
    tap(DIPLO_CANCEL_BTN_X + 10, DIPLO_CANCEL_BTN_Y + 10);
    CHECK(s_last_view.stage == TREATY_STAGE_QUESTION, "red button did not open question");
    // Immediate tap ignored (delay).
    tap(DIPLO_YES_X + 20, DIPLO_YESNO_Y + 20);
    CHECK(s_cancel_pact_calls == 0 && s_last_view.stage == TREATY_STAGE_QUESTION,
          "immediate double-tap answered Yes");
    for (int i = 0; i < 25; i++) step();
    tap(DIPLO_YES_X + 20, DIPLO_YESNO_Y + 20);
    CHECK(s_cancel_pact_calls == 1 && ui.mode == UI_MAP, "Yes did not cancel pact");
}

// Another person at the console answers later, so leaving must not end the meeting.
static void test_offer_to_a_person(void)
{
    for (int who = 0; who < 3; who++) { // nobody, me or the other one has accepted
        reset();
        s_state.human = true;
        s_diplo.clause_count = 1;
        s_diplo.accept_self = who == 1;
        s_diplo.accept_other = who == 2;
        open_meeting();
        key(KEY_B);
        CHECK(ui.mode == UI_MAP && s_cancel_calls == (who == 0), "B, accepted %d: %d cancels", who, s_cancel_calls);
    }
    reset();
    s_state.human = true;
    s_diplo.clause_count = 1;
    s_diplo.accept_other = true;
    open_meeting();
    tap(DIPLO_FOOTER_SPLIT1 + 5, PANEL_FOOTER_Y + 5);
    CHECK(s_cancel_calls == 1, "Cancel does not refuse the offer");
    reset(); // an AI player
    s_diplo.clause_count = 1;
    s_diplo.accept_self = true;
    open_meeting();
    key(KEY_B);
    CHECK(s_cancel_calls == 1, "a meeting with an AI player stays open");
}

int main(void)
{
    test_add_list_scroll_and_back();
    test_gold_picker();
    test_clause_grouping_and_remove();
    test_meeting_ended_and_question();
    test_offer_to_a_person();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
