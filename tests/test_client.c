// Plays real games through the client's game_loop.c on a PC, without a 3DS.
// Run it with scripts/check.sh. Usage: test_client <file.serv> <turns>
//
// The engine calls freeciv3ds_process_pending_actions() from its main loop at
// the point where the 3DS client's requests are applied. Here that name is
// taken by the test, which runs its checks there and calls the client's own
// function (renamed when game_loop.c is compiled) to apply its requests.
#include "fc_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "actions.h"
#include "city.h"
#include "citytools.h"
#include "effects.h"
#include "extras.h"
#include "game.h"
#include "government.h"
#include "improvement.h"
#include "map.h"
#include "maphand.h"
#include "movement.h"
#include "player.h"
#include "srv_main.h"
#include "terrain.h"
#include "tile.h"
#include "unit.h"
#include "unittools.h"

#include "game_loop.h"
#include "minimap_frame.h"
#include "options.h"
#include "view.h"

extern void client_process_pending_actions(void);
extern struct player *get_pov_player(void);

static int s_checks, s_failures, s_turns;

#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { \
        s_failures++; \
        printf("FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        putchar('\n'); \
    } \
} while (0)

void fc3ds_server_start(bool is_new_3ds) {}
void fc3ds_server_mark_work_pending(void) {}

static struct unit *find_unit(struct tile *ptile, const char *name, int not_id)
{
    unit_list_iterate(ptile->units, punit) {
        if (!strcmp(unit_rule_name(punit), name) && punit->id != not_id) {
            return punit;
        }
    } unit_list_iterate_end;
    return NULL;
}

static const char *press_x(int unit_id)
{
    static char notice[64];
    notice[0] = '\0';
    freeciv_request_unit_action(unit_id, UNIT_ACTION_CONTEXT);
    client_process_pending_actions();
    freeciv_take_action_notice(notice, sizeof(notice));
    return notice;
}

// Every unit in the starting stack can be selected, starting with a founder.
static void test_selection(struct tile *home, int x, int y)
{
    int founder = select_founder_on_tile(x, y);
    struct unit *punit = game_unit_by_number(founder);
    CHECK(punit && unit_can_do_action(punit, ACTION_FOUND_CITY),
          "a new game doesn't select a unit that can found a city");
    CHECK(select_pov_unit_on_tile(x, y, founder, false) == founder,
          "holding the stylus changes the selection");

    int size = unit_list_size(home->units), reached = 1;
    for (int id = select_pov_unit_on_tile(x, y, founder, true);
         id != founder && reached <= size;
         id = select_pov_unit_on_tile(x, y, id, true)) {
        reached++;
    }
    CHECK(reached == size, "taps reach %d of %d stacked units", reached, size);

    TileInfo info;
    get_tile_info(x, y, &info);
    tile_info_show_unit(&info, x, y, founder);
    CHECK(info.unit_id == founder, "the selected unit isn't the one shown");
}

// X and its message agree with what the engine allows, on every land tile.
static void test_x_on_every_tile(struct unit *worker)
{
    static const enum extra_cause causes[] = { EC_ROAD, EC_IRRIGATION, EC_MINE };
    static const enum unit_activity acts[] = { ACTIVITY_GEN_ROAD, ACTIVITY_IRRIGATE,
                                               ACTIVITY_MINE };
    struct tile *home = unit_tile(worker);
    int wrong = 0;

    whole_map_iterate(&(wld.map), ptile) {
        if (is_ocean_tile(ptile) || tile_city(ptile) || unit_list_size(ptile->units)) {
            continue;
        }
        worker->tile = ptile;
        bool can = false;
        for (int i = 0; i < 3; i++) {
            struct extra_type *target = next_extra_for_tile(ptile, causes[i],
                                                            unit_owner(worker), worker);
            can = can || (target
                          && can_unit_do_activity_targeted(&(wld.map), worker, acts[i],
                                                           activity_default_action(acts[i]),
                                                           target));
        }
        bool says_building = !strncmp(press_x(worker->id), "Building", 8);
        bool builds = worker->activity != ACTIVITY_IDLE;
        wrong += builds != can || says_building != can;
        set_unit_activity(worker, ACTIVITY_IDLE, ACTION_NONE);
    } whole_map_iterate_end;
    worker->tile = home;
    CHECK(wrong == 0, "X disagrees with the engine on %d tiles", wrong);
}

static void test_tile_details(int x, int y)
{
    TileDetails details;
    get_tile_details(x, y, &details);
    CHECK(details.explored && details.terrain[0], "no terrain on the home tile");
    CHECK(details.food + details.shields + details.trade > 0, "home tile yields nothing");

    int w, h, leaks = 0;
    get_map_dimensions(&w, &h);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            TileInfo info;
            get_tile_info(x, y, &info);
            get_tile_details(x, y, &details);
            leaks += details.explored != (info.visibility != 0)
                     || (!details.explored && details.terrain[0]);
        }
    }
    CHECK(leaks == 0, "%d tiles show terrain the player hasn't explored, or hide it", leaks);
}

static void test_found_city(struct player *pov, struct tile *home, int x, int y)
{
    int first = select_founder_on_tile(x, y);
    press_x(first);
    CHECK(city_list_size(pov->cities) == 1 && !game_unit_by_number(first),
          "X on Settlers didn't found a city");
    MessageLine msg;
    CHECK(get_message_lines(&msg, 1) == 1 && strstr(msg.text, "You have founded"),
          "Freeciv's message about the new city isn't in the log");

    struct unit *second = find_unit(home, "Settlers", first);
    if (second) {
        CHECK(!strcmp(press_x(second->id), "There is already a city here"),
              "no reason given for a second city on the same tile");
        adjc_iterate(&(wld.map), home, ptile) {
            if (!is_ocean_tile(ptile) && !tile_city(ptile)) {
                second->tile = ptile;
                const char *notice = press_x(second->id);
                CHECK(!strcmp(notice, "Too close to another city"),
                      "next to a city, X says \"%s\"", notice);
                second->tile = home;
                break;
            }
        } adjc_iterate_end;
    }
}

// A land tile with no city and no units, or NULL.
static struct tile *empty_land_tile(void)
{
    struct tile *found = NULL;
    whole_map_iterate(&(wld.map), ptile) {
        if (!found && !is_ocean_tile(ptile) && !tile_city(ptile)
            && !unit_list_size(ptile->units)) {
            found = ptile;
        }
    } whole_map_iterate_end;
    return found;
}

// What the client reads of a city: its style, picture, walls and units. The
// home city is checked for its style. A second city, on a tile of its own, is
// used for the rest, and removed again.
static void test_city_tiles(struct player *pov, struct tile *home)
{
    int x, y;
    TileInfo info;
    index_to_native_pos(&x, &y, tile_index(home));
    get_tile_info(x, y, &info);
    CHECK(info.city_id >= 0, "no city on the home tile");
    CHECK(!strncmp(info.city_style, "city.", 5), "the home city's style is \"%s\"",
          info.city_style);

    struct tile *ptile = empty_land_tile();
    struct unit_type *warriors = unit_type_by_rule_name("Warriors");
    CHECK(ptile && warriors, "no empty land tile or no Warriors for the city tests");
    if (!ptile || !warriors) {
        return;
    }
    create_city(pov, ptile, "3DS Test", pov);
    struct city *pcity = tile_city(ptile);
    CHECK(pcity != NULL, "create_city() made no city");
    if (!pcity) {
        return;
    }
    index_to_native_pos(&x, &y, tile_index(ptile));

    get_tile_info(x, y, &info);
    CHECK(!info.city_occupied, "an empty city reports units");
    struct unit *punit = create_unit(pov, ptile, warriors, 0, pcity->id, 0);
    CHECK(punit != NULL, "create_unit() made no unit in the test city");
    get_tile_info(x, y, &info);
    CHECK(info.city_occupied, "a city with a unit reports none");

    // The picture steps up at sizes 4, 8, 12 and 16 in classic.
    static const int sizes[4] = { 4, 8, 12, 16 };
    int image[4];
    for (int i = 0; i < 4; i++) {
        city_size_set(pcity, sizes[i]);
        get_tile_info(x, y, &info);
        image[i] = info.city_image;
    }
    CHECK(image[0] < image[1] && image[1] < image[2] && image[2] < image[3],
          "city_image doesn't grow with the size: %d, %d, %d, %d",
          image[0], image[1], image[2], image[3]);

    get_tile_info(x, y, &info);
    bool walls_before = info.city_walls;
    city_add_improvement(pcity, improvement_by_rule_name("City Walls"));
    get_tile_info(x, y, &info);
    CHECK(!walls_before && info.city_walls, "City Walls don't show on the city tile");

    if (punit) {
        wipe_unit(punit, ULR_DISBANDED, NULL);
    }
    remove_city(pcity);
}

// Presses the D-Pad towards the first free land tile next to the unit. Returns
// whether the unit got there. `notice` gets the message, if there is one.
static bool press_dpad(struct unit *punit, char *notice, size_t n)
{
    struct tile *from = unit_tile(punit);
    struct tile *to = NULL;
    MoveDir dir = MOVE_DIR_NORTH;
    for (int d = 0; d < 8 && !to; d++) {
        static const enum direction8 dirs[8] = { DIR8_NORTH, DIR8_NORTHEAST, DIR8_EAST,
            DIR8_SOUTHEAST, DIR8_SOUTH, DIR8_SOUTHWEST, DIR8_WEST, DIR8_NORTHWEST };
        struct tile *ptile = mapstep(&(wld.map), from, dirs[d]);
        if (ptile && !is_ocean_tile(ptile) && !tile_city(ptile)
            && !unit_list_size(ptile->units)) {
            to = ptile;
            dir = (MoveDir)d;
        }
    }
    CHECK(to != NULL, "no free land tile next to the test unit");
    int id = punit->id;
    notice[0] = '\0';
    freeciv_take_action_notice(notice, n); // drops an old one
    notice[0] = '\0';
    freeciv_request_unit_move(id, dir);
    client_process_pending_actions();
    freeciv_take_action_notice(notice, n);
    punit = game_unit_by_number(id);
    return to && punit && unit_tile(punit) == to;
}

// Grassland or Plains with no city and no units, where Workers have a job, or NULL.
static struct tile *workable_tile(void)
{
    struct tile *found = NULL;
    whole_map_iterate(&(wld.map), ptile) {
        const char *terrain = tile_terrain(ptile) ? terrain_rule_name(tile_terrain(ptile)) : "";
        if (!found && (!strcmp(terrain, "Grassland") || !strcmp(terrain, "Plains"))
            && !tile_city(ptile) && !unit_list_size(ptile->units)) {
            found = ptile;
        }
    } whole_map_iterate_end;
    return found;
}

// The D-Pad moves a unit whatever it is doing, as goto does. The engine only
// moves idle units.
static void test_move_busy_units(struct player *pov)
{
    static const struct { const char *type; enum unit_activity activity; } cases[] = {
        { "Warriors", ACTIVITY_IDLE }, { "Warriors", ACTIVITY_FORTIFYING },
        { "Warriors", ACTIVITY_FORTIFIED }, { "Warriors", ACTIVITY_SENTRY },
        { "Workers", ACTIVITY_LAST }, // whatever X starts
    };
    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        struct tile *ptile = workable_tile();
        struct unit *punit = ptile ? create_unit(pov, ptile, unit_type_by_rule_name(cases[i].type),
                                                 0, 0, -1) : NULL;
        CHECK(punit != NULL, "no unit for the move tests");
        if (!punit) {
            return;
        }
        int id = punit->id;
        char notice[64];
        if (cases[i].activity == ACTIVITY_LAST) {
            press_x(id);
            CHECK(punit->activity != ACTIVITY_IDLE, "X gives the Workers no job");
        } else {
            set_unit_activity(punit, cases[i].activity, activity_default_action(cases[i].activity));
        }
        enum unit_activity before = punit->activity;
        const char *name = unit_activity_name(before);

        // Without moves left it stays, keeps its activity, and says why.
        int moves = punit->moves_left;
        punit->moves_left = 0;
        CHECK(!press_dpad(punit, notice, sizeof(notice)), "%s moves without moves left", name);
        CHECK(!strcmp(notice, "No moves left this turn"), "%s without moves says \"%s\"",
              name, notice);
        CHECK(punit->activity == before, "%s stops without a move", name);

        punit->moves_left = moves;
        CHECK(press_dpad(punit, notice, sizeof(notice)), "the D-Pad doesn't move a unit with activity %s",
              name);
        punit = game_unit_by_number(id);
        if (punit) {
            wipe_unit(punit, ULR_DISBANDED, NULL);
        }
    }
}

// --- Land units on ships -----------------------------------------------------
// A coast painted on the open map: s_land with an inland strip west of it, two
// ocean tiles east of it, and a second island behind them.
static struct tile *s_land, *s_inland, *s_sea, *s_sea2, *s_isle;
static struct { struct terrain *terrain; bv_extras extras; } s_old_terrain[81];
static struct tile *s_painted[81];
static int s_painted_count;

static struct tile *step(struct tile *ptile, enum direction8 dir, int n)
{
    while (ptile && n-- > 0) {
        ptile = mapstep(&(wld.map), ptile, dir);
    }
    return ptile;
}

static bool paint_coast(struct player *pov)
{
    struct tile *center = NULL;
    whole_map_iterate(&(wld.map), ptile) {
        bool free_area = !center;
        if (free_area) {
            int n = 0;
            square_iterate(&(wld.map), ptile, 4, near) {
                free_area = free_area && !tile_city(near) && !unit_list_size(near->units);
                n++;
            } square_iterate_end;
            if (free_area && n == 9 * 9) {
                center = ptile;
            }
        }
    } whole_map_iterate_end;
    if (!center) {
        return false;
    }
    struct terrain *ocean = terrain_by_rule_name("Ocean");
    struct terrain *grass = terrain_by_rule_name("Grassland");
    s_painted_count = 0;
    square_iterate(&(wld.map), center, 4, ptile) {
        int i = s_painted_count++;
        s_painted[i] = ptile;
        s_old_terrain[i].terrain = tile_terrain(ptile);
        s_old_terrain[i].extras = ptile->extras;
        BV_CLR_ALL(ptile->extras);
        tile_set_terrain(ptile, ocean);
    } square_iterate_end;
    s_land = center;
    s_inland = step(center, DIR8_WEST, 3);
    s_sea = step(center, DIR8_EAST, 1);
    s_sea2 = step(center, DIR8_EAST, 2);
    s_isle = step(center, DIR8_EAST, 3);
    for (int i = 0; i <= 3; i++) {
        tile_set_terrain(step(center, DIR8_WEST, i), grass);
    }
    tile_set_terrain(s_isle, grass);
    // Goto plans straight through tiles the player has never seen.
    for (int i = 0; i < s_painted_count; i++) {
        map_show_tile(pov, s_painted[i]);
    }
    return true;
}

static void clear_coast(void)
{
    for (int i = 0; i < s_painted_count; i++) {
        struct tile *ptile = s_painted[i];
        struct city *pcity = tile_city(ptile);
        // Cargo goes with its ship, so take the units one at a time.
        while (unit_list_size(ptile->units)) {
            wipe_unit(unit_list_get(ptile->units, 0), ULR_DISBANDED, NULL);
        }
        if (pcity) {
            remove_city(pcity);
        }
    }
}

static void unpaint_coast(void)
{
    clear_coast();
    for (int i = 0; i < s_painted_count; i++) {
        tile_set_terrain(s_painted[i], s_old_terrain[i].terrain);
        s_painted[i]->extras = s_old_terrain[i].extras;
    }
}

static struct unit *spawn(struct player *pplayer, struct tile *ptile, const char *type)
{
    struct unit *punit = create_unit(pplayer, ptile, unit_type_by_rule_name(type), 0, 0, -1);
    CHECK(punit != NULL, "no %s for the ship tests", type);
    return punit;
}

static struct unit *spawn_aboard(struct player *pplayer, struct unit *ship, const char *type)
{
    struct unit *punit = create_unit_full(pplayer, unit_tile(ship),
                                          unit_type_by_rule_name(type), 0, 0, -1, -1, ship);
    CHECK(punit && unit_transport_get(punit) == ship, "no %s aboard", type);
    return punit;
}

static char s_said[64];

static const char *said(void)
{
    client_process_pending_actions();
    s_said[0] = '\0';
    freeciv_take_action_notice(s_said, sizeof(s_said));
    return s_said;
}

static const char *dpad_to(struct unit *punit, struct tile *dst)
{
    for (int d = 0; d < 8; d++) {
        static const enum direction8 dirs[8] = { DIR8_NORTH, DIR8_NORTHEAST, DIR8_EAST,
            DIR8_SOUTHEAST, DIR8_SOUTH, DIR8_SOUTHWEST, DIR8_WEST, DIR8_NORTHWEST };
        if (mapstep(&(wld.map), unit_tile(punit), dirs[d]) == dst) {
            freeciv_request_unit_move(punit->id, (MoveDir)d);
            return said();
        }
    }
    CHECK(false, "the D-Pad target isn't next to the unit");
    return "";
}

static const char *goto_tile(struct unit *punit, struct tile *dst)
{
    int x, y;
    index_to_native_pos(&x, &y, tile_index(dst));
    freeciv_request_unit_goto(punit->id, x, y);
    return said();
}

static bool at(const struct unit *punit, const struct tile *ptile, const struct unit *ship)
{
    return unit_tile(punit) == ptile && unit_transport_get(punit) == ship;
}

// Cases 1 to 3: aboard, sailing, and ashore again.
static void test_ship_trip(struct player *pov)
{
    struct unit *ship = spawn(pov, s_sea, "Trireme");
    struct unit *a = spawn(pov, s_land, "Warriors");
    struct unit *b = spawn(pov, s_land, "Settlers");
    struct unit *c = spawn(pov, s_land, "Warriors");

    dpad_to(a, s_sea);
    CHECK(at(a, s_sea, ship), "the D-Pad doesn't put Warriors aboard");
    dpad_to(b, s_sea);
    CHECK(at(b, s_sea, ship), "the D-Pad doesn't put Settlers aboard");
    const char *n = dpad_to(c, s_sea);
    CHECK(at(c, s_land, NULL) && !strcmp(n, "The Trireme is full"),
          "onto a full ship: \"%s\"", n);
    n = dpad_to(c, step(s_land, DIR8_NORTHEAST, 1));
    CHECK(at(c, s_land, NULL) && !strcmp(n, "No ship there"), "onto open water: \"%s\"", n);

    dpad_to(ship, s_sea2);
    CHECK(at(a, s_sea2, ship) && at(b, s_sea2, ship), "cargo doesn't follow the D-Pad");
    ship->moves_left = unit_move_rate(ship);
    goto_tile(ship, s_sea);
    CHECK(at(a, s_sea, ship) && at(b, s_sea, ship), "cargo doesn't follow Goto");

    static const enum unit_activity acts[] = { ACTIVITY_IDLE, ACTIVITY_SENTRY,
                                               ACTIVITY_FORTIFYING };
    for (int i = 0; i < ARRAY_SIZE(acts); i++) {
        struct unit *p = i ? spawn_aboard(pov, ship, "Warriors") : a;
        set_unit_activity(p, acts[i], activity_default_action(acts[i]));
        p->moves_left = unit_move_rate(p); // the next turn
        n = dpad_to(p, s_land);
        CHECK(at(p, s_land, NULL), "%s passenger doesn't land: \"%s\"",
              unit_activity_name(acts[i]), n);
        wipe_unit(p, ULR_DISBANDED, NULL);
    }
    tile_add_extra(s_land, extra_type_by_rule_name("Hut"));
    int id = b->id;
    b->moves_left = unit_move_rate(b);
    n = dpad_to(b, s_land);
    b = game_unit_by_number(id);
    CHECK(!b || at(b, s_land, NULL), "a passenger doesn't land on a hut: \"%s\"", n);
    clear_coast();
    tile_remove_extra(s_land, extra_type_by_rule_name("Hut"));

    create_city(pov, s_land, "3DS Harbor", pov);
    ship = spawn(pov, s_sea, "Transport");
    a = spawn_aboard(pov, ship, "Warriors");
    dpad_to(a, s_land);
    CHECK(at(a, s_land, NULL), "a passenger doesn't land in an own city");
    clear_coast();
}

// Cases 4 and 5: the ship and the unit in the same port.
static void test_ship_port(struct player *pov)
{
    create_city(pov, s_land, "3DS Harbor", pov);
    struct unit *a = spawn(pov, s_land, "Warriors");
    struct unit *ship = spawn(pov, s_land, "Trireme");

    const char *n = press_x(a->id);
    CHECK(at(a, s_land, ship) && !strcmp(n, "Boarded the Trireme"), "X in port: \"%s\"", n);
    n = press_x(a->id);
    CHECK(at(a, s_land, NULL) && !strcmp(n, "Left the Trireme"), "second X in port: \"%s\"", n);

    // Settlers can't found on a city, so X boards. Workers board before a job.
    struct unit *b = spawn(pov, s_land, "Settlers");
    press_x(b->id);
    CHECK(at(b, s_land, ship), "X doesn't put Settlers aboard in port");
    struct unit *w = spawn(pov, s_land, "Workers");
    press_x(w->id);
    CHECK(at(w, s_land, ship) && w->activity == ACTIVITY_IDLE,
          "X doesn't put Workers aboard in port");
    n = press_x(a->id);
    CHECK(at(a, s_land, NULL) && !strcmp(n, "The Trireme is full"),
          "X next to a full ship: \"%s\"", n);

    set_unit_activity(a, ACTIVITY_SENTRY, ACTION_NONE); // the ship must leave it
    dpad_to(ship, s_sea);
    CHECK(at(b, s_sea, ship) && at(w, s_sea, ship) && at(a, s_land, NULL),
          "the ship doesn't leave port with exactly its cargo");
    ship->moves_left = unit_move_rate(ship);
    dpad_to(ship, s_land);
    CHECK(at(b, s_land, ship), "cargo doesn't arrive in port");
    b->moves_left = unit_move_rate(b);
    n = dpad_to(b, step(s_land, DIR8_WEST, 1));
    CHECK(at(b, step(s_land, DIR8_WEST, 1), NULL), "no way from a ship in port to land: \"%s\"", n);
    w->moves_left = unit_move_rate(w);
    press_x(w->id);
    CHECK(at(w, s_land, NULL), "X doesn't take Workers off the ship in port");
    clear_coast();
}

// A refused step always says something, and B puts units to sleep that can't fortify.
static void test_ship_refusals(struct player *pov)
{
    struct unit *ship = spawn(pov, s_sea, "Trireme");
    const char *n = dpad_to(ship, s_land);
    CHECK(at(ship, s_sea, NULL) && !strcmp(n, "The Trireme can't go there"),
          "a ship onto land: \"%s\"", n);
    freeciv_request_unit_action(ship->id, UNIT_ACTION_FORTIFY_SENTRY);
    client_process_pending_actions();
    CHECK(ship->activity == ACTIVITY_SENTRY, "B doesn't put a ship on sentry");

    struct unit *a = spawn(pov, s_land, "Warriors");
    dpad_to(a, s_sea);
    freeciv_request_unit_action(a->id, UNIT_ACTION_FORTIFY_SENTRY);
    client_process_pending_actions();
    CHECK(at(a, s_sea, ship) && a->activity == ACTIVITY_SENTRY,
          "B doesn't put a passenger on sentry");
    clear_coast();
}

// Case 6: Goto.
static void test_ship_goto(struct player *pov)
{
    struct unit *ship = spawn(pov, s_sea, "Trireme");
    struct unit *a = spawn(pov, s_land, "Warriors");
    const char *n = goto_tile(a, s_sea);
    CHECK(at(a, s_sea, ship), "Goto doesn't put Warriors aboard: \"%s\"", n);

    a->moves_left = unit_move_rate(a);
    n = goto_tile(a, s_inland);
    CHECK(unit_tile(a) != s_sea && !unit_transported(a), "a passenger's Goto inland: \"%s\"", n);

    struct unit *b = spawn(pov, s_land, "Warriors");
    n = goto_tile(b, s_isle);
    CHECK(at(b, s_land, NULL) && !strcmp(n, "No route there"), "Goto another island: \"%s\"", n);
    n = goto_tile(b, step(s_land, DIR8_NORTHEAST, 1));
    CHECK(at(b, s_land, NULL) && !strcmp(n, "No ship there"), "Goto open water: \"%s\"", n);
    spawn_aboard(pov, ship, "Warriors");
    spawn_aboard(pov, ship, "Warriors");
    n = goto_tile(b, s_sea);
    CHECK(at(b, s_land, NULL) && !strcmp(n, "The Trireme is full"), "Goto a full ship: \"%s\"", n);
    clear_coast();
}

// Cases 7 and 8: attacks from a ship, no moves left, and a ship that sinks.
static void test_ship_trouble(struct player *pov)
{
    struct player *other = NULL;
    players_iterate(pplayer) {
        if (pplayer != pov && !other) {
            other = pplayer;
        }
    } players_iterate_end;
    CHECK(other != NULL, "no second player");
    if (other) {
        struct player_diplstate *ds = player_diplstate_get(pov, other);
        struct player_diplstate *back = player_diplstate_get(other, pov);
        enum diplstate_type old = ds->type, old_back = back->type;
        ds->type = back->type = DS_WAR;

        struct unit *ship = spawn(pov, s_sea, "Transport");
        struct unit *a = spawn_aboard(pov, ship, "Warriors");
        spawn(other, s_land, "Warriors");
        const char *n = dpad_to(a, s_land);
        CHECK(at(a, s_sea, ship) && !strcmp(n, "Can't attack from a ship"),
              "attack from a ship: \"%s\"", n);
        n = goto_tile(a, s_land);
        CHECK(at(a, s_sea, ship) && !strcmp(n, "Can't attack from a ship"),
              "Goto attack from a ship: \"%s\"", n);
        while (unit_list_size(s_land->units)) {
            wipe_unit(unit_list_get(s_land->units, 0), ULR_DISBANDED, NULL);
        }
        create_city(other, s_land, "3DS Enemy", other);
        n = dpad_to(a, s_land);
        CHECK(at(a, s_sea, ship) && !strcmp(n, "Can't attack from a ship"),
              "conquest from a ship: \"%s\"", n);
        clear_coast();
        ds->type = old;
        back->type = old_back;
    }

    struct unit *ship = spawn(pov, s_sea, "Trireme");
    struct unit *a = spawn_aboard(pov, ship, "Warriors");
    a->moves_left = 0;
    const char *n = dpad_to(a, s_land);
    CHECK(at(a, s_sea, ship) && !strcmp(n, "No moves left this turn"), "landing: \"%s\"", n);
    ship->moves_left = 0;
    n = dpad_to(ship, s_sea2);
    CHECK(at(a, s_sea, ship) && !strcmp(n, "No moves left this turn"), "sailing: \"%s\"", n);

    // The client still has the passenger selected when the ship goes down.
    int id = a->id, x, y;
    wipe_unit(ship, ULR_KILLED, NULL);
    CHECK(!game_unit_by_number(id), "a passenger survives its ship");
    CHECK(!find_unit_tile_by_id(id, &x, &y) && !strcmp(press_x(id), ""),
          "a drowned passenger is still there");
    freeciv_request_unit_move(id, MOVE_DIR_WEST);
    freeciv_request_unit_goto(id, 0, 0);
    client_process_pending_actions();
    clear_coast();
}

// What the top screen says, and what a tap on a ship picks.
static void test_ship_info(struct player *pov)
{
    struct unit *ship = spawn(pov, s_sea, "Trireme");
    struct unit *a = spawn_aboard(pov, ship, "Warriors");
    int x, y;
    index_to_native_pos(&x, &y, tile_index(s_sea));
    TileInfo info;
    get_tile_info(x, y, &info);
    CHECK(info.unit_id == ship->id, "the map shows the %s, not the ship", info.unit_name);
    CHECK(select_pov_unit_on_tile(x, y, -1, false) == ship->id, "a tap picks the passenger");
    CHECK(select_pov_unit_on_tile(x, y, ship->id, true) == a->id
          && select_pov_unit_on_tile(x, y, a->id, true) == ship->id,
          "taps don't go through the ship and its passenger");
    tile_info_show_unit(&info, x, y, ship->id);
    CHECK(!strcmp(info.unit_carry, "Cargo 1/2"), "ship: \"%s\"", info.unit_carry);
    tile_info_show_unit(&info, x, y, a->id);
    CHECK(!strcmp(info.unit_carry, "Aboard Trireme"), "passenger: \"%s\"", info.unit_carry);
    clear_coast();
}

static void test_ships(struct player *pov)
{
    bool painted = paint_coast(pov);
    CHECK(painted, "no free area for the ship tests");
    if (!painted) {
        return;
    }
    test_ship_trip(pov);
    test_ship_port(pov);
    test_ship_refusals(pov);
    test_ship_goto(pov);
    test_ship_trouble(pov);
    test_ship_info(pov);
    unpaint_coast();
}

// --- Declaring war and ending treaties ---------------------------------------

static struct player *first_ai(struct player *pov)
{
    players_iterate_alive(pplayer) {
        if (pplayer != pov && !is_barbarian(pplayer)) {
            return pplayer;
        }
    } players_iterate_alive_end;
    return NULL;
}

// Sets both sides of the pair, as the engine does when a treaty takes effect.
static void set_diplstate(struct player *p1, struct player *p2, enum diplstate_type type,
                          int turns)
{
    struct player_diplstate *ds12 = player_diplstate_get(p1, p2);
    struct player_diplstate *ds21 = player_diplstate_get(p2, p1);
    ds12->type = ds21->type = type;
    ds12->turns_left = ds21->turns_left = turns;
}

// Queues one cancel with other and returns the notice it leaves.
static const char *cancel_pact(struct player *other, char *notice, size_t n)
{
    notice[0] = '\0';
    freeciv_take_action_notice(notice, n); // drops an old one
    freeciv_request_diplomacy_cancel_pact(player_number(other));
    client_process_pending_actions();
    freeciv_take_action_notice(notice, n);
    return notice;
}

static const char *ds_name(enum diplstate_type type)
{
    static const char *names[] = { "armistice", "war", "ceasefire", "peace", "alliance",
                                   "no contact" };
    return names[type];
}

// Each state, what a cancel leads to, and the notice. "%s" is the name.
static void test_end_treaty(struct player *pov, struct player *ai)
{
    static const struct {
        enum diplstate_type before;
        int turns;
        enum diplstate_type next;
        CancelCheck check;
        const char *notice;
        enum diplstate_type after;
    } cases[] = {
        { DS_PEACE, 0, DS_WAR, CANCEL_ALLOWED, "You are at war with %s", DS_WAR },
        { DS_CEASEFIRE, 12, DS_WAR, CANCEL_ALLOWED, "You are at war with %s", DS_WAR },
        { DS_ARMISTICE, 9, DS_WAR, CANCEL_ALLOWED, "You are at war with %s", DS_WAR },
        { DS_ALLIANCE, 0, DS_ARMISTICE, CANCEL_ALLOWED, "Now armistice with %s", DS_ARMISTICE },
        { DS_WAR, 0, DS_WAR, CANCEL_NOT_POSSIBLE, "Already at war with %s", DS_WAR },
        { DS_NO_CONTACT, 0, DS_NO_CONTACT, CANCEL_NOT_POSSIBLE, "No contact with %s",
          DS_NO_CONTACT },
    };
    enum diplstate_type saved = player_diplstate_get(pov, ai)->type;
    int saved_turns = player_diplstate_get(pov, ai)->turns_left;
    for (int i = 0; i < ARRAY_SIZE(cases); i++) {
        const char *from = ds_name(cases[i].before);
        set_diplstate(pov, ai, cases[i].before, cases[i].turns);

        DiploState ds;
        get_diplo_state(player_number(ai), &ds);
        CHECK(ds.state == (int)cases[i].before, "%s: the state reads as %d", from, ds.state);
        CHECK(ds.turns_left == cases[i].turns, "%s: %d turns left, want %d", from,
              ds.turns_left, cases[i].turns);
        CHECK(ds.cancel_state == (int)cases[i].next, "%s: a cancel leads to %d, want %d", from,
              ds.cancel_state, cases[i].next);
        CHECK(ds.cancel == cases[i].check, "%s: cancel check %d, want %d", from, ds.cancel,
              cases[i].check);

        char want[40], notice[64];
        snprintf(want, sizeof(want), cases[i].notice, player_name(ai));
        const char *got = cancel_pact(ai, notice, sizeof(notice));
        CHECK(!strcmp(got, want), "%s: notice \"%s\", want \"%s\"", from, got, want);
        CHECK(strlen(got) <= 39, "%s: the notice is %d characters", from, (int)strlen(got));
        CHECK(player_diplstate_get(pov, ai)->type == cases[i].after,
              "%s: the state became %d, want %d", from,
              player_diplstate_get(pov, ai)->type, cases[i].after);
    }
    set_diplstate(pov, ai, saved, saved_turns);
}

// Republic has a senate in classic: no cancel without a reason, and no war.
static void test_senate(struct player *pov, struct player *ai)
{
    struct government *old = pov->government;
    struct government *republic = government_by_rule_name("Republic");
    if (!republic) {
        printf("  skipped: classic has no Republic for the senate test\n");
        return;
    }
    enum diplstate_type saved = player_diplstate_get(pov, ai)->type;
    int saved_turns = player_diplstate_get(pov, ai)->turns_left;
    pov->government = republic;
    if (get_player_bonus(pov, EFT_HAS_SENATE) <= 0) {
        printf("  skipped: Republic has no senate in this ruleset\n");
        pov->government = old;
        return;
    }
    set_diplstate(pov, ai, DS_PEACE, 0);

    DiploState ds;
    get_diplo_state(player_number(ai), &ds);
    CHECK(ds.cancel == CANCEL_SENATE, "a senate doesn't block a cancel: check %d", ds.cancel);

    char notice[64];
    const char *got = cancel_pact(ai, notice, sizeof(notice));
    CHECK(!strcmp(got, "The senate blocks this"), "the senate says \"%s\"", got);
    CHECK(player_diplstate_get(pov, ai)->type == DS_PEACE, "the senate let the peace end");

    pov->government = old;
    set_diplstate(pov, ai, saved, saved_turns);
}

// The first free land tile next to from, and the direction to it, or NULL.
static struct tile *free_neighbour(struct tile *from, MoveDir *dir)
{
    static const enum direction8 dirs[8] = { DIR8_NORTH, DIR8_NORTHEAST, DIR8_EAST,
        DIR8_SOUTHEAST, DIR8_SOUTH, DIR8_SOUTHWEST, DIR8_WEST, DIR8_NORTHWEST };
    for (int d = 0; d < 8; d++) {
        struct tile *ptile = mapstep(&(wld.map), from, dirs[d]);
        if (ptile && !is_ocean_tile(ptile) && !tile_city(ptile)
            && !unit_list_size(ptile->units)) {
            *dir = (MoveDir)d;
            return ptile;
        }
    }
    return NULL;
}

// A D-Pad press at a unit of the counterpart: nothing at peace, an attack
// right after the declaration of war.
static void test_attack_after_declaration(struct player *pov, struct player *ai)
{
    struct tile *home = workable_tile();
    MoveDir dir = MOVE_DIR_NORTH;
    struct tile *target = home ? free_neighbour(home, &dir) : NULL;
    struct unit *attacker = target ? create_unit(pov, home, unit_type_by_rule_name("Warriors"),
                                                 0, 0, -1) : NULL;
    struct unit *defender = attacker ? create_unit(ai, target, unit_type_by_rule_name("Warriors"),
                                                   0, 0, -1) : NULL;
    CHECK(defender != NULL, "no units for the attack test");
    if (!defender) {
        return;
    }
    enum diplstate_type saved = player_diplstate_get(pov, ai)->type;
    int saved_turns = player_diplstate_get(pov, ai)->turns_left;
    int a_id = attacker->id, d_id = defender->id, hp = defender->hp;
    set_diplstate(pov, ai, DS_PEACE, 0);

    freeciv_request_unit_move(a_id, dir);
    client_process_pending_actions();
    attacker = game_unit_by_number(a_id);
    defender = game_unit_by_number(d_id);
    CHECK(attacker && unit_tile(attacker) == home && defender && defender->hp == hp,
          "the D-Pad attacks at peace");

    char notice[64];
    cancel_pact(ai, notice, sizeof(notice));
    CHECK(player_diplstate_get(pov, ai)->type == DS_WAR, "no war after the declaration");

    attacker = game_unit_by_number(a_id);
    int moves = attacker ? attacker->moves_left : 0;
    freeciv_request_unit_move(a_id, dir);
    client_process_pending_actions();
    attacker = game_unit_by_number(a_id);
    defender = game_unit_by_number(d_id);
    bool attacked = !attacker || !defender || defender->hp < hp || attacker->moves_left < moves;
    CHECK(attacked, "the D-Pad doesn't attack right after the declaration of war");

    if (attacker) {
        wipe_unit(attacker, ULR_DISBANDED, NULL);
    }
    if (defender) {
        wipe_unit(defender, ULR_DISBANDED, NULL);
    }
    set_diplstate(pov, ai, saved, saved_turns);
}

// Runs the treaty tests against the first AI player. new-game has one; a game
// without any has nothing to declare war on.
static void test_declare_war(struct player *pov)
{
    struct player *ai = first_ai(pov);
    if (!ai) {
        printf("  skipped: no AI player to declare war on\n");
        return;
    }
    test_end_treaty(pov, ai);
    test_senate(pov, ai);
    test_attack_after_declaration(pov, ai);
}

// get_tile_water(): land has none, Ocean is shallow and Deep Ocean is deep.
static void test_water(void)
{
    int ocean = 0, deep = 0, land = 0, wrong = 0;
    whole_map_iterate(&(wld.map), ptile) {
        int x, y;
        index_to_native_pos(&x, &y, tile_index(ptile));
        WaterDepth water = get_tile_water(x, y);
        if (!is_ocean_tile(ptile)) {
            land++;
            wrong += water != WATER_NONE;
        } else if (!strcmp(terrain_rule_name(tile_terrain(ptile)), "Ocean")) {
            ocean++;
            wrong += water != WATER_SHALLOW;
        } else if (!strcmp(terrain_rule_name(tile_terrain(ptile)), "Deep Ocean")) {
            deep++;
            wrong += water != WATER_DEEP;
        }
    } whole_map_iterate_end;
    CHECK(land > 0 && ocean > 0, "the map has %d land and %d Ocean tiles", land, ocean);
    CHECK(wrong == 0, "get_tile_water() is wrong on %d tiles", wrong);
    printf("  water: %d land, %d Ocean, %d Deep Ocean tiles\n", land, ocean, deep);
}

static bool save_exists(const char *file)
{
    return access(file, F_OK) == 0;
}

static void save_as(const char *name)
{
    freeciv_request_save_game(name);
    client_process_pending_actions();
}

static void test_save_names(void)
{
    static SaveFile files[8];
    char fallback[64];
    snprintf(fallback, sizeof(fallback), "3ds-T%d.sav.gz", game.info.turn);

    save_as("???");
    CHECK(save_exists(fallback), "an unusable name doesn't fall back to %s", fallback);
    save_as("Mein Spiel \xC3\xBC/../2");
    CHECK(save_exists("Mein_Spiel______2.sav.gz"), "special characters aren't replaced");
    save_as("a-name-that-is-longer-than-the-forty-characters-allowed");
    CHECK(save_exists("a-name-that-is-longer-than-the-forty-cha.sav.gz"), "long name not cut");
    CHECK(get_save_files(files, 8) >= 3, "the load screen doesn't list the new saves");
    CHECK(!strncmp(files[0].filename, "a-name-", 7) && !strncmp(files[1].filename, "Mein_", 5)
          && !strcmp(files[2].filename, fallback),
          "saves aren't listed newest first: %s, %s, %s",
          files[0].filename, files[1].filename, files[2].filename);
}

static void check_messages(void)
{
    MessageLine lines[HUD_MESSAGE_LINES];
    int n = get_message_lines(lines, HUD_MESSAGE_LINES);
    printf("  top screen on turn %d:\n", game.info.turn);
    for (int i = 0; i < n; i++) {
        CHECK(lines[i].text[0] && strlen(lines[i].text) < MESSAGE_LINE_LEN
              && !strstr(lines[i].text, "[l "),
              "bad message line \"%s\"", lines[i].text);
        printf("    [T%d] %s\n", lines[i].turn, lines[i].text);
    }
}

static void test_message_history(void)
{
    static MessageLine all[MESSAGE_LOG_LINES];
    MessageLine newest[HUD_MESSAGE_LINES];
    int n = get_message_lines(all, MESSAGE_LOG_LINES);
    int k = get_message_lines(newest, HUD_MESSAGE_LINES);
    CHECK(n >= k, "history has %d lines, the top screen %d", n, k);
    for (int i = 1; i < n; i++) {
        CHECK(all[i].turn >= all[i - 1].turn, "history out of order at line %d", i);
    }
    for (int i = 0; i < k; i++) {
        CHECK(!strcmp(all[n - k + i].text, newest[i].text), "history doesn't end with the newest");
    }
    printf("  message history: %d lines\n", n);
}

// --- options.c: no game needed, runs before the games start -----------------

static void write_bytes(const char *path, const char *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL, "can't write %s", path);
    if (f) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

static void write_text(const char *path, const char *text)
{
    write_bytes(path, text, strlen(text));
}

// The file's text, in a static buffer that the next call overwrites.
static const char *read_text(const char *path)
{
    static char buf[4096];
    buf[0] = '\0';
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        buf[n] = '\0';
        fclose(f);
    }
    return buf;
}

static int count_of(const char *text, const char *word)
{
    int n = 0;
    for (const char *p = strstr(text, word); p; p = strstr(p + 1, word)) {
        n++;
    }
    return n;
}

static void test_options(void)
{
    const char *home = getenv("HOME") ? getenv("HOME") : ".";
    char path[256];
    snprintf(path, sizeof(path), "%s/options-test.txt", home);
    Options o;

    remove(path);
    options_load_from(path, &o);
    CHECK(o.iso_view, "a missing file doesn't give the default view");
    CHECK(o.dpad_by_map, "a missing file doesn't give the default D-Pad");

    o.iso_view = false;
    CHECK(options_save_to(path, &o), "saving the options failed");
    options_load_from(path, &o);
    CHECK(!o.iso_view, "overhead doesn't survive a save and load");
    CHECK(o.dpad_by_map, "saving the view changed the D-Pad");
    o.dpad_by_map = false;
    options_save_to(path, &o);
    options_load_from(path, &o);
    CHECK(!o.dpad_by_map && !o.iso_view, "dpad=screen doesn't survive a save and load");
    o.iso_view = true;
    options_save_to(path, &o);
    options_load_from(path, &o);
    CHECK(o.iso_view, "iso doesn't survive a save and load");

    // Other keys, comments and a line with spaces around '=' stay as they are.
    write_text(path, "volume=7\n# note = 3\nview=overhead\nzoom=fast\n");
    options_load_from(path, &o);
    CHECK(!o.iso_view, "view=overhead isn't read");
    CHECK(o.dpad_by_map, "a file without a dpad line doesn't give the default D-Pad");
    o.iso_view = true;
    CHECK(options_save_to(path, &o), "saving over a file with other keys failed");
    const char *text = read_text(path);
    CHECK(strstr(text, "volume=7\n") && strstr(text, "# note = 3\n")
          && strstr(text, "zoom=fast\n"),
          "a save lost a key it doesn't know: \"%s\"", text);
    CHECK(count_of(text, "view=") == 1 && strstr(text, "view=iso\n"),
          "the view line is wrong after a save: \"%s\"", text);

    // A broken file gives the defaults, and a tidy one is read anyway.
    write_text(path, "garbage without equals\n=\nview\nview=bogus\n");
    options_load_from(path, &o);
    CHECK(o.iso_view, "a broken file doesn't give the default view");
    write_text(path, "  view = overhead  \r\n");
    options_load_from(path, &o);
    CHECK(!o.iso_view, "view=overhead with spaces and CRLF isn't read");

    // A last line without a newline must not join the view line.
    write_text(path, "volume=7");
    o.iso_view = false;
    options_save_to(path, &o);
    CHECK(!strcmp(read_text(path), "volume=7\nview=overhead\ndpad=map\n"),
          "no newline after the last line: \"%s\"", read_text(path));

    // Too big to read whole: the file must stay as it is.
    static char big[70000];
    memset(big, 'x', sizeof(big));
    write_bytes(path, big, sizeof(big));
    CHECK(!options_save_to(path, &o), "a file too big to read was overwritten");
    CHECK(read_text(path)[0] == 'x' && access(path, F_OK) == 0, "the big file changed");
    remove(path);
}

// --- minimap_frame.h: pure arithmetic, no game needed ------------------------

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-3f;
}

static void test_minimap_frame(void)
{
    FrameLine l = { 2, 3, 8, 5 };
    CHECK(minimap_clip(&l, 10, 10) && near(l.x1, 2) && near(l.x2, 8) && near(l.y2, 5),
          "a line inside the map is changed");

    l = (FrameLine){ -4, 5, 4, 5 };
    CHECK(minimap_clip(&l, 10, 10) && near(l.x1, 0) && near(l.x2, 4) && near(l.y1, 5),
          "a line across the left edge isn't cut at x = 0");

    l = (FrameLine){ -2, -2, 2, 2 };
    CHECK(minimap_clip(&l, 10, 10) && near(l.x1, 0) && near(l.y1, 0) && near(l.x2, 2)
          && near(l.y2, 2), "a diagonal through the corner isn't cut to the map");

    l = (FrameLine){ -4, 12, 4, 12 };
    CHECK(!minimap_clip(&l, 10, 10), "a line below the map is kept");
    l = (FrameLine){ -5, 3, -1, 7 };
    CHECK(!minimap_clip(&l, 10, 10), "a line left of the map is kept");

    // A square inside the map is four lines, and nothing else.
    const float inside[4][2] = { { 2, 2 }, { 4, 2 }, { 4, 4 }, { 2, 4 } };
    FrameLine out[FRAME_MAX_LINES];
    CHECK(minimap_frame(inside, 10, 10, false, false, out, FRAME_MAX_LINES) == 4,
          "a square inside the map isn't four lines");

    // Top edge crosses the right side of a wrapping map: it is drawn on both
    // sides, and the right edge comes back at x = 2.
    const float wrap[4][2] = { { 8, 2 }, { 12, 2 }, { 12, 4 }, { 8, 4 } };
    int n = minimap_frame(wrap, 10, 10, true, false, out, FRAME_MAX_LINES);
    int outside = 0, wrapped_left = 0;
    for (int i = 0; i < n; i++) {
        outside += out[i].x1 < -1e-3f || out[i].x1 > 10.001f || out[i].x2 < -1e-3f
                   || out[i].x2 > 10.001f || out[i].y1 < -1e-3f || out[i].y1 > 10.001f
                   || out[i].y2 < -1e-3f || out[i].y2 > 10.001f;
        wrapped_left += near(out[i].x1, 0) && near(out[i].y1, 2);
    }
    CHECK(n == 6, "a wrapping edge gives %d lines, not 6", n);
    CHECK(outside == 0, "%d frame lines leave the map", outside);
    CHECK(wrapped_left == 1, "the part that comes back on the left is missing");

    // The same corners on a map that doesn't wrap: the right edge lies outside
    // and is dropped, the top and bottom edges are cut at x = 10.
    n = minimap_frame(wrap, 10, 10, false, false, out, FRAME_MAX_LINES);
    CHECK(n == 3 && out[0].x2 <= 10.001f, "a map without wrapping draws past its edge (%d lines)", n);
}

static void test_minimap_iso(void)
{
    ViewMode saved = g_view;
    g_view = VIEW_ISO;
    int bad = 0;
    // The centre of a tile's box is the middle of its square.
    for (int x = -3; x <= 3; x++) {
        for (int y = -3; y <= 3; y++) {
            int wx, wy;
            view_tile_to_world(x, y, &wx, &wy);
            float fx, fy;
            minimap_iso_tile(wx + ISO_TILE_W / 2.0f, wy + ISO_TILE_H / 2.0f, &fx, &fy);
            bad += !near(fx, x + 0.5f) || !near(fy, y + 0.5f);
        }
    }
    // The floor of the float position is the tile that view_world_to_tile() picks.
    for (int wx = -200; wx < 200; wx += 7) {
        for (int wy = -200; wy < 200; wy += 5) {
            float fx, fy;
            minimap_iso_tile(wx, wy, &fx, &fy);
            int tx, ty;
            view_world_to_tile(wx, wy, &tx, &ty);
            bad += (int)floorf(fx) != tx || (int)floorf(fy) != ty;
        }
    }
    CHECK(bad == 0, "%d points where the float tile and the tile disagree", bad);
    g_view = saved;
}

static void finish(void)
{
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    fflush(stdout);
    _exit(s_failures ? 1 : 0);
}

void freeciv3ds_process_pending_actions(void)
{
    static int last_turn = 0;
    struct player *pov = get_pov_player();

    if (server_state() != S_S_RUNNING || map_is_empty() || !pov) {
        return;
    }
    if (game.info.turn == last_turn) {
        return;
    }
    if (last_turn == 0) {
        struct tile *home = unit_tile(unit_list_get(pov->units, 0));
        int x, y;
        index_to_native_pos(&x, &y, tile_index(home));

        test_selection(home, x, y);
        test_tile_details(x, y);
        struct unit *worker = find_unit(home, "Workers", -1);
        if (worker) {
            test_x_on_every_tile(worker);
        }
        struct unit *explorer = find_unit(home, "Explorer", -1);
        if (explorer) {
            CHECK(!strcmp(press_x(explorer->id), "Explorer: nothing to do here"),
                  "no message for a unit without an X action");
        }
        test_found_city(pov, home, x, y);
        test_city_tiles(pov, home);
        test_move_busy_units(pov);
        test_ships(pov);
        test_declare_war(pov);
        test_water();
        test_save_names();
    } else {
        check_messages();
    }

    last_turn = game.info.turn;
    if (last_turn > s_turns) {
        CivInfo civ;
        get_civ_info(&civ);
        printf("  after %d turns: gold %d (%+d), %s in %d turns\n", s_turns, civ.gold,
               civ.gold_per_turn, civ.research_name, civ.research_turns);
        test_message_history();
        CHECK(civ.research_name[0], "no research target after %d turns", s_turns);
        finish();
    }
    force_end_of_sniff = TRUE; // what the A button does
}

int main(int argc, char **argv)
{
    s_turns = atoi(argv[2]);
    setvbuf(stdout, NULL, _IOLBF, 0);
    test_options();
    test_minimap_frame();
    test_minimap_iso();
    srv_init();
    init_game_seed();
    srvarg.ruleset = "classic"; // as in fc3ds_server.c
    srvarg.script_filename = argv[1];
    srvarg.port = 5600 + getpid() % 4000;
    srv_main();
    return 1;
}
