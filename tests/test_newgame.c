// Tests newgame.c and the start menu / setup screen input (ui_menu.c) with
// stubs in place of the server and renderer. scripts/check.sh runs it.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fc3ds_server.h"
#include "newgame.h"
#include "options.h"
#include "render.h"
#include "save_list.h"
#include "ui.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

UiState ui;
Options g_options = { .iso_view = true, .dpad_by_map = true, .anim_on = true };

// --- Stub state --------------------------------------------------------------
static touchPosition s_touch;
static int s_begin_new_n;
static bool s_begin_dev;
static NewGameConfig s_begin_cfg;
static int s_begin_load_n;
static int s_options_opened;

static bool s_drew_start_menu, s_drew_setup, s_drew_nations, s_drew_load;
static int s_last_row, s_last_nation_sel, s_last_nation_scroll, s_last_nation_count;
static NewGameConfig s_last_drawn_cfg;
static int s_last_top_row;
static NewGameConfig s_last_top_cfg;

// --- Stubs -------------------------------------------------------------------
void hidTouchRead(touchPosition *t) { *t = s_touch; }
void fc3ds_server_begin_new_game(bool dev, const NewGameConfig *cfg)
{
    s_begin_new_n++;
    s_begin_dev = dev;
    if (cfg) s_begin_cfg = *cfg;
}
static char s_loaded[64];
static int s_list_waits;
void fc3ds_server_begin_load_game(const char *filename)
{
    s_begin_load_n++;
    snprintf(s_loaded, sizeof(s_loaded), "%s", filename);
}
static int s_sync_reads; // on the main thread, where they stop the menu
int get_save_files(SaveFile *files, int max) { s_sync_reads++; return 0; }
static SaveFile s_saves[3] = { { .filename = "c.sav.gz" }, { .filename = "b.sav.gz" }, { .filename = "a.sav.gz" } };
static bool s_list_ready;
static int s_list_starts, s_list_waits;
void save_list_start(void) { s_list_starts++; }
void save_list_wait(void) { s_list_waits++; }
const SaveFile *save_list_get(int *count)
{
    *count = s_list_ready ? 3 : 0;
    return s_list_ready ? s_saves : NULL;
}
static int s_last_load_n;
static char s_loaded[64];
void panel_open_options(bool in_game) { s_options_opened++; }
void panel_touch(void) {}
void panel_keys(u32 kDown) {}
void panel_draw_top(void) {}
void panel_draw_bottom(void) {}
int clamp_scroll(int scroll, int n, int visible)
{
    int max = n > visible ? n - visible : 0;
    return scroll < 0 ? 0 : scroll > max ? max : scroll;
}
int hit_test_scroll_list(int py, int scroll, int n)
{
    int rel_y = py - PANEL_LIST_Y;
    if (rel_y < 0 || rel_y >= PANEL_ROW_H * PANEL_ROWS_VISIBLE) {
        return -1;
    }
    int row = scroll + rel_y / PANEL_ROW_H;
    return row < n ? row : -1;
}

void render_start_menu(void) { s_drew_start_menu = true; }
void render_start_menu_anim(uint32_t start, bool anim, int pressed) { s_drew_start_menu = true; }
void render_set_slide(float dx, float z_base) {}
void menu_scene_draw_bottom(bool animate) {}
void render_start_top(AudioStatus audio) {}
void render_load_picker(const SaveFile *files, int n, int scroll) { s_drew_load = true; s_last_load_n = n; }
void render_newgame_top(const NewGameConfig *cfg, int row)
{
    s_last_top_cfg = *cfg;
    s_last_top_row = row;
}
void render_newgame_setup(const NewGameConfig *cfg, int selected_row)
{
    s_drew_setup = true;
    s_last_drawn_cfg = *cfg;
    s_last_row = selected_row;
}
static int s_last_nation_who;
void render_nation_picker(const NewGameConfig *cfg, int who, int selected, int scroll, int total)
{
    s_last_nation_who = who;
    s_drew_nations = true;
    s_last_nation_sel = selected;
    s_last_nation_scroll = scroll;
    s_last_nation_count = total;
}

static void draw(void)
{
    s_drew_start_menu = s_drew_setup = s_drew_nations = s_drew_load = false;
    menu_draw_top(AUDIO_OK);
    menu_draw_bottom();
}

static bool tap(int px, int py, u32 extra_held)
{
    s_touch = (touchPosition){ .px = px, .py = py };
    bool started = menu_input(KEY_TOUCH, KEY_TOUCH | extra_held);
    draw();
    return started;
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t r = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[r] = '\0';
    return buf;
}

// --- Pure newgame.c tests ----------------------------------------------------
static void test_defaults_and_tables(void)
{
    NewGameConfig cfg;
    newgame_defaults(&cfg);
    CHECK(cfg.nation[0] == 0, "default nation=%d", cfg.nation[0]);
    CHECK(cfg.opponents == 4, "default opponents=%d (expected 4 for aifill 5)", cfg.opponents);
    CHECK(cfg.difficulty == NEWGAME_DIFF_EASY, "default diff=%d", cfg.difficulty);
    CHECK(cfg.map_size == NEWGAME_SIZE_NORMAL, "default map_size=%d", cfg.map_size);
    CHECK(cfg.land == NEWGAME_LAND_NORMAL, "default land=%d", cfg.land);

    int n = newgame_nation_count();
    CHECK(n >= 45 && n <= 60, "nation count=%d", n);
    CHECK(strcmp(newgame_nation_name(0), "Random") == 0, "index 0 not Random");
    CHECK(newgame_nation_rule_name(0) == NULL, "index 0 rule name not NULL");
    for (int i = 1; i < n; i++) {
        CHECK(strcasecmp(newgame_nation_name(i), newgame_nation_name(i + 1)) <= 0,
              "nations not sorted at %d: %s > %s",
              i, newgame_nation_name(i), newgame_nation_name(i + 1));
    }
    int ger = newgame_find_nation("German");
    CHECK(ger > 0 && strcmp(newgame_nation_name(ger), "German") == 0, "German lookup failed");
    CHECK(newgame_find_nation("NoSuchNation") == 0, "unknown nation should return 0");
    CHECK(newgame_nation_is_male(newgame_find_nation("English")) == false,
          "English first leader (Elizabeth I) should be female");
    CHECK(newgame_nation_is_male(newgame_find_nation("German")) == true,
          "German first leader (Arminius) should be male");
}

static void test_map_sizes(void)
{
    for (int opp = 1; opp <= NEWGAME_MAX_PLAYERS - 1; opp++) {
        NewGameConfig cfg;
        newgame_defaults(&cfg);
        cfg.opponents = opp;
        int last = 0;
        for (int sz = 0; sz < NEWGAME_SIZE_COUNT; sz++) {
            cfg.map_size = (NewGameMapSize)sz;
            int size = newgame_map_size(&cfg);
            CHECK(size > last && size < 6, "%d opponents: %s is %d, after %d", opp,
                  newgame_map_size_name(cfg.map_size), size, last);
            last = size;
        }
    }
}

static void test_write_script(void)
{
    const char *base = "3ds_port/romfs/start.serv";
    const char *out = "/tmp/test_newgame_out.serv";

    // Default choice must match start.serv byte-for-byte.
    NewGameConfig cfg;
    newgame_defaults(&cfg);
    CHECK(newgame_write_script(&cfg, base, out), "default write failed");
    char *orig = slurp(base);
    char *gen = slurp(out);
    CHECK(orig && gen && strcmp(orig, gen) == 0, "default script differs from start.serv");
    free(orig);
    free(gen);

    // Non-default choice emits commands in valid order.
    cfg.nation[0] = newgame_find_nation("English");
    cfg.opponents = 2;
    cfg.difficulty = NEWGAME_DIFF_HARD;
    cfg.map_size = NEWGAME_SIZE_SMALL;
    cfg.land = NEWGAME_LAND_ISLANDS;
    CHECK(newgame_write_script(&cfg, base, out), "custom write failed");
    gen = slurp(out);
    CHECK(gen != NULL, "custom output missing");
    if (gen) {
        char *p_create = strstr(gen, "create Human\n");
        char *p_nation = strstr(gen, "playernation Human \"English\" 0\n");
        char *p_aifill = strstr(gen, "set aifill 3\n");
        char *p_aitog  = strstr(gen, "aitoggle Human\n");
        char *p_skill  = strstr(gen, "\nhard\n");
        char *p_msize  = strstr(gen, "set size 1\n");
        char *p_gen    = strstr(gen, "set generator ISLAND\n");
        char *p_land   = strstr(gen, "set landmass 25\n");
        char *p_spos   = strstr(gen, "set startpos SINGLE\n");
        char *p_start  = strstr(gen, "\nstart");
        CHECK(p_create && p_nation && p_aifill && p_aitog && p_skill && p_msize
              && p_gen && p_land && p_spos && p_start, "missing command in:\n%s", gen);
        CHECK(p_create < p_nation && p_nation < p_start, "playernation out of order");
        CHECK(p_aitog < p_skill && p_skill < p_start, "skill command out of order");
        CHECK(p_msize < p_start && p_gen < p_start, "map setting after start");
        CHECK(strstr(gen, "set aifill 5") == NULL, "old aifill 5 left behind");
        free(gen);
    }

    // Missing base file returns false and creates no output file.
    unlink(out);
    CHECK(!newgame_write_script(&cfg, "/tmp/no_such_start.serv", out),
          "missing base should fail");
    CHECK(access(out, F_OK) != 0, "failed write left output file behind");
    unlink(out);
}

// --- Setup screen & nation picker input tests --------------------------------
static void test_setup_input(void)
{
    s_begin_new_n = 0;
    s_begin_dev = false;
    draw();
    CHECK(s_drew_start_menu, "should begin on start menu");

    // L+R + tap New Game still launches dev game at once.
    bool started = tap(STARTMENU_BTN_X + 10, STARTMENU_NEW_Y + 10, KEY_L | KEY_R);
    CHECK(started && s_begin_new_n == 1 && s_begin_dev, "L+R New Game did not start dev game");

    // Plain tap New Game opens setup screen with Start marked.
    s_begin_new_n = 0;
    started = tap(STARTMENU_BTN_X + 10, STARTMENU_NEW_Y + 10, 0);
    CHECK(!started && s_begin_new_n == 0, "plain New Game started immediately");
    CHECK(s_drew_setup && s_last_row == NEWGAME_ROW_START,
          "setup did not open on Start (row=%d)", s_last_row);
    CHECK(s_last_top_row == NEWGAME_ROW_START, "top screen row out of sync");

    // B returns to start menu.
    menu_input(KEY_B, 0);
    draw();
    CHECK(s_drew_start_menu, "B did not return to start menu");

    // Re-open, tap Back footer returns to start menu.
    tap(STARTMENU_BTN_X + 10, STARTMENU_NEW_Y + 10, 0);
    tap(220, PANEL_FOOTER_Y + 10, 0);
    CHECK(s_drew_start_menu, "Back footer did not return to start menu");

    // Re-open, navigate rows with D-Pad, cycle values with Left/Right/A/X.
    tap(STARTMENU_BTN_X + 10, STARTMENU_NEW_Y + 10, 0);
    menu_input(KEY_DDOWN, 0); // wraps from Start to the first row
    draw();
    CHECK(s_last_row == NEWGAME_ROW_HUMANS, "DDOWN from Start did not wrap to Players");
    menu_input(KEY_DDOWN, 0);

    // Left on Nation wraps to last nation; Right wraps back to Random.
    menu_input(KEY_DLEFT, 0);
    draw();
    CHECK(s_last_drawn_cfg.nation[0] == newgame_nation_count(), "DLEFT on Random didn't wrap");
    menu_input(KEY_DRIGHT, 0);
    draw();
    CHECK(s_last_drawn_cfg.nation[0] == 0, "DRIGHT didn't wrap back to Random");

    // Move to Opponents (row 1), test X/A/Left/Right and tap.
    menu_input(KEY_DDOWN, 0);
    menu_input(KEY_DRIGHT, 0); // 4 -> 5
    draw();
    CHECK(s_last_drawn_cfg.opponents == 5, "opp=%d", s_last_drawn_cfg.opponents);
    menu_input(KEY_A, 0);      // 5 -> 1 (wrap)
    draw();
    CHECK(s_last_drawn_cfg.opponents == 1, "A did not wrap opp (%d)", s_last_drawn_cfg.opponents);
    menu_input(KEY_X, 0);      // 1 -> 2
    draw();
    CHECK(s_last_drawn_cfg.opponents == 2, "X did not advance opp (%d)", s_last_drawn_cfg.opponents);
    tap(100, NEWGAME_LIST_Y + NEWGAME_ROW_OPPONENTS * NEWGAME_ROW_H + 5, 0); // 2 -> 3
    CHECK(s_last_drawn_cfg.opponents == 3, "tap did not advance opp (%d)", s_last_drawn_cfg.opponents);

    // Move to Difficulty (row 2), step right: Easy -> Normal.
    menu_input(KEY_DDOWN, 0);
    menu_input(KEY_DRIGHT, 0);
    draw();
    CHECK(s_last_drawn_cfg.difficulty == NEWGAME_DIFF_NORMAL, "diff=%d", s_last_drawn_cfg.difficulty);

    // Tap Nation row -> opens scrolling nation picker.
    tap(100, NEWGAME_LIST_Y + NEWGAME_ROW_NATION * NEWGAME_ROW_H + 5, 0);
    CHECK(s_drew_nations && s_last_nation_count == newgame_nation_count() + 1,
          "nation picker did not open (count=%d)", s_last_nation_count);
    CHECK(s_last_nation_sel == 0 && s_last_nation_scroll == 0, "picker did not start at Random");

    // B cancels picker without changing nation.
    menu_input(KEY_DDOWN, 0);
    menu_input(KEY_B, 0);
    draw();
    CHECK(s_drew_setup && s_last_drawn_cfg.nation[0] == 0, "B did not cancel nation picker");

    // Re-open picker, scroll down 10 rows, confirm with A.
    tap(100, NEWGAME_LIST_Y + NEWGAME_ROW_NATION * NEWGAME_ROW_H + 5, 0);
    for (int i = 0; i < 10; i++) menu_input(KEY_DDOWN, 0);
    draw();
    CHECK(s_last_nation_sel == 10 && s_last_nation_scroll == 5,
          "sel=%d scroll=%d", s_last_nation_sel, s_last_nation_scroll);
    menu_input(KEY_A, 0);
    draw();
    CHECK(s_drew_setup && s_last_drawn_cfg.nation[0] == 10,
          "A in picker did not select nation 10 (got %d)", s_last_drawn_cfg.nation[0]);

    // Re-open picker, tap a visible row (scroll=5 + slot 2 = index 7).
    tap(100, NEWGAME_LIST_Y + NEWGAME_ROW_NATION * NEWGAME_ROW_H + 5, 0);
    tap(60, PANEL_LIST_Y + 2 * PANEL_ROW_H + 5, 0);
    CHECK(s_drew_setup && s_last_drawn_cfg.nation[0] == 7,
          "tap in picker did not select nation 7 (got %d)", s_last_drawn_cfg.nation[0]);

    // Move to Start and press A -> begins game with chosen config.
    menu_input(KEY_DUP, 0);
    menu_input(KEY_DUP, 0); // wraps from Players to Start
    draw();
    CHECK(s_last_row == NEWGAME_ROW_START, "DUP from Nation did not wrap to Start");
    started = menu_input(KEY_A, 0);
    CHECK(started && s_begin_new_n == 1 && !s_begin_dev, "A on Start did not begin game");
    CHECK(s_begin_cfg.nation[0] == 7 && s_begin_cfg.opponents == 3
          && s_begin_cfg.difficulty == NEWGAME_DIFF_NORMAL,
          "begin cfg mismatch: nation=%d opp=%d diff=%d",
          s_begin_cfg.nation[0], s_begin_cfg.opponents, s_begin_cfg.difficulty);
}

static void test_several_people(void)
{
    NewGameConfig cfg;
    char buf[96];
    newgame_defaults(&cfg);
    CHECK(cfg.humans == 1 && newgame_min_opponents(&cfg) == 1 && newgame_max_opponents(&cfg) == 5,
          "wrong limits for one person");
    cfg.opponents = 5;
    newgame_step_row(&cfg, NEWGAME_ROW_HUMANS, +1);
    CHECK(cfg.humans == 2 && cfg.opponents == 4, "%d people and %d AI", cfg.humans, cfg.opponents);
    newgame_step_row(&cfg, NEWGAME_ROW_OPPONENTS, +1);
    CHECK(cfg.opponents == 0, "two people can't play without the AI (%d)", cfg.opponents);
    newgame_step_row(&cfg, NEWGAME_ROW_HUMANS, -1);
    CHECK(cfg.humans == 1 && cfg.opponents == 1, "one person alone: %d AI", cfg.opponents);
    newgame_step_row(&cfg, NEWGAME_ROW_HUMANS, -1);
    CHECK(cfg.humans == 4 && cfg.opponents <= 2, "%d people and %d AI", cfg.humans, cfg.opponents);
    cfg.nation[1] = 3;
    CHECK(newgame_nation_taken_by(&cfg, 2, 3) == 1 && newgame_nation_taken_by(&cfg, 1, 3) < 0
          && newgame_nation_taken_by(&cfg, 2, 0) < 0, "wrong idea of a taken nation");
    newgame_row_value(&cfg, NEWGAME_ROW_NATION, buf, sizeof(buf));
    char want[96];
    snprintf(want, sizeof(want), "Random, %s, Random, Random", newgame_nation_name(3));
    CHECK(!strcmp(buf, want), "nations: \"%s\"", buf);

    // In the menu one after the other chooses.
    menu_reset();
    tap(STARTMENU_BTN_X + 10, STARTMENU_NEW_Y + 10, 0);
    tap(100, NEWGAME_LIST_Y + NEWGAME_ROW_HUMANS * NEWGAME_ROW_H + 5, 0);
    CHECK(s_last_drawn_cfg.humans == 2, "tap on Players: %d", s_last_drawn_cfg.humans);
    tap(100, NEWGAME_LIST_Y + NEWGAME_ROW_NATION * NEWGAME_ROW_H + 5, 0);
    CHECK(s_drew_nations && s_last_nation_who == 0, "person %d chooses first", s_last_nation_who);
    while (s_last_nation_sel < 9) { menu_input(KEY_DDOWN, 0); draw(); }
    menu_input(KEY_A, 0);
    draw();
    CHECK(s_drew_nations && s_last_nation_who == 1, "the second person can't choose");
    while (s_last_nation_sel < 9) { menu_input(KEY_DDOWN, 0); draw(); }
    menu_input(KEY_A, 0);
    draw();
    CHECK(s_drew_nations, "two people have the same nation");
    menu_input(KEY_DDOWN, 0);
    menu_input(KEY_A, 0);
    draw();
    CHECK(s_drew_setup && s_last_drawn_cfg.nation[0] == 9 && s_last_drawn_cfg.nation[1] == 10,
          "nations %d and %d", s_last_drawn_cfg.nation[0], s_last_drawn_cfg.nation[1]);
}

// The console took 8.6 seconds to read 194 saves, and the menu stood still.
static void test_load_list_in_background(void)
{
    const int x = STARTMENU_BTN_X + 5, first_row = PANEL_LIST_Y + 5;
    menu_reset();
    s_sync_reads = s_list_starts = s_list_waits = s_begin_load_n = 0;
    s_list_ready = false;

    CHECK(!tap(x, STARTMENU_LOAD_Y + 5, 0), "opening the list started a game");
    CHECK(s_sync_reads == 0, "the menu read the saves itself");
    CHECK(s_list_starts == 1, "reading started %d times", s_list_starts);
    CHECK(s_drew_load && s_last_load_n < 0, "no hint that the saves are being read (n=%d)", s_last_load_n);
    CHECK(!tap(x, first_row, 0) && s_begin_load_n == 0, "a tap loaded a save that isn't there yet");

    // Back, and in again, while the first reading still runs.
    tap(x, PANEL_FOOTER_Y + 5, 0);
    CHECK(s_drew_start_menu, "Back doesn't work while the saves are being read");
    tap(x, STARTMENU_LOAD_Y + 5, 0);

    s_list_ready = true;
    menu_input(0, 0);
    draw();
    CHECK(s_last_load_n == 3, "the list shows %d saves", s_last_load_n);
    CHECK(tap(x, first_row + PANEL_ROW_H, 0) && s_begin_load_n == 1, "the tap loaded nothing");
    CHECK(!strcmp(s_loaded, "b.sav.gz"), "loaded %s", s_loaded);

    // A new game must not start while the list is being read either.
    menu_reset();
    s_list_ready = false;
    tap(x, STARTMENU_LOAD_Y + 5, 0);
    tap(x, PANEL_FOOTER_Y + 5, 0);
    s_list_waits = 0;
    CHECK(tap(x, STARTMENU_NEW_Y + 5, KEY_L | KEY_R), "the test game didn't start");
    CHECK(s_list_waits == 1, "the game started while the saves were being read");
    menu_reset();
}

int main(void)
{
    test_defaults_and_tables();
    test_map_sizes();
    test_write_script();
    test_setup_input();
    test_load_list_in_background();
    test_several_people();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
