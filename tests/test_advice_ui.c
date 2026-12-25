// Tests the advisor panel and map badge (ui_advice.c) with stand-ins for the
// engine and renderer. scripts/check.sh builds and runs it.

#include <stdio.h>
#include <string.h>

#include "advice.h"
#include "render.h"
#include "ui.h"
#include "ui_advice.h"
#include "ui_anim.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

UiState ui;

// --- Stubs -------------------------------------------------------------------
static Advice s_fake[MAX_ADVICE];
static int    s_fake_n;
static int    s_get_calls;
static int    s_opened_city = -1;
static UiMode s_opened_panel = UI_MAP;
static int    s_look_x = -1, s_look_y = -1;
static int    s_drawn_badge_n = -1;
static bool   s_drawn_badge_urgent;
static int    s_drawn_top_idx = -1, s_drawn_top_n = -1;
static int    s_drawn_bot_n = -1, s_drawn_bot_scroll = -1, s_drawn_bot_sel = -1;
static int    s_unit_x = 12, s_unit_y = 34;
static bool   s_unit_exists = true;

int get_advice(Advice *out, int max)
{
    s_get_calls++;
    int n = s_fake_n < max ? s_fake_n : max;
    if (n > 0) memcpy(out, s_fake, (size_t)n * sizeof(Advice));
    return n;
}

bool find_unit_tile_by_id(int unit_id, int *x, int *y)
{
    if (!s_unit_exists || unit_id <= 0) return false;
    *x = s_unit_x;
    *y = s_unit_y;
    return true;
}

void open_city(int city_id) { s_opened_city = city_id; ui.mode = UI_CITY; }
void open_panel(UiMode mode) { s_opened_panel = mode; ui.mode = mode; }
void map_look_at(int x, int y) { s_look_x = x; s_look_y = y; }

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

void render_advice_badge(int count, bool urgent)
{
    s_drawn_badge_n = count;
    s_drawn_badge_urgent = urgent;
}

void render_advice_top(const Advice *sel, int index, int count)
{
    (void)sel;
    s_drawn_top_idx = index;
    s_drawn_top_n = count;
}

void render_advice_panel(const Advice *items, int n, int scroll, int selected)
{
    (void)items;
    s_drawn_bot_n = n;
    s_drawn_bot_scroll = scroll;
    s_drawn_bot_sel = selected;
}

static void reset_stubs(void)
{
    memset(&ui, 0, sizeof(ui));
    ui.mode = UI_MAP;
    ui.sel_x = ui.sel_y = ui.unit_id = -1;
    ui.tap = TAP_SELECTS;
    s_get_calls = 0;
    s_opened_city = -1;
    s_opened_panel = UI_MAP;
    s_look_x = s_look_y = -1;
    s_drawn_badge_n = -1;
    s_drawn_badge_urgent = false;
    s_drawn_top_idx = s_drawn_top_n = -1;
    s_drawn_bot_n = s_drawn_bot_scroll = s_drawn_bot_sel = -1;
    s_unit_exists = true;
    ui_anim_set_frame(0);
    advice_reset();
}

static Advice make_entry(AdviceKind kind, AdviceTarget target, int id, const char *text)
{
    Advice a;
    memset(&a, 0, sizeof(a));
    a.kind = kind;
    a.target = target;
    a.id = id;
    a.x = 12;
    a.y = 34;
    snprintf(a.text, sizeof(a.text), "%s", text);
    snprintf(a.hint, sizeof(a.hint), "Hint for %s", text);
    return a;
}

static void test_badge_visibility_and_color(void)
{
    reset_stubs();
    s_fake_n = 0;
    advice_tick_refresh(1, true);
    CHECK(!advice_badge_visible(false), "badge shown when list is empty");
    advice_draw_badge(false);
    CHECK(s_drawn_badge_n == -1, "empty list drew badge");

    s_fake[0] = make_entry(ADVICE_UNDEFENDED, ADVICE_GO_CITY, 10, "Rome has no defender");
    s_fake_n = 1;
    advice_mark_dirty();
    advice_tick_refresh(1, true);
    CHECK(advice_badge_visible(false), "badge hidden with advice");
    CHECK(!advice_badge_visible(true), "badge shown over turn banner");
    ui.tap = TAP_GOTO;
    CHECK(!advice_badge_visible(false), "badge shown while picking goto tile");
    ui.tap = TAP_PARADROP;
    CHECK(!advice_badge_visible(false), "badge shown while picking paradrop tile");
    ui.tap = TAP_SELECTS;

    advice_draw_badge(false);
    CHECK(s_drawn_badge_n == 1 && !s_drawn_badge_urgent, "non-urgent badge should be blue");

    s_fake[0] = make_entry(ADVICE_STARVING, ADVICE_GO_CITY, 10, "Rome starves in 2 turns");
    advice_mark_dirty();
    advice_tick_refresh(1, true);
    advice_draw_badge(false);
    CHECK(s_drawn_badge_n == 1 && s_drawn_badge_urgent, "kind 3 badge should be red");

    CHECK(advice_badge_hit(ADVICE_BADGE_X + 2, ADVICE_BADGE_Y + 2), "hit inside badge missed");
    CHECK(!advice_badge_hit(ADVICE_BADGE_X + ADVICE_BADGE_W + 2, ADVICE_BADGE_Y + 2), "hit outside x");
    CHECK(!advice_badge_hit(ADVICE_BADGE_X + 2, ADVICE_BADGE_Y - 2), "hit outside y");
}

static void test_refresh_cadence(void)
{
    reset_stubs();
    s_fake[0] = make_entry(ADVICE_IDLE_UNITS, ADVICE_GO_UNIT, 5, "1 unit waits for orders");
    s_fake_n = 1;

    advice_tick_refresh(1, true);
    CHECK(s_get_calls == 1, "first tick did not refresh");

    ui_anim_set_frame(10);
    advice_tick_refresh(1, true);
    CHECK(s_get_calls == 1, "refreshed too soon (< 30 frames)");

    ui_anim_set_frame(ADVICE_REFRESH_FRAMES);
    advice_tick_refresh(1, true);
    CHECK(s_get_calls == 2, "did not refresh after 30 frames");

    // New turn refreshes immediately.
    ui_anim_set_frame(ADVICE_REFRESH_FRAMES + 2);
    advice_tick_refresh(2, true);
    CHECK(s_get_calls == 3, "new turn did not refresh");

    // Panel close (false -> true) refreshes immediately.
    advice_tick_refresh(2, false);
    advice_tick_refresh(2, true);
    CHECK(s_get_calls == 4, "panel close did not refresh");

    // Dirty flag (map_new_person) refreshes immediately.
    advice_mark_dirty();
    advice_tick_refresh(2, true);
    CHECK(s_get_calls == 5, "dirty flag did not refresh");
}

static void test_scroll_and_keys(void)
{
    reset_stubs();
    s_fake_n = 10;
    for (int i = 0; i < 10; i++) {
        s_fake[i] = make_entry(ADVICE_UNDEFENDED, ADVICE_GO_CITY, 100 + i, "City undefended");
    }
    advice_tick_refresh(1, true);
    ui.mode = UI_ADVICE;
    advice_open();
    advice_draw_bottom();
    CHECK(s_drawn_bot_n == 10 && s_drawn_bot_scroll == 0 && s_drawn_bot_sel == 0,
          "initial panel state wrong: n=%d scroll=%d sel=%d",
          s_drawn_bot_n, s_drawn_bot_scroll, s_drawn_bot_sel);

    advice_keys(KEY_DUP);
    advice_draw_bottom();
    CHECK(s_drawn_bot_sel == 0 && s_drawn_bot_scroll == 0, "selection went negative");

    for (int i = 0; i < 8; i++) advice_keys(KEY_DDOWN);
    advice_draw_bottom();
    CHECK(s_drawn_bot_sel == 8 && s_drawn_bot_scroll == 3,
          "scroll after 8 downs wrong: sel=%d scroll=%d", s_drawn_bot_sel, s_drawn_bot_scroll);

    for (int i = 0; i < 5; i++) advice_keys(KEY_DUP);
    advice_draw_bottom();
    CHECK(s_drawn_bot_sel == 3 && s_drawn_bot_scroll == 3,
          "scroll after 5 ups wrong: sel=%d scroll=%d", s_drawn_bot_sel, s_drawn_bot_scroll);

    advice_keys(KEY_DUP);
    advice_draw_bottom();
    CHECK(s_drawn_bot_sel == 2 && s_drawn_bot_scroll == 2,
          "list did not scroll up: sel=%d scroll=%d", s_drawn_bot_sel, s_drawn_bot_scroll);

    advice_draw_top();
    CHECK(s_drawn_top_idx == 2 && s_drawn_top_n == 10, "top screen index wrong");

    // Touching the second visible row selects index scroll + 1 = 3 -> city 103.
    advice_touch(50, PANEL_LIST_Y + PANEL_ROW_H + 5);
    CHECK(s_opened_city == 103 && ui.mode == UI_CITY, "scrolled touch opened city %d", s_opened_city);

    // B closes back to map.
    ui.mode = UI_ADVICE;
    advice_keys(KEY_B);
    CHECK(ui.mode == UI_MAP, "B did not close advice panel");

    // Footer Close tap returns to map.
    ui.mode = UI_ADVICE;
    advice_touch(200, PANEL_FOOTER_Y + 10);
    CHECK(ui.mode == UI_MAP, "Close tap did not close advice panel");
}

static void test_all_jumps_and_deferred_keys(void)
{
    reset_stubs();
    s_fake_n = 5;
    s_fake[0] = make_entry(ADVICE_RIOTS, ADVICE_GO_CITY, 42, "Riots in Rome");
    s_fake[1] = make_entry(ADVICE_IDLE_UNITS, ADVICE_GO_UNIT, 77, "1 unit waits for orders");
    s_fake[2] = make_entry(ADVICE_TREASURY, ADVICE_GO_RATES, -1, "Treasury empty in 2 turns");
    s_fake[3] = make_entry(ADVICE_NO_RESEARCH, ADVICE_GO_RESEARCH, -1, "No research chosen");
    s_fake[4] = make_entry(ADVICE_GOVERNMENT, ADVICE_GO_GOVERNMENT, -1, "Better government available");
    advice_tick_refresh(1, true);

    // Key A must not read game state or jump during advice_keys(); only in advice_refresh().
    ui.mode = UI_ADVICE;
    advice_open();
    advice_keys(KEY_A);
    CHECK(s_opened_city == -1 && ui.mode == UI_ADVICE, "advice_keys jumped before refresh");
    advice_refresh();
    CHECK(s_opened_city == 42 && ui.mode == UI_CITY, "city jump failed");

    // Unit jump.
    ui.mode = UI_ADVICE;
    advice_open();
    advice_keys(KEY_DDOWN);
    advice_keys(KEY_A);
    advice_refresh();
    CHECK(ui.mode == UI_MAP && ui.unit_id == 77 && ui.sel_x == 12 && ui.sel_y == 34
          && s_look_x == 12 && s_look_y == 34, "unit jump failed");

    // Panel jumps via touch.
    ui.mode = UI_ADVICE;
    advice_open();
    advice_touch(40, PANEL_LIST_Y + 2 * PANEL_ROW_H + 4);
    CHECK(s_opened_panel == UI_RATES && ui.mode == UI_RATES, "rates jump failed");

    ui.mode = UI_ADVICE;
    advice_open();
    advice_touch(40, PANEL_LIST_Y + 3 * PANEL_ROW_H + 4);
    CHECK(s_opened_panel == UI_RESEARCH && ui.mode == UI_RESEARCH, "research jump failed");

    ui.mode = UI_ADVICE;
    advice_open();
    advice_touch(40, PANEL_LIST_Y + 4 * PANEL_ROW_H + 4);
    CHECK(s_opened_panel == UI_GOVERNMENT && ui.mode == UI_GOVERNMENT, "government jump failed");
}

static void test_empty_list(void)
{
    reset_stubs();
    s_fake_n = 0;
    advice_tick_refresh(1, true);
    ui.mode = UI_ADVICE;
    advice_open();
    advice_keys(KEY_A);
    advice_refresh();
    CHECK(ui.mode == UI_ADVICE && s_opened_city == -1 && s_opened_panel == UI_MAP,
          "empty list jumped somewhere");
    advice_touch(40, PANEL_LIST_Y + 4);
    CHECK(ui.mode == UI_ADVICE, "tapping empty list changed mode");
    advice_draw_top();
    CHECK(s_drawn_top_n == 0, "empty top draw wrong");
    advice_draw_bottom();
    CHECK(s_drawn_bot_n == 0, "empty bottom draw wrong");
    advice_keys(KEY_B);
    CHECK(ui.mode == UI_MAP, "B on empty list did not close");
}

int main(void)
{
    test_badge_visibility_and_color();
    test_refresh_cadence();
    test_scroll_and_keys();
    test_all_jumps_and_deferred_keys();
    test_empty_list();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
