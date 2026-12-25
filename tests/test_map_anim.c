// Tests map_anim.c: moves, chains, the seam, fights, and the cache edits.
// The events come from a stub, so no game is needed.
#include <stdio.h>
#include <string.h>

#include "map_anim.h"
#include "ui_anim.h"
#include "view.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

// --- The stub that feeds events ----------------------------------------------
static UnitEvent s_queue[256];
static int s_head, s_tail;

bool freeciv_take_unit_event(UnitEvent *out)
{
    if (s_tail == s_head) return false;
    *out = s_queue[s_tail++];
    return true;
}

static void put(const UnitEvent *ev) { s_queue[s_head++] = *ev; }

static void put_move(int id, int owner, int x, int y, int tx, int ty)
{
    UnitEvent ev = { .type = UNIT_EVENT_MOVE, .to_x = tx, .to_y = ty };
    ev.unit = (EventUnit){ .id = id, .owner = owner, .x = x, .y = y, .hp = 10 };
    snprintf(ev.unit.name, sizeof(ev.unit.name), "Warriors");
    put(&ev);
}

static void put_fight(int a_id, int a_owner, int ax, int ay, int a_hp,
                      int d_id, int d_owner, int dx, int dy, int d_hp)
{
    UnitEvent ev = { .type = UNIT_EVENT_COMBAT };
    ev.unit = (EventUnit){ .id = a_id, .owner = a_owner, .x = ax, .y = ay, .hp = a_hp };
    ev.defender = (EventUnit){ .id = d_id, .owner = d_owner, .x = dx, .y = dy, .hp = d_hp };
    snprintf(ev.unit.name, sizeof(ev.unit.name), "Legion");
    snprintf(ev.defender.name, sizeof(ev.defender.name), "Phalanx");
    put(&ev);
}

// --- The hooks: records the edits, and answers what is seen ---------------------
static MapEdit s_edits[256];
static int s_n_edits;
static int s_unseen_x = -1000;

static void on_edit(const MapEdit *e) { if (s_n_edits < 256) s_edits[s_n_edits++] = *e; }
static int vis(int x, int y) { return x == s_unseen_x ? 1 : 2; }
static const MapAnimHooks s_hooks = { .visibility = vis, .edit = on_edit };

static int count_edits(MapEditType type, int id)
{
    int n = 0;
    for (int i = 0; i < s_n_edits; i++) {
        if (s_edits[i].type == type && s_edits[i].id == id) n++;
    }
    return n;
}

static void setup(bool wraps_x)
{
    map_anim_reset();
    s_head = s_tail = s_n_edits = 0;
    s_unseen_x = -1000;
    g_view = VIEW_OVERHEAD;
    ui_anim_set_frame(1000);
    map_anim_set_world(40, 30, wraps_x, false, 0);
}

static void tick_frames(int n, bool anim_on)
{
    for (int i = 0; i < n; i++) {
        ui_anim_tick(); // as main.c: the clock first, then the tick, then the drawing
        map_anim_tick(anim_on, true, &s_hooks);
    }
}

static int items(MapDraw *out, MapDrawKind kind, int cam_x, int cam_y)
{
    MapDraw all[16];
    int n = map_anim_draw_list(cam_x, cam_y, all, 16), m = 0;
    for (int i = 0; i < n; i++) {
        if (all[i].kind == kind) out[m++] = all[i];
    }
    return m;
}

// --- Tests ---------------------------------------------------------------------

static void test_one_move(void)
{
    setup(false);
    put_move(5, 1, 3, 3, 4, 3);
    map_anim_tick(true, true, &s_hooks);
    MapDraw d[4];
    CHECK(map_anim_active(), "a move starts an animation");
    CHECK(map_anim_hides(5), "the gliding unit is hidden on its tile");
    CHECK(!map_anim_hides(6), "other units are not");
    CHECK(count_edits(MAP_EDIT_LEAVE, 5) == 1, "the unit leaves its tile in the cache");
    CHECK(count_edits(MAP_EDIT_ARRIVE, 5) == 0, "and has not arrived yet");
    CHECK(items(d, MAP_DRAW_UNIT, 0, 0) == 1, "one sprite glides");
    CHECK(d[0].x == 90.0f && d[0].y == 90.0f, "it starts on the old tile (%.1f,%.1f)", d[0].x, d[0].y);
    CHECK(!strcmp(d[0].name, "Warriors") && d[0].owner == 1, "with its name and flag");

    int frames = 0;
    float last_x = d[0].x;
    while (map_anim_active() && frames < 60) {
        tick_frames(1, true);
        frames++;
        if (map_anim_active()) {
            CHECK(items(d, MAP_DRAW_UNIT, 0, 0) == 1, "never twice or none");
            CHECK(d[0].x >= last_x, "moves on");
            CHECK(d[0].x <= 120.0f, "and not past the new tile");
            last_x = d[0].x;
        }
    }
    CHECK(frames >= 8 && frames <= 11, "a move takes 130 to 180 ms, here %d frames", frames);
    CHECK(count_edits(MAP_EDIT_ARRIVE, 5) == 1, "it arrives in the cache at the end");
    CHECK(!map_anim_hides(5), "and is no longer hidden");
}

static void test_chain(void)
{
    setup(false);
    put_move(7, 1, 1, 1, 2, 1);
    put_move(7, 1, 2, 1, 3, 1);
    put_move(7, 1, 3, 1, 4, 1);
    map_anim_tick(true, true, &s_hooks);
    int frames = 0;
    MapDraw d[4];
    float last_x = -1;
    while (map_anim_active() && frames < 100) {
        CHECK(items(d, MAP_DRAW_UNIT, 0, 0) == 1, "frame %d: exactly one sprite", frames);
        CHECK(d[0].x >= last_x, "frame %d: x %.1f goes on", frames, d[0].x);
        last_x = d[0].x;
        tick_frames(1, true);
        frames++;
    }
    CHECK(frames < 3 * MAP_ANIM_GLIDE_FRAMES, "waiting moves speed up: %d frames for three", frames);
    CHECK(count_edits(MAP_EDIT_LEAVE, 7) == 3 && count_edits(MAP_EDIT_ARRIVE, 7) == 3,
          "each hop leaves and arrives once");
    // The order in the cache: leave 1, arrive 2, leave 2, arrive 3, ...
    CHECK(s_n_edits == 6, "six edits, got %d", s_n_edits);
    CHECK(s_edits[0].type == MAP_EDIT_LEAVE && s_edits[0].x == 1, "first: leave (1,1)");
    CHECK(s_edits[1].type == MAP_EDIT_ARRIVE && s_edits[1].x == 2, "then arrive (2,1)");
    CHECK(s_edits[2].type == MAP_EDIT_LEAVE && s_edits[2].x == 2, "then leave (2,1)");
    CHECK(s_edits[5].type == MAP_EDIT_ARRIVE && s_edits[5].x == 4, "last: arrive (4,1)");
}

static void test_wrap(void)
{
    setup(true);
    // Tile 39 is at x = 100 on the screen: cam_x = 39 * 30 - 100.
    int cam_x = 39 * 30 - 100;
    put_move(3, 1, 39, 5, 0, 5);
    map_anim_tick(true, true, &s_hooks);
    MapDraw d[4];
    tick_frames(4, true);
    CHECK(items(d, MAP_DRAW_UNIT, cam_x, 0) == 1, "one sprite");
    CHECK(d[0].x > 100.0f && d[0].x < 130.0f, "over the seam it moves one tile, x = %.1f", d[0].x);
    tick_frames(10, true);
    CHECK(!map_anim_active(), "done");
}

static void test_teleport(void)
{
    setup(false);
    put_move(8, 1, 1, 1, 10, 10);
    map_anim_tick(true, true, &s_hooks);
    CHECK(!map_anim_active(), "no glide for a jump of many tiles");
    CHECK(count_edits(MAP_EDIT_LEAVE, 8) == 1 && count_edits(MAP_EDIT_ARRIVE, 8) == 1,
          "but the cache changes");
    // Also a jump across the whole map that is only one tile on a wrapped one.
    setup(false);
    put_move(9, 1, 39, 5, 0, 5);
    map_anim_tick(true, true, &s_hooks);
    CHECK(!map_anim_active(), "on a map without a seam the ends are far apart");
}

static void test_more_than_places(void)
{
    setup(true);
    for (int i = 0; i < 30; i++) put_move(100 + i, 1, 2, i % 20, 3, i % 20);
    map_anim_tick(true, true, &s_hooks);
    int hidden = 0;
    for (int i = 0; i < 30; i++) hidden += map_anim_hides(100 + i);
    CHECK(hidden == MAP_ANIM_SLOTS, "as many animations as places: %d", hidden);
    tick_frames(40, true);
    CHECK(!map_anim_active(), "all over");
    int arrived = 0;
    for (int i = 0; i < 30; i++) arrived += count_edits(MAP_EDIT_ARRIVE, 100 + i) == 1;
    CHECK(arrived == 30, "every unit is on its new tile in the cache, %d of 30", arrived);
}

static void test_fight_won_and_lost(void)
{
    // The player (0) attacks and wins: the defender dies.
    setup(false);
    put_fight(1, 0, 5, 5, 7, 2, 1, 6, 5, 0);
    map_anim_tick(true, true, &s_hooks);
    MapDraw d[8];
    CHECK(map_anim_hides(1) && map_anim_hides(2), "both are drawn by the fight at first");
    CHECK(count_edits(MAP_EDIT_LEAVE, 2) == 1, "the loser leaves the cache");
    CHECK(count_edits(MAP_EDIT_LEAVE, 1) == 0, "the winner does not");
    int step = 0, saw_explosion = 0, saw_label = 0, max_frames = 0;
    for (; step < 60; step++) {
        if (!map_anim_active()) break;
        if (items(d, MAP_DRAW_EXPLOSION, 0, 0)) {
            saw_explosion++;
            CHECK(d[0].x == 180.0f && d[0].y == 150.0f, "the explosion is on the loser (%.0f,%.0f)", d[0].x, d[0].y);
        }
        if (items(d, MAP_DRAW_LABEL, 0, 0) == 1) {
            saw_label++;
            CHECK(d[0].hp == 7, "the label shows the hit points of the winner");
            CHECK(d[0].tone == MAP_LABEL_WIN, "green: the player won");
            CHECK(d[0].x == 150.0f, "over the winner (x %.0f)", d[0].x);
        }
        if (step >= MAP_ANIM_LUNGE_FRAMES) {
            CHECK(!map_anim_hides(1), "frame %d: the winner stands on its tile again", step);
        }
        tick_frames(1, true);
    }
    max_frames = step;
    CHECK(saw_explosion >= MAP_ANIM_EXPLODE_STEP * MAP_ANIM_EXPLODE_PICS - 1, "explosion shown for %d frames", saw_explosion);
    CHECK(saw_label >= 40 && saw_label <= 45, "the label shows about 700 ms: %d frames", saw_label);
    CHECK(max_frames <= 54, "all of it takes at most 900 ms: %d frames", max_frames);

    // The player's unit loses.
    setup(false);
    put_fight(1, 0, 5, 5, 0, 2, 1, 6, 5, 4);
    map_anim_tick(true, true, &s_hooks);
    CHECK(count_edits(MAP_EDIT_LEAVE, 1) == 1, "the attacker is the loser");
    tick_frames(MAP_ANIM_HIT_FRAME + 3, true);
    CHECK(items(d, MAP_DRAW_LABEL, 0, 0) == 1 && d[0].tone == MAP_LABEL_LOSS && d[0].hp == 4, "red, 4 HP");
    CHECK(d[0].x == 180.0f, "over the winner, who is the defender");
    int units = items(d, MAP_DRAW_UNIT, 0, 0);
    CHECK(units == 1 && d[0].alpha < 1.0f, "the attacker fades out where it stands: %d, alpha %.2f", units, units ? d[0].alpha : -1.0f);
    CHECK(units == 1 && d[0].front, "the lunging attacker is drawn in front");
    CHECK(items(d, MAP_DRAW_EXPLOSION, 0, 0) == 1 && d[0].x > 150.0f,
          "the blast follows the lunging attacker (x %.1f)", d[0].x);
    tick_frames(MAP_ANIM_FIGHT_FRAMES, true);
    CHECK(!map_anim_active() && !map_anim_hides(1), "over");
}

static void test_fight_both_alive(void)
{
    setup(false);
    put_fight(1, 0, 5, 5, 8, 2, 1, 6, 5, 3);
    map_anim_tick(true, true, &s_hooks);
    MapDraw d[8];
    int explosions = 0, units = 0, fading = 0;
    for (int i = 0; i < MAP_ANIM_FIGHT_FRAMES; i++) {
        explosions += items(d, MAP_DRAW_EXPLOSION, 0, 0);
        units = items(d, MAP_DRAW_UNIT, 0, 0);
        for (int k = 0; k < units; k++) fading += d[k].alpha < 1.0f;
        tick_frames(1, true);
    }
    CHECK(explosions == 0, "no explosion when no one dies");
    CHECK(fading == 0, "no one fades");
    CHECK(count_edits(MAP_EDIT_LEAVE, 1) + count_edits(MAP_EDIT_LEAVE, 2) == 0, "the cache keeps both");
    CHECK(!map_anim_hides(2), "the defender is never hidden");
}

static void test_animations_off(void)
{
    setup(false);
    put_move(5, 1, 3, 3, 4, 3);
    map_anim_tick(false, true, &s_hooks);
    CHECK(!map_anim_active() && !map_anim_hides(5), "no glide");
    CHECK(count_edits(MAP_EDIT_LEAVE, 5) == 1 && count_edits(MAP_EDIT_ARRIVE, 5) == 1,
          "the unit jumps in the cache");

    setup(false);
    put_fight(1, 0, 5, 5, 7, 2, 1, 6, 5, 0);
    map_anim_tick(false, true, &s_hooks);
    MapDraw d[8];
    CHECK(count_edits(MAP_EDIT_LEAVE, 2) == 1, "the loser is gone at once");
    CHECK(!map_anim_hides(1) && !map_anim_hides(2), "nothing is drawn by the fight");
    CHECK(items(d, MAP_DRAW_LABEL, 0, 0) == 1 && d[0].hp == 7, "but the label shows");
    CHECK(items(d, MAP_DRAW_EXPLOSION, 0, 0) == 0 && items(d, MAP_DRAW_UNIT, 0, 0) == 0, "and nothing else");
    tick_frames(MAP_ANIM_LABEL_FRAMES + 1, false);
    CHECK(items(d, MAP_DRAW_LABEL, 0, 0) == 0 && !map_anim_active(), "it goes after 700 ms");
}

static void test_reset_and_panel(void)
{
    setup(false);
    put_move(5, 1, 3, 3, 4, 3);
    put_move(6, 1, 3, 4, 4, 4);
    map_anim_tick(true, true, &s_hooks);
    CHECK(map_anim_active(), "running");
    map_anim_reset();
    MapDraw d[8];
    CHECK(!map_anim_active() && !map_anim_hides(5) && map_anim_draw_list(0, 0, d, 8) == 0, "reset drops all");

    setup(false);
    put_move(5, 1, 3, 3, 4, 3);
    map_anim_tick(true, false, &s_hooks); // a panel covers the map
    CHECK(!map_anim_active() && s_head == s_tail, "the events are taken and dropped");
    CHECK(s_n_edits == 0, "and change nothing");
}

static void test_unseen_edge(void)
{
    // A unit that comes out of the fog: it appears at the edge and fades in.
    setup(false);
    s_unseen_x = 3;
    put_move(5, 1, 3, 3, 4, 3);
    map_anim_tick(true, true, &s_hooks);
    MapDraw d[4];
    CHECK(items(d, MAP_DRAW_UNIT, 0, 0) == 1 && d[0].alpha < 0.2f, "invisible at the start, alpha %.2f", d[0].alpha);
    CHECK(d[0].x > 90.0f, "it starts at the edge between the tiles, x %.1f", d[0].x);
    // One that goes into the fog.
    setup(false);
    s_unseen_x = 4;
    put_move(5, 1, 3, 3, 4, 3);
    map_anim_tick(true, true, &s_hooks);
    CHECK(items(d, MAP_DRAW_UNIT, 0, 0) == 1 && d[0].alpha > 0.9f, "visible at the start");
    tick_frames(MAP_ANIM_GLIDE_FRAMES - 1, true);
    CHECK(items(d, MAP_DRAW_UNIT, 0, 0) == 1 && d[0].alpha < 0.3f && d[0].x < 106.0f, "gone at the edge, x %.1f alpha %.2f", d[0].x, d[0].alpha);
    // Not on the screen at all.
    setup(false);
    s_unseen_x = 3;
    put_move(5, 1, 3, 3, 3, 4);
    map_anim_tick(true, true, &s_hooks);
    CHECK(!map_anim_active(), "both ends unseen: no animation");
}

static void test_edit_apply(void)
{
    TileInfo t;
    memset(&t, 0, sizeof(t));
    t.visibility = 2;
    t.unit_owner = -1;
    t.unit_id = -1;
    t.city_owner = -1;
    MapEdit arrive = { .type = MAP_EDIT_ARRIVE, .id = 9, .owner = 2 };
    snprintf(arrive.name, sizeof(arrive.name), "Horsemen");
    map_edit_apply(&t, &arrive);
    CHECK(t.unit_id == 9 && t.unit_owner == 2 && t.num_units == 1 && !strcmp(t.unit_name, "Horsemen"), "arrives on an empty tile");
    MapEdit arrive2 = { .type = MAP_EDIT_ARRIVE, .id = 10, .owner = 2 };
    snprintf(arrive2.name, sizeof(arrive2.name), "Archers");
    map_edit_apply(&t, &arrive2);
    CHECK(t.num_units == 2 && t.unit_id == 9, "joins a stack, the top stays");
    map_edit_apply(&t, &arrive);
    CHECK(t.num_units == 2, "the map was read while the unit was on its way: it is not counted twice");
    MapEdit leave = { .type = MAP_EDIT_LEAVE, .id = 9 };
    map_edit_apply(&t, &leave);
    CHECK(t.num_units == 1 && t.unit_owner == 2, "one is left");
    MapEdit leave2 = { .type = MAP_EDIT_LEAVE, .id = 10 };
    map_edit_apply(&t, &leave2);
    CHECK(t.num_units == 1, "a unit that is not on top leaves the count alone when it is the last: stale data");
    t.unit_id = 10;
    map_edit_apply(&t, &leave2);
    CHECK(t.num_units == 0 && t.unit_owner == -1 && t.unit_id == -1, "the last one leaves, the tile is empty");
    t.visibility = 1;
    map_edit_apply(&t, &arrive);
    CHECK(t.num_units == 0 && t.unit_owner == -1, "a fogged tile shows no unit");
}

static void test_units_left(void)
{
    setup(false);
    put_move(5, 1, 3, 3, 4, 3);
    map_anim_tick(true, true, &s_hooks);
    bool show;
    CHECK(map_anim_units_left(1, 5, &show) == 0 && !show, "a lone gliding unit: nothing left");
    CHECK(map_anim_units_left(3, 5, &show) == 2 && !show, "top of a stack of three");
    CHECK(map_anim_units_left(3, 6, &show) == 3 && show, "another one on top");
}

int main(void)
{
    test_one_move();
    test_chain();
    test_wrap();
    test_teleport();
    test_more_than_places();
    test_fight_won_and_lost();
    test_fight_both_alive();
    test_animations_off();
    test_reset_and_panel();
    test_unseen_edge();
    test_edit_apply();
    test_units_left();
    printf("%d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
