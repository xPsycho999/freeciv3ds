// Plays real games through the client's game_loop.c on a PC, without a 3DS.
// Run it with scripts/check.sh. Usage: test_client <file.serv> <turns>
//
// The engine calls freeciv3ds_process_pending_actions() from its main loop at
// the point where the 3DS client's requests are applied. Here that name is
// taken by the test, which runs its checks there and calls the client's own
// function (renamed when game_loop.c is compiled) to apply its requests.
#include "fc_config.h"
#include <math.h>
#include <stdio.h>
#include <time.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "actions.h"
#include "road.h"
#include "workertask.h"
#include "autoworkers.h"
#include "city.h"
#include "citytools.h"
#include "cityturn.h"
#include "improvement.h"
#include "sanitycheck.h"
#include "specialist.h"
#include "citytools.h"
#include "cityturn.h"
#include "diplhand.h"
#include "diptreaty.h"
#include "effects.h"
#include "extras.h"
#include "game.h"
#include "government.h"
#include "improvement.h"
#include "map.h"
#include "maphand.h"
#include "movement.h"
#include "nation.h"
#include "notify.h"
#include "player.h"
#include "plrhand.h"
#include "research.h"
#include "spacerace.h"
#include "spaceship.h"
#include "specialist.h"
#include "srv_main.h"
#include "techtools.h"
#include "terrain.h"
#include "tile.h"
#include "unit.h"
#include "unittype.h"
#include "unittools.h"

#include "advice.h"
#include "game_loop.h"
#include "minimap_frame.h"
#include "nations.h"
#include "test_remote.h"
#include "newgame.h"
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
void remote_test_work(void);
void fc3ds_server_mark_work_pending(void) { remote_test_work(); }

static struct unit *find_unit(struct tile *ptile, const char *name, int not_id)
{
    unit_list_iterate(ptile->units, punit) {
        if (!strcmp(unit_rule_name(punit), name) && punit->id != not_id) {
            return punit;
        }
    } unit_list_iterate_end;
    return NULL;
}

static int select_founder_on_tile_of(struct player *pov)
{
    int x, y;
    index_to_native_pos(&x, &y, tile_index(unit_tile(unit_list_get(pov->units, 0))));
    return select_founder_on_tile(x, y);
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

// What the animations on the map are made of.
static void test_unit_events(struct player *pov)
{
    UnitEvent ev;
    while (freeciv_take_unit_event(&ev)) {}

    struct tile *from = workable_tile();
    struct unit *punit = from ? create_unit(pov, from, unit_type_by_rule_name("Horsemen"), 0, 0, -1) : NULL;
    CHECK(punit != NULL, "no unit for the unit events");
    if (!punit) {
        return;
    }
    char notice[64];
    int x, y, id = punit->id;
    index_to_native_pos(&x, &y, tile_index(from));
    CHECK(press_dpad(punit, notice, sizeof(notice)), "the Horsemen don't move: %s", notice);
    int to_x, to_y;
    index_to_native_pos(&to_x, &to_y, tile_index(unit_tile(punit)));
    CHECK(freeciv_take_unit_event(&ev) && ev.type == UNIT_EVENT_MOVE, "a move makes no event");
    CHECK(ev.unit.id == id && ev.unit.owner == player_index(pov) && !strcmp(ev.unit.name, "Horsemen"),
          "the event is about %d %s of %d", ev.unit.id, ev.unit.name, ev.unit.owner);
    CHECK(ev.unit.x == x && ev.unit.y == y && ev.to_x == to_x && ev.to_y == to_y,
          "the event goes from %d,%d to %d,%d", ev.unit.x, ev.unit.y, ev.to_x, ev.to_y);
    CHECK(!freeciv_take_unit_event(&ev), "one move makes two events");

    // A fight: the attacker, the defender, and who is left.
    struct player *enemy = NULL;
    players_iterate(p) {
        if (p != pov && p->is_alive && !is_barbarian(p)) enemy = p;
    } players_iterate_end;
    struct tile *there = NULL;
    adjc_iterate(&(wld.map), unit_tile(punit), ptile) {
        if (!there && !is_ocean_tile(ptile) && !tile_city(ptile) && unit_list_size(ptile->units) == 0) there = ptile;
    } adjc_iterate_end;
    struct unit *victim = enemy && there ? create_unit(enemy, there, unit_type_by_rule_name("Workers"), 0, 0, -1) : NULL;
    CHECK(victim != NULL, "nobody to fight");
    if (victim) {
        extern void freeciv3ds_on_combat(struct unit *attacker, struct unit *defender);
        int hp = victim->hp;
        victim->hp = 0;
        freeciv3ds_on_combat(punit, victim);
        victim->hp = hp;
        index_to_native_pos(&x, &y, tile_index(there));
        CHECK(freeciv_take_unit_event(&ev) && ev.type == UNIT_EVENT_COMBAT, "a fight makes no event");
        CHECK(ev.unit.id == id && ev.unit.hp > 0 && ev.unit.x == to_x && ev.unit.y == to_y, "the attacker is wrong");
        CHECK(ev.defender.id == victim->id && ev.defender.hp == 0 && ev.defender.x == x && ev.defender.y == y
              && ev.defender.owner == player_index(enemy) && !strcmp(ev.defender.name, "Workers"),
              "the defender is wrong");
        // Too many at once must not overwrite one that is being read.
        for (int i = 0; i < 1000; i++) freeciv3ds_on_combat(punit, victim);
        int n = 0;
        while (freeciv_take_unit_event(&ev)) n++;
        CHECK(n > 10 && n < 1000, "%d of 1000 events are left", n);
        wipe_unit(victim, ULR_DISBANDED, NULL);
    }
    wipe_unit(punit, ULR_DISBANDED, NULL);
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
    // Under fog of war the player would remember the painted sea.
    players_iterate(pplayer) {
        for (int i = 0; i < s_painted_count; i++) {
            if (tile_get_known(s_painted[i], pplayer) != TILE_UNKNOWN) {
                update_player_tile_knowledge(pplayer, s_painted[i]);
            }
        }
    } players_iterate_end;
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
        if (pplayer != pov && is_ai(pplayer) && !is_barbarian(pplayer)) {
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

// --- The unit menu -----------------------------------------------------------

static int menu_find(const UnitMenuItem *items, int n, const char *text)
{
    for (int i = 0; i < n; i++) {
        if (!strcmp(items[i].text, text)) {
            return i;
        }
    }
    return -1;
}

static void menu_check_invariants(const UnitMenuItem *items, int n, const char *ctx)
{
    CHECK(n >= 0 && n <= MAX_UNIT_MENU, "%s: %d rows out of bounds", ctx, n);
    for (int i = 0; i < n; i++) {
        size_t tlen = strlen(items[i].text);
        size_t nlen = strlen(items[i].note);
        CHECK(tlen > 0 && tlen <= 30, "%s: row %d text \"%s\" len %d",
              ctx, i, items[i].text, (int)tlen);
        CHECK(nlen < sizeof(items[i].note), "%s: row %d note too long", ctx, i);
        for (int j = i + 1; j < n; j++) {
            CHECK(strcmp(items[i].text, items[j].text) != 0,
                  "%s: duplicate row \"%s\"", ctx, items[i].text);
        }
    }
}

static int menu_for(struct unit *punit, struct tile *ptile, UnitMenuItem *items, const char *ctx)
{
    int x, y;
    index_to_native_pos(&x, &y, tile_index(ptile));
    int n = get_unit_menu(punit->id, x, y, items, MAX_UNIT_MENU);
    menu_check_invariants(items, n, ctx);
    return n;
}

static const char *menu_pick(int unit_id, const UnitMenuItem *item, char *notice, size_t sz)
{
    notice[0] = '\0';
    freeciv_take_action_notice(notice, sz);
    notice[0] = '\0';
    freeciv_request_unit_menu(unit_id, item);
    client_process_pending_actions();
    freeciv_take_action_notice(notice, sz);
    return notice;
}

static bool is_buildable_land(const struct tile *ptile)
{
    return ptile && tile_terrain(ptile) && !is_ocean_tile(ptile)
           && !terrain_has_flag(tile_terrain(ptile), TER_NO_CITIES)
           && !tile_city(ptile) && !unit_list_size(ptile->units);
}

// Finds two land tiles separated by at least min_dist, no cities/units.
static bool find_two_land_tiles(int min_dist, struct tile **a_out, struct tile **b_out)
{
    struct tile *a = NULL;
    whole_map_iterate(&(wld.map), ptile) {
        if (!a && is_buildable_land(ptile)) {
            a = ptile;
        }
    } whole_map_iterate_end;
    if (!a) {
        return false;
    }
    struct tile *b = NULL;
    whole_map_iterate(&(wld.map), ptile) {
        if (!b && is_buildable_land(ptile) && real_map_distance(a, ptile) >= min_dist) {
            b = ptile;
        }
    } whole_map_iterate_end;
    if (!b) {
        return false;
    }
    *a_out = a;
    *b_out = b;
    return true;
}

static void wipe_tile_units(struct tile *ptile)
{
    while (unit_list_size(ptile->units)) {
        wipe_unit(unit_list_get(ptile->units, 0), ULR_DISBANDED, NULL);
    }
}

static struct city *make_city(struct player *owner, struct tile *ptile, const char *name)
{
    create_city(owner, ptile, name, owner);
    return tile_city(ptile);
}

static void test_menu_found_and_join(struct player *pov)
{
    // Keep distance from existing cities and avoid TER_NO_CITIES so founding is legal.
    struct tile *spot = NULL;
    whole_map_iterate(&(wld.map), t) {
        if (!spot && is_buildable_land(t)
            && !citymindist_prevents_city_on_tile(&(wld.map), t)) {
            spot = t;
        }
    } whole_map_iterate_end;
    if (!spot) {
        return;
    }
    map_show_tile(pov, spot);
    struct unit *s = create_unit(pov, spot, unit_type_by_rule_name("Settlers"), 0, 0, -1);
    CHECK(s != NULL, "no Settlers for menu found test");
    if (!s) {
        return;
    }
    UnitMenuItem items[MAX_UNIT_MENU];
    UnitMenuItem nm_items[MAX_UNIT_MENU];
    char notice[64];
    int n = menu_for(s, spot, items, "settlers open land");
    int idx = menu_find(items, n, "Found City");
    CHECK(idx >= 0 && !items[idx].confirm, "Settlers menu missing Found City");
    CHECK(n > 0 && !strcmp(items[n - 1].text, "Disband") && items[n - 1].confirm,
          "Disband must be last with confirm");

    // Without moves left, Found City is absent but Disband remains.
    int saved_moves = s->moves_left;
    s->moves_left = 0;
    int nm = menu_for(s, spot, nm_items, "settlers no moves");
    CHECK(menu_find(nm_items, nm, "Found City") < 0, "Found City offered with 0 moves");
    CHECK(nm > 0 && !strcmp(nm_items[nm - 1].text, "Disband"), "Disband missing with 0 moves");
    s->moves_left = saved_moves;

    if (idx >= 0) {
        int sid = s->id;
        menu_pick(sid, &items[idx], notice, sizeof(notice));
        CHECK(!game_unit_by_number(sid) && tile_city(spot) != NULL,
              "Found City menu item did not found a city (notice \"%s\")", notice);
    }
    struct city *c = tile_city(spot);
    if (c) {
        int size_before = city_size_get(c);
        struct unit *s2 = create_unit(pov, spot, unit_type_by_rule_name("Settlers"), 0, c->id, -1);
        int nj = menu_for(s2, spot, items, "settlers in own city");
        CHECK(menu_find(items, nj, "Found City") < 0, "Found City offered on city tile");
        int jidx = menu_find(items, nj, "Join City");
        CHECK(jidx >= 0 && !items[jidx].confirm, "Join City missing on own city");
        if (jidx >= 0) {
            int s2id = s2->id;
            menu_pick(s2id, &items[jidx], notice, sizeof(notice));
            CHECK(!game_unit_by_number(s2id) && city_size_get(c) > size_before,
                  "Join City failed (notice \"%s\")", notice);
        }
        // At add_to_size_limit, Join City is absent.
        city_change_size(c, game.info.add_to_size_limit, pov, DEFAULT_SPECIALIST, "test");
        struct unit *s3 = create_unit(pov, spot, unit_type_by_rule_name("Settlers"), 0, c->id, -1);
        int nl = menu_for(s3, spot, items, "settlers full city");
        CHECK(menu_find(items, nl, "Join City") < 0, "Join City offered at size limit");
        wipe_unit(s3, ULR_DISBANDED, NULL);
        wipe_tile_units(spot);
        remove_city(c);
    }
}

static void test_menu_caravan(struct player *pov, struct player *ai)
{
    struct tile *ta = NULL, *tb = NULL;
    if (!find_two_land_tiles(2, &ta, &tb)) {
        return;
    }
    struct city *home = make_city(pov, ta, "3DS Trade Home");
    struct city *foreign = make_city(ai, tb, "3DS Trade Dst");
    if (!home || !foreign) {
        if (home) remove_city(home);
        if (foreign) remove_city(foreign);
        return;
    }
    map_show_tile(pov, ta);
    map_show_tile(pov, tb);

    struct unit_type *caravan_ut = unit_type_by_rule_name("Caravan");
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];

    // Help Wonder on own city building a wonder.
    struct impr_type *pyramids = improvement_by_rule_name("Pyramids");
    if (pyramids && caravan_ut) {
        home->production = universal_by_number(VUT_IMPROVEMENT, improvement_number(pyramids));
        home->shield_stock = 0;
        struct unit *cv = create_unit(pov, ta, caravan_ut, 0, home->id, -1);
        int n = menu_for(cv, ta, items, "caravan wonder");
        int widx = menu_find(items, n, "Help Wonder");
        CHECK(widx >= 0 && !items[widx].confirm, "Help Wonder missing on wonder city");
        if (widx >= 0) {
            int cid = cv->id;
            menu_pick(cid, &items[widx], notice, sizeof(notice));
            CHECK(!game_unit_by_number(cid) && home->shield_stock > 0,
                  "Help Wonder did not add shields (notice \"%s\")", notice);
        }
        if (game_unit_by_number(cv->id)) {
            wipe_unit(cv, ULR_DISBANDED, NULL);
        }
    }

    // Trade on an adjacent foreign city (at peace).
    MoveDir dir = MOVE_DIR_NORTH;
    struct tile *adj = free_neighbour(tb, &dir);
    if (adj && caravan_ut) {
        map_show_tile(pov, adj);
        enum diplstate_type saved = player_diplstate_get(pov, ai)->type;
        int saved_turns = player_diplstate_get(pov, ai)->turns_left;
        set_diplstate(pov, ai, DS_ALLIANCE, 0);

        // With home city: menu offers trade/marketplace, and D-Pad opens menu.
        struct unit *cv = create_unit(pov, adj, caravan_ut, 0, home->id, -1);
        int n = menu_for(cv, tb, items, "caravan foreign city");
        int tidx = menu_find(items, n, "Establish Trade Route");
        int midx = menu_find(items, n, "Enter Marketplace");
        CHECK(tidx >= 0 || midx >= 0, "Caravan has neither trade route nor marketplace");
        // Check D-Pad toward the allied foreign city asks for menu instead of moving.
        int req_u = -1, req_x = -1, req_y = -1;
        freeciv_take_menu_request(&req_u, &req_x, &req_y); // clear any old one
        MoveDir to_city = MOVE_DIR_NORTH;
        static const enum direction8 dirs[8] = { DIR8_NORTH, DIR8_NORTHEAST, DIR8_EAST,
            DIR8_SOUTHEAST, DIR8_SOUTH, DIR8_SOUTHWEST, DIR8_WEST, DIR8_NORTHWEST };
        for (int d = 0; d < 8; d++) {
            if (mapstep(&(wld.map), adj, dirs[d]) == tb) {
                to_city = (MoveDir)d;
                break;
            }
        }
        freeciv_request_unit_move(cv->id, to_city);
        client_process_pending_actions();
        bool got_req = freeciv_take_menu_request(&req_u, &req_x, &req_y);
        int tx, ty;
        index_to_native_pos(&tx, &ty, tile_index(tb));
        CHECK(got_req && req_u == cv->id && req_x == tx && req_y == ty,
              "Caravan bumping tradeable allied city did not request menu");
        CHECK(unit_tile(cv) == adj, "Caravan moved instead of opening trade menu");
        int pick = tidx >= 0 ? tidx : midx;
        if (pick >= 0) {
            int gold_before = pov->economic.gold;
            int cvid = cv->id;
            menu_pick(cvid, &items[pick], notice, sizeof(notice));
            CHECK(!game_unit_by_number(cvid) && pov->economic.gold >= gold_before,
                  "Caravan trade failed (notice \"%s\")", notice);
        } else {
            wipe_unit(cv, ULR_DISBANDED, NULL);
        }

        // Without home city: cannot trade, so bumping allied foreign city moves in.
        struct unit *cv2 = create_unit(pov, adj, caravan_ut, 0, 0, -1);
        int n2 = menu_for(cv2, tb, items, "caravan homeless foreign");
        CHECK(menu_find(items, n2, "Establish Trade Route") < 0
              && menu_find(items, n2, "Enter Marketplace") < 0,
              "Homeless caravan offered trade action");
        freeciv_request_unit_move(cv2->id, to_city);
        client_process_pending_actions();
        CHECK(!freeciv_take_menu_request(&req_u, &req_x, &req_y),
              "Homeless caravan opened menu on allied city");
        CHECK(unit_tile(cv2) == tb, "Homeless caravan did not move into allied city");
        wipe_unit(cv2, ULR_DISBANDED, NULL);

        set_diplstate(pov, ai, saved, saved_turns);
    }

    // Disband for Shields on own city producing a building.
    struct impr_type *granary = improvement_by_rule_name("Granary");
    if (granary) {
        home->production = universal_by_number(VUT_IMPROVEMENT, improvement_number(granary));
        home->shield_stock = 0;
        struct unit *w = create_unit(pov, ta, unit_type_by_rule_name("Warriors"), 0, home->id, -1);
        int n = menu_for(w, ta, items, "warriors recover");
        int ridx = menu_find(items, n, "Disband for Shields");
        CHECK(ridx >= 0 && items[ridx].confirm, "Disband for Shields missing or not confirm");
        if (ridx >= 0) {
            int wid = w->id;
            menu_pick(wid, &items[ridx], notice, sizeof(notice));
            CHECK(!game_unit_by_number(wid) && home->shield_stock > 0,
                  "Disband for Shields failed (notice \"%s\")", notice);
        } else {
            wipe_unit(w, ULR_DISBANDED, NULL);
        }
    }

    wipe_tile_units(ta);
    wipe_tile_units(tb);
    remove_city(home);
    remove_city(foreign);
}

static void test_menu_diplomat_and_spy(struct player *pov, struct player *ai)
{
    struct tile *ctile = NULL;
    whole_map_iterate(&(wld.map), t) {
        if (!ctile && is_buildable_land(t)) {
            ctile = t;
        }
    } whole_map_iterate_end;
    MoveDir unused_dir = MOVE_DIR_NORTH;
    struct tile *adj = ctile ? free_neighbour(ctile, &unused_dir) : NULL;
    if (!ctile || !adj) {
        return;
    }
    struct city *fcity = make_city(ai, ctile, "3DS Dip Target");
    if (!fcity) {
        return;
    }
    // A capital with a Palace cannot be incited in classic.
    struct impr_type *palace = improvement_by_rule_name("Palace");
    if (palace && city_has_building(fcity, palace)) {
        city_remove_improvement(fcity, palace);
    }
    city_change_size(fcity, 3, ai, DEFAULT_SPECIALIST, "test");
    map_show_tile(pov, ctile);
    map_show_tile(pov, adj);

    enum diplstate_type saved_ds = player_diplstate_get(pov, ai)->type;
    int saved_turns = player_diplstate_get(pov, ai)->turns_left;
    bool had_embassy = BV_ISSET(pov->real_embassy, player_index(ai));
    int saved_gold = pov->economic.gold;
    BV_CLR(pov->real_embassy, player_index(ai));
    set_diplstate(pov, ai, DS_PEACE, 0);

    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];
    struct unit_type *dip_ut = unit_type_by_rule_name("Diplomat");
    struct unit_type *spy_ut = unit_type_by_rule_name("Spy");

    // Diplomat next to foreign city at peace without embassy.
    struct unit *dip = create_unit(pov, adj, dip_ut, 0, 0, -1);
    int n = menu_for(dip, ctile, items, "diplomat peace city");
    int eidx = menu_find(items, n, "Establish Embassy");
    int sidx = menu_find(items, n, "Steal Tech");
    int iidx = menu_find(items, n, "Incite City");
    CHECK(eidx >= 0 && items[eidx].confirm, "Diplomat Establish Embassy missing or not confirm");
    CHECK(sidx >= 0 && items[sidx].confirm, "Diplomat Steal Tech missing");
    CHECK(iidx >= 0 && items[iidx].confirm && strstr(items[iidx].note, "gold"),
          "Diplomat Incite City missing or without gold note (\"%s\")",
          iidx >= 0 ? items[iidx].note : "");
    CHECK(menu_find(items, n, "Investigate City") < 0, "Investigate City must be omitted");

    // D-Pad bump into foreign city requests the menu and leaves no notice.
    static const enum direction8 dirs[8] = { DIR8_NORTH, DIR8_NORTHEAST, DIR8_EAST,
        DIR8_SOUTHEAST, DIR8_SOUTH, DIR8_SOUTHWEST, DIR8_WEST, DIR8_NORTHWEST };
    MoveDir to_city = MOVE_DIR_NORTH;
    for (int d = 0; d < 8; d++) {
        if (mapstep(&(wld.map), adj, dirs[d]) == ctile) {
            to_city = (MoveDir)d;
            break;
        }
    }
    int req_u = -1, req_x = -1, req_y = -1;
    freeciv_take_menu_request(&req_u, &req_x, &req_y);
    notice[0] = '\0';
    freeciv_take_action_notice(notice, sizeof(notice));
    notice[0] = '\0';
    freeciv_request_unit_move(dip->id, to_city);
    client_process_pending_actions();
    int cx, cy;
    index_to_native_pos(&cx, &cy, tile_index(ctile));
    CHECK(freeciv_take_menu_request(&req_u, &req_x, &req_y)
          && req_u == dip->id && req_x == cx && req_y == cy,
          "Diplomat bump did not request menu");
    CHECK(!freeciv_take_action_notice(notice, sizeof(notice)),
          "Diplomat bump menu request left notice \"%s\"", notice);

    // Establish Embassy creates real embassy and consumes the Diplomat.
    if (eidx >= 0) {
        int did = dip->id;
        menu_pick(did, &items[eidx], notice, sizeof(notice));
        CHECK(player_has_real_embassy(pov, ai), "Establish Embassy did not create embassy");
        CHECK(!game_unit_by_number(did), "Diplomat survived Establish Embassy Stay");
        CHECK(!strcmp(notice, "Embassy established"), "Embassy notice \"%s\"", notice);
    }

    // Incite without enough gold leaves "Not enough gold" and keeps the unit.
    set_diplstate(pov, ai, DS_WAR, 0);
    pov->economic.gold = 0;
    struct unit *dip2 = create_unit(pov, adj, dip_ut, 0, 0, -1);
    int n2 = menu_for(dip2, ctile, items, "diplomat war city");
    CHECK(menu_find(items, n2, "Establish Embassy") < 0, "Embassy offered after already held");
    CHECK(menu_find(items, n2, "Sabotage City") >= 0, "Sabotage City missing at war");
    int i2 = menu_find(items, n2, "Incite City");
    if (i2 >= 0) {
        int d2id = dip2->id;
        menu_pick(d2id, &items[i2], notice, sizeof(notice));
        CHECK(!strcmp(notice, "Not enough gold"), "poor incite says \"%s\"", notice);
        CHECK(game_unit_by_number(d2id) != NULL && city_owner(fcity) == ai,
              "poor incite consumed unit or city");
    }
    // Dead unit between list and choice does not crash.
    if (n2 > 0) {
        int dead_id = dip2->id;
        wipe_unit(dip2, ULR_DISBANDED, NULL);
        menu_pick(dead_id, &items[0], notice, sizeof(notice));
        dip2 = NULL;
    }

    // Spy next to foreign city at war: Poison, Sabotage, Sabotage Production.
    // Steal Tech is hidden once an embassy confirms the AI has no extra techs.
    if (spy_ut) {
        struct unit *spy = create_unit(pov, adj, spy_ut, 0, 0, -1);
        int ns = menu_for(spy, ctile, items, "spy war city");
        CHECK(menu_find(items, ns, "Poison City") >= 0, "Spy missing Poison City");
        CHECK(menu_find(items, ns, "Sabotage City") >= 0, "Spy missing Sabotage City");
        CHECK(menu_find(items, ns, "Sabotage Production") >= 0,
              "Spy missing Sabotage Production");
        BV_CLR(pov->real_embassy, player_index(ai));
        int ns2 = menu_for(spy, ctile, items, "spy war city no embassy");
        CHECK(menu_find(items, ns2, "Steal Tech") >= 0, "Spy missing Steal Tech without embassy");
        int spy_emb = menu_find(items, ns2, "Establish Embassy");
        CHECK(spy_emb >= 0 && !items[spy_emb].confirm,
              "Spy Establish Embassy missing or marked confirm");
        BV_SET(pov->real_embassy, player_index(ai));
        wipe_unit(spy, ULR_DISBANDED, NULL);
    }

    // Bribe Unit on an adjacent foreign unit outside a city.
    struct tile *fu_tile = free_neighbour(adj, &unused_dir);
    if (fu_tile && fu_tile != ctile) {
        map_show_tile(pov, fu_tile);
        struct unit *victim = create_unit(ai, fu_tile, unit_type_by_rule_name("Warriors"), 0, 0, -1);
        struct unit *dip3 = create_unit(pov, adj, dip_ut, 0, 0, -1);
        int nb = menu_for(dip3, fu_tile, items, "diplomat bribe unit");
        int bidx = menu_find(items, nb, "Bribe Unit");
        CHECK(bidx >= 0 && items[bidx].confirm && strstr(items[bidx].note, "gold"),
              "Bribe Unit missing or without gold note");
        wipe_unit(dip3, ULR_DISBANDED, NULL);
        wipe_unit(victim, ULR_DISBANDED, NULL);
    }

    // Warriors at war attack directly with NO menu request.
    struct unit *w_att = create_unit(pov, adj, unit_type_by_rule_name("Warriors"), 0, 0, -1);
    struct tile *e_tile = free_neighbour(adj, &unused_dir);
    if (e_tile && e_tile != ctile) {
        struct unit *w_def = create_unit(ai, e_tile, unit_type_by_rule_name("Warriors"), 0, 0, -1);
        MoveDir wdir = MOVE_DIR_NORTH;
        for (int d = 0; d < 8; d++) {
            if (mapstep(&(wld.map), adj, dirs[d]) == e_tile) {
                wdir = (MoveDir)d;
                break;
            }
        }
        int wa_id = w_att->id, wd_id = w_def->id, hp = w_def->hp, mv = w_att->moves_left;
        freeciv_take_menu_request(&req_u, &req_x, &req_y);
        freeciv_request_unit_move(wa_id, wdir);
        client_process_pending_actions();
        CHECK(!freeciv_take_menu_request(&req_u, &req_x, &req_y),
              "Warriors at war got a menu request instead of attacking");
        w_att = game_unit_by_number(wa_id);
        w_def = game_unit_by_number(wd_id);
        CHECK(!w_att || !w_def || w_def->hp < hp || w_att->moves_left < mv,
              "Warriors at war did not attack");
        if (w_def) wipe_unit(w_def, ULR_DISBANDED, NULL);
    }
    if (w_att) wipe_unit(w_att, ULR_DISBANDED, NULL);

    pov->economic.gold = saved_gold;
    if (had_embassy) {
        BV_SET(pov->real_embassy, player_index(ai));
    } else {
        BV_CLR(pov->real_embassy, player_index(ai));
    }
    set_diplstate(pov, ai, saved_ds, saved_turns);
    wipe_tile_units(adj);
    wipe_tile_units(ctile);
    remove_city(fcity);
}

static void test_menu_workers_and_extras(struct player *pov)
{
    struct tile *ptile = workable_tile();
    if (!ptile) {
        return;
    }
    map_show_tile(pov, ptile);
    bv_extras old_extras = ptile->extras;
    BV_CLR_ALL(ptile->extras);
    struct unit *w = create_unit(pov, ptile, unit_type_by_rule_name("Workers"), 0, 0, -1);
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];

    int n = menu_for(w, ptile, items, "workers bare grass");
    int ridx = menu_find(items, n, "Build Road");
    CHECK(ridx >= 0, "Workers missing Build Road");
    CHECK(menu_find(items, n, "Build Irrigation") >= 0 || menu_find(items, n, "Build Road") >= 0,
          "Workers missing a job on workable tile");
    if (ridx >= 0) {
        menu_pick(w->id, &items[ridx], notice, sizeof(notice));
        CHECK(w->activity == ACTIVITY_GEN_ROAD && !strcmp(notice, "Building: Road"),
              "Build Road failed: activity=%d notice=\"%s\"", w->activity, notice);
        set_unit_activity(w, ACTIVITY_IDLE, ACTION_NONE);
    }

    // With Road + Pollution present, test Railroad (if tech known), Clean Pollution, Pillage.
    struct extra_type *road = extra_type_by_rule_name("Road");
    struct extra_type *pollution = extra_type_by_rule_name("Pollution");
    tile_add_extra(ptile, road);
    tile_add_extra(ptile, pollution);
    int n2 = menu_for(w, ptile, items, "workers road+pollution");
    CHECK(menu_find(items, n2, "Clean Pollution") >= 0, "Workers missing Clean Pollution");
    int pidx = menu_find(items, n2, "Pillage Road");
    CHECK(pidx >= 0 && items[pidx].confirm, "Workers missing Pillage Road (confirm)");
    struct research *res = research_get(pov);
    struct advance *rr_adv = advance_by_rule_name("Railroad");
    if (rr_adv && research_invention_state(res, advance_number(rr_adv)) == TECH_KNOWN) {
        CHECK(menu_find(items, n2, "Build Railroad") >= 0, "Workers missing Build Railroad");
    }
    struct advance *con_adv = advance_by_rule_name("Construction");
    struct advance *rad_adv = advance_by_rule_name("Radio");
    if (con_adv && rad_adv
        && research_invention_state(res, advance_number(con_adv)) == TECH_KNOWN
        && research_invention_state(res, advance_number(rad_adv)) == TECH_KNOWN) {
        CHECK(menu_find(items, n2, "Build Fortress") >= 0
              && menu_find(items, n2, "Build Airbase") >= 0,
              "Workers missing Fortress and/or Airbase");
    }

    // Disband works and removes unit.
    int didx = menu_find(items, n2, "Disband");
    CHECK(didx == n2 - 1 && items[didx].confirm, "Disband not last with confirm");
    int wid = w->id;
    menu_pick(wid, &items[didx], notice, sizeof(notice));
    CHECK(!game_unit_by_number(wid), "Disband did not remove unit");

    ptile->extras = old_extras;
}

static void test_menu_upgrade_and_home(struct player *pov)
{
    struct tile *ta = NULL, *tb = NULL;
    if (!find_two_land_tiles(2, &ta, &tb)) {
        return;
    }
    struct city *c1 = make_city(pov, ta, "3DS Home 1");
    struct city *c2 = make_city(pov, tb, "3DS Home 2");
    if (!c1 || !c2) {
        if (c1) remove_city(c1);
        if (c2) remove_city(c2);
        return;
    }
    int saved_gold = pov->economic.gold;
    pov->economic.gold = 2000;
    struct unit_type *war_ut = unit_type_by_rule_name("Warriors");
    struct unit *u = create_unit(pov, tb, war_ut, 0, c1->id, -1);
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];

    set_unit_activity(u, ACTIVITY_FORTIFIED, activity_default_action(ACTIVITY_FORTIFIED));
    int n = menu_for(u, tb, items, "upgrade+home");
    // What costs the unit or its tile something comes after everything else.
    int shields = menu_find(items, n, "Disband for Shields");
    CHECK(shields < 0 || shields == n - 2, "Disband for Shields is row %d of %d", shields, n);
    int hidx = menu_find(items, n, "Set Home City");
    CHECK(hidx >= 0 && !items[hidx].confirm, "Set Home City missing");
    if (hidx >= 0) {
        menu_pick(u->id, &items[hidx], notice, sizeof(notice));
        CHECK(u->homecity == c2->id, "Home city did not change (notice \"%s\")", notice);
        CHECK(u->activity == ACTIVITY_FORTIFIED, "a new home city wakes a fortified unit");
    }
    int nh = menu_for(u, tb, items, "already home");
    CHECK(menu_find(items, nh, "Set Home City") < 0, "Set Home City offered when already home");

    const struct unit_type *to = can_upgrade_unittype(pov, war_ut);
    if (to) {
        int price = unit_upgrade_price(pov, war_ut, to);
        int gold_before = pov->economic.gold;
        int uidx = menu_find(items, nh, "Upgrade Unit");
        CHECK(uidx >= 0 && !items[uidx].confirm && strstr(items[uidx].note, "gold"),
              "Upgrade Unit missing or no price note");
        if (uidx >= 0) {
            menu_pick(u->id, &items[uidx], notice, sizeof(notice));
            CHECK(unit_type_get(u) == to && pov->economic.gold == gold_before - price,
                  "Upgrade Unit failed: type=%s gold=%d want=%d notice=\"%s\"",
                  unit_rule_name(u), pov->economic.gold, gold_before - price, notice);
            CHECK(u->activity == ACTIVITY_FORTIFIED, "an upgrade wakes a fortified unit");
        }
    }

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < 1000; i++) {
        menu_for(u, tb, items, "timing");
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("  unit menu: %.0f us for one list\n",
           ((t1.tv_sec - t0.tv_sec) * 1e9 + t1.tv_nsec - t0.tv_nsec) / 1e6);

    pov->economic.gold = saved_gold;
    wipe_unit(u, ULR_DISBANDED, NULL);
    remove_city(c1);
    remove_city(c2);
}

static void test_menu_ship(struct player *pov)
{
    if (!paint_coast(pov)) {
        return;
    }
    create_city(pov, s_land, "3DS Menu Port", pov);
    struct unit *ship = spawn(pov, s_land, "Trireme");
    struct unit *w = spawn(pov, s_land, "Warriors");
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];

    int n = menu_for(w, s_land, items, "board ship");
    int bidx = menu_find(items, n, "Board Trireme");
    CHECK(bidx >= 0 && !items[bidx].confirm, "Board Trireme missing in port");
    if (bidx >= 0) {
        menu_pick(w->id, &items[bidx], notice, sizeof(notice));
        CHECK(at(w, s_land, ship), "Board Trireme failed (notice \"%s\")", notice);
    }
    int n2 = menu_for(w, s_land, items, "leave ship");
    int lidx = menu_find(items, n2, "Leave Trireme");
    CHECK(lidx >= 0 && !items[lidx].confirm, "Leave Trireme missing aboard in port");
    if (lidx >= 0) {
        menu_pick(w->id, &items[lidx], notice, sizeof(notice));
        CHECK(at(w, s_land, NULL), "Leave Trireme failed (notice \"%s\")", notice);
    }
    unpaint_coast();
}

// A job or a sleep that the player gives by hand ends the automatic mode, or the
// engine would replace it on the next turn.
static void test_menu_keeps_choice(struct player *pov)
{
    struct tile *ptile = workable_tile();
    CHECK(ptile != NULL, "no tile for the menu choice test");
    if (!ptile) {
        return;
    }
    map_show_tile(pov, ptile);
    struct unit *w = create_unit(pov, ptile, unit_type_by_rule_name("Workers"), 0, 0, -1);
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];
    // X twice must not turn a field into a forest.
    int n = menu_for(w, ptile, items, "worker on a field");
    int change = -1;
    for (int i = n - 1; i >= 0; i--) {
        if (strstr(items[i].text, ": ")) change = i; // "Plant: Forest"
    }
    CHECK(change > menu_find(items, n, "Work automatically"),
          "a change of terrain is row %d of %d", change, n);
    handle_unit_server_side_agent_set(pov, w->id, SSA_AUTOWORKER);
    n = menu_for(w, ptile, items, "auto worker, own choice");
    menu_pick(w->id, &items[0], notice, sizeof(notice));
    CHECK(w->activity != ACTIVITY_IDLE && w->ssa_controller == SSA_NONE,
          "\"%s\" leaves the automatic work on", items[0].text);

    handle_unit_server_side_agent_set(pov, w->id, SSA_AUTOWORKER);
    freeciv_request_unit_action(w->id, UNIT_ACTION_FORTIFY_SENTRY);
    client_process_pending_actions();
    CHECK(w->activity == ACTIVITY_SENTRY && w->ssa_controller == SSA_NONE,
          "B leaves the automatic work on");
    wipe_unit(w, ULR_DISBANDED, NULL);
}

static void test_menu_auto_modes(struct player *pov)
{
    // At home: automatic Workers look for work near their own cities.
    struct tile *ptile = city_list_size(pov->cities)
                         ? city_tile(city_list_get(pov->cities, 0)) : NULL;
    CHECK(ptile != NULL, "no city for the automatic Workers");
    if (!ptile) {
        return;
    }
    map_show_tile(pov, ptile);
    struct unit *w = create_unit(pov, ptile, unit_type_by_rule_name("Workers"), 0, 0, -1);
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];
    int x, y;
    index_to_native_pos(&x, &y, tile_index(ptile));

    int n = menu_for(w, ptile, items, "workers auto");
    int aidx = menu_find(items, n, "Work automatically");
    CHECK(aidx >= 0 && !items[aidx].confirm, "Work automatically missing");
    if (aidx >= 0) {
        menu_pick(w->id, &items[aidx], notice, sizeof(notice));
        CHECK(w->ssa_controller == SSA_AUTOWORKER, "SSA_AUTOWORKER not set");
    }
    TileInfo info;
    get_tile_info(x, y, &info);
    tile_info_show_unit(&info, x, y, w->id);
    CHECK(!strcmp(info.unit_activity, "Auto work"),
          "Auto work activity shows \"%s\"", info.unit_activity);
    int n2 = menu_for(w, ptile, items, "workers auto on");
    CHECK(menu_find(items, n2, "Stop automatic work") >= 0
          && menu_find(items, n2, "Work automatically") < 0,
          "Stop automatic work missing or duplicate");

    // Let the engine's autoworker run once.
    auto_workers_player(pov);
    w = game_unit_by_number(w->id);
    CHECK(w && (w->activity != ACTIVITY_IDLE || unit_tile(w) != ptile || w->moves_left < unit_move_rate(w)),
          "autoworker did no work");

    // A D-Pad step stops automatic work.
    if (w) {
        w->moves_left = unit_move_rate(w);
        press_dpad(w, notice, sizeof(notice));
        CHECK(w->ssa_controller == SSA_NONE, "D-Pad step did not stop SSA_AUTOWORKER");

        // Goto also stops automatic work.
        int na = menu_for(w, unit_tile(w), items, "workers re-auto");
        int ra = menu_find(items, na, "Work automatically");
        if (ra >= 0) {
            menu_pick(w->id, &items[ra], notice, sizeof(notice));
            MoveDir dir = MOVE_DIR_NORTH;
            struct tile *nb = free_neighbour(unit_tile(w), &dir);
            if (nb) {
                w->moves_left = unit_move_rate(w);
                goto_tile(w, nb);
                CHECK(w->ssa_controller == SSA_NONE, "Goto did not stop SSA_AUTOWORKER");
            }
        }
        wipe_unit(w, ULR_DISBANDED, NULL);
    }

    // Auto explore.
    struct tile *etile = workable_tile();
    struct unit *ex = etile ? create_unit(pov, etile, unit_type_by_rule_name("Explorer"), 0, 0, -1) : NULL;
    if (ex) {
        int exid = ex->id;
        int ne = menu_for(ex, etile, items, "explorer auto");
        int eidx = menu_find(items, ne, "Explore automatically");
        CHECK(eidx >= 0 && !items[eidx].confirm, "Explore automatically missing");
        if (eidx >= 0) {
            menu_pick(exid, &items[eidx], notice, sizeof(notice));
            ex = game_unit_by_number(exid);
            if (ex) {
                // Only stays exploring if unexplored tiles remain reachable.
                if (ex->ssa_controller == SSA_AUTOEXPLORE) {
                    int exx, exy;
                    index_to_native_pos(&exx, &exy, tile_index(unit_tile(ex)));
                    get_tile_info(exx, exy, &info);
                    tile_info_show_unit(&info, exx, exy, exid);
                    CHECK(!strcmp(info.unit_activity, "Exploring"),
                          "Exploring activity shows \"%s\"", info.unit_activity);
                    ex->moves_left = unit_move_rate(ex);
                    press_dpad(ex, notice, sizeof(notice));
                    ex = game_unit_by_number(exid);
                    if (ex) {
                        CHECK(ex->ssa_controller == SSA_NONE && ex->activity != ACTIVITY_EXPLORE,
                              "D-Pad step did not stop SSA_AUTOEXPLORE");
                    }
                }
            }
        }
        if (ex) {
            wipe_unit(ex, ULR_DISBANDED, NULL);
        }
    }
}

static void test_menu_crash_all_units(struct player *pov, struct player *ai)
{
    // Pick tiles well away from existing cities and units so Nuclear actions
    // cannot wipe out the player's starting city and end the game early.
    struct tile *ltile = NULL, *ctile = NULL, *ftile = NULL;
    int best_dist = -1;
    whole_map_iterate(&(wld.map), t) {
        if (!is_buildable_land(t)) {
            continue;
        }
        int min_d = 9999;
        players_iterate(p) {
            city_list_iterate(p->cities, pc) {
                int d = real_map_distance(t, city_tile(pc));
                if (d < min_d) {
                    min_d = d;
                }
            } city_list_iterate_end;
            unit_list_iterate(p->units, pu) {
                int d = real_map_distance(t, unit_tile(pu));
                if (d < min_d) {
                    min_d = d;
                }
            } unit_list_iterate_end;
        } players_iterate_end;
        if (min_d > best_dist) {
            MoveDir unused = MOVE_DIR_NORTH;
            struct tile *nb = free_neighbour(t, &unused);
            if (nb && is_buildable_land(nb)) {
                best_dist = min_d;
                ltile = t;
                ftile = nb;
            }
        }
    } whole_map_iterate_end;
    if (!ltile || !ftile) {
        return;
    }
    whole_map_iterate(&(wld.map), t) {
        if (!ctile && is_buildable_land(t) && t != ltile && t != ftile
            && real_map_distance(t, ltile) >= 3 && real_map_distance(t, ftile) >= 3) {
            ctile = t;
        }
    } whole_map_iterate_end;
    if (!ctile) {
        return;
    }
    struct city *own_city = make_city(pov, ctile, "3DS Crash Own");
    struct city *for_city = make_city(ai, ftile, "3DS Crash For");
    if (!own_city || !for_city) {
        if (own_city) remove_city(own_city);
        if (for_city) remove_city(for_city);
        return;
    }
    city_change_size(own_city, 3, pov, DEFAULT_SPECIALIST, "test");
    city_change_size(for_city, 3, ai, DEFAULT_SPECIALIST, "test");
    map_show_tile(pov, ltile);
    map_show_tile(pov, ctile);
    map_show_tile(pov, ftile);

    int saved_gold = pov->economic.gold;
    enum diplstate_type saved_ds = player_diplstate_get(pov, ai)->type;
    int saved_turns = player_diplstate_get(pov, ai)->turns_left;
    bool had_embassy = BV_ISSET(pov->real_embassy, player_index(ai));
    int own_id = own_city->id, for_id = for_city->id;

    // Track cities that existed before so any newly founded ones are removed.
    int before_cities[256];
    int n_before = 0;
    players_iterate(p) {
        city_list_iterate(p->cities, pc) {
            if (n_before < 256) before_cities[n_before++] = pc->id;
        } city_list_iterate_end;
    } players_iterate_end;

    struct tile *targets[3] = { ltile, ctile, ftile };
    int tried = 0;
    unit_type_iterate(ut) {
        if (!can_exist_at_tile(&(wld.map), ut, ltile)
            || utype_has_flag(ut, UTYF_GAMELOSS)) {
            continue;
        }
        for (int s = 0; s < 3; s++) {
            struct tile *spawn_t = (s == 1) ? ctile : ltile;
            struct tile *tgt_t = targets[s];
            struct unit *probe = create_unit(pov, spawn_t, ut, 0, own_id, -1);
            if (!probe) {
                continue;
            }
            UnitMenuItem items[MAX_UNIT_MENU];
            int n = menu_for(probe, tgt_t, items, unit_name_translation(probe));
            wipe_unit(probe, ULR_DISBANDED, NULL);
            for (int i = 0; i < n; i++) {
                // Fresh unit for every row.
                if (!game_city_by_number(for_id)) {
                    create_city(ai, ftile, "3DS Crash For", ai);
                    for_id = tile_city(ftile) ? tile_city(ftile)->id : -1;
                }
                if (!game_city_by_number(own_id)) {
                    create_city(pov, ctile, "3DS Crash Own", pov);
                    own_id = tile_city(ctile) ? tile_city(ctile)->id : -1;
                }
                struct unit *u = create_unit(pov, spawn_t, ut, 0, own_id, -1);
                if (!u) {
                    continue;
                }
                // Save/restore home tiles' ownership & city presence isn't needed
                // because ltile/ftile/ctile are isolated; skip nothing and run all rows.
                pov->economic.gold = 5000;
                char notice[64];
                menu_pick(u->id, &items[i], notice, sizeof(notice));
                tried++;
                u = game_unit_by_number(u->id);
                if (u) {
                    wipe_unit(u, ULR_DISBANDED, NULL);
                }
            }
        }
    } unit_type_iterate_end;
    CHECK(tried > 0, "crash test tried 0 menu rows");
    printf("  menu crash test: ran %d rows across all unit types\n", tried);

    // Clean up any leftover units and cities created during the crash test.
    players_iterate(p) {
        city_list_iterate_safe(p->cities, pc) {
            bool existed = false;
            for (int i = 0; i < n_before; i++) {
                if (before_cities[i] == pc->id) {
                    existed = true;
                    break;
                }
            }
            if (!existed || pc->id == own_id || pc->id == for_id) {
                wipe_tile_units(city_tile(pc));
                remove_city(pc);
            }
        } city_list_iterate_safe_end;
    } players_iterate_end;
    wipe_tile_units(ltile);
    wipe_tile_units(ctile);
    wipe_tile_units(ftile);
    pov->economic.gold = saved_gold;
    if (had_embassy) {
        BV_SET(pov->real_embassy, player_index(ai));
    } else {
        BV_CLR(pov->real_embassy, player_index(ai));
    }
    set_diplstate(pov, ai, saved_ds, saved_turns);
}

static int targets_for(struct unit *punit, const UnitMenuItem *row, UnitMenuItem *out)
{
    int n = get_unit_menu_targets(punit->id, row, out, MAX_UNIT_TARGETS);
    CHECK(n >= 0 && n <= MAX_UNIT_TARGETS, "%d targets", n);
    for (int i = 0; i < n; i++) {
        CHECK(out[i].text[0] && out[i].opens == MENU_OPENS_NOTHING, "target %d of \"%s\" is odd",
              i, row->text);
    }
    return n;
}

// Sabotage and theft with a target of choice. Each try can fail by the dice of the
// engine, so a new Spy tries again.
static void test_menu_spy_targets(struct player *pov, struct player *ai)
{
    static UnitMenuItem targets[MAX_UNIT_TARGETS];
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];
    struct tile *ctile = NULL;
    whole_map_iterate(&(wld.map), t) {
        if (!ctile && is_buildable_land(t)) ctile = t;
    } whole_map_iterate_end;
    MoveDir dir;
    struct tile *adj = ctile ? free_neighbour(ctile, &dir) : NULL;
    struct city *fcity = adj ? make_city(ai, ctile, "3DS Spy Target") : NULL;
    if (!fcity) {
        CHECK(false, "no city for the Spy");
        return;
    }
    struct impr_type *barracks = improvement_by_rule_name("Barracks");
    struct impr_type *palace = improvement_by_rule_name("Palace");
    struct unit_type *spy_ut = unit_type_by_rule_name("Spy");
    city_add_improvement(fcity, barracks);
    if (!city_has_building(fcity, palace)) city_add_improvement(fcity, palace);
    city_change_size(fcity, 3, ai, DEFAULT_SPECIALIST, "test");
    map_show_tile(pov, ctile);
    map_show_tile(pov, adj);
    enum diplstate_type saved_ds = player_diplstate_get(pov, ai)->type;
    int saved_turns = player_diplstate_get(pov, ai)->turns_left;
    bool had_embassy = BV_ISSET(pov->real_embassy, player_index(ai));

    // Sabotage needs a war.
    set_diplstate(pov, ai, DS_PEACE, 0);
    struct unit *spy = create_unit(pov, adj, spy_ut, 0, 0, -1);
    int n = menu_for(spy, ctile, items, "spy targets, peace");
    CHECK(menu_find(items, n, "Sabotage Building...") < 0, "sabotage offered at peace");
    set_diplstate(pov, ai, DS_WAR, 0);
    n = menu_for(spy, ctile, items, "spy targets, war");
    int row = menu_find(items, n, "Sabotage Building...");
    CHECK(row >= 0 && items[row].opens == MENU_OPENS_LIST && !items[row].confirm,
          "no list of buildings at war");
    if (row >= 0) {
        UnitMenuItem parent = items[row];
        int nt = targets_for(spy, &parent, targets);
        int b = menu_find(targets, nt, "Barracks");
        CHECK(b >= 0 && targets[b].confirm, "Barracks are no target");
        CHECK(menu_find(targets, nt, "Palace") < 0, "the Palace can't be sabotaged");
        // The row that opens the list does nothing by itself.
        menu_pick(spy->id, &parent, notice, sizeof(notice));
        CHECK(city_has_building(fcity, barracks) && game_unit_by_number(spy->id),
              "the row without a target did something");
        if (b >= 0) {
            UnitMenuItem target = targets[b];
            city_remove_improvement(fcity, barracks);
            int id = spy->id;
            menu_pick(id, &target, notice, sizeof(notice));
            CHECK(!strcmp(notice, "That building is gone") && game_unit_by_number(id),
                  "sold building: \"%s\"", notice);
            city_add_improvement(fcity, barracks);
            bool done = false;
            for (int i = 0; i < 60 && !done; i++) {
                struct unit *u = create_unit(pov, adj, spy_ut, 0, 0, -1);
                menu_pick(u->id, &target, notice, sizeof(notice));
                done = !city_has_building(fcity, barracks);
                CHECK(!strcmp(notice, done ? "Destroyed: Barracks" : "The mission failed"),
                      "sabotage (%d) says \"%s\"", done, notice);
            }
            CHECK(done, "60 Spies could not sabotage the Barracks");
            CHECK(city_has_building(fcity, palace), "another building was hit");
        }
    }

    // Theft: a technology that they have and we can get.
    struct research *ours = research_get(pov), *theirs = research_get(ai);
    Tech_type_id tech = A_NONE;
    advance_iterate(padvance) {
        Tech_type_id t = advance_number(padvance);
        if (tech == A_NONE && research_invention_state(ours, t) == TECH_PREREQS_KNOWN) tech = t;
    } advance_iterate_end;
    if (tech != A_NONE) {
        enum tech_state their_state = research_invention_state(theirs, tech);
        research_invention_set(theirs, tech, TECH_KNOWN);
        const char *name = advance_rule_name(advance_by_number(tech));
        BV_CLR(pov->real_embassy, player_index(ai));
        spy = create_unit(pov, adj, spy_ut, 0, 0, -1);
        n = menu_for(spy, ctile, items, "spy theft without embassy");
        CHECK(menu_find(items, n, "Steal Chosen Tech...") < 0,
              "their technologies are shown without an embassy");
        BV_SET(pov->real_embassy, player_index(ai));
        n = menu_for(spy, ctile, items, "spy theft");
        row = menu_find(items, n, "Steal Chosen Tech...");
        CHECK(row >= 0 && items[row].opens == MENU_OPENS_LIST, "no list of technologies");
        UnitMenuItem parent = items[row >= 0 ? row : 0];
        int nt = row >= 0 ? targets_for(spy, &parent, targets) : 0;
        int t = menu_find(targets, nt, name);
        CHECK(t >= 0 && targets[t].confirm, "%s is not in the list", name);
        for (int i = 0; i < nt; i++) {
            CHECK(research_invention_state(theirs, targets[i].sub_target) == TECH_KNOWN
                  && research_invention_state(ours, targets[i].sub_target) != TECH_KNOWN,
                  "%s can't be stolen", targets[i].text);
        }
        bool done = false;
        for (int i = 0; i < 100 && t >= 0 && !done; i++) {
            struct unit *u = create_unit(pov, adj, spy_ut, 0, 0, -1);
            fcity->steal = 0; // the engine makes each theft from a city harder
            menu_pick(u->id, &targets[t], notice, sizeof(notice));
            done = research_invention_state(ours, tech) == TECH_KNOWN;
            char want[64];
            snprintf(want, sizeof(want), "Stolen: %s", name);
            CHECK(!strncmp(notice, done ? want : "The mission failed", 39),
                  "theft (%d) says \"%s\"", done, notice);
        }
        CHECK(done, "100 Spies could not steal %s", name);
        research_invention_set(ours, tech, TECH_PREREQS_KNOWN);
        research_invention_set(theirs, tech, their_state);
        research_update(ours);
        research_update(theirs);
    }

    wipe_tile_units(adj);
    remove_city(fcity);
    if (had_embassy) {
        BV_SET(pov->real_embassy, player_index(ai));
    } else {
        BV_CLR(pov->real_embassy, player_index(ai));
    }
    set_diplstate(pov, ai, saved_ds, saved_turns);
}

static void test_menu_airlift(struct player *pov, struct player *ai)
{
    static UnitMenuItem targets[MAX_UNIT_TARGETS];
    UnitMenuItem items[MAX_UNIT_MENU];
    char notice[64];
    struct tile *ta = NULL, *tb = NULL, *tc = NULL;
    if (!find_two_land_tiles(6, &ta, &tb)) {
        CHECK(false, "no land for an airlift");
        return;
    }
    struct city *from = make_city(pov, ta, "3DS Airport");
    struct city *to = make_city(pov, tb, "3DS Far Away");
    whole_map_iterate(&(wld.map), t) {
        if (!tc && is_buildable_land(t)) tc = t;
    } whole_map_iterate_end;
    struct city *foreign = tc ? make_city(ai, tc, "3DS Foreign") : NULL;
    if (!from || !to) {
        CHECK(false, "no cities for an airlift");
        return;
    }
    struct unit *w = create_unit(pov, ta, unit_type_by_rule_name("Warriors"), 0, from->id, -1);
    from->airlift = 0;
    int n = menu_for(w, ta, items, "airlift without airport");
    CHECK(menu_find(items, n, "Airlift to...") < 0, "airlift without an airport");
    from->airlift = 1;
    to->airlift = 1;
    n = menu_for(w, ta, items, "airlift");
    int row = menu_find(items, n, "Airlift to...");
    CHECK(row >= 0 && items[row].opens == MENU_OPENS_LIST, "no airlift with an airport");
    if (row >= 0) {
        UnitMenuItem parent = items[row];
        int nt = targets_for(w, &parent, targets);
        int t = menu_find(targets, nt, "3DS Far Away");
        CHECK(t >= 0 && strstr(targets[t].note, "tiles") && !targets[t].confirm,
              "the other city is no target");
        CHECK(menu_find(targets, nt, "3DS Airport") < 0, "airlift to the same city");
        CHECK(menu_find(targets, nt, "3DS Foreign") < 0, "airlift to a foreign city");
        int last = 0;
        for (int i = 0; i < nt; i++) { // the nearest first, also when the list is cut
            int d = atoi(targets[i].note);
            CHECK(d >= last, "%d tiles come after %d", d, last);
            last = d;
        }
        static UnitMenuItem one[2];
        CHECK(get_unit_menu_targets(w->id, &parent, one, 1) == 1
              && !strcmp(one[0].text, targets[0].text) && !one[1].text[0], "a cut list is wrong");
        if (t >= 0) {
            menu_pick(w->id, &targets[t], notice, sizeof(notice));
            CHECK(unit_tile(w) == tb && !strcmp(notice, "Airlifted to 3DS Far Away"),
                  "airlift says \"%s\"", notice);
        }
        struct unit *w2 = create_unit(pov, ta, unit_type_by_rule_name("Warriors"), 0, from->id, -1);
        n = menu_for(w2, ta, items, "second airlift");
        CHECK(menu_find(items, n, "Airlift to...") < 0, "two airlifts from one airport");
    }
    wipe_tile_units(ta);
    wipe_tile_units(tb);
    remove_city(from);
    remove_city(to);
    if (foreign) remove_city(foreign);
}

static bool drop_row(struct unit *u, struct tile *ptile, UnitMenuItem *out, char *why)
{
    int x, y;
    index_to_native_pos(&x, &y, tile_index(ptile));
    memset(out, 0, sizeof(*out));
    return get_paradrop_row(u->id, x, y, out, why, 40);
}

static void test_menu_paradrop(struct player *pov, struct player *ai)
{
    UnitMenuItem items[MAX_UNIT_MENU], drop;
    char notice[64], why[40];
    struct unit_type *para = unit_type_by_rule_name("Paratroopers");
    int range = para->paratroopers_range;
    struct tile *home = NULL;
    whole_map_iterate(&(wld.map), t) {
        MoveDir d;
        if (!home && is_buildable_land(t) && free_neighbour(t, &d)) home = t;
    } whole_map_iterate_end;
    struct city *base = home ? make_city(pov, home, "3DS Drop Base") : NULL;
    if (!base) {
        CHECK(false, "no city for the paradrop");
        return;
    }
    struct unit *u = create_unit(pov, home, para, 0, base->id, -1);
    int n = menu_for(u, home, items, "paratroopers");
    int row = menu_find(items, n, "Paradrop...");
    CHECK(row >= 0 && items[row].opens == MENU_OPENS_MAP, "no paradrop from a city");
    CHECK(!drop_row(u, home, &drop, why) && strstr(why, "already"), "own tile: \"%s\"", why);

    struct tile *seen = NULL, *fogged = NULL, *water = NULL, *far = NULL, *black = NULL;
    whole_map_iterate(&(wld.map), t) {
        int d = real_map_distance(home, t);
        if (d == 0) continue;
        bool free_land = is_buildable_land(t) && !tile_owner(t);
        if (d > range) {
            far = t;
        } else if (tile_get_known(t, pov) == TILE_UNKNOWN) {
            if (!black) {
                black = t;
            } else if (!fogged && free_land) {
                map_show_tile(pov, t);
                if (tile_get_known(t, pov) == TILE_KNOWN_UNSEEN) fogged = t;
            } else if (!water && is_ocean_tile(t)) {
                map_show_tile(pov, t);
                water = t;
            }
        } else if (tile_get_known(t, pov) == TILE_KNOWN_SEEN && !seen
                   && is_buildable_land(t)) {
            seen = t;
        } else if (!fogged && free_land && tile_get_known(t, pov) == TILE_KNOWN_UNSEEN) {
            fogged = t;
        } else if (!water && is_ocean_tile(t)) {
            water = t;
        }
    } whole_map_iterate_end;
    printf("  paradrop tiles: seen %d, fogged %d, water %d, far %d, unknown %d\n",
           !!seen, !!fogged, !!water, !!far, !!black);
    if (far) CHECK(!drop_row(u, far, &drop, why) && strstr(why, "Too far"), "far: \"%s\"", why);
    if (black) CHECK(!drop_row(u, black, &drop, why) && strstr(why, "explored"), "unknown: \"%s\"", why);
    if (water) CHECK(!drop_row(u, water, &drop, why) && strstr(why, "land there"), "water: \"%s\"", why);
    if (fogged) {
        CHECK(drop_row(u, fogged, &drop, why) && drop.confirm && drop.note[0],
              "fogged %s, known as %s: \"%s\", confirm %d", terrain_rule_name(tile_terrain(fogged)),
              terrain_rule_name(map_get_player_tile(fogged, pov)->terrain), why, drop.confirm);
    }
    // A unit next to it lifts the fog.
    MoveDir unused;
    struct tile *post = fogged && !seen ? free_neighbour(fogged, &unused) : NULL;
    if (post) {
        create_unit(pov, post, unit_type_by_rule_name("Explorer"), 0, 0, -1);
        seen = tile_get_known(fogged, pov) == TILE_KNOWN_SEEN ? fogged : NULL;
    }
    CHECK(seen != NULL, "no tile in sight for the paradrop");
    if (seen) {
        enum diplstate_type saved_ds = player_diplstate_get(pov, ai)->type;
        int saved_turns = player_diplstate_get(pov, ai)->turns_left;
        set_diplstate(pov, ai, DS_WAR, 0);
        struct unit *enemy = create_unit(ai, seen, unit_type_by_rule_name("Warriors"), 0, 0, -1);
        CHECK(!drop_row(u, seen, &drop, why) && strstr(why, "Units"), "enemy unit: \"%s\"", why);
        wipe_unit(enemy, ULR_DISBANDED, NULL);
        bool ok = drop_row(u, seen, &drop, why);
        CHECK(ok && !drop.confirm, "tile in sight: \"%s\", confirm %d", why, drop.confirm);
        if (ok) {
            menu_pick(u->id, &drop, notice, sizeof(notice));
            CHECK(unit_tile(u) == seen && !strcmp(notice, "The unit has landed"),
                  "paradrop says \"%s\"", notice);
            n = menu_for(u, seen, items, "after the drop");
            CHECK(menu_find(items, n, "Paradrop...") < 0, "paradrop from open land");
            CHECK(!drop_row(u, home, &drop, why), "a second drop is possible");
        }
        set_diplstate(pov, ai, saved_ds, saved_turns);
        wipe_tile_units(seen);
    }
    if (post) wipe_tile_units(post);
    wipe_tile_units(home);
    remove_city(base);
}

static void test_unit_menu(struct player *pov)
{
    test_menu_found_and_join(pov);
    test_menu_workers_and_extras(pov);
    test_menu_upgrade_and_home(pov);
    test_menu_ship(pov);
    test_menu_auto_modes(pov);
    test_menu_keeps_choice(pov);
    struct player *ai = first_ai(pov);
    if (ai) {
        test_menu_caravan(pov, ai);
        test_menu_diplomat_and_spy(pov, ai);
        test_menu_spy_targets(pov, ai);
        test_menu_airlift(pov, ai);
        test_menu_paradrop(pov, ai);
        test_menu_crash_all_units(pov, ai);
    }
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

// --- Full treaty clause tests (both directions) ------------------------------

static int find_tradeable_tech(struct player *giver, struct player *receiver,
                               Tech_type_id exclude)
{
    struct research *gr = research_get(giver);
    struct research *rr = research_get(receiver);
    advance_iterate(padvance) {
        Tech_type_id t = advance_number(padvance);
        if (t == A_NONE || t == exclude || !valid_advance_by_number(t)) continue;
        if (research_invention_state(gr, t) == TECH_KNOWN
            && research_invention_state(rr, t) != TECH_KNOWN
            && research_invention_gettable(rr, t, game.info.tech_trade_allow_holes)) {
            return t;
        }
    } advance_iterate_end;
    return -1;
}

static int find_new_tech_to_grant(struct player *p1, struct player *p2)
{
    struct research *r1 = research_get(p1);
    struct research *r2 = research_get(p2);
    advance_iterate(padvance) {
        Tech_type_id t = advance_number(padvance);
        if (t == A_NONE || !valid_advance_by_number(t)) continue;
        if (research_invention_state(r1, t) != TECH_KNOWN
            && research_invention_state(r2, t) != TECH_KNOWN
            && research_invention_gettable(r1, t, game.info.tech_trade_allow_holes)
            && research_invention_gettable(r2, t, game.info.tech_trade_allow_holes)) {
            return t;
        }
    } advance_iterate_end;
    return -1;
}

static void accept_treaty_both(struct player *pov, struct player *ai)
{
    struct treaty *pt = find_treaty(pov, ai);
    if (!pt) return;
    bool ai_acc = (pt->plr0 == ai) ? pt->accept0 : pt->accept1;
    if (!ai_acc) {
        handle_diplomacy_accept_treaty_req(ai, player_number(pov));
    }
    freeciv_request_diplomacy_accept(player_number(ai));
    client_process_pending_actions();
}

void freeciv3ds_on_message(const struct player *who, enum event_type event, const char *message); // called by notify.c
void freeciv3ds_on_unit_move(struct unit *punit, struct tile *from, struct tile *to);

// Needs an open meeting. The screen shows DIPLO_MAX_CLAUSES clauses, so a treaty
// must not get more: the player would agree to something that isn't shown.
static void test_treaty_is_full(struct player *pov, struct player *ai)
{
    int ai_id = player_number(ai);
    static TreatyOption opts[MAX_TREATY_OPTIONS];
    struct treaty *ptreaty = find_treaty(pov, ai);
    CHECK(ptreaty != NULL, "no meeting for the test of a full treaty");
    if (!ptreaty) {
        return;
    }
    char line[MAX_LEN_NAME + 32];
    snprintf(line, sizeof(line), "*%s (AI)* No deal.", player_name(ai));
    freeciv3ds_on_message(pov, E_DIPLOMACY, line);
    DiploState st;
    get_diplo_state(ai_id, &st);
    CHECK(!strcmp(st.last_reply, "No deal."), "the reply is \"%s\"", st.last_reply);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_SEAMAP, 0);
    client_process_pending_actions();
    get_diplo_state(ai_id, &st);
    CHECK(strcmp(st.last_reply, "No deal.") != 0, "the reply to the old treaty stays");

    // A clause has the same name in the list and in the treaty.
    DiploInfo info;
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_MAP, 0);
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    bool named = false;
    for (int i = 0; i < info.clause_count; i++) {
        named |= !strcmp(info.clauses[i].desc, "World Map");
    }
    CHECK(named, "the treaty has no clause with the name World Map");
    freeciv_request_diplomacy_remove_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_MAP, 0);
    client_process_pending_actions();

    advance_iterate(padvance) {
        if (clause_list_size(ptreaty->clauses) < DIPLO_MAX_CLAUSES) {
            add_clause(ptreaty, pov, CLAUSE_ADVANCE, advance_number(padvance), NULL);
        }
    } advance_iterate_end;
    CHECK(clause_list_size(ptreaty->clauses) == DIPLO_MAX_CLAUSES, "the treaty is not full");
    int n = get_treaty_options(ai_id, CLAUSE_FROM_SELF, opts, MAX_TREATY_OPTIONS);
    CHECK(n == 1 && !opts[0].selectable, "a full treaty offers %d rows", n);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_MAP, 0);
    client_process_pending_actions();
    CHECK(clause_list_size(ptreaty->clauses) == DIPLO_MAX_CLAUSES,
          "a full treaty took one more clause");
}

static void test_treaty_clauses(struct player *pov)
{
    struct player *ai = first_ai(pov);
    if (!ai) {
        printf("  skipped: no AI player for treaty tests\n");
        return;
    }
    int pov_id = player_number(pov);
    int ai_id = player_number(ai);

    // Ensure contact and clean starting state.
    enum diplstate_type orig_ds = player_diplstate_get(pov, ai)->type;
    int orig_turns = player_diplstate_get(pov, ai)->turns_left;
    int orig_contact = player_diplstate_get(pov, ai)->contact_turns_left;
    int orig_pov_gold = pov->economic.gold;
    int orig_ai_gold = ai->economic.gold;
    bool orig_pov_embassy = player_has_real_embassy(pov, ai);
    bool orig_ai_embassy = player_has_real_embassy(ai, pov);
    bool orig_pov_vis = gives_shared_vision(pov, ai);
    bool orig_ai_vis = gives_shared_vision(ai, pov);
    int orig_love = ai->ai_common.love[player_index(pov)];

    player_diplstate_get(pov, ai)->contact_turns_left = 20;
    player_diplstate_get(ai, pov)->contact_turns_left = 20;
    set_diplstate(pov, ai, DS_WAR, 0);
    BV_CLR(pov->real_embassy, player_index(ai));
    BV_CLR(ai->real_embassy, player_index(pov));
    pov->economic.gold = 200;
    ai->economic.gold = 150;

    // Grant each side one unique tech the other lacks (and can get).
    // dev-game finishes the whole tech tree; new-game always has fresh techs.
    int t_pov = find_new_tech_to_grant(pov, ai);
    if (t_pov >= 0) found_new_tech(research_get(pov), t_pov, FALSE, TRUE);
    int t_ai = find_new_tech_to_grant(ai, pov);
    if (t_ai >= 0) found_new_tech(research_get(ai), t_ai, FALSE, TRUE);
    bool have_techs = (t_pov >= 0 && t_ai >= 0);
    if (!have_techs) {
        printf("  note: no unresearched tech pair left, skipping tech trade checks\n");
    } else {
        CHECK(t_pov != t_ai && find_tradeable_tech(pov, ai, -1) >= 0
              && find_tradeable_tech(ai, pov, -1) >= 0, "need distinct tradeable techs");
    }

    // Open meeting.
    if (find_treaty(pov, ai)) handle_diplomacy_cancel_meeting_req(pov, ai_id);
    freeciv_request_diplomacy_init(ai_id);
    client_process_pending_actions();
    DiploInfo info;
    get_diplo_info(ai_id, &info);
    CHECK(info.active, "treaty meeting did not open");

    // 1. Without embassy, other's gold and techs must be hidden with info rows.
    DiploState dst;
    get_diplo_state(ai_id, &dst);
    CHECK(dst.attitude[0] != '\0', "AI attitude should not be empty");
    CHECK(strcmp(dst.attitude, love_text(ai->ai_common.love[player_index(pov)])) == 0,
          "attitude '%s' != love_text '%s'", dst.attitude,
          love_text(ai->ai_common.love[player_index(pov)]));

    TreatyOption opts[MAX_TREATY_OPTIONS];
    int n = get_treaty_options(ai_id, CLAUSE_FROM_OTHER, opts, MAX_TREATY_OPTIONS);
    bool saw_gold_info = false, saw_tech_info = false;
    bool leaked_gold = false, leaked_tech = false;
    for (int i = 0; i < n; i++) {
        if (!opts[i].selectable && strstr(opts[i].text, "gold")) saw_gold_info = true;
        if (!opts[i].selectable && strstr(opts[i].text, "tech")) saw_tech_info = true;
        if (opts[i].selectable && opts[i].type == DIPLO_CLAUSE_GOLD) leaked_gold = true;
        if (opts[i].selectable && opts[i].type == DIPLO_CLAUSE_ADVANCE) leaked_tech = true;
    }
    CHECK(!leaked_gold, "other's gold leaked without embassy");
    CHECK(!leaked_tech, "other's techs leaked without embassy");
    CHECK(saw_gold_info, "missing info row about embassy for gold");
    CHECK(saw_tech_info, "missing info row about embassy for techs");

    // 2. Establish embassy for pov->ai, verify other's gold and techs appear.
    establish_embassy(pov, ai);
    n = get_treaty_options(ai_id, CLAUSE_FROM_OTHER, opts, MAX_TREATY_OPTIONS);
    bool has_ai_gold = false, has_ai_tech = false, has_ai_emb = false;
    int ai_gold_max = 0;
    for (int i = 0; i < n; i++) {
        if (opts[i].selectable && opts[i].type == DIPLO_CLAUSE_GOLD) {
            has_ai_gold = true;
            ai_gold_max = opts[i].value;
        }
        if (opts[i].selectable && opts[i].type == DIPLO_CLAUSE_ADVANCE
            && opts[i].value == t_ai) {
            has_ai_tech = true;
        }
        if (opts[i].selectable && opts[i].type == DIPLO_CLAUSE_EMBASSY) {
            has_ai_emb = true; // AI giving embassy to us (ai doesn't have embassy with pov)
        }
    }
    CHECK(has_ai_gold && ai_gold_max == 150, "ai gold option=%d max=%d", has_ai_gold, ai_gold_max);
    if (have_techs) {
        CHECK(has_ai_tech, "ai unique tech missing from options with embassy");
    }
    CHECK(!has_ai_emb, "pov already has embassy with ai, should not offer embassy from ai");

    // Self giving embassy to AI should be offered (AI doesn't have one with us).
    n = get_treaty_options(ai_id, CLAUSE_FROM_SELF, opts, MAX_TREATY_OPTIONS);
    CHECK(n > 0 && opts[0].type == DIPLO_CLAUSE_EMBASSY && opts[0].selectable,
          "expected embassy first for self options");
    int self_gold_max = 0;
    bool has_self_tech = false;
    for (int i = 0; i < n; i++) {
        if (opts[i].type == DIPLO_CLAUSE_GOLD && opts[i].selectable) {
            self_gold_max = opts[i].value;
        }
        if (have_techs && opts[i].type == DIPLO_CLAUSE_ADVANCE && opts[i].value == t_pov) {
            has_self_tech = true;
        }
        // Nothing already known by AI may be offered.
        if (opts[i].type == DIPLO_CLAUSE_ADVANCE && opts[i].selectable) {
            CHECK(research_invention_state(research_get(ai), opts[i].value) != TECH_KNOWN,
                  "offered tech %d that ai already knows", opts[i].value);
            CHECK(research_invention_gettable(research_get(ai), opts[i].value,
                  game.info.tech_trade_allow_holes),
                  "offered ungettable tech %d", opts[i].value);
        }
    }
    CHECK(self_gold_max == 200, "self gold max=%d, want 200", self_gold_max);
    if (have_techs) {
        CHECK(has_self_tech, "self unique tech missing from options");
    }

    // 3. Pacts at WAR: Ceasefire, Peace, Alliance (check against pplayer_can_make_treaty).
    n = get_treaty_options(ai_id, CLAUSE_FROM_BOTH, opts, MAX_TREATY_OPTIONS);
    for (int i = 0; i < n; i++) {
        CHECK(opts[i].giver == CLAUSE_FROM_BOTH && opts[i].selectable,
              "pact option %d has wrong giver %d", opts[i].type, opts[i].giver);
    }

    // 4. Gold limits: 0, -5, and > available must not be added.
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 0);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, -5);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 201);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_GOLD, 151);
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    CHECK(info.clause_count == 0, "illegal gold clauses added: count=%d", info.clause_count);

    // 5. Add & remove clauses from both sides and an AI-proposed pact.
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 40);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_GOLD, 30);
    if (have_techs) {
        freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_ADVANCE, t_pov);
        freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_ADVANCE, t_ai);
    }
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    int want_count = have_techs ? 4 : 2;
    CHECK(info.clause_count == want_count, "expected %d clauses, got %d",
          want_count, info.clause_count);
    int seen_self = 0, seen_other = 0;
    for (int i = 0; i < info.clause_count; i++) {
        if (info.clauses[i].giver == CLAUSE_FROM_SELF) seen_self++;
        if (info.clauses[i].giver == CLAUSE_FROM_OTHER) seen_other++;
    }
    CHECK(seen_self == want_count / 2 && seen_other == want_count / 2,
          "givers self=%d other=%d", seen_self, seen_other);

    // Duplicates must no longer be offered in get_treaty_options.
    n = get_treaty_options(ai_id, CLAUSE_FROM_SELF, opts, MAX_TREATY_OPTIONS);
    for (int i = 0; i < n; i++) {
        CHECK(!(opts[i].type == DIPLO_CLAUSE_GOLD && opts[i].selectable),
              "gold still offered after being added");
        if (have_techs) {
            CHECK(!(opts[i].type == DIPLO_CLAUSE_ADVANCE && opts[i].value == t_pov),
                  "tech still offered after being added");
        }
    }

    // Remove clauses from both sides.
    freeciv_request_diplomacy_remove_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 40);
    freeciv_request_diplomacy_remove_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_GOLD, 30);
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    CHECK(info.clause_count == (have_techs ? 2 : 0),
          "after removing both gold clauses, count=%d", info.clause_count);

    // AI proposes ceasefire -> appears as CLAUSE_FROM_BOTH and is removable with CLAUSE_FROM_BOTH.
    handle_diplomacy_create_clause_req(ai, pov_id, ai_id, CLAUSE_CEASEFIRE, 0);
    get_diplo_info(ai_id, &info);
    bool saw_pact = false;
    for (int i = 0; i < info.clause_count; i++) {
        if (info.clauses[i].type == DIPLO_CLAUSE_CEASEFIRE) {
            saw_pact = true;
            CHECK(info.clauses[i].giver == CLAUSE_FROM_BOTH, "pact giver=%d", info.clauses[i].giver);
        }
    }
    CHECK(saw_pact, "AI-proposed ceasefire missing");
    freeciv_request_diplomacy_remove_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_CEASEFIRE, 0);
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    for (int i = 0; i < info.clause_count; i++) {
        CHECK(info.clauses[i].type != DIPLO_CLAUSE_CEASEFIRE, "AI-proposed ceasefire not removed");
    }

    // Ask for gold for free (with ceasefire so the AI evaluates instead of
    // silently refusing at war) -> log whether AI accepts or complains.
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_CEASEFIRE, 0);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_GOLD, 30);
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    get_diplo_state(ai_id, &dst);
    printf("  AI reply (ask 30 gold + ceasefire): accept_other=%d reply=\"%s\"\n",
           info.accept_other, dst.last_reply);
    freeciv_request_diplomacy_remove_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_GOLD, 30);
    freeciv_request_diplomacy_remove_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_CEASEFIRE, 0);
    client_process_pending_actions();

    // 6. Execute: tech for tech + gold both ways + embassy + ceasefire + maps + vision.
    // First test AI reaction to tech-for-tech (with ceasefire so AI evaluates):
    if (have_techs) {
        freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_CEASEFIRE, 0);
        client_process_pending_actions();
        get_diplo_info(ai_id, &info);
        get_diplo_state(ai_id, &dst);
        printf("  AI reaction (tech-for-tech + ceasefire): accept_other=%d reply=\"%s\"\n",
               info.accept_other, dst.last_reply);
        freeciv_request_diplomacy_remove_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_CEASEFIRE, 0);
        client_process_pending_actions();
    }
    // Drain halfway so we stay under CMD_RING_SIZE (7 usable slots).
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 50);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_GOLD, 25);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_EMBASSY, 0);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_SEAMAP, 0);
    client_process_pending_actions();
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_MAP, 0);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_VISION, 0);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_OTHER, DIPLO_CLAUSE_VISION, 0);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_CEASEFIRE, 0);
    client_process_pending_actions();

    int pov_gold_before = pov->economic.gold;
    int ai_gold_before = ai->economic.gold;
    int pov_known_before = 0, ai_sea_before = 0;
    whole_map_iterate(&(wld.map), ptile) {
        if (tile_get_known(ptile, pov) != TILE_UNKNOWN) pov_known_before++;
        if (is_ocean_tile(ptile) && tile_get_known(ptile, ai) != TILE_UNKNOWN) ai_sea_before++;
    } whole_map_iterate_end;
    int fee = game.server.diplgoldcost;
    char notice[64];
    freeciv_take_action_notice(notice, sizeof(notice)); // clear older notice
    accept_treaty_both(pov, ai);
    notice[0] = '\0';
    bool got_notice = freeciv_take_action_notice(notice, sizeof(notice));
    CHECK(got_notice && strcmp(notice, "Treaty agreed") == 0,
          "expected 'Treaty agreed' notice, got %d '%s'", got_notice, notice);

    get_diplo_info(ai_id, &info);
    CHECK(!info.active, "meeting should close after both accept");
    int pov_known_after = 0, ai_sea_after = 0;
    whole_map_iterate(&(wld.map), ptile) {
        if (tile_get_known(ptile, pov) != TILE_UNKNOWN) pov_known_after++;
        if (is_ocean_tile(ptile) && tile_get_known(ptile, ai) != TILE_UNKNOWN) ai_sea_after++;
    } whole_map_iterate_end;
    CHECK(pov_known_after > pov_known_before,
          "world map did not reveal tiles (%d -> %d)", pov_known_before, pov_known_after);
    CHECK(ai_sea_after >= ai_sea_before,
          "seamap reduced known ocean (%d -> %d)", ai_sea_before, ai_sea_after);
    if (have_techs) {
        CHECK(research_invention_state(research_get(ai), t_pov) == TECH_KNOWN, "ai did not get tech");
        CHECK(research_invention_state(research_get(pov), t_ai) == TECH_KNOWN, "pov did not get tech");
    }
    CHECK(player_has_real_embassy(ai, pov), "ai did not get embassy");
    CHECK(gives_shared_vision(pov, ai), "ai did not get shared vision");
    CHECK(gives_shared_vision(ai, pov), "pov did not get shared vision");
    CHECK(player_diplstate_get(pov, ai)->type == DS_CEASEFIRE, "ceasefire not applied");
    int want_pov_gold = pov_gold_before - 50 + (25 * (100 - fee) / 100);
    int want_ai_gold = ai_gold_before - 25 + (50 * (100 - fee) / 100);
    CHECK(pov->economic.gold == want_pov_gold, "pov gold=%d want=%d", pov->economic.gold, want_pov_gold);
    CHECK(ai->economic.gold == want_ai_gold, "ai gold=%d want=%d", ai->economic.gold, want_ai_gold);

    // Test AI reaction to gold gift and alliance, and apply Peace -> Alliance.
    freeciv_request_diplomacy_init(ai_id);
    client_process_pending_actions();
    get_diplo_state(ai_id, &dst);
    CHECK(dst.last_reply[0] == '\0', "new meeting should clear stale AI reply, got '%s'",
          dst.last_reply);
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 50);
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    printf("  AI reaction (50 gold gift): accept_other=%d\n", info.accept_other);

    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_PEACE, 0);
    client_process_pending_actions();
    accept_treaty_both(pov, ai);
    CHECK(player_diplstate_get(pov, ai)->type == DS_ARMISTICE, "peace should enter armistice");

    set_diplstate(pov, ai, DS_PEACE, 0);
    freeciv_request_diplomacy_init(ai_id);
    client_process_pending_actions();
    freeciv_request_diplomacy_add_clause(ai_id, CLAUSE_FROM_BOTH, DIPLO_CLAUSE_ALLIANCE, 0);
    client_process_pending_actions();
    get_diplo_info(ai_id, &info);
    get_diplo_state(ai_id, &dst);
    printf("  AI reaction (alliance at peace): accept_other=%d reply=\"%s\"\n",
           info.accept_other, dst.last_reply);
    CHECK(info.accept_other || dst.last_reply[0] != '\0',
          "AI refused alliance without capturing reply");
    accept_treaty_both(pov, ai);
    CHECK(player_diplstate_get(pov, ai)->type == DS_ALLIANCE, "alliance not applied");

    freeciv_request_diplomacy_init(ai_id);
    client_process_pending_actions();
    test_treaty_is_full(pov, ai);

    // Restore player state.
    if (find_treaty(pov, ai)) handle_diplomacy_cancel_meeting_req(pov, ai_id);
    if (!orig_pov_vis && gives_shared_vision(pov, ai)) remove_shared_vision(pov, ai);
    if (!orig_ai_vis && gives_shared_vision(ai, pov)) remove_shared_vision(ai, pov);
    if (!orig_pov_embassy) BV_CLR(pov->real_embassy, player_index(ai));
    if (!orig_ai_embassy) BV_CLR(ai->real_embassy, player_index(pov));
    pov->economic.gold = orig_pov_gold;
    ai->economic.gold = orig_ai_gold;
    ai->ai_common.love[player_index(pov)] = orig_love;
    set_diplstate(pov, ai, orig_ds, orig_turns);
    player_diplstate_get(pov, ai)->contact_turns_left = orig_contact;
    player_diplstate_get(ai, pov)->contact_turns_left = orig_contact;
}

static int find_building(const CityBuilding *list, int n, int id)
{
    for (int i = 0; i < n; i++) {
        if (list[i].id == id) return i;
    }
    return -1;
}

static int find_city_tile(const CityTilesInfo *info, int tile_id)
{
    for (int i = 0; i < info->count; i++) {
        if (info->tiles[i].tile_id == tile_id) return i;
    }
    return -1;
}

static void drain_notice(char *out, size_t n)
{
    out[0] = '\0';
    client_process_pending_actions();
    freeciv_take_action_notice(out, n);
}

static void test_city_pages(struct player *pov)
{
    if (city_list_size(pov->cities) == 0) {
        printf("  skipped: no city for city pages test\n");
        return;
    }
    struct city *pcity = city_list_get(pov->cities, 0);
    int orig_gold = pov->economic.gold;
    int orig_size = city_size_get(pcity);
    bool orig_did_sell = pcity->did_sell;

    // Grow one step at a time so Freeciv updates nationality after each step.
    for (int s = orig_size + 1; s <= 4; s++) {
        city_change_size(pcity, s, pov, DEFAULT_SPECIALIST, "test");
    }
    auto_arrange_workers(pcity);
    city_refresh(pcity);

    // Happiness fields match the engine's feelings.
    CityInfo cinfo;
    get_city_info(pcity->id, &cinfo);
    CHECK(cinfo.valid, "city info invalid");
    CHECK(cinfo.happy == pcity->feel[CITIZEN_HAPPY][FEELING_FINAL]
          && cinfo.content == pcity->feel[CITIZEN_CONTENT][FEELING_FINAL]
          && cinfo.unhappy == pcity->feel[CITIZEN_UNHAPPY][FEELING_FINAL]
          && cinfo.angry == pcity->feel[CITIZEN_ANGRY][FEELING_FINAL],
          "CityInfo feelings don't match engine");
    CHECK(cinfo.is_happy == city_happy(pcity)
          && cinfo.is_unhappy == city_unhappy(pcity)
          && cinfo.celebrating == city_celebrating(pcity)
          && cinfo.in_disorder == (pcity->anarchy != 0),
          "CityInfo happiness flags don't match engine");

    // --- Buildings: sell, refuse second sale, refuse wonder ---
    struct impr_type *temple = improvement_by_rule_name("Temple");
    struct impr_type *granary = improvement_by_rule_name("Granary");
    struct impr_type *pyramids = improvement_by_rule_name("Pyramids");
    CHECK(temple && granary && pyramids, "classic improvements missing");
    if (temple && granary && pyramids) {
        bool had_temple = city_has_building(pcity, temple);
        bool had_granary = city_has_building(pcity, granary);
        bool had_pyramids = city_has_building(pcity, pyramids);
        if (!had_temple) city_add_improvement(pcity, temple);
        if (!had_granary) city_add_improvement(pcity, granary);
        if (!had_pyramids) city_add_improvement(pcity, pyramids);
        pcity->did_sell = FALSE;
        city_refresh(pcity);

        static CityBuilding blist[CITY_MAX_BUILDINGS];
        int bn = get_city_buildings(pcity->id, blist, CITY_MAX_BUILDINGS);
        int ti = find_building(blist, bn, improvement_number(temple));
        int pi = find_building(blist, bn, improvement_number(pyramids));
        CHECK(ti >= 0 && blist[ti].can_sell && blist[ti].sell_gold == impr_sell_gold(temple),
              "Temple not listed as sellable with engine price (ti=%d)", ti);
        CHECK(pi >= 0 && !blist[pi].can_sell && blist[pi].is_wonder && blist[pi].reason[0] != '\0',
              "Pyramids wonder should be unsellable with reason (pi=%d)", pi);

        char notice[40];
        // Wonder refused.
        freeciv_request_city_sell(pcity->id, improvement_number(pyramids));
        drain_notice(notice, sizeof(notice));
        CHECK(city_has_building(pcity, pyramids), "wonder was sold!");
        CHECK(notice[0] != '\0', "refused wonder sale gave no notice");

        // Normal sale: gold rises by exact price, building gone.
        int gold_before = pov->economic.gold;
        int price = impr_sell_gold(temple);
        freeciv_request_city_sell(pcity->id, improvement_number(temple));
        drain_notice(notice, sizeof(notice));
        CHECK(!city_has_building(pcity, temple), "Temple still in city after selling");
        CHECK(pov->economic.gold == gold_before + price,
              "gold after sell: got %d, want %d (+%d)",
              pov->economic.gold, gold_before + price, price);

        // Second sale in same turn refused with notice.
        bn = get_city_buildings(pcity->id, blist, CITY_MAX_BUILDINGS);
        int gi = find_building(blist, bn, improvement_number(granary));
        CHECK(gi >= 0 && !blist[gi].can_sell && blist[gi].reason[0] != '\0',
              "Granary should be unsellable after first sale");
        freeciv_request_city_sell(pcity->id, improvement_number(granary));
        drain_notice(notice, sizeof(notice));
        CHECK(city_has_building(pcity, granary), "second sale in same turn succeeded!");
        CHECK(notice[0] != '\0', "refused second sale gave no notice");

        if (!had_temple && city_has_building(pcity, temple)) city_remove_improvement(pcity, temple);
        if (!had_granary && city_has_building(pcity, granary)) city_remove_improvement(pcity, granary);
        if (!had_pyramids && city_has_building(pcity, pyramids)) city_remove_improvement(pcity, pyramids);
    }

    // --- Citizens: worked -> specialist -> worked, yield sum, auto-arrange ---
    static CityTilesInfo tinfo;
    get_city_tiles(pcity->id, &tinfo);
    CHECK(tinfo.valid && tinfo.count == 21, "expected 21 tiles in classic radius, got %d", tinfo.count);

    // Check tile yield sums agree with citizen_base (and surplus = prod - usage).
    int sum_f = 0, sum_s = 0, sum_t = 0;
    int worked_id = -1, center_id = -1;
    for (int i = 0; i < tinfo.count; i++) {
        if (tinfo.tiles[i].status == CITY_TILE_CENTER) {
            center_id = tinfo.tiles[i].tile_id;
            sum_f += tinfo.tiles[i].food;
            sum_s += tinfo.tiles[i].shields;
            sum_t += tinfo.tiles[i].trade;
        } else if (tinfo.tiles[i].status == CITY_TILE_WORKED) {
            if (worked_id < 0) worked_id = tinfo.tiles[i].tile_id;
            sum_f += tinfo.tiles[i].food;
            sum_s += tinfo.tiles[i].shields;
            sum_t += tinfo.tiles[i].trade;
        }
    }
    CHECK(sum_f == pcity->citizen_base[O_FOOD]
          && sum_s == pcity->citizen_base[O_SHIELD]
          && sum_t == pcity->citizen_base[O_TRADE],
          "tile yields (%d,%d,%d) != citizen_base (%d,%d,%d)",
          sum_f, sum_s, sum_t,
          pcity->citizen_base[O_FOOD], pcity->citizen_base[O_SHIELD], pcity->citizen_base[O_TRADE]);

    char notice[40];
    if (worked_id >= 0) {
        int specs_before = city_specialists(pcity);
        freeciv_request_city_toggle_tile(pcity->id, worked_id);
        drain_notice(notice, sizeof(notice));
        get_city_tiles(pcity->id, &tinfo);
        int wi = find_city_tile(&tinfo, worked_id);
        CHECK(wi >= 0 && tinfo.tiles[wi].status == CITY_TILE_FREE,
              "worked tile did not become free");
        CHECK(city_specialists(pcity) == specs_before + 1,
              "specialist count did not rise after freeing tile (%d -> %d)",
              specs_before, city_specialists(pcity));

        // Specialists: cycle to next allowed kind and refuse invalid id.
        static CitySpecialist splist[CITY_MAX_SPECIALISTS];
        int spn = get_city_specialists(pcity->id, splist, CITY_MAX_SPECIALISTS);
        CHECK(spn >= 2, "expected at least 2 specialist kinds, got %d", spn);
        int from_sp = -1, to_sp = -1;
        for (int i = 0; i < spn; i++) {
            if (splist[i].count > 0 && from_sp < 0) from_sp = splist[i].id;
            else if (splist[i].allowed && to_sp < 0) to_sp = splist[i].id;
        }
        CHECK(from_sp >= 0 && to_sp >= 0, "no specialist pair to test");
        if (from_sp >= 0 && to_sp >= 0) {
            int fc_before = pcity->specialists[from_sp];
            int tc_before = pcity->specialists[to_sp];
            freeciv_request_city_change_specialist(pcity->id, from_sp, to_sp);
            drain_notice(notice, sizeof(notice));
            CHECK(pcity->specialists[from_sp] == fc_before - 1
                  && pcity->specialists[to_sp] == tc_before + 1,
                  "specialist did not change from %d to %d", from_sp, to_sp);

            // Disallowed/invalid target refused with notice.
            freeciv_request_city_change_specialist(pcity->id, to_sp, 99);
            drain_notice(notice, sizeof(notice));
            CHECK(notice[0] != '\0', "invalid specialist target gave no notice");
            CHECK(pcity->specialists[to_sp] == tc_before + 1, "invalid specialist mutated city");
        }

        // Put the worker back on the same tile.
        freeciv_request_city_toggle_tile(pcity->id, worked_id);
        drain_notice(notice, sizeof(notice));
        get_city_tiles(pcity->id, &tinfo);
        wi = find_city_tile(&tinfo, worked_id);
        CHECK(wi >= 0 && tinfo.tiles[wi].status == CITY_TILE_WORKED,
              "free tile did not become worked again");
        CHECK(city_specialists(pcity) == specs_before,
              "specialist count did not drop back (%d != %d)",
              city_specialists(pcity), specs_before);
    } else {
        CHECK(false, "size-4 city has no worked tile to toggle");
    }

    // Tile of another city cannot be taken.
    struct tile *ctile = city_tile(pcity);
    struct tile *other_tile = NULL;
    for (int i = 0; i < tinfo.count && !other_tile; i++) {
        if (tinfo.tiles[i].status == CITY_TILE_CENTER) continue;
        struct tile *t = index_to_tile(&(wld.map), tinfo.tiles[i].tile_id);
        if (t && !is_ocean_tile(t) && !tile_city(t)) {
            other_tile = t;
        }
    }
    if (other_tile) {
        create_city(pov, other_tile, "TestOther", pov);
        struct city *other = tile_city(other_tile);
        if (other) {
            struct tile *shared = NULL;
            city_map_iterate(city_map_radius_sq_get(pcity), cidx, cx, cy) {
                if (is_free_worked_index(cidx)) continue;
                struct tile *t = city_map_to_tile(&(wld.map), ctile,
                                                  city_map_radius_sq_get(pcity), cx, cy);
                if (t && t != other_tile && city_map_includes_tile(other, t)
                    && tile_worked(t) == other) {
                    shared = t;
                    break;
                }
            } city_map_iterate_end;
            if (!shared) {
                // Force one free overlapping tile to be worked by `other`.
                city_map_iterate(city_map_radius_sq_get(pcity), cidx, cx, cy) {
                    if (is_free_worked_index(cidx)) continue;
                    struct tile *t = city_map_to_tile(&(wld.map), ctile,
                                                      city_map_radius_sq_get(pcity), cx, cy);
                    if (t && t != other_tile && city_map_includes_tile(other, t)
                        && city_can_work_tile(other, t) && tile_worked(t) == NULL) {
                        if (city_specialists(other) == 0) {
                            city_change_size(other, city_size_get(other) + 1, pov,
                                             DEFAULT_SPECIALIST, "test");
                        }
                        city_map_update_worker(other, t);
                        normal_specialist_type_iterate(sp) {
                            if (other->specialists[sp] > 0) {
                                other->specialists[sp]--;
                                break;
                            }
                        } normal_specialist_type_iterate_end;
                        city_refresh(other);
                        shared = t;
                        break;
                    }
                } city_map_iterate_end;
            }
            if (shared) {
                // Give pcity a specialist so the only blocker is `other`.
                if (worked_id >= 0) {
                    struct tile *wt = index_to_tile(&(wld.map), worked_id);
                    if (wt && tile_worked(wt) == pcity && wt != shared) {
                        city_map_update_empty(pcity, wt);
                        pcity->specialists[DEFAULT_SPECIALIST]++;
                        city_refresh(pcity);
                    }
                }
                get_city_tiles(pcity->id, &tinfo);
                int si = find_city_tile(&tinfo, tile_index(shared));
                CHECK(si >= 0 && tinfo.tiles[si].status == CITY_TILE_OTHER_CITY,
                      "shared tile worked by other city not marked OTHER_CITY");
                freeciv_request_city_toggle_tile(pcity->id, tile_index(shared));
                drain_notice(notice, sizeof(notice));
                CHECK(tile_worked(shared) == other, "took tile from another city!");
                CHECK(notice[0] != '\0', "taking other city's tile gave no notice");
            }
            remove_city(other);
        }
    }

    // Center tile runs auto_arrange_workers() and leaves a valid city.
    if (center_id >= 0) {
        freeciv_request_city_toggle_tile(pcity->id, center_id);
        drain_notice(notice, sizeof(notice));
        city_refresh(pcity);
        sanity_check_city(pcity);
        int worked = 0;
        city_map_iterate(city_map_radius_sq_get(pcity), cidx, cx, cy) {
            if (is_free_worked_index(cidx)) continue;
            struct tile *t = city_map_to_tile(&(wld.map), ctile,
                                              city_map_radius_sq_get(pcity), cx, cy);
            if (t && tile_worked(t) == pcity) worked++;
        } city_map_iterate_end;
        CHECK(worked + city_specialists(pcity) == city_size_get(pcity),
              "after auto-arrange: %d worked + %d spec != size %d",
              worked, city_specialists(pcity), city_size_get(pcity));
    }

    // Restore original city state.
    pov->economic.gold = orig_gold;
    pcity->did_sell = orig_did_sell;
    if (city_size_get(pcity) != orig_size) {
        city_change_size(pcity, orig_size, pov, DEFAULT_SPECIALIST, "test");
    }
    auto_arrange_workers(pcity);
    city_refresh(pcity);
    sanity_check_city(pcity);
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

void save_job_wait(void) {} // saves here are complete at once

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

static void write_text(const char *path, const char *text);

static const char *fake_autosave(int i)
{
    static char name[64];
    snprintf(name, sizeof(name), "freeciv-T9%03d-Y-1000-%s.sav.gz", i, i % 5 ? "auto" : "final");
    return name;
}

static int count_autosaves(void)
{
    static SaveFile files[200];
    int n = 0, all = get_save_files(files, 200);
    for (int i = 0; i < all; i++) {
        n += !strncmp(files[i].filename, "freeciv-T", 9)
             && (strstr(files[i].filename, "-auto.") || strstr(files[i].filename, "-final."));
    }
    return n;
}

// Every turn makes an autosave. Only the newest ones stay, and never a save of
// the player's own is deleted.
static void test_autosave_cleanup(void)
{
    static const char *OWN[] = {
        "my-auto.sav.gz", "freeciv-auto.sav.gz", "freeciv-T9001-Y-1000-manual.sav.gz",
        "freeciv-T9001-Y-1000-auto-copy.sav.gz", "3ds-T9001.sav.gz", "xfreeciv-T9001-Y-1000-auto.sav.gz",
    };
    const int own = sizeof(OWN) / sizeof(OWN[0]), made = KEEP_AUTOSAVES + 15;
    static SaveFile newest;
    for (int i = 0; i < own; i++) write_text(OWN[i], "own");
    for (int i = 0; i < made; i++) {
        write_text(fake_autosave(i), "auto");
        get_save_files(&newest, 1); // keeps the order they were made in
    }
    int before = count_autosaves();

    g_options.tidy_autosaves = false;
    CHECK(saves_after_autosave("freeciv-T9001-Y-1000-auto") == 0 && count_autosaves() == before,
          "autosaves deleted although the option is off");

    // The second game reaches the turn of an old autosave: the same name and
    // size, but now it is the newest.
    g_options.tidy_autosaves = true;
    write_text(fake_autosave(1), "AUTO");
    int deleted = saves_after_autosave("freeciv-T9001-Y-1000-auto");
    CHECK(deleted > 0 && deleted <= TIDY_AT_ONCE, "%d deleted in one turn", deleted);
    for (int i = 0; i < 100 && saves_after_autosave("freeciv-T9001-Y-1000-auto") > 0; i++) {}

    CHECK(count_autosaves() == KEEP_AUTOSAVES, "%d autosaves are left", count_autosaves());
    CHECK(save_exists(fake_autosave(1)), "the autosave just written was deleted");
    for (int i = 0; i < made; i++) {
        bool keep = i == 1 || i > made - KEEP_AUTOSAVES;
        CHECK(save_exists(fake_autosave(i)) == keep, "%s is %s", fake_autosave(i), keep ? "gone" : "left");
    }
    for (int i = 0; i < own; i++) CHECK(save_exists(OWN[i]), "deleted a save of the player: %s", OWN[i]);

    // A save by hand doesn't clean up.
    CHECK(saves_after_autosave("my-auto") == 0 && saves_after_autosave(NULL) == 0, "a save by hand cleans up");

    for (int i = 0; i < own; i++) remove(OWN[i]);
    for (int i = 0; i < made; i++) remove(fake_autosave(i));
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
    CHECK(o.anim_on, "a missing file doesn't give animations on by default");
    CHECK(o.tidy_autosaves, "a missing file keeps all autosaves");

    o.iso_view = false;
    CHECK(options_save_to(path, &o), "saving the options failed");
    options_load_from(path, &o);
    CHECK(!o.iso_view, "overhead doesn't survive a save and load");
    CHECK(o.dpad_by_map, "saving the view changed the D-Pad");
    CHECK(o.anim_on, "saving the view changed animations");
    o.dpad_by_map = false;
    o.anim_on = false;
    o.tidy_autosaves = false;
    options_save_to(path, &o);
    options_load_from(path, &o);
    CHECK(!o.dpad_by_map && !o.iso_view && !o.anim_on, "dpad=screen/anim=off doesn't survive a save and load");
    CHECK(!o.tidy_autosaves, "autosaves=all doesn't survive a save and load");
    o.iso_view = true;
    o.anim_on = true;
    o.tidy_autosaves = true;
    options_save_to(path, &o);
    options_load_from(path, &o);
    CHECK(o.iso_view && o.anim_on, "iso/anim=on doesn't survive a save and load");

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
    CHECK(!strcmp(read_text(path), "volume=7\nview=overhead\ndpad=map\nanim=on\nautosaves=last20\n"),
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

// The engine calls this when a victory or a defeat ends the game.
static enum { MODE_NORMAL, MODE_END_WIN, MODE_END_DEFEAT, MODE_AGAIN, MODE_HOTSEAT, MODE_REMOTE,
    MODE_END_LOSE, MODE_SPACESHIP_WIN, MODE_SPACESHIP_AI_WIN, MODE_ADVICE } s_mode = MODE_NORMAL;

static void check_spaceship_end_result(bool expect_win)
{
    GameResult r;
    get_game_result(&r);
    CHECK(r.state == (expect_win ? GAME_WON : GAME_LOST),
          "spaceship end state=%d expected=%d", r.state, expect_win ? GAME_WON : GAME_LOST);
    CHECK(strcmp(r.reason, "Spaceship") == 0,
          "spaceship end reason='%s'", r.reason);
    bool found_human = false, found_ai = false;
    for (int i = 0; i < r.player_count; i++) {
        if (r.players[i].is_human) {
            found_human = true;
            CHECK(r.players[i].winner == expect_win,
                  "human winner=%d expected=%d", r.players[i].winner, expect_win);
        } else {
            found_ai = true;
            CHECK(r.players[i].winner == !expect_win,
                  "ai winner=%d expected=%d", r.players[i].winner, !expect_win);
        }
    }
    CHECK(found_human && found_ai, "missing human=%d ai=%d", found_human, found_ai);
}

static void give_ready_spaceship(struct player *pplayer)
{
    struct player_spaceship *ship = &pplayer->spaceship;
    spaceship_init(ship);
    ship->state = SSHIP_STARTED;
    ship->structurals = 12;
    ship->components = 4;
    ship->modules = 3;
    // Place parts for AI (human parts are auto-placed by client_process_pending_actions()).
    if (pplayer != get_pov_player()) {
        struct spaceship_component place;
        while (next_spaceship_component(pplayer, ship, &place)) {
            if (!do_spaceship_place(pplayer, ACT_REQ_SS_AGENT, place.type, place.num)) {
                break;
            }
        }
    }
}

static struct city *find_or_make_capital(struct player *pplayer)
{
    struct city *cap = player_primary_capital(pplayer);
    if (cap) {
        return cap;
    }
    if (city_list_size(pplayer->cities) > 0) {
        cap = city_list_get(pplayer->cities, 0);
    } else if (unit_list_size(pplayer->units) > 0) {
        struct tile *ptile = unit_tile(unit_list_get(pplayer->units, 0));
        create_city(pplayer, ptile, "SpaceTestCap", NULL);
        cap = tile_city(ptile);
    }
    if (cap && !player_primary_capital(pplayer)) {
        struct impr_type *palace = improvement_by_rule_name("Palace");
        if (palace) {
            city_add_improvement(cap, palace);
            update_capital(pplayer);
        }
    }
    return cap;
}

static void test_spaceship(struct player *pov)
{
    SpaceshipInfo info;
    struct player *ai = NULL;
    players_iterate(p) {
        if (p != pov && !is_barbarian(p)) {
            ai = p;
            break;
        }
    } players_iterate_end;
    CHECK(ai != NULL, "spaceship: no AI player");
    if (!ai) {
        return;
    }

    int pov_id = player_number(pov);
    int ai_id = player_number(ai);
    int had_cities = city_list_size(pov->cities);
    bool made_city = (had_cities == 0);
    struct city *cap = find_or_make_capital(pov);
    CHECK(cap != NULL && player_primary_capital(pov) == cap, "spaceship: no capital");
    if (!cap) {
        return;
    }

    // Initial state: no ship.
    get_spaceship(pov_id, &info);
    CHECK(info.state == SPACESHIP_NONE, "initial state=%d", info.state);
    CHECK(info.is_self && info.has_capital && info.spacerace_enabled,
          "initial flags self=%d cap=%d race=%d",
          info.is_self, info.has_capital, info.spacerace_enabled);
    CHECK(!info.can_launch, "can launch with no ship");
    CHECK(info.max_structurals == NUM_SS_STRUCTURALS
          && info.max_components == NUM_SS_COMPONENTS
          && info.max_modules == NUM_SS_MODULES
          && info.max_fuel == NUM_SS_COMPONENTS / 2
          && info.max_propulsion == NUM_SS_COMPONENTS / 2
          && info.max_habitation == NUM_SS_MODULES / 3
          && info.max_life_support == NUM_SS_MODULES / 3
          && info.max_solar_panels == NUM_SS_MODULES / 3,
          "wrong max part counts");

    int ids[SPACESHIP_MAX_PLAYERS];
    int nids = get_spaceship_players(ids, SPACESHIP_MAX_PLAYERS);
    CHECK(nids == 1 && ids[0] == pov_id, "initial spaceship players n=%d id0=%d", nids, nids ? ids[0] : -1);

    // Launch refused before ready.
    char notice[64];
    freeciv_take_action_notice(notice, sizeof(notice));
    freeciv_request_spaceship_launch();
    client_process_pending_actions();
    CHECK(pov->spaceship.state == SSHIP_NONE, "launch succeeded with no ship");
    CHECK(freeciv_take_action_notice(notice, sizeof(notice)) && notice[0] != '\0',
          "refused launch gave no notice");

    // Partial ship (structurals only): auto-placed, still cannot launch.
    pov->spaceship.state = SSHIP_STARTED;
    pov->spaceship.structurals = 6;
    client_process_pending_actions();
    get_spaceship(pov_id, &info);
    CHECK(info.state == SPACESHIP_BUILDING, "partial state=%d", info.state);
    CHECK(info.structurals == 6 && info.structurals_built == 6,
          "structurals placed=%d built=%d", info.structurals, info.structurals_built);
    CHECK(info.structure_mask != 0 && !info.can_launch, "partial mask=%u launch=%d",
          info.structure_mask, info.can_launch);

    freeciv_request_spaceship_launch();
    client_process_pending_actions();
    CHECK(pov->spaceship.state == SSHIP_STARTED, "launch succeeded before ready");
    CHECK(freeciv_take_action_notice(notice, sizeof(notice)) && notice[0] != '\0',
          "early launch gave no notice");

    // Full enough ship: parts auto-placed, derived numbers match engine.
    give_ready_spaceship(pov);
    client_process_pending_actions();
    struct player_spaceship expected = pov->spaceship;
    spaceship_calc_derived(&expected);
    get_spaceship(pov_id, &info);
    CHECK(info.structurals == 12 && info.fuel == 2 && info.propulsion == 2
          && info.habitation == 1 && info.life_support == 1 && info.solar_panels == 1,
          "unexpected counts s=%d f=%d p=%d h=%d l=%d sol=%d",
          info.structurals, info.fuel, info.propulsion,
          info.habitation, info.life_support, info.solar_panels);
    CHECK(info.population == expected.population
          && info.mass == expected.mass
          && info.support_pct == (int)(expected.support_rate * 100.0)
          && info.energy_pct == (int)(expected.energy_rate * 100.0)
          && info.success_pct == (int)(expected.success_rate * 100.0)
          && fabs(info.travel_time - expected.travel_time) < 1e-6,
          "derived mismatch pop=%d/%d mass=%d/%d succ=%d/%d time=%f/%f",
          info.population, expected.population, info.mass, expected.mass,
          info.success_pct, (int)(expected.success_rate * 100.0),
          info.travel_time, expected.travel_time);
    CHECK(info.can_launch && info.arrival_text[0] != '\0',
          "ready ship can_launch=%d arr='%s'", info.can_launch, info.arrival_text);

    // Other player with a ship: own comes first, AI ship visible.
    give_ready_spaceship(ai);
    nids = get_spaceship_players(ids, SPACESHIP_MAX_PLAYERS);
    CHECK(nids == 2 && ids[0] == pov_id && ids[1] == ai_id,
          "players n=%d ids=%d,%d", nids, nids > 0 ? ids[0] : -1, nids > 1 ? ids[1] : -1);
    SpaceshipInfo ai_info;
    get_spaceship(ai_id, &ai_info);
    CHECK(!ai_info.is_self && !ai_info.can_launch && ai_info.state == SPACESHIP_BUILDING
          && ai_info.habitation == 1 && ai_info.fuel == 2,
          "ai ship mismatch self=%d launch=%d state=%d", ai_info.is_self, ai_info.can_launch, ai_info.state);

    // Launch succeeds.
    freeciv_request_spaceship_launch();
    client_process_pending_actions();
    get_spaceship(pov_id, &info);
    CHECK(info.state == SPACESHIP_LAUNCHED && !info.can_launch && info.turns_left > 0,
          "after launch state=%d can=%d turns=%d", info.state, info.can_launch, info.turns_left);
    CHECK(freeciv_take_action_notice(notice, sizeof(notice)) && strcmp(notice, "Spaceship launched!") == 0,
          "launch notice='%s'", notice);

    // Losing the capital destroys the ship (via engine's unit_conquer_city()).
    struct tile *tmp_tile = NULL;
    whole_map_iterate(&(wld.map), pt) {
        if (!is_ocean_tile(pt) && !tile_city(pt) && unit_list_size(pt->units) == 0
            && !citymindist_prevents_city_on_tile(&(wld.map), pt)) {
            tmp_tile = pt;
            break;
        }
    } whole_map_iterate_end;
    struct impr_type *palace = improvement_by_rule_name("Palace");
    CHECK(tmp_tile != NULL && palace != NULL, "no tile or Palace for capture test");
    if (tmp_tile && palace) {
        bool orig_had_palace = city_has_building(cap, palace);
        if (orig_had_palace) {
            city_remove_improvement(cap, palace);
        }
        create_city(pov, tmp_tile, "SpaceTmpCap", NULL);
        struct city *tmp_cap = tile_city(tmp_tile);
        city_size_set(tmp_cap, 2);
        city_add_improvement(tmp_cap, palace);
        update_capital(pov);
        CHECK(player_primary_capital(pov) == tmp_cap, "tmp capital not primary");

        struct player_diplstate *ds1 = player_diplstate_get(pov, ai);
        struct player_diplstate *ds2 = player_diplstate_get(ai, pov);
        enum diplstate_type old1 = ds1->type, old2 = ds2->type;
        ds1->type = DS_WAR;
        ds2->type = DS_WAR;

        struct unit *invader = create_unit(ai, tmp_tile, unit_type_by_rule_name("Warriors"), 0, 0, -1);
        unit_conquer_city(invader, tmp_cap);
        get_spaceship(pov_id, &info);
        CHECK(info.state == SPACESHIP_NONE && info.structurals == 0 && info.fuel == 0,
              "capital loss did not destroy ship: state=%d s=%d f=%d",
              info.state, info.structurals, info.fuel);

        // Clean up temporary city, unit, capital and diplomatic state.
        if (tile_city(tmp_tile)) {
            remove_city(tile_city(tmp_tile));
        }
        unit_list_iterate_safe(tmp_tile->units, u) {
            wipe_unit(u, ULR_EDITOR, NULL);
        } unit_list_iterate_safe_end;
        ds1->type = old1;
        ds2->type = old2;
        if (orig_had_palace) {
            city_add_improvement(cap, palace);
            update_capital(pov);
        }
    }

    // Restore state for subsequent tests.
    spaceship_init(&pov->spaceship);
    spaceship_init(&ai->spaceship);
    if (made_city) {
        remove_city(cap);
    }
    freeciv_take_action_notice(notice, sizeof(notice));
}

static void check_end_win_result(void)
{
    GameResult r;
    get_game_result(&r);
    CHECK(r.state == GAME_WON, "win state=%d", r.state);
    CHECK(strcmp(r.reason, "Conquest") == 0, "win reason='%s'", r.reason);
    CHECK(r.turn > 0 && r.year[0] != '\0', "win turn=%d year='%s'", r.turn, r.year);
    CHECK(r.player_count == 2, "win player_count=%d", r.player_count);
    bool found_human = false, found_ai = false;
    for (int i = 0; i < r.player_count; i++) {
        CHECK(r.players[i].score_known, "score hidden after game over for %s", r.players[i].name);
        if (i > 0) {
            CHECK(r.players[i - 1].score >= r.players[i].score, "scores not sorted descending");
        }
        if (r.players[i].is_human) {
            found_human = true;
            CHECK(r.players[i].winner && r.players[i].alive, "human not living winner");
        } else {
            found_ai = true;
            CHECK(!r.players[i].winner && !r.players[i].alive, "ai not dead loser");
        }
    }
    CHECK(found_human && found_ai, "missing human=%d ai=%d", found_human, found_ai);
    // Commands after game over must be dropped safely.
    freeciv_request_set_rates(40, 20, 40);
    freeciv_request_save_game("after-end");
}

static void check_end_lose_result(void)
{
    GameResult r;
    get_game_result(&r);
    CHECK(r.state == GAME_LOST, "lose state=%d", r.state);
    CHECK(strcmp(r.reason, "Conquest") == 0, "lose reason='%s'", r.reason);
    CHECK(r.player_count == 2, "lose player_count=%d", r.player_count);
    bool found_human = false, found_ai = false;
    for (int i = 0; i < r.player_count; i++) {
        CHECK(r.players[i].score_known, "score hidden after game over for %s", r.players[i].name);
        if (r.players[i].is_human) {
            found_human = true;
            CHECK(!r.players[i].winner && !r.players[i].alive, "human not dead loser");
        } else {
            found_ai = true;
            CHECK(r.players[i].winner && r.players[i].alive, "ai not living winner");
        }
    }
    CHECK(found_human && found_ai, "missing human=%d ai=%d", found_human, found_ai);
}

void freeciv3ds_game_over(void)
{
    if (s_mode == MODE_END_WIN) {
        check_end_win_result();
        finish();
    }
    if (s_mode == MODE_END_LOSE) {
        check_end_lose_result();
        finish();
    }
    if (s_mode == MODE_SPACESHIP_WIN) {
        check_spaceship_end_result(true);
        finish();
    }
    if (s_mode == MODE_SPACESHIP_AI_WIN) {
        check_spaceship_end_result(false);
        finish();
    }
    if (s_mode == MODE_AGAIN || s_mode == MODE_HOTSEAT || s_mode == MODE_ADVICE) {
        return; // the server frees this game and asks for the next one
    }
    CHECK(false, "the game ended in the middle of the tests");
    finish();
}

// --- New-game setup check (non-default script generated by newgame.c) --------
static bool s_newgame_mode = false;
static NewGameConfig s_newgame_cfg;

static void make_newgame_test_cfg(NewGameConfig *cfg)
{
    newgame_defaults(cfg);
    cfg->nation[0] = newgame_find_nation("English");
    cfg->opponents = 2; // 3 players total
    cfg->difficulty = NEWGAME_DIFF_HARD;
    cfg->map_size = NEWGAME_SIZE_SMALL;
    cfg->land = NEWGAME_LAND_ISLANDS;
}

static void test_newgame_default_script(const char *base_path)
{
    NewGameConfig def;
    newgame_defaults(&def);
    const char *out_path = "/tmp/fc3ds_default_check.serv";
    CHECK(newgame_write_script(&def, base_path, out_path), "default newgame script write failed");
    FILE *fa = fopen(base_path, "rb"), *fb = fopen(out_path, "rb");
    CHECK(fa && fb, "cannot open scripts for default comparison");
    if (fa && fb) {
        bool same = true;
        int ca, cb;
        do {
            ca = fgetc(fa);
            cb = fgetc(fb);
            if (ca != cb) same = false;
        } while (ca != EOF && cb != EOF && same);
        CHECK(same, "default newgame script differs from %s", base_path);
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    unlink(out_path);
}

static void test_newgame_engine_state(struct player *pov)
{
    // Every nation in nations.h must resolve in the loaded classic ruleset.
    int bad = 0;
    for (int i = 0; i < NATION_COUNT; i++) {
        struct nation_type *pn = nation_by_rule_name(NATIONS[i].rule_name);
        if (!pn || !is_nation_playable(pn) || !nation_is_in_current_set(pn)) {
            printf("FAIL bad nation in nations.h: %s (ptr=%d playable=%d in_set=%d)\n",
                   NATIONS[i].rule_name, pn != NULL,
                   pn ? is_nation_playable(pn) : 0,
                   pn ? nation_is_in_current_set(pn) : 0);
            bad++;
        }
    }
    CHECK(bad == 0, "%d nations in nations.h rejected by engine", bad);

    CHECK(!is_ai(pov), "human player is AI");
    const char *want_nation = newgame_nation_rule_name(s_newgame_cfg.nation[0]);
    const char *got_nation = nation_rule_name(nation_of_player(pov));
    CHECK(got_nation && !strcmp(got_nation, want_nation),
          "human nation is '%s', expected '%s'", got_nation ? got_nation : "(null)", want_nation);
    CHECK(pov->is_male == newgame_nation_is_male(s_newgame_cfg.nation[0]),
          "human leader sex is %d, expected %d", pov->is_male,
          newgame_nation_is_male(s_newgame_cfg.nation[0]));

    int want_players = 1 + s_newgame_cfg.opponents;
    CHECK(player_count() == want_players, "player count %d, expected %d",
          player_count(), want_players);

    int ai_count = 0;
    players_iterate(pplayer) {
        if (pplayer == pov) continue;
        CHECK(is_ai(pplayer), "other player %s is not AI", player_name(pplayer));
        CHECK(pplayer->ai_common.skill_level == AI_LEVEL_HARD,
              "AI %s skill level %d, expected HARD (%d)",
              player_name(pplayer), pplayer->ai_common.skill_level, AI_LEVEL_HARD);
        ai_count++;
    } players_iterate_end;
    CHECK(ai_count == s_newgame_cfg.opponents, "AI count %d, expected %d",
          ai_count, s_newgame_cfg.opponents);

    double target = newgame_map_size(&s_newgame_cfg) * 1000.0;
    int got_tiles = wld.map.xsize * wld.map.ysize;
    CHECK(got_tiles <= 6000, "map has %d tiles (> 6000)", got_tiles);
    CHECK(fabs(got_tiles - target) <= target * 0.35,
          "map size %dx%d=%d far from target %.0f",
          wld.map.xsize, wld.map.ysize, got_tiles, target);
    printf("  newgame: %s (%s), %d players, %dx%d=%d tiles (target %.0f), %d nations ok\n",
           got_nation, pov->is_male ? "M" : "F", player_count(),
           wld.map.xsize, wld.map.ysize, got_tiles, target, NATION_COUNT);
}

// --- Several games in one run: new game, another one, a saved one, and so on -
#define AGAIN_GAMES 7
static int s_game_no = 1;
static const char *s_first_script;
static size_t s_heap[AGAIN_GAMES + 1];

static void leave_game(void) // what fc3ds_server_return_to_menu() does
{
    game.server.autosaves &= ~(1 << AS_GAME_OVER);
    set_server_state(S_S_OVER);
    force_end_of_sniff = TRUE;
}

// The engine calls this between two games, when the old one is gone.
void freeciv3ds_next_game(void)
{
    freeciv3ds_forget_game();
    if (s_mode == MODE_HOTSEAT) {
        static char load[600];
        s_game_no++;
        force_end_of_sniff = FALSE;
        snprintf(load, sizeof(load), "%s/3ds_port/romfs/load.serv", getenv("FC3DS_ROOT"));
        srvarg.script_filename = load;
        fc_strlcpy(srvarg.load_filename, "hotseat.sav.gz", sizeof(srvarg.load_filename));
        init_game_seed();
        return;
    }
    s_heap[s_game_no] = mallinfo2().uordblks;
    printf("  game %d is gone, %zu KB in use\n", s_game_no, s_heap[s_game_no] / 1024);
    CHECK(map_is_empty() && player_count() == 0, "the old game is still there");
    static SaveFile saves[1];
    CHECK(get_save_files(saves, 1) == 1 && !strstr(saves[0].filename, "final"),
          "leaving a game makes the save %s", saves[0].filename);
    MessageLine line;
    CHECK(get_message_lines(&line, 1) == 0, "the messages of the old game are still there");
    if (s_game_no == AGAIN_GAMES) {
        // Game 1 also loads what every game needs. Later ones must not add much.
        long grown = (long)(s_heap[AGAIN_GAMES] - s_heap[AGAIN_GAMES - 3]) / 3 / 1024;
        CHECK(grown < 200, "every game leaves %ld KB behind", grown);
        printf("  every game leaves %ld KB behind\n", grown);
        finish();
    }
    s_game_no++;
    static char custom[] = "/tmp/fc3ds_again.serv", load[600];
    force_end_of_sniff = FALSE;
    srvarg.load_filename[0] = '\0';
    if (s_game_no % 3 == 2) {
        make_newgame_test_cfg(&s_newgame_cfg);
        CHECK(newgame_write_script(&s_newgame_cfg, s_first_script, custom), "no script");
        srvarg.script_filename = custom;
    } else if (s_game_no % 3 == 0) {
        snprintf(load, sizeof(load), "%s/3ds_port/romfs/load.serv", getenv("FC3DS_ROOT"));
        srvarg.script_filename = load;
        fc_strlcpy(srvarg.load_filename, "again.sav.gz", sizeof(srvarg.load_filename));
    } else {
        srvarg.script_filename = (char *)s_first_script;
    }
    init_game_seed();
}

static void run_again_turn(struct player *pov)
{
    static int game_seen = 0, first_turn = 0;
    if (game_seen != s_game_no) {
        game_seen = s_game_no;
        first_turn = game.info.turn;
        CHECK(!is_ai(pov) && unit_list_size(pov->units) > 0, "game %d: no human with units", s_game_no);
        GameResult r;
        get_game_result(&r);
        CHECK(r.state == GAME_RUNNING && !r.reason[0], "game %d starts with an end", s_game_no);
        if (s_game_no % 3 == 2) {
            test_newgame_engine_state(pov);
        } else if (s_game_no % 3 == 0) {
            CHECK(game.info.turn == 3 && city_list_size(pov->cities) == 1,
                  "the saved game has turn %d and %d cities", game.info.turn,
                  city_list_size(pov->cities));
        } else {
            CHECK(game.info.turn == 1, "game %d starts on turn %d", s_game_no, game.info.turn);
            press_x(select_founder_on_tile_of(pov));
            CHECK(city_list_size(pov->cities) == 1, "game %d: no city", s_game_no);
        }
    } else if (game.info.turn == first_turn + 2) {
        if (s_game_no == 1) {
            save_as("again");
        }
        leave_game();
        return;
    }
    force_end_of_sniff = TRUE;
}

// --- Hotseat: three people and one AI player ----------------------------------
static struct player *human(int number)
{
    char name[16];
    snprintf(name, sizeof(name), "Player %d", number);
    return player_by_name(name);
}

static bool log_has(const char *text)
{
    static MessageLine all[MESSAGE_LOG_LINES];
    int n = get_message_lines(all, MESSAGE_LOG_LINES);
    for (int i = 0; i < n; i++) {
        if (strstr(all[i].text, text)) return true;
    }
    return false;
}

static void hand_over_to(int number)
{
    freeciv_set_human(player_number(human(number)));
    CHECK(get_pov_player() == human(number), "the console is not with player %d", number);
}

static void test_hotseat_start(void)
{
    static const char *const NATIONS_WANTED[3] = { "English", "Roman", "German" };
    HumanInfo h;
    CHECK(get_human_count() == 3 && player_count() == 4, "%d people, %d players",
          get_human_count(), player_count());
    CHECK(get_next_human(true, &h) && h.number == 1 && !strcmp(h.name, "Player 1") && h.nation[0],
          "the first one is %d \"%s\"", h.number, h.name);
    for (int i = 1; i <= 3; i++) {
        CHECK(human(i) && !strcmp(nation_rule_name(nation_of_player(human(i))), NATIONS_WANTED[i - 1]),
              "wrong nation for player %d", i);
        hand_over_to(i);
        int x, y;
        CHECK(find_pov_unit_tile(&x, &y), "player %d has no unit", i);
        TileInfo t;
        get_tile_info(x, y, &t);
        CHECK(t.visibility == 2 && t.unit_owner == player_index(human(i)), "player %d sees wrong units", i);
        // The tile of the first unit of every other person, as this person sees it.
        for (int k = 1; k <= 3; k++) {
            struct tile *home = unit_tile(unit_list_get(human(k)->units, 0));
            index_to_native_pos(&x, &y, tile_index(home));
            get_tile_info(x, y, &t);
            CHECK(t.visibility == (int)tile_get_known(home, human(i)), "player %d sees the map of %d", i, k);
        }
        CHECK(get_next_human(false, &h) == (i < 3) && (i == 3 || h.number == i + 1),
              "after player %d comes %d", i, h.number);
    }
}

static void test_hotseat_messages(void)
{
    notify_player(human(2), NULL, E_CITY_LOST, ftc_server, "only for the second");
    notify_player(NULL, NULL, E_CITY_LOST, ftc_server, "for everyone");
    char line[MAX_LEN_NAME + 32];
    struct player *ai = first_ai(human(1));
    snprintf(line, sizeof(line), "*%s (AI)* Only for you.", player_name(ai));
    freeciv3ds_on_message(human(2), E_DIPLOMACY, line);
    for (int i = 1; i <= 3; i++) {
        hand_over_to(i);
        CHECK(log_has("only for the second") == (i == 2), "wrong private messages for player %d", i);
        CHECK(log_has("for everyone"), "player %d misses a message", i);
        DiploState st;
        get_diplo_state(player_number(ai), &st);
        CHECK(!strcmp(st.last_reply, i == 2 ? "Only for you." : ""), "player %d reads \"%s\"", i, st.last_reply);
    }
}

static void test_hotseat_commands(void)
{
    // An order counts for the person at the console, and leaves nothing for the next.
    hand_over_to(2);
    int founder = select_founder_on_tile_of(human(2));
    freeciv_request_unit_action(founder, UNIT_ACTION_CONTEXT);
    client_process_pending_actions();
    CHECK(city_list_size(human(2)->cities) == 1 && city_list_size(human(1)->cities) == 0, "wrong city");
    struct unit *u = unit_list_get(human(1)->units, 0);
    int moves = u->moves_left;
    for (int d = 0; d < 8; d++) freeciv_request_unit_move(u->id, (MoveDir)d), client_process_pending_actions();
    CHECK(u->moves_left == moves, "player 2 moved a unit of player 1");
    freeciv3ds_on_message(human(2), E_DIPLOMACY, "A treaty containing 1 clause was agreed upon.");
    freeciv3ds_on_unit_move(unit_list_get(human(2)->units, 0), unit_tile(unit_list_get(human(2)->units, 0)),
                            unit_tile(unit_list_get(human(2)->units, 0)));
    hand_over_to(3);
    char notice[64];
    UnitEvent ev;
    CHECK(!freeciv_take_action_notice(notice, sizeof(notice)), "player 3 gets the notice \"%s\"", notice);
    CHECK(!freeciv_take_unit_event(&ev), "player 3 sees the moves of player 2");
}

// People at several consoles give orders in the same step, some of them nonsense.
static void test_orders_of_several(void)
{
    char notice[64];
    UnitEvent ev;
    hand_over_to(1);
    freeciv_watch_for(player_number(human(3)), true);
    struct unit *mine = unit_list_get(human(1)->units, 0);
    struct unit *theirs = unit_list_get(human(3)->units, 1);
    int x3 = tile_index(unit_tile(theirs)), x1 = tile_index(unit_tile(mine));
    for (int d = 0; d < 8 && tile_index(unit_tile(theirs)) == x3; d++) {
        GameCommand move = { CMD_UNIT_MOVE, theirs->id, d, 0, 0 };
        CHECK(freeciv_push_command(player_number(human(3)), &move), "no room for an order");
        client_process_pending_actions();
    }
    CHECK(tile_index(unit_tile(theirs)) != x3 && tile_index(unit_tile(mine)) == x1, "wrong unit moved");
    CHECK(get_pov_player() == human(1), "an order from outside moves the console");
    CHECK(!freeciv_take_unit_event(&ev), "player 1 sees a move far away");
    freeciv_look_as(player_number(human(3)));
    CHECK(freeciv_take_unit_event(&ev) && ev.unit.id == theirs->id, "player 3 does not see the own move");
    freeciv_look_as(player_number(human(1)));

    // The answer goes to the one who gave the order.
    GameCommand launch = { CMD_SPACESHIP_LAUNCH, 0, 0, 0, 0 };
    freeciv_push_command(player_number(human(3)), &launch);
    client_process_pending_actions();
    CHECK(!freeciv_take_action_notice(notice, sizeof(notice)), "player 1 gets \"%s\"", notice);
    freeciv_look_as(player_number(human(3)));
    CHECK(freeciv_take_action_notice(notice, sizeof(notice)), "player 3 gets no answer");
    freeciv_look_as(player_number(human(1)));

    // Forged orders: units and cities of others, numbers out of range.
    GameCommand steal = { CMD_UNIT_ACTION, mine->id, UNIT_ACTION_DISBAND, 0, 0 };
    int id = mine->id, units = unit_list_size(human(1)->units);
    freeciv_push_command(player_number(human(3)), &steal);
    client_process_pending_actions();
    CHECK(game_unit_by_number(id) && unit_list_size(human(1)->units) == units, "player 3 disbands a unit of 1");
    GameCommand save = { CMD_SAVE_GAME, 0, 0, 0, 0 }, unknown = { 99, 0, 0, 0, 0 };
    CHECK(!freeciv_push_command(player_number(human(3)), &save), "another console can save the game");
    CHECK(!freeciv_push_command(player_number(human(3)), &unknown), "an unknown order is accepted");
    static const int BAD[] = { -2147483647, -1, 0, 1, 7, 8, 101, 255, 99999, 2147483647 };
    for (int kind = 0; kind < CMD_SAVE_GAME; kind++) {
        for (int i = 0; i < 400; i++) {
            if (kind == CMD_UNIT_ACTION && i % 10 == 2) continue; // would disband for real
            GameCommand bad = { kind, i % 3 ? BAD[i % 10] : theirs->id, BAD[i / 10 % 10], BAD[i * 7 % 10], BAD[i * 3 % 10] };
            freeciv_push_command(player_number(human(3)), &bad);
            client_process_pending_actions();
        }
    }
    CHECK(unit_list_size(human(1)->units) == units && get_pov_player() == human(1), "nonsense from 3 hits 1");
    freeciv_watch_for(player_number(human(3)), false);
}

// The rules of turns.h, as far as the engine applies them.
static void test_turn_rules(void)
{
    char notice[64];
    hand_over_to(1);
    struct unit *mine = NULL;
    unit_list_iterate(human(1)->units, punit) {
        if (!unit_transported(punit)) mine = punit;
    } unit_list_iterate_end;
    CHECK(mine, "player 1 has no unit that can move");
    struct tile *start = unit_tile(mine);
    GameCommand moves[8];
    for (int d = 0; d < 8; d++) moves[d] = (GameCommand){ CMD_UNIT_MOVE, mine->id, d, 0, 0 };
#define TRY_TO_MOVE() do { \
        mine->moves_left = unit_move_rate(mine); \
        for (int d = 0; d < 8 && unit_tile(mine) == start; d++) { \
            freeciv_push_command(player_number(human(1)), &moves[d]); \
            client_process_pending_actions(); \
        } \
    } while (0)

    freeciv_set_turn_rules(player_number(human(3)), 0);
    TRY_TO_MOVE();
    CHECK(unit_tile(mine) == start, "player 1 moves in the turn of 3");
    CHECK(freeciv_take_action_notice(notice, sizeof(notice)) && strstr(notice, "turn"), "notice \"%s\"", notice);

    // The unit acted at the end of the last turn, and rests for ten seconds.
    freeciv_set_turn_rules(-1, 10);
    mine->server.action_turn = game.info.turn - 1;
    mine->server.action_timestamp = time(NULL);
    TRY_TO_MOVE();
    CHECK(unit_tile(mine) == start, "the unit does not rest");
    CHECK(freeciv_take_action_notice(notice, sizeof(notice)) && strstr(notice, "rests for"), "notice \"%s\"", notice);
    CHECK(unit_can_do_action_now(mine), "the engine itself, as for a route or the AI, has to wait");
    mine->server.action_timestamp = time(NULL) - 11;
    TRY_TO_MOVE();
    CHECK(unit_tile(mine) != start, "the unit rests for ever");
    start = unit_tile(mine);
    TRY_TO_MOVE();
    CHECK(unit_tile(mine) != start, "a second move in the same turn has to wait");
    freeciv_set_turn_rules(-1, 0);
#undef TRY_TO_MOVE
}

static bool offer_for(int number)
{
    HumanInfo h;
    if (number == 1) {
        return get_next_human(true, &h) && h.number == 1 && h.offer;
    }
    int back = player_number(get_pov_player());
    freeciv_set_human(player_number(human(number - 1)));
    bool offer = get_next_human(false, &h) && h.number == number && h.offer;
    freeciv_set_human(back);
    return offer;
}

static void test_hotseat_treaty(void)
{
    struct player *a = human(1), *b = human(2);
    player_diplstate_get(a, b)->contact_turns_left = 20;
    player_diplstate_get(b, a)->contact_turns_left = 20;
    hand_over_to(1);
    a->economic.gold = 100;
    int gold = b->economic.gold;
    freeciv_request_diplomacy_init(player_number(b));
    freeciv_request_diplomacy_add_clause(player_number(b), CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 30);
    client_process_pending_actions();
    CHECK(!offer_for(2), "a treaty that nobody accepted is an offer");
    freeciv_request_diplomacy_accept(player_number(b));
    client_process_pending_actions();
    CHECK(offer_for(2) && !offer_for(3) && !offer_for(1), "the offer waits for the wrong person");
    CHECK(b->economic.gold == gold, "the gold is gone before the answer");
    hand_over_to(2);
    DiploInfo d;
    DiploState st;
    get_diplo_info(player_number(a), &d);
    get_diplo_state(player_number(a), &st);
    CHECK(d.active && d.accept_other && !d.accept_self && d.clause_count == 1
          && d.clauses[0].giver == CLAUSE_FROM_OTHER && st.human, "player 2 sees another treaty");
    PlayerOption po[8];
    int n = get_other_players(po, 8), marked = 0;
    for (int i = 0; i < n; i++) marked += po[i].offer ? po[i].player_id == player_number(a) ? 1 : 10 : 0;
    CHECK(marked == 1, "the list marks %d", marked);
    freeciv_request_diplomacy_init(player_number(a)); // what the list does, must keep the treaty
    freeciv_request_diplomacy_accept(player_number(a));
    client_process_pending_actions();
    CHECK(b->economic.gold == gold + 30 && !find_treaty(a, b), "no deal: %d gold", b->economic.gold);
    // And one that has to wait for the next turn.
    freeciv_request_diplomacy_init(player_number(a));
    freeciv_request_diplomacy_add_clause(player_number(a), CLAUSE_FROM_SELF, DIPLO_CLAUSE_SEAMAP, 0);
    freeciv_request_diplomacy_accept(player_number(a));
    client_process_pending_actions();
}

static void run_hotseat_turn(int turn)
{
    static bool loaded = false;
    HumanInfo h;
    GameResult r;
    char fallen[64];
    if (s_game_no == 2 && !loaded) {
        loaded = true;
        CHECK(get_human_count() == 3 && get_next_human(true, &h) && h.number == 1,
              "the saved game starts with %d of %d", h.number, get_human_count());
        hand_over_to(1);
        CHECK(get_next_human(false, &h) && h.number == 3, "player %d comes after 1", h.number);
        finish();
    }
    if (turn == 1) {
        test_hotseat_start();
        test_hotseat_messages();
        test_hotseat_commands();
        test_orders_of_several();
        test_turn_rules();
        test_hotseat_treaty();
        hand_over_to(3);
    } else if (turn == 2) {
        CHECK(offer_for(1), "the offer is gone after the turn");
        CHECK(!is_ai(human(1)) && !is_ai(human(3)), "the AI took over");
        save_as("hotseat-treaty"); // to try a treaty of two people in the emulator
        hand_over_to(2);
        kill_player(human(2));
    } else if (turn == 3) {
        get_game_result(&r);
        CHECK(!human(2)->is_alive && r.state == GAME_RUNNING, "one person fell, and the state is %d", r.state);
        get_fallen_humans(fallen, sizeof(fallen));
        CHECK(!strcmp(fallen, "Player 2"), "out of the game: \"%s\"", fallen);
        hand_over_to(1);
        CHECK(get_next_human(false, &h) && h.number == 3, "player %d comes after 1", h.number);
        save_as("hotseat");
        leave_game();
        return;
    }
    force_end_of_sniff = TRUE;
}

static int find_advice(const Advice *list, int n, AdviceKind kind, int id)
{
    for (int i = 0; i < n; i++) {
        if (list[i].kind == kind && (id < 0 || list[i].id == id)) {
            return i;
        }
    }
    return -1;
}

static bool advice_sorted_and_valid(const Advice *list, int n)
{
    for (int i = 1; i < n; i++) {
        if (list[i].kind < list[i - 1].kind) {
            return false;
        }
    }
    return true;
}

static struct tile *find_land_tile_at_distance(struct tile *center, int min_d, int max_d,
                                                struct player *fog_for)
{
    square_iterate(&(wld.map), center, max_d, ptile) {
        int d = real_map_distance(center, ptile);
        if (d < min_d || d > max_d) continue;
        if (is_ocean_tile(ptile)) continue;
        if (tile_city(ptile) != NULL) continue;
        if (fog_for && tile_get_known(ptile, fog_for) == TILE_KNOWN_SEEN) continue;
        return ptile;
    } square_iterate_end;
    return NULL;
}

static void run_advice_turn(int turn)
{
    static Advice list[64];
    struct player *p1 = human(1);
    struct player *p2 = human(2);
    struct player *ai = first_ai(p1);
    CHECK(p1 && p2 && ai, "expected 2 humans and 1 AI");
    if (!p1 || !p2 || !ai) {
        finish();
    }

    hand_over_to(1);
    int founder = select_founder_on_tile_of(p1);
    CHECK(founder >= 0, "player 1 has no founder");
    freeciv_request_unit_action(founder, UNIT_ACTION_CONTEXT);
    client_process_pending_actions();
    CHECK(city_list_size(p1->cities) == 1, "player 1 failed to found city");
    struct city *c1 = city_list_get(p1->cities, 0);

    // Move p1's initial units out of c1 and mark them fortified so idle/defender checks are controlled.
    struct tile *c1_tile = city_tile(c1);
    unit_list_iterate_safe(p1->units, u) {
        u->activity = ACTIVITY_FORTIFIED;
        u->moves_left = 0;
        u->done_moving = TRUE;
    } unit_list_iterate_safe_end;
    struct tile *out_tile = find_land_tile_at_distance(c1_tile, 1, 2, NULL);
    if (out_tile) {
        unit_list_iterate_safe(c1_tile->units, u) {
            unit_move(u, out_tile, 0, NULL, FALSE, FALSE, FALSE, FALSE, FALSE);
            u->activity = ACTIVITY_FORTIFIED;
            u->moves_left = 0;
            u->done_moving = TRUE;
        } unit_list_iterate_safe_end;
    }
    city_refresh(c1);

    // Rule 4: undefended city (and adding a non-land or civilian unit must not count).
    int n = get_advice(list, 64);
    CHECK(advice_sorted_and_valid(list, n), "advice list not sorted");
    int idx = find_advice(list, n, ADVICE_UNDEFENDED, c1->id);
    CHECK(idx >= 0 && list[idx].target == ADVICE_GO_CITY && strstr(list[idx].text, "no defender"),
          "missing undefended advice for %s (count=%d)", city_name_get(c1), n);
    struct unit *settler = create_unit_full(p1, c1_tile, unit_type_by_rule_name("Settlers"),
                                            0, c1->id, 0, -1, NULL);
    settler->activity = ACTIVITY_FORTIFIED;
    settler->moves_left = 0;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_UNDEFENDED, c1->id) >= 0,
          "civilian unit wrongly counted as defender");
    struct unit *def = create_unit_full(p1, c1_tile, unit_type_by_rule_name("Warriors"),
                                        0, c1->id, 0, -1, NULL);
    def->activity = ACTIVITY_FORTIFIED;
    def->moves_left = 0;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_UNDEFENDED, c1->id) < 0,
          "undefended advice stayed after placing Warriors");

    // Rule 1: riots / disorder (city_unhappy() or anarchy != 0).
    c1->feel[CITIZEN_HAPPY][FEELING_FINAL] = 0;
    c1->feel[CITIZEN_UNHAPPY][FEELING_FINAL] = 2;
    c1->feel[CITIZEN_ANGRY][FEELING_FINAL] = 0;
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_RIOTS, c1->id);
    CHECK(idx >= 0 && list[idx].target == ADVICE_GO_CITY && strstr(list[idx].text, "Riots in "),
          "missing riots advice when city_unhappy()");
    CHECK(idx >= 0 && strstr(list[idx].hint, "TAX"), "riots hint missing TAX");
    c1->feel[CITIZEN_UNHAPPY][FEELING_FINAL] = 0;
    c1->anarchy = 0;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_RIOTS, c1->id) < 0, "riots advice stayed when happy");

    // Rule 2: visible enemy military unit at war within 2 tiles; fogged enemy gives no entry.
    set_diplstate(p1, ai, DS_WAR, 0);
    struct tile *near_tile = find_land_tile_at_distance(c1_tile, 2, 2, NULL);
    CHECK(near_tile != NULL, "no land tile at distance 2 from city");
    if (near_tile) {
        // First fog the tile and make sure enemy in fog gives NO advice.
        struct player_tile *plrtile = map_get_player_tile(near_tile, p1);
        int saved_seen = plrtile ? plrtile->seen_count[V_MAIN] : 0;
        if (plrtile) {
            plrtile->seen_count[V_MAIN] = 0;
        }
        map_hide_tile(p1, near_tile);
        struct unit *enemy = create_unit_full(ai, near_tile, unit_type_by_rule_name("Warriors"),
                                              0, 0, 0, -1, NULL);
        CHECK(!can_player_see_unit(p1, enemy), "test setup failed: enemy is visible in fog");
        n = get_advice(list, 64);
        CHECK(find_advice(list, n, ADVICE_ENEMY_NEAR, c1->id) < 0,
              "fogged enemy unit leaked into advice");

        // Now reveal the tile: enemy becomes visible -> advice appears.
        if (plrtile) {
            plrtile->seen_count[V_MAIN] = saved_seen > 0 ? saved_seen : 1;
        }
        map_show_tile(p1, near_tile);
        CHECK(can_player_see_unit(p1, enemy), "test setup failed: enemy not visible after reveal");
        n = get_advice(list, 64);
        idx = find_advice(list, n, ADVICE_ENEMY_NEAR, c1->id);
        CHECK(idx >= 0 && strstr(list[idx].text, "Enemies near "),
              "missing enemy-near advice for visible enemy at distance 2");

        // Remove enemy -> advice goes away.
        wipe_unit(enemy, ULR_EDITOR, NULL);
        n = get_advice(list, 64);
        CHECK(find_advice(list, n, ADVICE_ENEMY_NEAR, c1->id) < 0,
              "enemy-near advice stayed after enemy removed");
    }

    // Rule 3: starving within 3 turns (food surplus and stock).
    c1->surplus[O_FOOD] = -2;
    c1->food_stock = 10; // 6 turns left -> no warning
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_STARVING, c1->id) < 0,
          "starving warning fired at 6 turns");
    c1->food_stock = 4; // 3 turns left -> warn
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_STARVING, c1->id);
    CHECK(idx >= 0 && strstr(list[idx].text, "3"), "missing starving advice for 3 turns");
    c1->surplus[O_FOOD] = 2;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_STARVING, c1->id) < 0,
          "starving advice stayed after positive food surplus");

    // Rule 5: treasury empty within 5 turns at present income.
    int saved_gold = p1->economic.gold;
    int saved_c1_gold = c1->surplus[O_GOLD];
    c1->surplus[O_GOLD] = -5;
    p1->economic.gold = 30; // 6 turns -> no warning
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_TREASURY, -1) < 0,
          "treasury warning fired at 6 turns");
    p1->economic.gold = 20; // 4 turns -> warn
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_TREASURY, -1);
    CHECK(idx >= 0 && list[idx].target == ADVICE_GO_RATES && strstr(list[idx].text, "4"),
          "missing treasury advice for 4 turns (text=%s)", idx >= 0 ? list[idx].text : "");
    p1->economic.gold = saved_gold;
    c1->surplus[O_GOLD] = saved_c1_gold;

    // Rule 6: no research chosen, although one is possible.
    struct research *res = research_get(p1);
    Tech_type_id saved_tech = res->researching;
    res->researching = A_UNSET;
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_NO_RESEARCH, -1);
    CHECK(idx >= 0 && list[idx].target == ADVICE_GO_RESEARCH, "missing no-research advice");
    res->researching = advance_number(advance_by_rule_name("Alphabet"));
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_NO_RESEARCH, -1) < 0,
          "no-research advice stayed after choosing tech");
    res->researching = saved_tech;

    // Rule 7: no shield surplus.
    c1->surplus[O_SHIELD] = 0;
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_NO_PRODUCTION, c1->id);
    CHECK(idx >= 0 && list[idx].target == ADVICE_GO_CITY, "missing no-production advice");
    c1->surplus[O_SHIELD] = 3;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_NO_PRODUCTION, c1->id) < 0,
          "no-production advice stayed after shield surplus > 0");

    // Rule 8: size limit names the building from engine rules (Aqueduct, then Sewer System).
    city_size_set(c1, 8);
    c1->production.kind = VUT_UTYPE;
    c1->production.value.utype = unit_type_by_rule_name("Warriors");
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_SIZE_LIMIT, c1->id);
    CHECK(idx >= 0 && strstr(list[idx].text, "Aqueduct"),
          "size 8 city missing Aqueduct advice (text=%s)", idx >= 0 ? list[idx].text : "");
    city_add_improvement(c1, improvement_by_rule_name("Aqueduct"));
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_SIZE_LIMIT, c1->id) < 0,
          "size 8 city with Aqueduct still warned");
    city_size_set(c1, 12);
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_SIZE_LIMIT, c1->id);
    CHECK(idx >= 0 && strstr(list[idx].text, "Sewer System"),
          "size 12 city missing Sewer System advice (text=%s)", idx >= 0 ? list[idx].text : "");
    city_add_improvement(c1, improvement_by_rule_name("Sewer System"));
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_SIZE_LIMIT, c1->id) < 0,
          "size 12 city with Sewer System still warned");

    // Rule 9: knows a better government than Despotism/Anarchy and still has Despotism.
    struct government *desp = government_by_rule_name("Despotism");
    struct government *mon = government_by_rule_name("Monarchy");
    struct government *anarchy = game.government_during_revolution;
    p1->government = desp;
    research_invention_set(res, advance_number(advance_by_rule_name("Monarchy")), TECH_KNOWN);
    n = get_advice(list, 64);
    idx = find_advice(list, n, ADVICE_GOVERNMENT, -1);
    CHECK(idx >= 0 && list[idx].target == ADVICE_GO_GOVERNMENT, "missing better-government advice");
    p1->government = anarchy;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_GOVERNMENT, -1) < 0,
          "government advice fired during Anarchy");
    p1->government = mon;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_GOVERNMENT, -1) < 0,
          "government advice stayed after switching to Monarchy");

    // Rule 10: one line for all idle units with moves left and no orders.
    unit_list_iterate(p1->units, u) {
        u->activity = ACTIVITY_FORTIFIED;
        u->moves_left = 0;
        u->done_moving = TRUE;
    } unit_list_iterate_end;
    struct unit *iu[3];
    for (int i = 0; i < 3; i++) {
        iu[i] = create_unit_full(p1, c1_tile, unit_type_by_rule_name("Warriors"),
                                 0, c1->id, 3, -1, NULL);
        iu[i]->activity = ACTIVITY_IDLE;
        iu[i]->done_moving = FALSE;
        iu[i]->has_orders = FALSE;
    }
    n = get_advice(list, 64);
    int idle_hits = 0;
    idx = -1;
    for (int i = 0; i < n; i++) {
        if (list[i].kind == ADVICE_IDLE_UNITS) {
            idle_hits++;
            idx = i;
        }
    }
    CHECK(idle_hits == 1 && idx >= 0 && strstr(list[idx].text, "3 units wait for orders"),
          "expected one '3 units wait for orders' entry (hits=%d, text=%s)",
          idle_hits, idx >= 0 ? list[idx].text : "");
    struct unit *first_expected = NULL;
    unit_list_iterate(p1->units, u) {
        if (u->moves_left > 0 && u->activity == ACTIVITY_IDLE && !u->done_moving
            && !unit_has_orders(u) && u->ssa_controller == SSA_NONE) {
            first_expected = u;
            break;
        }
    } unit_list_iterate_end;
    CHECK(idx >= 0 && list[idx].target == ADVICE_GO_UNIT && first_expected
          && list[idx].id == first_expected->id,
          "idle advice does not point to first idle unit");
    for (int i = 0; i < 3; i++) {
        iu[i]->activity = ACTIVITY_FORTIFIED;
    }
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_IDLE_UNITS, -1) < 0,
          "idle advice stayed after fortifying all units");

    // Hotseat isolation: p1 has problems (riots + undefended), p2 must not see p1's advice.
    c1->feel[CITIZEN_UNHAPPY][FEELING_FINAL] = 2;
    c1->surplus[O_SHIELD] = 0;
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_RIOTS, c1->id) >= 0, "setup: p1 missing riots");
    hand_over_to(2);
    n = get_advice(list, 64);
    CHECK(find_advice(list, n, ADVICE_RIOTS, c1->id) < 0
          && find_advice(list, n, ADVICE_NO_PRODUCTION, c1->id) < 0,
          "hotseat leak: player 2 saw player 1 advice");

    // Dead player gets nothing.
    hand_over_to(1);
    p1->is_alive = FALSE;
    CHECK(get_advice(list, 64) == 0, "dead player received advice");
    p1->is_alive = TRUE;

    // Timing benchmark on a larger game state (15 cities, 30 units).
    int extra_cities = 0;
    whole_map_iterate(&(wld.map), ptile) {
        if (extra_cities >= 14) break;
        if (is_ocean_tile(ptile) || tile_city(ptile)) continue;
        if (terrain_has_flag(tile_terrain(ptile), TER_NO_CITIES)) continue;
        if (real_map_distance(c1_tile, ptile) < 4) continue;
        if (!city_can_be_built_here(&(wld.map), ptile, NULL, FALSE)) continue;
        create_city(p1, ptile, city_name_suggestion(p1, ptile), p1);
        struct city *ec = tile_city(ptile);
        if (ec) {
            city_size_set(ec, 8);
            ec->surplus[O_FOOD] = -1;
            ec->food_stock = 2;
            ec->surplus[O_SHIELD] = 0;
            create_unit_full(p1, ptile, unit_type_by_rule_name("Warriors"),
                             0, ec->id, 3, -1, NULL);
            extra_cities++;
        }
    } whole_map_iterate_end;
    struct timespec t0, t1;
    const int ITERS = 500;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int total_entries = 0;
    for (int i = 0; i < ITERS; i++) {
        total_entries += get_advice(list, 64);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = ((t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / ITERS;
    printf("  get_advice timing: %.4f ms/call (%d cities, %d units, %d entries)\n",
           ms, city_list_size(p1->cities), unit_list_size(p1->units), total_entries / ITERS);
    CHECK(advice_sorted_and_valid(list, get_advice(list, 64)), "large-game advice not sorted");

    // Game over gets nothing.
    set_server_state(S_S_OVER);
    CHECK(get_advice(list, 64) == 0, "game over returned advice");
    set_server_state(S_S_RUNNING);

    (void)turn;
    finish();
}

static void run_end_mode_turn(struct player *pov, int turn)
{
    if (turn == 1) {
        if (s_mode == MODE_END_WIN) {
            // Before killing AI: verify embassy rule hides opponent score while running.
            GameResult r;
            get_game_result(&r);
            CHECK(r.state == GAME_RUNNING, "initial state=%d", r.state);
            struct player *ai = NULL;
            players_iterate(p) {
                if (p != pov && !is_barbarian(p)) ai = p;
            } players_iterate_end;
            CHECK(ai != NULL, "no AI found");
            if (ai) {
                for (int i = 0; i < r.player_count; i++) {
                    if (r.players[i].is_human) {
                        CHECK(r.players[i].score_known, "human score hidden");
                    } else {
                        CHECK(!r.players[i].score_known && r.players[i].score == -1,
                              "unembassied AI score leaked: known=%d score=%d",
                              r.players[i].score_known, r.players[i].score);
                    }
                }
                establish_embassy(pov, ai);
                get_game_result(&r);
                bool ai_known = false;
                for (int i = 0; i < r.player_count; i++) {
                    if (!r.players[i].is_human) ai_known = r.players[i].score_known;
                }
                CHECK(ai_known, "embassied AI score stayed hidden");
            }
            players_iterate(p) {
                if (p != pov && !is_barbarian(p) && p->is_alive) {
                    kill_player(p);
                }
            } players_iterate_end;
        } else if (s_mode == MODE_SPACESHIP_WIN || s_mode == MODE_SPACESHIP_AI_WIN) {
            struct player *racer = pov;
            if (s_mode == MODE_SPACESHIP_AI_WIN) {
                players_iterate(p) {
                    if (p != pov && !is_barbarian(p)) {
                        racer = p;
                        break;
                    }
                } players_iterate_end;
            }
            CHECK(find_or_make_capital(racer) != NULL, "spaceship win: no capital");
            give_ready_spaceship(racer);
            if (racer == pov) {
                freeciv_request_spaceship_launch();
                client_process_pending_actions();
            } else {
                handle_spaceship_launch(racer);
            }
            CHECK(racer->spaceship.state == SSHIP_LAUNCHED,
                  "spaceship win: launch failed state=%d", racer->spaceship.state);
            // Jump to the year before arrival so the next turn triggers arrival.
            game.info.year = racer->spaceship.launch_year + (int)racer->spaceship.travel_time - 1;
        } else {
            kill_player(pov);
        }
    } else if (s_mode == MODE_END_DEFEAT && turn == 2) {
        GameResult r;
        get_game_result(&r);
        CHECK(r.state == GAME_DEFEATED, "defeat state=%d", r.state);
        CHECK(strcmp(r.reason, "Defeated") == 0, "defeat reason='%s'", r.reason);
        CHECK(r.player_count == 3, "defeat player_count=%d", r.player_count);
        int alive = 0;
        for (int i = 0; i < r.player_count; i++) {
            if (r.players[i].alive) alive++;
            if (r.players[i].is_human) CHECK(!r.players[i].alive, "human still alive");
        }
        CHECK(alive == 2, "expected 2 live AIs, got %d", alive);
    } else if (s_mode == MODE_END_DEFEAT && turn >= 3) {
        finish();
    } else if (turn > s_turns) {
        CHECK(false, "expected game over before turn %d", turn);
        finish();
    }
    force_end_of_sniff = TRUE;
}

void freeciv3ds_process_pending_actions(void)
{
    static int last_turn = 0;
    struct player *pov = get_pov_player();

    if (server_state() != S_S_RUNNING || map_is_empty() || !pov) {
        return;
    }
    if (s_mode == MODE_REMOTE) {
        if (remote_test_parked(client_process_pending_actions)) force_end_of_sniff = TRUE;
        return;
    }
    if (s_mode == MODE_ADVICE) {
        if (game.info.turn != last_turn) {
            last_turn = game.info.turn;
            run_advice_turn(last_turn);
        }
        return;
    }
    if (s_mode == MODE_HOTSEAT) {
        static int last_game = 0;
        if (s_game_no != last_game || game.info.turn != last_turn) {
            last_game = s_game_no;
            last_turn = game.info.turn;
            run_hotseat_turn(last_turn);
        }
        return;
    }
    if (s_mode == MODE_AGAIN) {
        static int last_game = 0; // two games can be on the same turn
        if (s_game_no != last_game || game.info.turn != last_turn) {
            last_game = s_game_no;
            last_turn = game.info.turn;
            run_again_turn(pov);
        }
        return;
    }
    if (game.info.turn == last_turn) {
        return;
    }
    if (s_newgame_mode) {
        if (last_turn == 0) {
            test_newgame_engine_state(pov);
        }
        last_turn = game.info.turn;
        if (last_turn > s_turns) {
            CHECK(!is_ai(pov), "human became AI after %d turns", s_turns);
            finish();
        }
        force_end_of_sniff = TRUE;
        return;
    }
    if (s_mode != MODE_NORMAL) {
        last_turn = game.info.turn;
        run_end_mode_turn(pov, last_turn);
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
        test_unit_events(pov);
        test_ships(pov);
        test_declare_war(pov);
        test_treaty_clauses(pov);
        test_city_pages(pov);
        test_spaceship(pov);
        test_unit_menu(pov);
        test_water();
        test_save_names();
        test_autosave_cleanup();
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
    if (argc >= 4) {
        if (strcmp(argv[3], "end-win") == 0)         s_mode = MODE_END_WIN;
        else if (strcmp(argv[3], "end-defeat") == 0) s_mode = MODE_END_DEFEAT;
        else if (strcmp(argv[3], "end-lose") == 0)   s_mode = MODE_END_LOSE;
        else if (strcmp(argv[3], "spaceship-win") == 0)    s_mode = MODE_SPACESHIP_WIN;
        else if (strcmp(argv[3], "spaceship-ai-win") == 0) s_mode = MODE_SPACESHIP_AI_WIN;
        else if (strcmp(argv[3], "again") == 0)      s_mode = MODE_AGAIN;
        else if (strcmp(argv[3], "hotseat") == 0)    s_mode = MODE_HOTSEAT;
        else if (strcmp(argv[3], "advice") == 0)     s_mode = MODE_ADVICE;
        else if (strcmp(argv[3], "remote") == 0)     s_mode = MODE_REMOTE;
    }
    s_first_script = argv[1];
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (s_mode == MODE_NORMAL) {
        test_options();
        test_minimap_frame();
        test_minimap_iso();
    }
    const char *remote_script = s_mode == MODE_REMOTE ? remote_test_lobby(argv[1]) : NULL;
    srv_init();
    init_game_seed();
    srvarg.ruleset = "classic"; // as in fc3ds_server.c
    if (s_mode == MODE_HOTSEAT || s_mode == MODE_ADVICE) {
        static char hs_path[] = "/tmp/fc3ds_hotseat.serv";
        static char adv_path[] = "/tmp/fc3ds_advice.serv";
        char *script_path = s_mode == MODE_ADVICE ? adv_path : hs_path;
        newgame_defaults(&s_newgame_cfg);
        s_newgame_cfg.humans = s_mode == MODE_ADVICE ? 2 : 3;
        s_newgame_cfg.opponents = 1;
        s_newgame_cfg.nation[0] = newgame_find_nation("English");
        s_newgame_cfg.nation[1] = newgame_find_nation("Roman");
        if (s_mode == MODE_HOTSEAT) {
            s_newgame_cfg.nation[2] = newgame_find_nation("German");
        }
        CHECK(newgame_write_script(&s_newgame_cfg, argv[1], script_path), "no script for the hotseat");
        srvarg.script_filename = script_path;
    } else if (argc > 3 && !strcmp(argv[3], "newgame")) {
        static char ng_path[] = "/tmp/fc3ds_newgame_custom.serv";
        s_newgame_mode = true;
        make_newgame_test_cfg(&s_newgame_cfg);
        test_newgame_default_script(argv[1]);
        CHECK(newgame_write_script(&s_newgame_cfg, argv[1], ng_path),
              "newgame_write_script failed for custom config");
        srvarg.script_filename = ng_path;
    } else {
        srvarg.script_filename = remote_script ? (char *)remote_script : argv[1];
    }
    srvarg.port = 5600 + getpid() % 4000;
    srv_main();
    return 1;
}
