#include "game_loop.h"
#include "fc3ds_server.h"
#include "options.h"
#include "save_job.h"
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <3ds.h>

#include "fc_config.h"
#include "fc_types.h"
#include "srv_main.h"
#include "game.h"
#include "map.h"
#include "movement.h"
#include "terrain.h"
#include "tile.h"
#include "unit.h"
#include "unittype.h"
#include "city.h"
#include "player.h"
#include "stdinhand.h"
#include "extras.h"
#include "unithand.h"
#include "maphand.h"
#include "unittools.h"
#include "actions.h"
#include "citytools.h"
#include "cityturn.h"
#include "cityhand.h"
#include "sanitycheck.h"
#include "specialist.h"
#include "shared.h"
#include "research.h"
#include "tech.h"
#include "government.h"
#include "improvement.h"
#include "requirements.h"
#include "effects.h"
#include "hand_gen.h"
#include "diptreaty.h"
#include "savemain.h"
#include "events.h"
#include "featured_text.h"
#include "pf_tools.h"
#include "calendar.h"
#include "nation.h"
#include "spacerace.h"
#include "spaceship.h"
#include "victory.h"
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>

// POSIX Stubs missing from devkitARM for Freeciv
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
uid_t getuid(void) { return 1000; }
uid_t geteuid(void) { return 1000; }
char *basename(char *path) {
    char *base = strrchr(path, '/');
    return base ? base + 1 : path;
}
clock_t clock(void) {
    return (clock_t)(osGetTime() / 10);
}

#define SOC_ALIGN      0x1000
#define SOC_BUFFERSIZE 0x100000
static u32 *soc_buffer = NULL;

void init_freeciv(bool is_new_3ds)
{
    // Initialize the SOC service so the Freeciv server's socket calls
    // (server_open_socket, and the fc_select() in its main loop) work.
    // Without this the server loop spins on an invalid socket and never
    // advances turns.
    soc_buffer = (u32 *)memalign(SOC_ALIGN, SOC_BUFFERSIZE);
    if (soc_buffer != NULL) {
        Result rc = socInit(soc_buffer, SOC_BUFFERSIZE);
        if (R_FAILED(rc)) {
            printf("socInit failed: 0x%08lX\n", rc);
        }
    } else {
        printf("Failed to allocate SOC buffer\n");
    }

    // Set the data path to our ROMFS data directory
    setenv("FREECIV_DATA_PATH", "romfs:/data", 1);
    setenv("HOME", "sdmc:/", 1);

    // Freeciv's "savename" setting is a bare filename (no path component
    // allowed - see is_safe_filename()), so save_game() writes relative to
    // the process cwd. HBL launches us with cwd = the .3dsx's own directory,
    // which would otherwise scatter freeciv-T*.sav.gz next to unrelated
    // homebrew. Redirect into a dedicated folder instead.
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/freeciv", 0777);
    mkdir("sdmc:/3ds/freeciv/saves", 0777);
    chdir("sdmc:/3ds/freeciv/saves");

    // Spawn the (cooperatively-gated) Freeciv server coroutine thread -
    // see fc3ds_server.c/.h.
    fc3ds_server_start(is_new_3ds);
}

void deinit_freeciv(void)
{
    // Release the SOC service and its buffer on exit so the app can return
    // cleanly to the Homebrew Launcher / HOME menu.
    socExit();
    if (soc_buffer != NULL) {
        free(soc_buffer);
        soc_buffer = NULL;
    }
}

void get_map_dimensions(int *w, int *h)
{
    if (map_is_empty()) {
        *w = 40;
        *h = 40;
    } else {
        *w = wld.map.xsize;
        *h = wld.map.ysize;
    }
}

bool game_map_is_empty(void)
{
    return map_is_empty();
}

// --- Native-coordinate tile access -----------------------------------------
// The classic ruleset generates an ISO|HEX map, whose *map* coordinates form a
// sheared diamond: on a 48-wide map the unit at native (40,15) is at map (48,15),
// off the square grid we draw. Native coordinates always fill exactly
// xsize x ysize, so the whole client uses those: port_native_tile() for lookups,
// and index_to_native_pos(), never index_to_map_pos(), for positions.
bool map_wraps_x(void)
{
    return !map_is_empty() && current_wrap_has_flag(WRAP_X);
}

bool map_wraps_y(void)
{
    return !map_is_empty() && current_wrap_has_flag(WRAP_Y);
}

// Resolve a native (nx, ny): wrap on any axis the topology wraps, reject
// out-of-range coordinates on a non-wrapping axis. One place owns every
// seam/edge decision so terrain, entities, neighbour matching, touch and goto
// all agree on what tile a coordinate names.
static struct tile *port_native_tile(int nx, int ny)
{
    if (map_is_empty()) {
        return NULL;
    }
    int xs = wld.map.xsize, ys = wld.map.ysize;
    if (current_wrap_has_flag(WRAP_X)) {
        nx = ((nx % xs) + xs) % xs;
    } else if (nx < 0 || nx >= xs) {
        return NULL;
    }
    if (current_wrap_has_flag(WRAP_Y)) {
        ny = ((ny % ys) + ys) % ys;
    } else if (ny < 0 || ny >= ys) {
        return NULL;
    }
    return native_pos_to_tile(&(wld.map), nx, ny);
}

WaterDepth get_tile_water(int x, int y)
{
    struct tile *ptile = map_is_empty() ? NULL : port_native_tile(x, y);
    if (!ptile || !ptile->terrain) {
        return WATER_SHALLOW;
    }
    if (get_tile_type(x, y) != TERRAIN_OCEAN) {
        return WATER_NONE;
    }
    return strcmp(ptile->terrain->graphic_str, "floor") == 0 ? WATER_DEEP : WATER_SHALLOW;
}

TerrainType get_tile_type(int x, int y)
{
    // Check if the game has started and the map is initialized
    if (map_is_empty()) {
        return TERRAIN_OCEAN;
    }

    // Native-coordinate lookup (wraps/edge-rejects per topology).
    struct tile *ptile = port_native_tile(x, y);
    if (!ptile || !ptile->terrain) {
        return TERRAIN_OCEAN;
    }
    
    // Retrieve the terrain rule name and map it to our UI's TerrainType
    const char *terrain_name = terrain_rule_name(ptile->terrain);
    
    if (!terrain_name) {
        return TERRAIN_OCEAN;
    }
    
    if (strcasecmp(terrain_name, "Plains") == 0) return TERRAIN_PLAINS;
    if (strcasecmp(terrain_name, "Grassland") == 0) return TERRAIN_GRASSLAND;
    if (strcasecmp(terrain_name, "Forest") == 0) return TERRAIN_FOREST;
    if (strcasecmp(terrain_name, "Hills") == 0) return TERRAIN_HILLS;
    if (strcasecmp(terrain_name, "Mountains") == 0) return TERRAIN_MOUNTAINS;
    if (strcasecmp(terrain_name, "Tundra") == 0) return TERRAIN_TUNDRA;
    if (strcasecmp(terrain_name, "Arctic") == 0) return TERRAIN_ARCTIC;
    if (strcasecmp(terrain_name, "Glacier") == 0) return TERRAIN_ARCTIC;
    if (strcasecmp(terrain_name, "Swamp") == 0) return TERRAIN_SWAMP;
    if (strcasecmp(terrain_name, "Jungle") == 0) return TERRAIN_JUNGLE;
    if (strcasecmp(terrain_name, "Desert") == 0) return TERRAIN_DESERT;

    return TERRAIN_OCEAN;
}

// Set once server_state() == S_S_OVER is observed, so main-thread requests
// drop without calling server_state() outside parked reads.
static volatile bool s_game_over = false;
static char s_game_end_reason[48] = "";

int get_game_turn(void)
{
    if (map_is_empty()) {
        return 0;
    }
    return game.info.turn;
}

static int cmp_score_lines(const void *pa, const void *pb)
{
    const ScoreLine *a = (const ScoreLine *)pa;
    const ScoreLine *b = (const ScoreLine *)pb;
    if (a->score_known != b->score_known) {
        return b->score_known - a->score_known;
    }
    if (a->score_known && a->score != b->score) {
        return (b->score > a->score) - (b->score < a->score);
    }
    if (a->winner != b->winner) {
        return b->winner - a->winner;
    }
    if (a->alive != b->alive) {
        return b->alive - a->alive;
    }
    return strcmp(a->name, b->name);
}

// The person whom freeciv_set_human() gave the console. -1: the first one.
static int s_human_id = -1;
// Whose order runs now, on the server thread only. -1 between the orders.
static int s_acting_id = -1;
static int s_on_turn = -1;     // the only player whose orders count, -1 for everybody
static int s_unit_rest_s = 0;

static bool another_human_lives(const struct player *pov)
{
    players_iterate_alive(pplayer) {
        if (pplayer != pov && !is_ai(pplayer) && !is_barbarian(pplayer)) {
            return true;
        }
    } players_iterate_alive_end;
    return false;
}

void get_game_result(GameResult *out)
{
    memset(out, 0, sizeof(*out));
    out->state = GAME_RUNNING;
    if (map_is_empty()) {
        return;
    }
    struct player *pov = get_pov_player();
    if (!pov) {
        return;
    }
    bool over = (server_state() == S_S_OVER);
    s_game_over = over;
    if (over && !pov->is_winner) {
        // The people at this console see the end together, so one winner is enough.
        players_iterate(pplayer) {
            if (!is_ai(pplayer) && pplayer->is_winner) {
                pov = pplayer;
            }
        } players_iterate_end;
        s_human_id = player_number(pov);
    }
    if (over) {
        out->state = pov->is_winner ? GAME_WON : GAME_LOST;
    } else if (!pov->is_alive && !another_human_lives(pov)) {
        out->state = GAME_DEFEATED;
    } else {
        out->state = GAME_RUNNING;
    }
    out->turn = game.info.turn;
    const char *yr = textyear(game.info.year);
    fc_strlcpy(out->year, yr ? yr : "", sizeof(out->year));
    if (out->state == GAME_DEFEATED) {
        fc_strlcpy(out->reason, "Defeated", sizeof(out->reason));
    } else if (over) {
        if (s_game_end_reason[0] != '\0') {
            fc_strlcpy(out->reason, s_game_end_reason, sizeof(out->reason));
        } else if (game.info.turn > game.server.end_turn) {
            fc_strlcpy(out->reason, "Last turn", sizeof(out->reason));
        }
    }

    static ScoreLine all[MAX_NUM_PLAYER_SLOTS]; // 55 KB, more than the main thread's stack
    int total = 0;
    players_iterate(pplayer) {
        if (is_barbarian(pplayer) || total >= MAX_NUM_PLAYER_SLOTS) {
            continue;
        }
        ScoreLine *s = &all[total++];
        memset(s, 0, sizeof(*s));
        s->player_id = player_number(pplayer);
        const char *nm = player_name(pplayer);
        fc_strlcpy(s->name, nm ? nm : "?", sizeof(s->name));
        const char *nat = pplayer->nation ? nation_plural_for_player(pplayer) : NULL;
        fc_strlcpy(s->nation, nat ? nat : "?", sizeof(s->nation));
        s->alive = pplayer->is_alive;
        s->winner = pplayer->is_winner;
        s->is_human = (pplayer == pov);
        // Mirror report.c's embassy rule during play (includes EFT_HAVE_EMBASSIES).
        bool show_score = over || pplayer == pov || team_has_embassy(pov->team, pplayer);
        s->score_known = show_score;
        s->score = show_score ? pplayer->score.game : -1;
    } players_iterate_end;

    qsort(all, (size_t)total, sizeof(all[0]), cmp_score_lines);
    int n = total < GAME_RESULT_MAX_PLAYERS ? total : GAME_RESULT_MAX_PLAYERS;
    for (int i = 0; i < n; i++) {
        out->players[i] = all[i];
    }
    out->player_count = n;
}

// --- Spaceship --------------------------------------------------------------
_Static_assert(SPACESHIP_MAX_STRUCTURALS == NUM_SS_STRUCTURALS, "structurals cap");
_Static_assert(SPACESHIP_MAX_COMPONENTS == NUM_SS_COMPONENTS, "components cap");
_Static_assert(SPACESHIP_MAX_MODULES == NUM_SS_MODULES, "modules cap");

static SpaceshipState map_spaceship_state(enum spaceship_state st)
{
    switch (st) {
    case SSHIP_STARTED:  return SPACESHIP_BUILDING;
    case SSHIP_LAUNCHED: return SPACESHIP_LAUNCHED;
    case SSHIP_ARRIVED:  return SPACESHIP_ARRIVED;
    default:             return SPACESHIP_NONE;
    }
}

// Auto-places finished spaceship parts for the human player through the
// engine's own handler, mirroring client/packhand.c's spaceship_autoplace().
// Server thread only.
static void place_spaceship_parts(struct player *pov)
{
    if (pov->spaceship.state != SSHIP_STARTED) {
        return;
    }
    struct player_spaceship *ship = &pov->spaceship;
    if (num_spaceship_structurals_placed(ship) >= ship->structurals
        && ship->fuel + ship->propulsion >= ship->components
        && ship->habitation + ship->life_support + ship->solar_panels >= ship->modules) {
        return;
    }
    struct spaceship_component place;
    int guard = NUM_SS_STRUCTURALS + NUM_SS_COMPONENTS + NUM_SS_MODULES;
    while (guard-- > 0 && next_spaceship_component(pov, ship, &place)) {
        int before = num_spaceship_structurals_placed(ship)
                     + ship->fuel + ship->propulsion
                     + ship->habitation + ship->life_support + ship->solar_panels;
        handle_spaceship_place(pov, place.type, place.num);
        int after = num_spaceship_structurals_placed(ship)
                    + ship->fuel + ship->propulsion
                    + ship->habitation + ship->life_support + ship->solar_panels;
        if (after <= before) {
            break;
        }
    }
}

void freeciv3ds_spaceship_autoplace(void)
{
    if (map_is_empty() || server_state() == S_S_OVER) {
        return;
    }
    players_iterate(pplayer) {
        if (!is_ai(pplayer)) {
            place_spaceship_parts(pplayer);
        }
    } players_iterate_end;
}

void get_spaceship(int player_id, SpaceshipInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->player_id = -1;
    out->turns_left = -1;
    out->max_structurals = NUM_SS_STRUCTURALS;
    out->max_components = NUM_SS_COMPONENTS;
    out->max_fuel = NUM_SS_COMPONENTS / 2;
    out->max_propulsion = NUM_SS_COMPONENTS / 2;
    out->max_modules = NUM_SS_MODULES;
    out->max_habitation = NUM_SS_MODULES / 3;
    out->max_life_support = NUM_SS_MODULES / 3;
    out->max_solar_panels = NUM_SS_MODULES / 3;

    if (map_is_empty()) {
        return;
    }
    struct player *pplayer = player_by_number(player_id);
    if (!pplayer || is_barbarian(pplayer)) {
        return;
    }
    struct player *pov = get_pov_player();
    const struct player_spaceship *ship = &pplayer->spaceship;

    out->player_id = player_number(pplayer);
    const char *nm = player_name(pplayer);
    fc_strlcpy(out->owner_name, nm ? nm : "?", sizeof(out->owner_name));
    const char *nat = pplayer->nation ? nation_plural_for_player(pplayer) : NULL;
    fc_strlcpy(out->nation, nat ? nat : "?", sizeof(out->nation));

    out->is_self = (pplayer == pov);
    out->state = map_spaceship_state(ship->state);
    out->has_capital = (player_primary_capital(pplayer) != NULL);
    out->spacerace_enabled = victory_enabled(VC_SPACERACE);
    out->can_launch = (out->is_self
                       && out->spacerace_enabled
                       && out->has_capital
                       && ship->state == SSHIP_STARTED
                       && ship->success_rate > 0.0);

    out->structurals = num_spaceship_structurals_placed(ship);
    out->structurals_built = ship->structurals;
    out->components_built = ship->components;
    out->fuel = ship->fuel;
    out->propulsion = ship->propulsion;
    out->modules_built = ship->modules;
    out->habitation = ship->habitation;
    out->life_support = ship->life_support;
    out->solar_panels = ship->solar_panels;

    u32 mask = 0;
    for (int i = 0; i < NUM_SS_STRUCTURALS; i++) {
        if (BV_ISSET(ship->structure, i)) {
            mask |= (1u << i);
        }
    }
    out->structure_mask = mask;

    out->population = ship->population;
    out->mass = ship->mass;
    out->support_pct = (int)(ship->support_rate * 100.0);
    out->energy_pct = (int)(ship->energy_rate * 100.0);
    out->success_pct = (int)(ship->success_rate * 100.0);
    out->travel_time = ship->travel_time;
    out->launch_year = ship->launch_year;

    if (ship->state == SSHIP_LAUNCHED || ship->state == SSHIP_ARRIVED) {
        int arr = ship->launch_year + (int)ship->travel_time;
        out->arrival_year = arr;
        const char *yt = textyear(arr);
        fc_strlcpy(out->arrival_text, yt ? yt : "", sizeof(out->arrival_text));
        if (ship->state == SSHIP_ARRIVED) {
            out->turns_left = 0;
        } else {
            struct packet_game_info sim = game.info;
            int turns = 0;
            while (sim.year < arr && turns < 500) {
                game_next_year(&sim);
                turns++;
            }
            out->turns_left = turns;
        }
    } else if (ship->fuel > 0 && ship->propulsion > 0) {
        int arr = game.info.year + (int)ship->travel_time;
        out->arrival_year = arr;
        const char *yt = textyear(arr);
        fc_strlcpy(out->arrival_text, yt ? yt : "", sizeof(out->arrival_text));
    }
}

int get_spaceship_players(int *out_ids, int max)
{
    if (map_is_empty() || max <= 0) {
        return 0;
    }
    struct player *pov = get_pov_player();
    int count = 0;
    if (pov && !is_barbarian(pov)) {
        out_ids[count++] = player_number(pov);
    }
    players_iterate(pplayer) {
        if (count >= max) {
            break;
        }
        if (pplayer == pov || is_barbarian(pplayer)) {
            continue;
        }
        if (pplayer->spaceship.state != SSHIP_NONE) {
            out_ids[count++] = player_number(pplayer);
        }
    } players_iterate_end;
    return count;
}

bool find_pov_unit_tile(int *x, int *y)
{
    if (map_is_empty()) {
        return false;
    }
    struct player *pov = get_pov_player();
    if (!pov) {
        return false;
    }
    // From the player's own unit list, not by scanning the map for tiles whose
    // first unit is theirs: that misses units stacked under another player's.
    if (unit_list_size(pov->units) == 0) {
        return false; // no units placed yet this frame - caller retries
    }
    struct unit *punit = unit_list_get(pov->units, 0);
    struct tile *ptile = punit ? unit_tile(punit) : NULL;
    if (!ptile) {
        return false;
    }
    index_to_native_pos(x, y, tile_index(ptile));
    return true;
}

bool find_unit_tile_by_id(int unit_id, int *x, int *y)
{
    if (map_is_empty() || unit_id < 0) {
        return false;
    }
    struct unit *punit = game_unit_by_number(unit_id);
    if (!punit) {
        return false;
    }
    struct tile *ptile = unit_tile(punit);
    if (!ptile) {
        return false;
    }
    index_to_native_pos(x, y, tile_index(ptile));
    return true;
}

bool get_unit_goto_tile(int unit_id, int *x, int *y)
{
    if (map_is_empty() || unit_id < 0) {
        return false;
    }
    struct unit *punit = game_unit_by_number(unit_id);
    // unit_has_orders() says whether a route is active. goto_tile alone doesn't:
    // it can be left over, and point at the unit's own tile, with no orders.
    if (!punit || !unit_has_orders(punit) || !punit->goto_tile) {
        return false;
    }
    index_to_native_pos(x, y, tile_index(punit->goto_tile));
    return true;
}

// Pending-command ring: filled from the main (render/input) thread and
// drained from the server thread inside freeciv3ds_process_pending_actions(),
// which server/sernet.c calls once per server_sniff_all_input() loop
// iteration (see port-patches/freeciv-core.patch). Freeciv game state
// (struct unit/struct city/struct player/...) must only ever be mutated on
// the server thread, so the request functions themselves do nothing but
// record intent.
//
// A ring (not single slots) so rapid input - several taps/presses queued
// within the same busy step - is never dropped by one request overwriting
// another still-unconsumed one.
typedef struct {
    int who; // player number, -1 for the pov player of a game without people
    PendingCmdKind kind;
    int a, b, c, d;
} PendingCmd;

#define CMD_RING_SIZE 32 // up to four people
static PendingCmd s_cmd_ring[CMD_RING_SIZE];
// head: next slot the producer (main thread) will write.
// tail: next slot the consumer (server thread) will read.
// ui_map.c's button/D-Pad handlers call enqueue_cmd() without checking
// fc3ds_server_is_busy(), and on New 3DS the server thread runs on core 2, so
// the producer and consumer can overlap across cores. volatile gives no
// ordering there, hence the __sync_synchronize() around each slot access.
static volatile int s_cmd_head = 0;
static volatile int s_cmd_tail = 0;

static bool enqueue_cmd_for(int who, PendingCmdKind kind, int a, int b, int c, int d)
{
    if (s_game_over) {
        return false;
    }
    int head = s_cmd_head;
    int next = (head + 1) % CMD_RING_SIZE;
    if (next == s_cmd_tail) {
        // Ring full - drop. With one command queued per button press or tap,
        // this is not expected to trigger in practice.
        return false;
    }
    __sync_synchronize(); // the slot was read before s_cmd_tail freed it
    s_cmd_ring[head] = (PendingCmd){ .who = who, .kind = kind, .a = a, .b = b, .c = c, .d = d };
    __sync_synchronize(); // slot contents before s_cmd_head
    s_cmd_head = next; // publish
    fc3ds_server_mark_work_pending();
    return true;
}

static bool (*s_send_order)(const GameCommand *cmd) = NULL;

void freeciv_send_orders_to(bool (*send)(const GameCommand *cmd))
{
    s_send_order = send;
}

static void enqueue_cmd(PendingCmdKind kind, int a, int b, int c, int d)
{
    if (s_send_order) {
        GameCommand cmd = { kind, a, b, c, d };
        s_send_order(&cmd);
        return;
    }
    enqueue_cmd_for(s_human_id, kind, a, b, c, d);
}

bool freeciv_push_command(int player_id, const GameCommand *cmd)
{
    if (cmd->kind < 0 || cmd->kind >= CMD_SAVE_GAME || player_id < 0) {
        return false; // only the console with the game saves it
    }
    return enqueue_cmd_for(player_id, (PendingCmdKind)cmd->kind, cmd->a, cmd->b, cmd->c, cmd->d);
}

static enum direction8 move_dir_to_direction8(MoveDir dir)
{
    switch (dir) {
    case MOVE_DIR_NORTH:     return DIR8_NORTH;
    case MOVE_DIR_NORTHEAST: return DIR8_NORTHEAST;
    case MOVE_DIR_EAST:      return DIR8_EAST;
    case MOVE_DIR_SOUTHEAST: return DIR8_SOUTHEAST;
    case MOVE_DIR_SOUTH:     return DIR8_SOUTH;
    case MOVE_DIR_SOUTHWEST: return DIR8_SOUTHWEST;
    case MOVE_DIR_WEST:      return DIR8_WEST;
    case MOVE_DIR_NORTHWEST: return DIR8_NORTHWEST;
    }
    return DIR8_NORTH;
}

void freeciv_request_unit_move(int unit_id, MoveDir dir)
{
    enqueue_cmd(CMD_UNIT_MOVE, unit_id, (int)move_dir_to_direction8(dir), 0, 0);
}

void freeciv_request_unit_goto(int unit_id, int tile_x, int tile_y)
{
    // Without a look at the map, which a guest doesn't have (guest.c).
    enqueue_cmd(CMD_UNIT_GOTO, unit_id, tile_x, tile_y, 0);
}

void freeciv_request_unit_action(int unit_id, UnitActionKind kind)
{
    enqueue_cmd(CMD_UNIT_ACTION, unit_id, (int)kind, 0, 0);
}

void freeciv_request_city_production(int city_id, int kind, int value)
{
    enqueue_cmd(CMD_CITY_PRODUCTION, city_id, kind, value, 0);
}

void freeciv_request_city_buy(int city_id)
{
    enqueue_cmd(CMD_CITY_BUY, city_id, 0, 0, 0);
}

void freeciv_request_set_research(int tech)
{
    enqueue_cmd(CMD_SET_RESEARCH, tech, 0, 0, 0);
}

void freeciv_request_set_rates(int tax, int lux, int sci)
{
    enqueue_cmd(CMD_SET_RATES, tax, lux, sci, 0);
}

void freeciv_request_set_government(int government)
{
    enqueue_cmd(CMD_SET_GOVERNMENT, government, 0, 0, 0);
}

void freeciv_request_city_worklist_append(int city_id, int kind, int value)
{
    enqueue_cmd(CMD_CITY_WORKLIST_APPEND, city_id, kind, value, 0);
}

void freeciv_request_city_worklist_remove(int city_id, int index)
{
    enqueue_cmd(CMD_CITY_WORKLIST_REMOVE, city_id, index, 0, 0);
}

void freeciv_request_city_sell(int city_id, int building_id)
{
    enqueue_cmd(CMD_CITY_SELL, city_id, building_id, 0, 0);
}

void freeciv_request_city_toggle_tile(int city_id, int tile_id)
{
    enqueue_cmd(CMD_CITY_TOGGLE_TILE, city_id, tile_id, 0, 0);
}

void freeciv_request_city_change_specialist(int city_id, int from, int to)
{
    enqueue_cmd(CMD_CITY_CHANGE_SPECIALIST, city_id, from, to, 0);
}

void freeciv_request_diplomacy_init(int counterpart)
{
    enqueue_cmd(CMD_DIPLOMACY_INIT, counterpart, 0, 0, 0);
}

void freeciv_request_diplomacy_cancel(int counterpart)
{
    enqueue_cmd(CMD_DIPLOMACY_CANCEL, counterpart, 0, 0, 0);
}

void freeciv_request_diplomacy_add_clause(int counterpart, ClauseGiver giver,
                                               int clause_type, int value)
{
    enqueue_cmd(CMD_DIPLOMACY_ADD_CLAUSE, counterpart, clause_type, value, (int)giver);
}

void freeciv_request_diplomacy_remove_clause(int counterpart, ClauseGiver giver,
                                                  int clause_type, int value)
{
    enqueue_cmd(CMD_DIPLOMACY_REMOVE_CLAUSE, counterpart, clause_type, value, (int)giver);
}

void freeciv_request_diplomacy_accept(int counterpart)
{
    enqueue_cmd(CMD_DIPLOMACY_ACCEPT, counterpart, 0, 0, 0);
}

void freeciv_request_diplomacy_cancel_pact(int counterpart)
{
    enqueue_cmd(CMD_DIPLOMACY_CANCEL_PACT, counterpart, 0, 0, 0);
}

static char s_save_name[SAVE_NAME_MAX + 1];

void freeciv_request_spaceship_launch(void)
{
    enqueue_cmd(CMD_SPACESHIP_LAUNCH, 0, 0, 0, 0);
}

void freeciv_request_save_game(const char *name)
{
    if (s_game_over) {
        return;
    }
    int n = 0;
    bool usable = false;
    for (const char *c = name; *c && n < SAVE_NAME_MAX; c++) {
        if (((unsigned char)*c & 0xC0) == 0x80) {
            continue; // rest of a UTF-8 character already replaced by one '_'
        }
        bool ok = (*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z')
                  || (*c >= 'A' && *c <= 'Z') || *c == '-';
        s_save_name[n++] = ok ? *c : '_';
        usable = usable || ok;
    }
    s_save_name[usable ? n : 0] = '\0';
    enqueue_cmd(CMD_SAVE_GAME, 0, 0, 0, 0);
}

// Try each action id in order (ruleset-variant slots, e.g. ACTION_ATTACK vs
// ACTION_ATTACK2, are alternates - not to be applied together) against a
// city target; performs and returns TRUE on the first one the ruleset's
// action-enabler system allows. Mirrors ai/default/daitools.c's
// dai_unit_attack() dispatch, which is the reference for doing this without
// a client connection.
static bool try_city_actions(struct player *pov, struct unit *punit, struct city *tcity,
                              const action_id *ids, int n)
{
    for (int i = 0; i < n; i++) {
        if (is_action_enabled_unit_on_city(&(wld.map), ids[i], punit, tcity)) {
            unit_perform_action(pov, punit->id, tcity->id, 0, "", ids[i], ACT_REQ_PLAYER);
            return true;
        }
    }
    return false;
}

static bool try_stack_actions(struct player *pov, struct unit *punit, struct tile *dst,
                               const action_id *ids, int n)
{
    for (int i = 0; i < n; i++) {
        if (is_action_enabled_unit_on_stack(&(wld.map), ids[i], punit, dst)) {
            unit_perform_action(pov, punit->id, tile_index(dst), 0, "", ids[i], ACT_REQ_PLAYER);
            return true;
        }
    }
    return false;
}

// What the last orders of each person left for their screen. Written here on the
// server thread, read only while the server is parked.
typedef struct {
    char notice[40]; // about the last move or context action, freeciv_take_action_notice()
    // Menu request left by move_or_fight() when a D-Pad step targets a tile with
    // menu actions (such as a foreign city for a Diplomat or Caravan).
    bool menu_req;
    int  menu_unit, menu_x, menu_y;
} PersonNotes;
static PersonNotes s_notes[MAX_HUMANS];
static int s_notes_of = 0; // human_index() of the one who gave the order, or who looks
#define s_action_notice (s_notes[s_notes_of].notice)

// An order from the player ends automatic work or exploring, or the engine would
// replace it on the next turn. By itself it only ends exploring.
static void end_automatic_mode(struct player *pov, struct unit *punit)
{
    if (punit->ssa_controller != SSA_NONE) {
        handle_unit_server_side_agent_set(pov, punit->id, SSA_NONE);
    }
}

// --- Land units on ships -----------------------------------------------------

static bool enemy_at(const struct player *pov, const struct tile *ptile)
{
    const struct city *pcity = tile_city(ptile);
    if (pcity && pplayers_at_war(pov, city_owner(pcity))) {
        return true;
    }
    unit_list_iterate(ptile->units, punit) {
        if (pplayers_at_war(pov, unit_owner(punit))) {
            return true;
        }
    } unit_list_iterate_end;
    return false;
}

// A ship on ptile that could carry punit, but has no room left. NULL if there
// is one with room, or none at all; *room says which.
static const struct unit *full_ship(const struct player *pov, const struct unit *punit,
                                    const struct tile *ptile, bool *room)
{
    const struct unit *full = NULL;
    *room = false;
    unit_list_iterate(ptile->units, ptrans) {
        if (ptrans != punit && pplayers_allied(pov, unit_owner(ptrans))
            && can_unit_type_transport(unit_type_get(ptrans), unit_class_get(punit))) {
            if (get_transporter_occupancy(ptrans) < get_transporter_capacity(ptrans)) {
                *room = true;
                return NULL;
            }
            full = ptrans;
        }
    } unit_list_iterate_end;
    return full;
}

static void say_full(const struct unit *ship)
{
    fc_snprintf(s_action_notice, sizeof(s_action_notice), "The %s is full",
                unit_rule_name(ship));
}

// Says why the engine refused to take punit to dst, if the reason is certain.
// The engine itself tells a player without a connection nothing.
static bool explain_refusal(struct player *pov, const struct unit *punit,
                            const struct tile *dst)
{
    if (unit_transported(punit) && is_ocean_tile(unit_tile(punit))
        && real_map_distance(unit_tile(punit), dst) == 1 && enemy_at(pov, dst)) {
        fc_strlcpy(s_action_notice, "Can't attack from a ship", sizeof(s_action_notice));
        return true;
    }
    if (!is_ocean_tile(dst) || can_unit_exist_at_tile(&(wld.map), punit, dst)) {
        return false;
    }
    bool room;
    const struct unit *full = full_ship(pov, punit, dst, &room);
    if (room) {
        return false; // so it is something else
    }
    if (full) {
        say_full(full);
    } else {
        fc_strlcpy(s_action_notice, "No ship there", sizeof(s_action_notice));
    }
    return true;
}

// Finds the ship punit can board or leave on its current tile, or NULL.
static struct unit *ship_action_target(const struct unit *punit, action_id *act_out,
                                       const char **label_out, const char **done_out)
{
    struct unit *ptrans = unit_transport_get(punit);
    action_id act = ACTION_TRANSPORT_DEBOARD;
    const char *label = "Leave %s";
    const char *done = "Left the %s";
    if (!ptrans) {
        ptrans = transporter_for_unit(punit);
        act = ACTION_TRANSPORT_BOARD;
        label = "Board %s";
        done = "Boarded the %s";
    }
    if (!ptrans || !is_action_enabled_unit_on_unit(&(wld.map), act, punit, ptrans)) {
        return NULL;
    }
    if (act_out) {
        *act_out = act;
    }
    if (label_out) {
        *label_out = label;
    }
    if (done_out) {
        *done_out = done;
    }
    return ptrans;
}

// X with a ship on the unit's tile: get aboard, or get off again. A step onto
// the ship or off it does the same at sea, but in a port there is no step.
static bool try_ship_action(struct player *pov, struct unit *punit)
{
    action_id act;
    const char *done;
    struct unit *ptrans = ship_action_target(punit, &act, NULL, &done);
    if (!ptrans) {
        return false;
    }
    char notice[sizeof(s_action_notice)];
    fc_snprintf(notice, sizeof(notice), done, unit_rule_name(ptrans));
    if (unit_perform_action(pov, punit->id, ptrans->id, 0, "", act, ACT_REQ_PLAYER)) {
        fc_strlcpy(s_action_notice, notice, sizeof(s_action_notice));
    }
    return true;
}

// --- The unit menu -----------------------------------------------------------

enum {
    // 0 .. ACTION_COUNT - 1 are Freeciv action_id values directly.
    MENU_CMD_SHIP = 1000,
    MENU_CMD_AUTO_WORK,
    MENU_CMD_AUTO_EXPLORE,
    MENU_CMD_AUTO_STOP,
    MENU_CMD_DISBAND
};

enum menu_confirm_kind {
    MENU_CF_NONE,
    MENU_CF_YES,
    MENU_CF_CONSUMED
};

enum menu_price_kind {
    MENU_PRICE_NONE,
    MENU_PRICE_UPGRADE,
    MENU_PRICE_INCITE,
    MENU_PRICE_BRIBE_UNIT,
    MENU_PRICE_BRIBE_STACK
};

typedef struct {
    action_id ids[2];
    const char *text;
    enum menu_confirm_kind confirm;
    enum menu_price_kind price;
    MenuOpens opens; // MENU_OPENS_NOTHING where it is left out
} MenuActionSpec;

// Ordered as the menu should appear. Variant slots (*_ESC, *_STAY) share one
// entry so only the first enabled variant produces a row.
static const MenuActionSpec s_menu_actions[] = {
    { { ACTION_FOUND_CITY, ACTION_NONE }, "Found City", MENU_CF_NONE, MENU_PRICE_NONE },
    { { ACTION_JOIN_CITY, ACTION_NONE }, "Join City", MENU_CF_NONE, MENU_PRICE_NONE },
    { { ACTION_HELP_WONDER, ACTION_NONE }, "Help Wonder", MENU_CF_NONE, MENU_PRICE_NONE },
    { { ACTION_MARKETPLACE, ACTION_NONE }, "Enter Marketplace", MENU_CF_NONE, MENU_PRICE_NONE },
    { { ACTION_TRADE_ROUTE, ACTION_NONE }, "Establish Trade Route", MENU_CF_NONE, MENU_PRICE_NONE },
    { { ACTION_ESTABLISH_EMBASSY, ACTION_ESTABLISH_EMBASSY_STAY }, "Establish Embassy", MENU_CF_CONSUMED, MENU_PRICE_NONE },
    { { ACTION_SPY_SABOTAGE_CITY, ACTION_SPY_SABOTAGE_CITY_ESC }, "Sabotage City", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_SPY_SABOTAGE_CITY_PRODUCTION, ACTION_SPY_SABOTAGE_CITY_PRODUCTION_ESC }, "Sabotage Production", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_SPY_TARGETED_SABOTAGE_CITY, ACTION_SPY_TARGETED_SABOTAGE_CITY_ESC }, "Sabotage Building...", MENU_CF_NONE, MENU_PRICE_NONE, MENU_OPENS_LIST },
    { { ACTION_SPY_STEAL_TECH, ACTION_SPY_STEAL_TECH_ESC }, "Steal Tech", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_SPY_TARGETED_STEAL_TECH, ACTION_SPY_TARGETED_STEAL_TECH_ESC }, "Steal Chosen Tech...", MENU_CF_NONE, MENU_PRICE_NONE, MENU_OPENS_LIST },
    { { ACTION_SPY_INCITE_CITY, ACTION_SPY_INCITE_CITY_ESC }, "Incite City", MENU_CF_YES, MENU_PRICE_INCITE },
    { { ACTION_SPY_POISON, ACTION_SPY_POISON_ESC }, "Poison City", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_SPY_BRIBE_UNIT, ACTION_NONE }, "Bribe Unit", MENU_CF_YES, MENU_PRICE_BRIBE_UNIT },
    { { ACTION_SPY_BRIBE_STACK, ACTION_NONE }, "Bribe Stack", MENU_CF_YES, MENU_PRICE_BRIBE_STACK },
    { { ACTION_SPY_SABOTAGE_UNIT, ACTION_SPY_SABOTAGE_UNIT_ESC }, "Sabotage Unit", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_SPY_ATTACK, ACTION_NONE }, "Eliminate Spy", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_NUKE, ACTION_NONE }, "Explode Nuclear", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_NUKE_CITY, ACTION_NONE }, "Nuke City", MENU_CF_YES, MENU_PRICE_NONE },
    { { ACTION_NUKE_UNITS, ACTION_NONE }, "Nuke Units", MENU_CF_YES, MENU_PRICE_NONE },
};

static const MenuActionSpec s_menu_late_actions[] = {
    { { ACTION_UPGRADE_UNIT, ACTION_NONE }, "Upgrade Unit", MENU_CF_NONE, MENU_PRICE_UPGRADE },
    { { ACTION_HOME_CITY, ACTION_NONE }, "Set Home City", MENU_CF_NONE, MENU_PRICE_NONE },
};

// Last, because X twice does the first row: this one costs the unit.
static const MenuActionSpec s_menu_last_actions[] = {
    { { ACTION_DISBAND_UNIT_RECOVER, ACTION_NONE }, "Disband for Shields", MENU_CF_YES, MENU_PRICE_NONE },
};

static const struct {
    action_id ids[2];
    const char *text;
} s_menu_terrain_actions[] = {
    { { ACTION_CULTIVATE, ACTION_CULTIVATE2 }, "Cultivate" },
    { { ACTION_PLANT, ACTION_PLANT2 }, "Plant" },
    { { ACTION_TRANSFORM_TERRAIN, ACTION_TRANSFORM_TERRAIN2 }, "Transform" },
};

static bool menu_has_text(const UnitMenuItem *out, int n, const char *text)
{
    for (int i = 0; i < n; i++) {
        if (strcmp(out[i].text, text) == 0) {
            return true;
        }
    }
    return false;
}

static void menu_push(UnitMenuItem *out, int *n, int limit,
                      int command, int target, int sub_target, int x, int y,
                      const char *text, const char *note, bool confirm)
{
    if (*n >= limit || !text || !text[0] || menu_has_text(out, *n, text)) {
        return;
    }
    UnitMenuItem *item = &out[*n];
    memset(item, 0, sizeof(*item));
    item->command = command;
    item->target = target;
    item->sub_target = sub_target;
    item->x = x;
    item->y = y;
    fc_strlcpy(item->text, text, sizeof(item->text));
    // Keep menu labels within the 30-character UI limit.
    if (strlen(item->text) > 30) {
        item->text[30] = '\0';
    }
    if (note && note[0]) {
        fc_strlcpy(item->note, note, sizeof(item->note));
    }
    item->confirm = confirm;
    (*n)++;
}

static void menu_format_price(struct player *pov, struct unit *punit,
                              struct city *tcity, struct unit *tunit,
                              struct tile *ptile, action_id act_id,
                              enum menu_price_kind kind, char *buf, size_t bufsz)
{
    buf[0] = '\0';
    switch (kind) {
    case MENU_PRICE_UPGRADE:
        if (tcity && is_action_enabled_unit_on_city(&(wld.map), act_id, punit, tcity)) {
            const struct unit_type *to = can_upgrade_unittype(pov, unit_type_get(punit));
            if (to) {
                int cost = unit_upgrade_price(pov, unit_type_get(punit), to);
                fc_snprintf(buf, bufsz, "%d gold", cost);
            }
        }
        break;
    case MENU_PRICE_INCITE:
        if (tcity && player_can_see_city_externals(pov, tcity)
            && is_action_enabled_unit_on_city(&(wld.map), act_id, punit, tcity)) {
            int cost = city_incite_cost(pov, tcity);
            if (cost < INCITE_IMPOSSIBLE_COST) {
                fc_snprintf(buf, bufsz, "%d gold", cost);
            }
        }
        break;
    case MENU_PRICE_BRIBE_UNIT:
        if (tunit && can_player_see_unit(pov, tunit)
            && is_action_enabled_unit_on_unit(&(wld.map), act_id, punit, tunit)) {
            int cost = unit_bribe_cost(tunit, pov, punit);
            fc_snprintf(buf, bufsz, "%d gold", cost);
        }
        break;
    case MENU_PRICE_BRIBE_STACK:
        if (ptile && can_player_see_tile(pov, ptile)
            && is_action_enabled_unit_on_stack(&(wld.map), act_id, punit, ptile)) {
            int cost = stack_bribe_cost(ptile, pov, punit);
            fc_snprintf(buf, bufsz, "%d gold", cost);
        }
        break;
    case MENU_PRICE_NONE:
        break;
    }
}

static int menu_target_for_action(const struct action *paction,
                                  int unit_id, struct city *tcity,
                                  struct unit *tunit, struct tile *ptile)
{
    switch (action_get_target_kind(paction)) {
    case ATK_CITY:
        return tcity ? tcity->id : -1;
    case ATK_UNIT:
        return tunit ? tunit->id : -1;
    case ATK_STACK:
    case ATK_TILE:
    case ATK_EXTRAS:
        return ptile ? tile_index(ptile) : -1;
    case ATK_SELF:
        return unit_id;
    case ATK_COUNT:
        return -1;
    }
    return -1;
}

// The buildings the Spy can choose from. The engine tells a player with a Spy
// next to the city about all of them, also the hidden ones.
static int targets_buildings(const struct action *paction, struct city *tcity,
                             int x, int y, UnitMenuItem *out, int max)
{
    int n = 0;
    city_built_iterate(tcity, pimprove) {
        if (pimprove->sabotage > 0) {
            menu_push(out, &n, max, paction->id, tcity->id, improvement_number(pimprove),
                      x, y, improvement_rule_name(pimprove), "", true);
        }
    } city_built_iterate_end;
    return n;
}

// Only with an embassy: without one the player doesn't know what they have.
static int targets_techs(struct player *pov, const struct action *paction, struct city *tcity,
                         int x, int y, UnitMenuItem *out, int max)
{
    struct player *victim = city_owner(tcity);
    if (!player_has_embassy(pov, victim) && !players_on_same_team(pov, victim)) {
        return 0;
    }
    const struct research *ours = research_get(pov), *theirs = research_get(victim);
    int n = 0;
    advance_iterate(padvance) {
        Tech_type_id tech = advance_number(padvance);
        if (research_invention_state(theirs, tech) == TECH_KNOWN
            && research_invention_state(ours, tech) != TECH_KNOWN
            && research_invention_gettable(ours, tech, game.info.tech_steal_allow_holes)) {
            menu_push(out, &n, max, paction->id, tcity->id, tech, x, y,
                      advance_rule_name(padvance), "", true);
        }
    } advance_iterate_end;
    return n;
}

static bool can_airlift_from_here(struct player *pov, const struct unit *punit)
{
    switch (test_unit_can_airlift_to(&(wld.map), pov, punit, NULL)) {
    case AR_OK:
    case AR_OK_SRC_UNKNOWN:
    case AR_OK_DST_UNKNOWN:
        return true;
    default:
        return false;
    }
}

static bool can_airlift_to(struct player *pov, struct unit *punit, struct city *pcity)
{
    return pcity != tile_city(unit_tile(punit))
           && action_prob_possible(action_prob_vs_city(&(wld.map), punit, ACTION_AIRLIFT, pcity));
}

static bool airlift_has_target(struct player *pov, struct unit *punit)
{
    if (!can_airlift_from_here(pov, punit)) {
        return false;
    }
    players_iterate(pplayer) {
        if (pplayer == pov || pplayers_allied(pov, pplayer)) {
            city_list_iterate(pplayer->cities, pcity) {
                if (can_airlift_to(pov, punit, pcity)) {
                    return true;
                }
            } city_list_iterate_end;
        }
    } players_iterate_end;
    return false;
}

static int targets_cities(struct player *pov, struct unit *punit, UnitMenuItem *out, int max)
{
    if (!can_airlift_from_here(pov, punit)) {
        return 0;
    }
    int n = 0;
    int dist[MAX_UNIT_TARGETS];
    if (max > MAX_UNIT_TARGETS) max = MAX_UNIT_TARGETS;
    players_iterate(pplayer) {
        if (pplayer != pov && !pplayers_allied(pov, pplayer)) {
            continue;
        }
        city_list_iterate(pplayer->cities, pcity) {
            if (!can_airlift_to(pov, punit, pcity)) {
                continue;
            }
            // Insertion sort. A full list loses its farthest city.
            int d = real_map_distance(unit_tile(punit), city_tile(pcity));
            int at = n < max ? n : max;
            while (at > 0 && dist[at - 1] > d) at--;
            if (at >= max) {
                continue;
            }
            int last = n < max ? n : max - 1;
            memmove(&out[at + 1], &out[at], (size_t)(last - at) * sizeof(out[0]));
            memmove(&dist[at + 1], &dist[at], (size_t)(last - at) * sizeof(dist[0]));
            if (n < max) n++;
            dist[at] = d;
            int x, y, none = 0;
            index_to_native_pos(&x, &y, tile_index(city_tile(pcity)));
            char note[sizeof(out[0].note)];
            fc_snprintf(note, sizeof(note), "%d tile%s", d, d == 1 ? "" : "s");
            menu_push(&out[at], &none, 1, ACTION_AIRLIFT, pcity->id, -1, x, y,
                      city_name_get(pcity), note, false);
        } city_list_iterate_end;
    } players_iterate_end;
    return n;
}

int get_unit_menu_targets(int unit_id, const UnitMenuItem *row, UnitMenuItem *out, int max)
{
    struct player *pov = get_pov_player();
    struct unit *punit = game_unit_by_number(unit_id);
    if (map_is_empty() || !row || !out || max <= 0 || row->opens != MENU_OPENS_LIST
        || !pov || !punit || unit_owner(punit) != pov
        || row->command < 0 || row->command >= ACTION_COUNT || !action_id_exists(row->command)) {
        return 0;
    }
    const struct action *paction = action_by_number(row->command);
    if (paction->result == ACTRES_AIRLIFT) {
        return targets_cities(pov, punit, out, max);
    }
    struct city *tcity = game_city_by_number(row->target);
    if (!tcity || !action_prob_possible(action_prob_vs_city(&(wld.map), punit,
                                                            paction->id, tcity))) {
        return 0;
    }
    switch (paction->result) {
    case ACTRES_SPY_TARGETED_SABOTAGE_CITY:
        return targets_buildings(paction, tcity, row->x, row->y, out, max);
    case ACTRES_SPY_TARGETED_STEAL_TECH:
        return targets_techs(pov, paction, tcity, row->x, row->y, out, max);
    default:
        return 0;
    }
}

// The first one that is possible counts. Which ones a ruleset uses differs.
static const action_id s_paradrop_ids[] = {
    ACTION_PARADROP_ENTER, ACTION_PARADROP_ENTER_CONQUER, ACTION_PARADROP,
    ACTION_PARADROP_CONQUER, ACTION_PARADROP_FRIGHTEN, ACTION_PARADROP_FRIGHTEN_CONQUER
};

static bool can_paradrop_from_here(const struct unit *punit)
{
    if (unit_type_get(punit)->paratroopers_range <= 0) {
        return false;
    }
    for (int i = 0; i < ARRAY_SIZE(s_paradrop_ids); i++) {
        if (action_maybe_possible_actor_unit(&(wld.map), s_paradrop_ids[i], punit)) {
            return true;
        }
    }
    return false;
}

// Under fog of war the engine checks the terrain that the player remembers, and
// refuses only after the choice. Say it before.
static bool known_terrain_holds_unit(struct player *pov, const struct unit *punit,
                                     const struct tile *ptile)
{
    const struct player_tile *plrtile = map_get_player_tile(ptile, pov);
    if (plrtile->site) {
        return true;
    }
    bv_extras extras;
    dbv_to_bv(extras.vec, &(plrtile->extras));
    return is_native_to_class(unit_class_get(punit), plrtile->terrain, &extras);
}

bool get_paradrop_row(int unit_id, int x, int y, UnitMenuItem *out, char *why, size_t whysz)
{
    struct player *pov = get_pov_player();
    struct unit *punit = game_unit_by_number(unit_id);
    struct tile *ptile = map_is_empty() ? NULL : port_native_tile(x, y);
    why[0] = '\0';
    if (!pov || !punit || unit_owner(punit) != pov || !ptile || !can_paradrop_from_here(punit)) {
        fc_strlcpy(why, "Can't paradrop now", whysz);
        return false;
    }
    int range = unit_type_get(punit)->paratroopers_range;
    int dist = real_map_distance(unit_tile(punit), ptile);
    if (dist == 0) {
        fc_strlcpy(why, "The unit is already there", whysz);
        return false;
    }
    if (dist > range) {
        fc_snprintf(why, whysz, "Too far: %d tiles, at most %d", dist, range);
        return false;
    }
    if (tile_get_known(ptile, pov) == TILE_UNKNOWN) {
        fc_strlcpy(why, "That tile is not explored", whysz);
        return false;
    }
    bool seen = can_player_see_tile(pov, ptile);
    if (seen ? !can_unit_exist_at_tile(&(wld.map), punit, ptile)
             : !known_terrain_holds_unit(pov, punit, ptile)) {
        fc_strlcpy(why, "The unit can't land there", whysz);
        return false;
    }
    if (seen) {
        unit_list_iterate(ptile->units, other) {
            if (can_player_see_unit(pov, other) && !pplayers_allied(pov, unit_owner(other))) {
                fc_strlcpy(why, "Units of others are there", whysz);
                return false;
            }
        } unit_list_iterate_end;
    }
    for (int i = 0; i < ARRAY_SIZE(s_paradrop_ids); i++) {
        const struct action *paction = action_by_number(s_paradrop_ids[i]);
        if (!action_prob_possible(action_prob_unit_vs_tgt(&(wld.map), paction, punit,
                                                          tile_city(ptile), NULL, ptile, NULL))) {
            continue;
        }
        int n = 0;
        menu_push(out, &n, 1, paction->id, tile_index(ptile), -1, x, y, "Paradrop here",
                  seen ? "" : "You can't see that tile", !seen);
        return n == 1;
    }
    fc_strlcpy(why, "Can't paradrop there", whysz);
    return false;
}

static void menu_add_action_specs(struct player *pov, struct unit *punit,
                                  struct city *tcity, struct unit *tunit,
                                  struct tile *ptile, int x, int y,
                                  const MenuActionSpec *specs, int count,
                                  UnitMenuItem *out, int *n, int limit)
{
    for (int i = 0; i < count && *n < limit; i++) {
        for (int v = 0; v < 2; v++) {
            action_id act_id = specs[i].ids[v];
            if (act_id == ACTION_NONE || !action_id_exists(act_id)) {
                continue;
            }
            const struct action *paction = action_by_number(act_id);
            // Freeciv asserts in actres_possible() if TRADE_ROUTE/MARKETPLACE
            // is queried for a unit without a home city.
            if ((paction->result == ACTRES_TRADE_ROUTE
                 || paction->result == ACTRES_MARKETPLACE)
                && !unit_home(punit)) {
                continue;
            }
            int target = menu_target_for_action(paction, punit->id, tcity, tunit, ptile);
            if (target < 0) {
                continue;
            }
            struct act_prob prob = action_prob_unit_vs_tgt(&(wld.map), paction, punit,
                                                           tcity, tunit, ptile, NULL);
            if (!action_prob_possible(prob)) {
                continue;
            }
            bool confirm = (specs[i].confirm == MENU_CF_YES)
                           || (specs[i].confirm == MENU_CF_CONSUMED
                               && utype_is_consumed_by_action(paction, unit_type_get(punit)));
            char note[sizeof(out[0].note)];
            menu_format_price(pov, punit, tcity, tunit, ptile, act_id,
                              specs[i].price, note, sizeof(note));
            int before = *n;
            menu_push(out, n, limit, (int)act_id, target, -1, x, y,
                      specs[i].text, note, confirm);
            if (*n > before && specs[i].opens == MENU_OPENS_LIST) {
                out[before].opens = MENU_OPENS_LIST;
                UnitMenuItem first;
                if (get_unit_menu_targets(punit->id, &out[before], &first, 1) == 0) {
                    *n = before; // nothing to choose from
                }
            }
            break;
        }
    }
}

static void menu_add_extra_actions(struct unit *punit, struct city *tcity,
                                   struct unit *tunit, struct tile *ptile,
                                   int x, int y, const action_id ids[2],
                                   enum extra_cause cause,
                                   enum extra_rmcause rmcause,
                                   bool must_exist, const char *verb,
                                   bool confirm,
                                   UnitMenuItem *out, int *n, int limit)
{
    extra_type_iterate(pextra) {
        if (*n >= limit) {
            break;
        }
        bool match = must_exist
                     ? (tile_has_extra(ptile, pextra)
                        && (rmcause == ERM_NONE || is_extra_removed_by(pextra, rmcause)))
                     : is_extra_caused_by(pextra, cause);
        if (!match) {
            continue;
        }
        for (int v = 0; v < 2; v++) {
            action_id act_id = ids[v];
            if (act_id == ACTION_NONE || !action_id_exists(act_id)) {
                continue;
            }
            const struct action *paction = action_by_number(act_id);
            struct act_prob prob = action_prob_unit_vs_tgt(&(wld.map), paction, punit,
                                                           tcity, tunit, ptile, pextra);
            if (!action_prob_possible(prob)) {
                continue;
            }
            char text[sizeof(out[0].text)];
            fc_snprintf(text, sizeof(text), "%s %s", verb, extra_rule_name(pextra));
            menu_push(out, n, limit, (int)act_id, tile_index(ptile),
                      extra_index(pextra), x, y, text, "", confirm);
            break;
        }
    } extra_type_iterate_end;
}

static bool menu_is_action_enabled(struct player *pov, struct unit *punit,
                                   const struct action *paction,
                                   struct city *tcity, struct unit *tunit,
                                   struct tile *ttile, struct extra_type *textra)
{
    const struct civ_map *nmap = &(wld.map);
    switch (action_get_target_kind(paction)) {
    case ATK_CITY:
        return tcity && is_action_enabled_unit_on_city(nmap, paction->id, punit, tcity);
    case ATK_UNIT:
        return tunit && is_action_enabled_unit_on_unit(nmap, paction->id, punit, tunit);
    case ATK_STACK:
        return ttile && is_action_enabled_unit_on_stack(nmap, paction->id, punit, ttile);
    case ATK_TILE:
        return ttile && is_action_enabled_unit_on_tile(nmap, paction->id, punit, ttile, textra);
    case ATK_EXTRAS:
        return ttile && is_action_enabled_unit_on_extras(nmap, paction->id, punit, ttile, textra);
    case ATK_SELF:
        return is_action_enabled_unit_on_self(nmap, paction->id, punit);
    case ATK_COUNT:
        return false;
    }
    return false;
}

static void menu_set_result_notice(struct player *pov, action_id act_id,
                                   int unit_id, int old_city_id,
                                   int old_gold, int old_shields,
                                   const char *tgt_city_name,
                                   const char *tgt_unit_name,
                                   const char *sub_name,
                                   bool ok)
{
    const struct action *paction = action_by_number(act_id);
    struct unit *after_unit = game_unit_by_number(unit_id);
    struct city *after_city = old_city_id >= 0 ? game_city_by_number(old_city_id) : NULL;

    switch (paction->result) {
    case ACTRES_FOUND_CITY:
        if (!after_unit && after_city) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice),
                        "Founded %s", city_name_get(after_city));
        } else if (!after_unit) {
            fc_strlcpy(s_action_notice, "City founded", sizeof(s_action_notice));
        } else {
            fc_strlcpy(s_action_notice, "Can't found a city here", sizeof(s_action_notice));
        }
        break;
    case ACTRES_JOIN_CITY:
        fc_snprintf(s_action_notice, sizeof(s_action_notice),
                    ok ? "Joined %s" : "Can't join %s", tgt_city_name);
        break;
    case ACTRES_HELP_WONDER:
        if (ok && after_city) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice),
                        "+%d shields to %s", after_city->shield_stock - old_shields,
                        city_name_get(after_city));
        } else {
            fc_strlcpy(s_action_notice, ok ? "Helped build wonder" : "Can't help wonder",
                       sizeof(s_action_notice));
        }
        break;
    case ACTRES_DISBAND_UNIT_RECOVER:
        if (ok && after_city) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice),
                        "+%d shields to %s", after_city->shield_stock - old_shields,
                        city_name_get(after_city));
        } else {
            fc_strlcpy(s_action_notice, ok ? "Disbanded for shields" : "Can't disband here",
                       sizeof(s_action_notice));
        }
        break;
    case ACTRES_MARKETPLACE:
        if (ok) {
            int gain = pov->economic.gold - old_gold;
            if (gain > 0) {
                fc_snprintf(s_action_notice, sizeof(s_action_notice),
                            "Sold goods (+%d gold)", gain);
            } else {
                fc_strlcpy(s_action_notice, "Sold goods", sizeof(s_action_notice));
            }
        } else {
            fc_strlcpy(s_action_notice, "Can't enter marketplace", sizeof(s_action_notice));
        }
        break;
    case ACTRES_TRADE_ROUTE:
        if (ok) {
            int gain = pov->economic.gold - old_gold;
            if (gain > 0) {
                fc_snprintf(s_action_notice, sizeof(s_action_notice),
                            "Trade route (+%d gold)", gain);
            } else {
                fc_strlcpy(s_action_notice, "Trade route established", sizeof(s_action_notice));
            }
        } else {
            fc_strlcpy(s_action_notice, "Can't trade here", sizeof(s_action_notice));
        }
        break;
    case ACTRES_ESTABLISH_EMBASSY:
        fc_strlcpy(s_action_notice, ok ? "Embassy established" : "Can't establish embassy",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_SABOTAGE_CITY:
        fc_strlcpy(s_action_notice, ok ? "City sabotaged" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_SABOTAGE_CITY_PRODUCTION:
        fc_strlcpy(s_action_notice, ok ? "Production sabotaged" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_STEAL_TECH:
        fc_strlcpy(s_action_notice, ok ? "Technology stolen" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_TARGETED_SABOTAGE_CITY:
        if (ok) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice), "Destroyed: %s", sub_name);
        } else {
            fc_strlcpy(s_action_notice, "The mission failed", sizeof(s_action_notice));
        }
        break;
    case ACTRES_SPY_TARGETED_STEAL_TECH:
        if (ok) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice), "Stolen: %s", sub_name);
        } else {
            fc_strlcpy(s_action_notice, "The mission failed", sizeof(s_action_notice));
        }
        break;
    case ACTRES_AIRLIFT:
        fc_snprintf(s_action_notice, sizeof(s_action_notice),
                    ok ? "Airlifted to %s" : "Can't airlift to %s", tgt_city_name);
        break;
    case ACTRES_PARADROP:
    case ACTRES_PARADROP_CONQUER:
        // do_paradrop() returns TRUE even when the unit dies there.
        if (ok && !after_unit) {
            fc_strlcpy(s_action_notice, "The unit was lost at the landing",
                       sizeof(s_action_notice));
        } else {
            fc_strlcpy(s_action_notice, ok ? "The unit has landed" : "Can't land there",
                       sizeof(s_action_notice));
        }
        break;
    case ACTRES_SPY_INCITE_CITY:
        fc_strlcpy(s_action_notice, ok ? "City incited!" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_POISON:
        fc_strlcpy(s_action_notice, ok ? "City poisoned" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_BRIBE_UNIT:
        if (ok) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice),
                        "Bribed %s", tgt_unit_name);
        } else {
            fc_strlcpy(s_action_notice, "The mission failed", sizeof(s_action_notice));
        }
        break;
    case ACTRES_SPY_BRIBE_STACK:
        fc_strlcpy(s_action_notice, ok ? "Stack bribed" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_SABOTAGE_UNIT:
        fc_strlcpy(s_action_notice, ok ? "Unit sabotaged" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    case ACTRES_SPY_ATTACK:
        // spy_attack() returns TRUE even when the attacking spy dies.
        if (!after_unit) {
            fc_strlcpy(s_action_notice, "The spy was caught", sizeof(s_action_notice));
        } else {
            fc_strlcpy(s_action_notice, ok ? "Spy attack done" : "The mission failed",
                       sizeof(s_action_notice));
        }
        break;
    case ACTRES_NUKE:
    case ACTRES_NUKE_UNITS:
        fc_strlcpy(s_action_notice, ok ? "Nuclear strike!" : "Can't nuke there",
                   sizeof(s_action_notice));
        break;
    case ACTRES_ROAD:
    case ACTRES_IRRIGATE:
    case ACTRES_MINE:
    case ACTRES_BASE:
        fc_snprintf(s_action_notice, sizeof(s_action_notice),
                    ok ? "Building: %s" : "Can't build %s", sub_name);
        break;
    case ACTRES_CLEAN:
        fc_snprintf(s_action_notice, sizeof(s_action_notice),
                    ok ? "Cleaning: %s" : "Can't clean %s", sub_name);
        break;
    case ACTRES_CULTIVATE:
        fc_strlcpy(s_action_notice, ok ? "Cultivating" : "Can't cultivate here",
                   sizeof(s_action_notice));
        break;
    case ACTRES_PLANT:
        fc_strlcpy(s_action_notice, ok ? "Planting forest" : "Can't plant here",
                   sizeof(s_action_notice));
        break;
    case ACTRES_TRANSFORM_TERRAIN:
        fc_strlcpy(s_action_notice, ok ? "Transforming terrain" : "Can't transform here",
                   sizeof(s_action_notice));
        break;
    case ACTRES_PILLAGE:
        fc_snprintf(s_action_notice, sizeof(s_action_notice),
                    ok ? "Pillaging: %s" : "Can't pillage %s", sub_name);
        break;
    case ACTRES_UPGRADE_UNIT:
        if (ok && after_unit) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice),
                        "Upgraded to %s", unit_rule_name(after_unit));
        } else {
            fc_strlcpy(s_action_notice, ok ? "Unit upgraded" : "Can't upgrade unit",
                       sizeof(s_action_notice));
        }
        break;
    case ACTRES_HOME_CITY:
        if (ok) {
            fc_snprintf(s_action_notice, sizeof(s_action_notice),
                        "Home city: %s", tgt_city_name);
        } else {
            fc_strlcpy(s_action_notice, "Can't set home city", sizeof(s_action_notice));
        }
        break;
    default:
        fc_strlcpy(s_action_notice, ok ? "Done" : "The mission failed",
                   sizeof(s_action_notice));
        break;
    }
}

static void do_unit_menu(struct player *pov, int unit_id, int command,
                         int target, int sub_target)
{
    struct unit *punit = game_unit_by_number(unit_id);
    if (!punit || unit_owner(punit) != pov) {
        return;
    }

    if (command == MENU_CMD_SHIP) {
        if (!try_ship_action(pov, punit)) {
            fc_strlcpy(s_action_notice, "Can't board or leave ship",
                       sizeof(s_action_notice));
        }
        return;
    }
    if (command == MENU_CMD_AUTO_WORK) {
        handle_unit_server_side_agent_set(pov, unit_id, SSA_AUTOWORKER);
        punit = game_unit_by_number(unit_id);
        fc_strlcpy(s_action_notice,
                   (punit && punit->ssa_controller == SSA_AUTOWORKER)
                       ? "Automatic work on" : "Can't work automatically",
                   sizeof(s_action_notice));
        return;
    }
    if (command == MENU_CMD_AUTO_EXPLORE) {
        handle_unit_server_side_agent_set(pov, unit_id, SSA_AUTOEXPLORE);
        punit = game_unit_by_number(unit_id);
        // do_explore() can move onto a hut and kill the unit.
        fc_strlcpy(s_action_notice,
                   (!punit || punit->ssa_controller == SSA_AUTOEXPLORE)
                       ? "Exploring automatically" : "Can't explore automatically",
                   sizeof(s_action_notice));
        return;
    }
    if (command == MENU_CMD_AUTO_STOP) {
        if (punit->activity == ACTIVITY_EXPLORE) {
            unit_activity_handling(punit, ACTIVITY_IDLE, ACTION_NONE);
        }
        handle_unit_server_side_agent_set(pov, unit_id, SSA_NONE);
        fc_strlcpy(s_action_notice, "Automatic work stopped", sizeof(s_action_notice));
        return;
    }
    if (command == MENU_CMD_DISBAND) {
        char uname[32];
        fc_strlcpy(uname, unit_rule_name(punit), sizeof(uname));
        wipe_unit(punit, ULR_DISBANDED, NULL);
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "%s disbanded", uname);
        return;
    }

    if (command < 0 || command >= ACTION_COUNT || !action_id_exists((action_id)command)) {
        return;
    }
    action_id act_id = (action_id)command;
    const struct action *paction = action_by_number(act_id);
    struct city *tcity = NULL;
    struct unit *tunit = NULL;
    struct tile *ttile = NULL;
    struct extra_type *textra = NULL;

    switch (action_get_target_kind(paction)) {
    case ATK_CITY:
        tcity = game_city_by_number(target);
        ttile = tcity ? city_tile(tcity) : NULL;
        break;
    case ATK_UNIT:
        tunit = game_unit_by_number(target);
        ttile = tunit ? unit_tile(tunit) : NULL;
        break;
    case ATK_STACK:
    case ATK_TILE:
    case ATK_EXTRAS:
        ttile = index_to_tile(&(wld.map), target);
        tcity = ttile ? tile_city(ttile) : NULL;
        break;
    case ATK_SELF:
        ttile = unit_tile(punit);
        break;
    case ATK_COUNT:
        return;
    }
    // The number means something else for each kind. A row that opens a list has none.
    char sub_name[40] = "";
    switch (paction->sub_target_kind) {
    case ASTK_BUILDING: {
        struct impr_type *pimprove = sub_target >= 0 ? improvement_by_number(sub_target) : NULL;
        if (!pimprove || !tcity || !city_has_building(tcity, pimprove)) {
            fc_strlcpy(s_action_notice, "That building is gone", sizeof(s_action_notice));
            return;
        }
        fc_strlcpy(sub_name, improvement_rule_name(pimprove), sizeof(sub_name));
        break;
    }
    case ASTK_TECH: {
        struct advance *padvance = sub_target >= 0 ? valid_advance_by_number(sub_target) : NULL;
        if (!padvance || research_invention_state(research_get(pov), sub_target) == TECH_KNOWN) {
            fc_strlcpy(s_action_notice, "Can't steal that", sizeof(s_action_notice));
            return;
        }
        fc_strlcpy(sub_name, advance_rule_name(padvance), sizeof(sub_name));
        break;
    }
    default:
        if (sub_target >= 0 && sub_target < MAX_EXTRA_TYPES) {
            textra = extra_by_number(sub_target);
            fc_strlcpy(sub_name, extra_rule_name(textra), sizeof(sub_name));
        }
        break;
    }

    if ((paction->result == ACTRES_TRADE_ROUTE || paction->result == ACTRES_MARKETPLACE)
        && !unit_home(punit)) {
        fc_strlcpy(s_action_notice, "Can't trade here", sizeof(s_action_notice));
        return;
    }

    if (!menu_is_action_enabled(pov, punit, paction, tcity, tunit, ttile, textra)) {
        if (paction->result == ACTRES_UPGRADE_UNIT
            && unit_upgrade_test(&(wld.map), punit, FALSE) == UU_NO_MONEY) {
            fc_strlcpy(s_action_notice, "Not enough gold", sizeof(s_action_notice));
        } else if (paction->result == ACTRES_FOUND_CITY && ttile) {
            if (tile_city(ttile)) {
                fc_strlcpy(s_action_notice, "There is already a city here",
                           sizeof(s_action_notice));
            } else if (citymindist_prevents_city_on_tile(&(wld.map), ttile)) {
                fc_strlcpy(s_action_notice, "Too close to another city",
                           sizeof(s_action_notice));
            } else if (punit->moves_left <= 0) {
                fc_strlcpy(s_action_notice, "No moves left this turn",
                           sizeof(s_action_notice));
            } else {
                fc_strlcpy(s_action_notice, "Can't found a city here",
                           sizeof(s_action_notice));
            }
        } else {
            fc_strlcpy(s_action_notice, "Can't do that now", sizeof(s_action_notice));
        }
        return;
    }

    // Refuse unaffordable gold actions before waking a busy unit.
    int need_gold = 0;
    if (paction->result == ACTRES_SPY_INCITE_CITY && tcity) {
        need_gold = city_incite_cost(pov, tcity);
    } else if (paction->result == ACTRES_SPY_BRIBE_UNIT && tunit) {
        need_gold = unit_bribe_cost(tunit, pov, punit);
    } else if (paction->result == ACTRES_SPY_BRIBE_STACK && ttile) {
        need_gold = stack_bribe_cost(ttile, pov, punit);
    } else if (paction->result == ACTRES_UPGRADE_UNIT) {
        const struct unit_type *to = can_upgrade_unittype(pov, unit_type_get(punit));
        if (to) {
            need_gold = unit_upgrade_price(pov, unit_type_get(punit), to);
        }
    }
    if (need_gold > pov->economic.gold) {
        fc_strlcpy(s_action_notice, "Not enough gold", sizeof(s_action_notice));
        return;
    }

    if ((paction->result == ACTRES_TRADE_ROUTE || paction->result == ACTRES_MARKETPLACE)
        && tcity) {
        struct city *home = player_city_by_number(pov, punit->homecity);
        if (!home || !unit_current_goods(punit, home) || !can_cities_trade(home, tcity)) {
            fc_strlcpy(s_action_notice, "Can't trade here", sizeof(s_action_notice));
            return;
        }
    }

    int old_gold = pov->economic.gold;
    int old_city_id = tcity ? tcity->id : -1;
    int old_shields = tcity ? tcity->shield_stock : 0;
    char tgt_city_name[48];
    char tgt_unit_name[32];
    fc_strlcpy(tgt_city_name, tcity ? city_name_get(tcity) : "", sizeof(tgt_city_name));
    fc_strlcpy(tgt_unit_name, tunit ? unit_rule_name(tunit) : "", sizeof(tgt_unit_name));

    const char *name = "";
    if (paction->result == ACTRES_FOUND_CITY && ttile) {
        name = city_name_suggestion(pov, ttile);
    }

    // Only after all checks passed: the unit stops what it is doing, and the engine
    // no longer picks its jobs. An upgrade or a new home city changes neither.
    if (paction->result != ACTRES_UPGRADE_UNIT && paction->result != ACTRES_HOME_CITY) {
        end_automatic_mode(pov, punit);
        if (punit->activity != ACTIVITY_IDLE) {
            unit_activity_handling(punit, ACTIVITY_IDLE, ACTION_NONE);
        }
    }

    int sub_id = (sub_target >= 0) ? sub_target : 0;
    bool ok = unit_perform_action(pov, unit_id, target, sub_id, name,
                                  act_id, ACT_REQ_PLAYER);
    menu_set_result_notice(pov, act_id, unit_id, old_city_id, old_gold, old_shields,
                           tgt_city_name, tgt_unit_name, sub_name, ok);
}

// Called from server/unittools.c, see port-patches/. As Freeciv's own setting
// "unitwaittime", but only for the orders of a person: not for the AI, which moves in the
// first moment of a turn, nor for a route that goes on at the change of the turn. It is
// also not in the saved game, where it would slow down somebody who plays on alone.
int freeciv3ds_unit_rest(const struct unit *punit);
int freeciv3ds_unit_rest(const struct unit *punit)
{
    const struct player *owner = unit_owner(punit);
    if (s_unit_rest_s <= 0 || s_acting_id != player_number(owner)
        || punit->server.action_turn != game.info.turn - 1) {
        return 0;
    }
    int left = s_unit_rest_s - (int)(time(NULL) - punit->server.action_timestamp);
    if (left > 0) {
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "This unit rests for %d second%s",
                    left, left == 1 ? "" : "s");
    }
    return left;
}

// Resolve "move punit onto dst" into attack/conquer-city/capture if dst is
// occupied by someone else, falling back to a plain move otherwise. This is
// what gives moving into an enemy the standard Freeciv "bump to attack" UX
// - there is deliberately no separate attack button.
static void move_or_fight(struct player *pov, struct unit *punit, struct tile *dst)
{
    if (freeciv3ds_unit_rest(punit) > 0) {
        return; // and it stays fortified and keeps its route
    }
    // A manual D-Pad move overrides any pending goto route -
    // without this, a stale punit->goto_tile/orders list
    // would keep rendering a "ghost" target marker after the player took
    // over. free_unit_orders() (common/unit.c) is the same clear used by
    // handle_unit_orders() itself before installing a new route; it no-ops
    // if the unit has no orders.
    free_unit_orders(punit);

    struct city *tcity = tile_city(dst);
    if (tcity && city_owner(tcity) != pov) {
        static const action_id conquer_ids[] = {
            ACTION_CONQUER_CITY_SHRINK, ACTION_CONQUER_CITY_SHRINK2,
            ACTION_CONQUER_CITY_SHRINK3, ACTION_CONQUER_CITY_SHRINK4
        };
        if (try_city_actions(pov, punit, tcity, conquer_ids, ARRAY_SIZE(conquer_ids))) {
            return;
        }
    }
    if (dst->units && unit_list_size(dst->units) > 0) {
        static const action_id combat_ids[] = {
            ACTION_CAPTURE_UNITS, ACTION_ATTACK, ACTION_ATTACK2
        };
        if (try_stack_actions(pov, punit, dst, combat_ids, ARRAY_SIZE(combat_ids))) {
            return;
        }
    }
    bool foreign_city = tcity && city_owner(tcity) != pov;
    bool foreign_unit = false;
    if (dst->units) {
        unit_list_iterate(dst->units, u) {
            if (unit_owner(u) != pov && can_player_see_unit(pov, u)) {
                foreign_unit = true;
                break;
            }
        } unit_list_iterate_end;
    }
    if (foreign_city || foreign_unit) {
        int dx, dy;
        index_to_native_pos(&dx, &dy, tile_index(dst));
        UnitMenuItem probe[MAX_UNIT_MENU];
        int n = get_unit_menu(punit->id, dx, dy, probe, MAX_UNIT_MENU);
        // Do not hijack a plain move into an allied city just for Disband Unit Recover.
        if (n > 0 && !(n == 1 && probe[0].command == ACTION_DISBAND_UNIT_RECOVER)) {
            PersonNotes *notes = &s_notes[s_notes_of];
            notes->menu_req = true;
            notes->menu_unit = punit->id;
            notes->menu_x = dx;
            notes->menu_y = dy;
            return;
        }
    }
    if (punit->moves_left <= 0) {
        // It keeps what it is doing: a press that can't move it must not stop a job.
        fc_strlcpy(s_action_notice, "No moves left this turn", sizeof(s_action_notice));
        return;
    }
    end_automatic_mode(pov, punit);
    // The engine only moves idle units, and refuses the others without a message.
    // So wake a fortified, sentried or working one first, as handle_unit_orders()
    // does for a goto.
    if (punit->activity != ACTIVITY_IDLE) {
        unit_activity_handling(punit, ACTIVITY_IDLE, ACTION_NONE);
    }
    // Same validated path handle_unit_orders()/ORDER_MOVE uses server-side
    // (server/unittools.c) - movement points, terrain, ZOC etc are all
    // checked inside. move_do_not_act=TRUE: a plain move, no action menu -
    // safe here since the enabler-controlled cases above were already tried.
    int unit_id = punit->id;
    struct tile *src = unit_tile(punit);
    if (!unit_move_handling(punit, dst, TRUE) && game_unit_by_number(unit_id)
        && unit_tile(punit) == src && !explain_refusal(pov, punit, dst)) {
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "The %s can't go there",
                    unit_rule_name(punit));
    }
}

// UNIT_ACTION_FORTIFY_SENTRY: Fortify if not already fortified/fortifying,
// else Sentry. unit_activity_handling() silently no-ops if the activity
// isn't valid for this unit. Ships, passengers at sea and Workers can't
// fortify, so they go on sentry at once.
static void do_fortify_sentry(struct player *pov, struct unit *punit)
{
    end_automatic_mode(pov, punit);
    if (punit->activity == ACTIVITY_FORTIFIED || punit->activity == ACTIVITY_FORTIFYING) {
        unit_activity_handling(punit, ACTIVITY_SENTRY, ACTION_NONE);
    } else {
        unit_activity_handling(punit, ACTIVITY_FORTIFYING, activity_default_action(ACTIVITY_FORTIFYING));
        if (punit->activity != ACTIVITY_FORTIFYING) {
            unit_activity_handling(punit, ACTIVITY_SENTRY, ACTION_NONE);
        }
    }
}

// UNIT_ACTION_CONTEXT: Found City for a Settler, else Build Road/Irrigate/
// Mine (first available extra) for a Worker. Getting on or off a ship comes
// before these in a city or at sea, and after them elsewhere.
static void do_context_action(struct player *pov, struct unit *punit)
{
    struct tile *ptile = unit_tile(punit);

    bool founder = unit_can_do_action(punit, ACTION_FOUND_CITY);
    bool in_port = tile_city(ptile) || is_ocean_tile(ptile);
    // In a city or at sea there is no city to found, and a job can wait.
    if (in_port && try_ship_action(pov, punit)) {
        return;
    }

    if (founder) {
        int unit_id = punit->id;
        unit_do_action(pov, punit->id, tile_index(ptile), 0,
                       city_name_suggestion(pov, ptile), ACTION_FOUND_CITY);
        // Founding uses up the unit. Freeciv refuses without saying why.
        if (game_unit_by_number(unit_id)) {
            const char *why = "Can't found a city here";
            if (tile_city(ptile)) {
                why = "There is already a city here";
            } else if (citymindist_prevents_city_on_tile(&(wld.map), ptile)) {
                why = "Too close to another city";
            } else if (punit->moves_left <= 0) {
                why = "No moves left this turn";
            }
            fc_strlcpy(s_action_notice, why, sizeof(s_action_notice));
        }
        return;
    }

    static const enum extra_cause causes[] = { EC_ROAD, EC_IRRIGATION, EC_MINE };
    static const enum unit_activity activities[] = { ACTIVITY_GEN_ROAD, ACTIVITY_IRRIGATE, ACTIVITY_MINE };
    for (int i = 0; i < ARRAY_SIZE(causes); i++) {
        struct extra_type *target = next_extra_for_tile(ptile, causes[i], pov, punit);
        if (target) {
            unit_activity_handling_targeted(punit, activities[i], &target,
                                            activity_default_action(activities[i]));
            // next_extra_for_tile() also offers extras this unit can't build.
            if (punit->activity == activities[i]) {
                fc_snprintf(s_action_notice, sizeof(s_action_notice),
                            "Building: %s", extra_rule_name(target));
                return;
            }
        }
    }
    if (!in_port && try_ship_action(pov, punit)) {
        return;
    }
    bool room;
    const struct unit *full = unit_transported(punit)
                              ? NULL : full_ship(pov, punit, ptile, &room);
    if (full) {
        say_full(full);
        return;
    }
    fc_snprintf(s_action_notice, sizeof(s_action_notice), "%s: nothing to do here",
                unit_rule_name(punit));
}

bool freeciv_take_action_notice(char *buf, size_t bufsz)
{
    if (s_action_notice[0] == '\0') {
        return false;
    }
    fc_strlcpy(buf, s_action_notice, bufsz);
    s_action_notice[0] = '\0';
    return true;
}

// Short name of a diplstate for the notice, in lower case.
static const char *diplstate_word(enum diplstate_type type)
{
    switch (type) {
    case DS_ARMISTICE:  return "armistice";
    case DS_WAR:        return "war";
    case DS_CEASEFIRE:  return "ceasefire";
    case DS_PEACE:      return "peace";
    case DS_ALLIANCE:   return "alliance";
    case DS_NO_CONTACT: return "no contact";
    case DS_TEAM:       return "team";
    default:            return "?";
    }
}

// Check clause requirements without side effects, matching add_clause().
static bool treaty_clause_reqs_ok(const struct player *pfrom,
                                  const struct player *pto,
                                  enum clause_type type)
{
    if (!clause_enabled(type)) {
        return false;
    }
    struct clause_info *info = clause_info_get(type);
    const struct req_context from_ctxt = { .player = pfrom };
    const struct req_context to_ctxt = { .player = pto };
    if (!are_reqs_active(&from_ctxt, &to_ctxt, &info->giver_reqs, RPT_POSSIBLE)) {
        return false;
    }
    if (!are_reqs_active(&to_ctxt, &from_ctxt, &info->receiver_reqs, RPT_POSSIBLE)) {
        return false;
    }
    if (!are_reqs_active(&from_ctxt, &to_ctxt, &info->either_reqs, RPT_POSSIBLE)
        && !are_reqs_active(&to_ctxt, &from_ctxt, &info->either_reqs, RPT_POSSIBLE)) {
        return false;
    }
    return true;
}

static bool treaty_has_clause(const struct treaty *ptreaty,
                              const struct player *pfrom,
                              enum clause_type type,
                              int value,
                              bool match_value)
{
    clause_list_iterate(ptreaty->clauses, pclause) {
        if (pclause->type != type) {
            continue;
        }
        if (is_pact_clause(type)) {
            return true;
        }
        if (pclause->from == pfrom && (!match_value || pclause->value == value)) {
            return true;
        }
    } clause_list_iterate_end;
    return false;
}

// The screen shows DIPLO_MAX_CLAUSES clauses. One more would be agreed to unseen.
static bool treaty_is_full(const struct treaty *ptreaty)
{
    return clause_list_size(ptreaty->clauses) >= DIPLO_MAX_CLAUSES;
}

static bool treaty_pact_legal(const struct player *pov,
                              const struct player *other,
                              const struct treaty *ptreaty,
                              enum clause_type type)
{
    enum diplstate_type ds = player_diplstate_get(pov, other)->type;
    enum diplstate_type target;
    switch (type) {
    case CLAUSE_CEASEFIRE: target = DS_CEASEFIRE; break;
    case CLAUSE_PEACE:     target = DS_PEACE;     break;
    case CLAUSE_ALLIANCE:  target = DS_ALLIANCE;  break;
    default: return false;
    }
    if (ds == DS_TEAM) {
        return false;
    }
    if ((ds == DS_PEACE && type == CLAUSE_PEACE)
        || (ds == DS_ARMISTICE && type == CLAUSE_PEACE)
        || (ds == DS_ALLIANCE && type == CLAUSE_ALLIANCE)
        || (ds == DS_CEASEFIRE && type == CLAUSE_CEASEFIRE)) {
        return false;
    }
    if (pplayer_can_make_treaty(pov, other, target) != DIPL_OK) {
        return false;
    }
    if (!treaty_clause_reqs_ok(pov, other, type)) {
        return false;
    }
    if (treaty_has_clause(ptreaty, pov, type, 0, false)) {
        return false;
    }
    return true;
}

static void do_diplomacy_add_clause(struct player *pov, int counterpart,
                                    ClauseGiver giver, enum clause_type type, int value)
{
    struct player *other = player_by_number(counterpart);
    if (!other || other == pov) {
        return;
    }
    struct treaty *ptreaty = find_treaty(pov, other);
    if (!ptreaty) {
        return;
    }
    struct player *pfrom = (giver == CLAUSE_FROM_OTHER) ? other : pov;
    struct player *pto = (pfrom == pov) ? other : pov;

    if (!clause_type_is_valid(type) || !treaty_clause_reqs_ok(pfrom, pto, type)
        || treaty_is_full(ptreaty)) {
        return;
    }
    if (is_pact_clause(type)) {
        if (!treaty_pact_legal(pov, other, ptreaty, type)) {
            return;
        }
        pfrom = pov;
    } else if (type == CLAUSE_GOLD) {
        if (value <= 0 || value > pfrom->economic.gold) {
            return;
        }
    } else if (type == CLAUSE_EMBASSY) {
        if (player_has_real_embassy(pto, pfrom)) {
            return;
        }
    } else if (type == CLAUSE_VISION) {
        if (gives_shared_vision(pfrom, pto)) {
            return;
        }
    } else if (type == CLAUSE_ADVANCE) {
        if (!valid_advance_by_number(value) || value == A_NONE) {
            return;
        }
        if (research_invention_state(research_get(pfrom), value) != TECH_KNOWN
            || research_invention_state(research_get(pto), value) == TECH_KNOWN
            || !research_invention_gettable(research_get(pto), value,
                                            game.info.tech_trade_allow_holes)) {
            return;
        }
    } else if (type != CLAUSE_MAP && type != CLAUSE_SEAMAP) {
        return;
    }
    handle_diplomacy_create_clause_req(pov, counterpart, player_number(pfrom), type, value);
}

static void do_diplomacy_remove_clause(struct player *pov, int counterpart,
                                       ClauseGiver giver, enum clause_type type, int value)
{
    struct player *other = player_by_number(counterpart);
    if (!other || other == pov) {
        return;
    }
    struct treaty *ptreaty = find_treaty(pov, other);
    if (!ptreaty) {
        return;
    }
    if (giver == CLAUSE_FROM_BOTH || is_pact_clause(type)) {
        // A pact proposed by the AI has pclause->from == other, so match by type.
        struct player *from = NULL;
        clause_list_iterate(ptreaty->clauses, pclause) {
            if (pclause->type == type) {
                from = pclause->from;
                break;
            }
        } clause_list_iterate_end;
        if (!from) {
            return;
        }
        handle_diplomacy_remove_clause_req(pov, counterpart, player_number(from), type, value);
        return;
    }
    int from_id = (giver == CLAUSE_FROM_OTHER) ? counterpart : player_number(pov);
    handle_diplomacy_remove_clause_req(pov, counterpart, from_id, type, value);
}

// One step down from the current state with counterpart. The engine checks
// everything (senate, team, contact) and handle_diplomacy_cancel_pact() closes
// an open meeting. This only reads the result for the notice. The clause is
// ignored for a treaty, so pass the one the engine passes for alliances.
static void do_diplomacy_cancel_pact(struct player *pov, int counterpart)
{
    struct player *other = player_by_number(counterpart);
    if (!other || other == pov) {
        return;
    }
    enum diplstate_type before = player_diplstate_get(pov, other)->type;
    handle_diplomacy_cancel_pact(pov, counterpart, CLAUSE_ALLIANCE);
    enum diplstate_type after = player_diplstate_get(pov, other)->type;

    // The notice is 40 bytes with the NUL, so snprintf cuts the name at the end.
    const char *name = player_name(other);
    if (after == DS_WAR && before != DS_WAR) {
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "You are at war with %s", name);
    } else if (after != before) {
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "Now %s with %s",
                    diplstate_word(after), name);
    } else if (before == DS_WAR) {
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "Already at war with %s", name);
    } else if (before == DS_NO_CONTACT) {
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "No contact with %s", name);
    } else if (pplayer_can_cancel_treaty(pov, other) == DIPL_SENATE_BLOCKING) {
        fc_strlcpy(s_action_notice, "The senate blocks this", sizeof(s_action_notice));
    } else {
        fc_snprintf(s_action_notice, sizeof(s_action_notice), "Cannot end this with %s", name);
    }
}

int get_unit_menu(int unit_id, int x, int y, UnitMenuItem *out, int max)
{
    if (map_is_empty() || !out || max <= 0 || unit_id < 0) {
        return 0;
    }
    struct player *pov = get_pov_player();
    struct unit *punit = game_unit_by_number(unit_id);
    struct tile *ptile = port_native_tile(x, y);
    if (!pov || !punit || unit_owner(punit) != pov || !ptile
        || tile_get_known(ptile, pov) == TILE_UNKNOWN) {
        return 0;
    }

    bool same_tile = (unit_tile(punit) == ptile);
    // Reserve the last slot for Disband on the unit's own tile.
    int limit = same_tile ? (max - 1) : max;
    int n = 0;

    struct city *tcity = tile_city(ptile);
    struct unit *tunit = NULL;
    if (ptile->units) {
        unit_list_iterate(ptile->units, u) {
            if (unit_owner(u) != pov && can_player_see_unit(pov, u)) {
                tunit = u;
                break;
            }
        } unit_list_iterate_end;
    }

    menu_add_action_specs(pov, punit, tcity, tunit, ptile, x, y,
                          s_menu_actions, ARRAY_SIZE(s_menu_actions),
                          out, &n, limit);

    if (same_tile) {
        if (airlift_has_target(pov, punit)) {
            int row = n;
            menu_push(out, &n, limit, ACTION_AIRLIFT, -1, -1, x, y, "Airlift to...", "", false);
            if (n > row) out[row].opens = MENU_OPENS_LIST;
        }
        if (can_paradrop_from_here(punit)) {
            char note[sizeof(out[0].note)];
            fc_snprintf(note, sizeof(note), "up to %d tiles",
                        unit_type_get(punit)->paratroopers_range);
            int row = n;
            menu_push(out, &n, limit, ACTION_PARADROP_ENTER, -1, -1, x, y, "Paradrop...",
                      note, false);
            if (n > row) out[row].opens = MENU_OPENS_MAP;
        }
        action_id ship_act;
        const char *label;
        struct unit *ptrans = ship_action_target(punit, &ship_act, &label, NULL);
        if (ptrans) {
            char text[sizeof(out[0].text)];
            fc_snprintf(text, sizeof(text), label, unit_rule_name(ptrans));
            menu_push(out, &n, limit, MENU_CMD_SHIP, ptrans->id, -1, x, y,
                      text, "", false);
        }

        static const action_id road_ids[2] = { ACTION_ROAD, ACTION_ROAD2 };
        static const action_id irr_ids[2] = { ACTION_IRRIGATE, ACTION_IRRIGATE2 };
        static const action_id mine_ids[2] = { ACTION_MINE, ACTION_MINE2 };
        static const action_id base_ids[2] = { ACTION_BASE, ACTION_BASE2 };
        static const action_id clean_ids[2] = { ACTION_CLEAN, ACTION_CLEAN2 };

        menu_add_extra_actions(punit, tcity, tunit, ptile, x, y, road_ids,
                               EC_ROAD, ERM_NONE, false, "Build", false, out, &n, limit);
        menu_add_extra_actions(punit, tcity, tunit, ptile, x, y, irr_ids,
                               EC_IRRIGATION, ERM_NONE, false, "Build", false, out, &n, limit);
        menu_add_extra_actions(punit, tcity, tunit, ptile, x, y, mine_ids,
                               EC_MINE, ERM_NONE, false, "Build", false, out, &n, limit);
        menu_add_extra_actions(punit, tcity, tunit, ptile, x, y, base_ids,
                               EC_BASE, ERM_NONE, false, "Build", false, out, &n, limit);
        menu_add_extra_actions(punit, tcity, tunit, ptile, x, y, clean_ids,
                               EC_NONE, ERM_CLEAN, true, "Clean", false, out, &n, limit);
    }

    menu_add_action_specs(pov, punit, tcity, tunit, ptile, x, y,
                          s_menu_late_actions, ARRAY_SIZE(s_menu_late_actions),
                          out, &n, limit);

    if (same_tile) {
        if (punit->ssa_controller == SSA_AUTOWORKER
            || punit->ssa_controller == SSA_AUTOEXPLORE) {
            menu_push(out, &n, limit, MENU_CMD_AUTO_STOP, unit_id, -1, x, y,
                      "Stop automatic work", "", false);
        } else {
            if (can_unit_do_autoworker(punit)) {
                menu_push(out, &n, limit, MENU_CMD_AUTO_WORK, unit_id, -1, x, y,
                          "Work automatically", "", false);
            }
            if (can_unit_do_activity(&(wld.map), punit, ACTIVITY_EXPLORE,
                                     activity_default_action(ACTIVITY_EXPLORE))) {
                menu_push(out, &n, limit, MENU_CMD_AUTO_EXPLORE, unit_id, -1, x, y,
                          "Explore automatically", "", false);
            }
        }
        for (int i = 0; i < ARRAY_SIZE(s_menu_terrain_actions) && n < limit; i++) {
            for (int v = 0; v < 2; v++) {
                action_id act_id = s_menu_terrain_actions[i].ids[v];
                if (act_id == ACTION_NONE || !action_id_exists(act_id)) {
                    continue;
                }
                const struct action *paction = action_by_number(act_id);
                if (action_prob_possible(action_prob_unit_vs_tgt(&(wld.map), paction,
                                                                 punit, tcity, tunit,
                                                                 ptile, NULL))) {
                    // The terrain it turns into: planting can cost an irrigation.
                    const struct terrain *now = tile_terrain(ptile);
                    const struct terrain *then = paction->result == ACTRES_PLANT ? now->plant_result
                                                 : paction->result == ACTRES_CULTIVATE
                                                   ? now->cultivate_result : now->transform_result;
                    char text[sizeof(out[0].text)];
                    fc_snprintf(text, sizeof(text), "%s: %s", s_menu_terrain_actions[i].text,
                                then ? terrain_rule_name(then) : "?");
                    menu_push(out, &n, limit, (int)act_id, tile_index(ptile), -1, x, y,
                              text, "", false);
                    break;
                }
            }
        }

        static const action_id pillage_ids[2] = { ACTION_PILLAGE, ACTION_PILLAGE2 };
        menu_add_extra_actions(punit, tcity, tunit, ptile, x, y, pillage_ids,
                               EC_NONE, ERM_NONE, true, "Pillage", true, out, &n, limit);
    }
    menu_add_action_specs(pov, punit, tcity, tunit, ptile, x, y,
                          s_menu_last_actions, ARRAY_SIZE(s_menu_last_actions),
                          out, &n, limit);
    if (same_tile) {
        menu_push(out, &n, max, MENU_CMD_DISBAND, unit_id, -1, x, y,
                  "Disband", "", true);
    }

    return n;
}

void freeciv_request_unit_menu(int unit_id, const UnitMenuItem *item)
{
    if (s_game_over || !item || unit_id < 0) {
        return;
    }
    enqueue_cmd(CMD_UNIT_MENU, unit_id, item->command, item->target, item->sub_target);
}

bool freeciv_take_menu_request(int *unit_id, int *x, int *y)
{
    PersonNotes *notes = &s_notes[s_notes_of];
    if (!notes->menu_req) {
        return false;
    }
    if (unit_id) {
        *unit_id = notes->menu_unit;
    }
    if (x) {
        *x = notes->menu_x;
    }
    if (y) {
        *y = notes->menu_y;
    }
    notes->menu_req = false;
    return true;
}

static int s_message_total[MAX_HUMANS]; // lines ever added; the newest is at (total - 1)

static int human_index(const struct player *who);

// Moves and fights that each person sees. Written on the server thread by the hooks
// further down, read on the main thread at the same time. Each index is changed by
// one side only, as in audio.c.
#define UNIT_EVENTS 64
#define SOUND_EVENTS 16
typedef struct {
    UnitEvent events[UNIT_EVENTS];
    volatile int head, tail;
    volatile bool watched; // also if this person is not the pov player
    SoundEvent sounds[SOUND_EVENTS]; // for a console that is not this one
    volatile int sound_head, sound_tail;
} EventQueue;
static EventQueue s_events[MAX_HUMANS];
static int s_events_of = 0; // human_index() of the pov player

// Last message each AI player sent each person through dai_diplo_notify() (E_DIPLOMACY).
// Written on the server thread, read while parked in get_diplo_state().
#define MAX_AI_REPLIES 24
typedef struct {
    int  to; // human_index()
    char name[48];
    char text[160];
} AiReply;
static AiReply s_ai_replies[MAX_AI_REPLIES];

static void clear_ai_reply(const struct player *to, const char *name)
{
    if (!name || !name[0]) {
        return;
    }
    for (int i = 0; i < MAX_AI_REPLIES; i++) {
        if (s_ai_replies[i].to == human_index(to) && strcmp(s_ai_replies[i].name, name) == 0) {
            s_ai_replies[i].name[0] = '\0';
            s_ai_replies[i].text[0] = '\0';
        }
    }
}

static void set_ai_reply(int to, const char *name, const char *text)
{
    if (!name || !name[0] || !text || !text[0]) {
        return;
    }
    int slot = -1;
    for (int i = 0; i < MAX_AI_REPLIES; i++) {
        if (s_ai_replies[i].to == to && strcmp(s_ai_replies[i].name, name) == 0) {
            slot = i;
            break;
        }
        if (slot < 0 && s_ai_replies[i].name[0] == '\0') {
            slot = i;
        }
    }
    if (slot < 0) {
        slot = 0;
    }
    s_ai_replies[slot].to = to;
    fc_strlcpy(s_ai_replies[slot].name, name, sizeof(s_ai_replies[slot].name));
    fc_strlcpy(s_ai_replies[slot].text, text, sizeof(s_ai_replies[slot].text));
}

static void capture_diplo_message(int to, const char *plain)
{
    if (strstr(plain, "was agreed upon.")) {
        fc_strlcpy(s_notes[to].notice, "Treaty agreed", sizeof(s_notes[to].notice));
    }
    // dai_diplo_notify() formats AI speech as "*<Name> (AI)* <message>".
    if (plain[0] != '*') {
        return;
    }
    const char *tag = strstr(plain + 1, " (AI)* ");
    if (!tag) {
        return;
    }
    char name[48];
    size_t nlen = (size_t)(tag - (plain + 1));
    if (nlen == 0 || nlen >= sizeof(name)) {
        return;
    }
    memcpy(name, plain + 1, nlen);
    name[nlen] = '\0';
    set_ai_reply(to, name, tag + 7);
}

void freeciv3ds_forget_game(void)
{
    s_cmd_tail = s_cmd_head;
    memset(s_notes, 0, sizeof(s_notes));
    s_notes_of = 0;
    memset(s_events, 0, sizeof(s_events));
    s_events_of = 0;
    memset(s_message_total, 0, sizeof(s_message_total));
    s_human_id = -1;
    s_game_end_reason[0] = '\0';
    s_game_over = false;
    memset(s_ai_replies, 0, sizeof(s_ai_replies));
}

void freeciv3ds_process_pending_actions(void)
{
    if (map_is_empty()) {
        return;
    }
    if (server_state() == S_S_OVER) {
        s_game_over = true;
        return;
    }
    if (!get_pov_player()) {
        return;
    }
    freeciv3ds_spaceship_autoplace();

    while (s_cmd_tail != s_cmd_head) {
        __sync_synchronize(); // s_cmd_head before slot contents
        PendingCmd cmd = s_cmd_ring[s_cmd_tail];
        __sync_synchronize(); // slot read before s_cmd_tail frees it
        s_cmd_tail = (s_cmd_tail + 1) % CMD_RING_SIZE;

        s_acting_id = -1;
        struct player *pov = cmd.who >= 0 ? player_by_number(cmd.who) : get_pov_player();
        int person = pov ? human_index(pov) : -1;
        if (person < 0 || person >= MAX_HUMANS) {
            continue;
        }
        s_acting_id = player_number(pov);
        s_notes_of = person;
        if (s_on_turn >= 0 && s_on_turn != s_acting_id && cmd.kind != CMD_SAVE_GAME) {
            fc_strlcpy(s_action_notice, "It is not your turn", sizeof(s_action_notice));
            continue;
        }

        switch (cmd.kind) {
        case CMD_UNIT_MOVE: {
            struct unit *punit = game_unit_by_number(cmd.a);
            if (punit && unit_owner(punit) == pov) {
                struct tile *dst = mapstep(&(wld.map), unit_tile(punit), (enum direction8)cmd.b);
                if (dst) {
                    move_or_fight(pov, punit, dst);
                }
            }
            break;
        }
        case CMD_UNIT_GOTO: {
            struct unit *punit = game_unit_by_number(cmd.a);
            struct tile *dst_tile = port_native_tile(cmd.b, cmd.c);
            if (punit && unit_owner(punit) == pov && dst_tile && freeciv3ds_unit_rest(punit) <= 0) {
                // Mirror the client's goto->orders flow (client/goto.c's
                // make_path_orders()/send_goto_path()) rather than stepping
                // the unit ourselves: build a path with the server's own
                // pathfinder, convert it straight to a packet_unit_orders,
                // and let handle_unit_orders() (server/unithand.c) validate
                // and install it - that's the exact call the client's
                // packet would have driven server-side, and it already
                // calls execute_orders() for us.
                struct pf_parameter parameter;
                pft_fill_unit_parameter(&parameter, &(wld.map), punit);
                struct pf_map *pfm = pf_map_new(&parameter);
                struct pf_path *path = pf_map_path(pfm, dst_tile);

                int unit_id = punit->id;
                struct tile *src = unit_tile(punit);
                bool stuck = !path || path->length <= 1;

                // NULL (no path at all) and a length-1 path (already there)
                // both mean "nothing to order". An unreachable tile is exactly
                // this NULL case, so it must be checked before any deref.
                if (path && path->length > 1) {
                    // packet_unit_orders embeds a MAX_LEN_ROUTE(2000)-entry
                    // array by value (~48KB) - static so this doesn't cost
                    // stack on every drain, matching the static snapshot
                    // arrays already used for UI lists elsewhere in this port.
                    static struct packet_unit_orders pkt;
                    memset(&pkt, 0, sizeof(pkt));
                    pkt.unit_id = punit->id;
                    pkt.src_tile = tile_index(unit_tile(punit));
                    pkt.repeat = FALSE;
                    pkt.vigilant = FALSE;

                    struct tile *old_tile = path->positions[0].tile;
                    int len = 0;
                    for (int i = 0; i < path->length - 1 && len < MAX_LEN_ROUTE; i++) {
                        struct tile *new_tile = path->positions[i + 1].tile;
                        if (same_pos(new_tile, old_tile)) {
                            // A path can repeat a tile to mean "wait here"
                            // (e.g. a fuel-limited unit refueling) - see
                            // ai/default/daitools.c's immediate_destination().
                            pkt.orders[len].order = ORDER_FULL_MP;
                            pkt.orders[len].dir = DIR8_ORIGIN;
                        } else {
                            pkt.orders[len].order = ORDER_MOVE;
                            pkt.orders[len].dir =
                                get_direction_for_step(&(wld.map), old_tile, new_tile);
                        }
                        pkt.orders[len].activity = ACTIVITY_LAST;
                        pkt.orders[len].target = NO_TARGET;
                        pkt.orders[len].sub_target = NO_TARGET;
                        pkt.orders[len].action = ACTION_NONE;
                        old_tile = new_tile;
                        len++;
                    }
                    pkt.length = len;
                    pkt.dest_tile = tile_index(old_tile);

                    end_automatic_mode(pov, punit);
                    handle_unit_orders(pov, &pkt);
                    // Refused at the first step: the orders are gone again.
                    punit = game_unit_by_number(unit_id);
                    stuck = punit && unit_tile(punit) == src
                            && punit->moves_left > 0 && !unit_has_orders(punit);
                }
                if (stuck && dst_tile != src && !explain_refusal(pov, punit, dst_tile)) {
                    fc_strlcpy(s_action_notice, "No route there", sizeof(s_action_notice));
                }
                if (path) {
                    pf_path_destroy(path);
                }
                pf_map_destroy(pfm);
            }
            break;
        }
        case CMD_UNIT_ACTION: {
            struct unit *punit = game_unit_by_number(cmd.a);
            if (punit && unit_owner(punit) == pov) {
                switch ((UnitActionKind)cmd.b) {
                case UNIT_ACTION_FORTIFY_SENTRY:
                    do_fortify_sentry(pov, punit);
                    break;
                case UNIT_ACTION_CONTEXT:
                    do_context_action(pov, punit);
                    break;
                case UNIT_ACTION_DISBAND:
                    // Direct wipe, not the action-enabler-gated Disband Unit -
                    // always available, no shield recovery. Simple MVP semantics.
                    wipe_unit(punit, ULR_DISBANDED, NULL);
                    break;
                }
            }
            break;
        }
        case CMD_UNIT_MENU:
            do_unit_menu(pov, cmd.a, cmd.b, cmd.c, cmd.d);
            break;
        case CMD_CITY_PRODUCTION:
            // Self-validating: no-ops on an illegal kind/value or a
            // non-pov/nonexistent city_id.
            handle_city_change(pov, cmd.a, cmd.b, cmd.c);
            break;
        case CMD_CITY_BUY:
            handle_city_buy(pov, cmd.a);
            break;
        case CMD_SET_RESEARCH:
            handle_player_research(pov, cmd.a);
            break;
        case CMD_SET_RATES:
            handle_player_rates(pov, cmd.a, cmd.b, cmd.c);
            break;
        case CMD_SET_GOVERNMENT:
            // Self-validating: no-ops if cmd.a isn't a real government or
            // can_change_to_government() rejects it (tech/wonder reqs unmet).
            handle_player_change_government(pov, (Government_type_id)cmd.a);
            break;
        case CMD_CITY_WORKLIST_APPEND: {
            // One layer below handle_city_worklist() (server/cityhand.c),
            // which takes a whole worklist by pointer and doesn't fit the
            // ring's scalar payload - same pattern as unit_move_handling()
            // vs handle_unit_orders() elsewhere in this file.
            // Its only other effect, send_city_info(), is a no-op
            // network sync with no connected client, same as every other
            // handle_city_*() call this port already bypasses that way.
            struct city *pcity = player_city_by_number(pov, cmd.a);
            if (pcity) {
                struct universal prod = universal_by_number((enum universals_n)cmd.b, cmd.c);
                if (universals_n_is_valid(prod.kind)) {
                    worklist_append(&pcity->worklist, &prod);
                }
            }
            break;
        }
        case CMD_CITY_WORKLIST_REMOVE: {
            struct city *pcity = player_city_by_number(pov, cmd.a);
            if (pcity && cmd.b >= 0 && cmd.b < worklist_length(&pcity->worklist)) {
                worklist_remove(&pcity->worklist, cmd.b);
            }
            break;
        }
        case CMD_CITY_SELL: {
            struct city *pcity = player_city_by_number(pov, cmd.a);
            struct impr_type *pimprove = improvement_by_number(cmd.b);
            if (!pcity) {
                fc_strlcpy(s_action_notice, "City not found", sizeof(s_action_notice));
                break;
            }
            if (!pimprove) {
                fc_strlcpy(s_action_notice, "Building not found", sizeof(s_action_notice));
                break;
            }
            enum test_result res = test_player_sell_building_now(pov, pcity, pimprove);
            if (res == TR_ALREADY_SOLD) {
                fc_strlcpy(s_action_notice, "Already sold this turn", sizeof(s_action_notice));
            } else if (res != TR_SUCCESS) {
                if (is_wonder(pimprove)) {
                    fc_strlcpy(s_action_notice, "Cannot sell a wonder", sizeof(s_action_notice));
                } else if (!city_has_building(pcity, pimprove)) {
                    fc_strlcpy(s_action_notice, "Not in this city", sizeof(s_action_notice));
                } else {
                    fc_strlcpy(s_action_notice, "Cannot sell that building", sizeof(s_action_notice));
                }
            } else {
                const char *iname = improvement_name_translation(pimprove);
                int price = impr_sell_gold(pimprove);
                really_handle_city_sell(pov, pcity, pimprove);
                fc_snprintf(s_action_notice, sizeof(s_action_notice),
                            "Sold %.18s (+%d g)", iname ? iname : "building", price);
            }
            break;
        }
        case CMD_CITY_TOGGLE_TILE: {
            struct city *pcity = player_city_by_number(pov, cmd.a);
            struct tile *ptile = index_to_tile(&(wld.map), cmd.b);
            if (!pcity || !ptile || !city_map_includes_tile(pcity, ptile)) {
                fc_strlcpy(s_action_notice, "Tile outside city radius", sizeof(s_action_notice));
                break;
            }
            if (is_free_worked(pcity, ptile)) {
                handle_city_make_specialist(pov, cmd.a, cmd.b);
                fc_strlcpy(s_action_notice, "Workers arranged", sizeof(s_action_notice));
            } else if (tile_worked(ptile) == pcity) {
                handle_city_make_specialist(pov, cmd.a, cmd.b);
            } else if (!city_can_work_tile(pcity, ptile)) {
                struct player *towner = tile_owner(ptile);
                if (tile_worked(ptile) != NULL && tile_worked(ptile) != pcity) {
                    fc_strlcpy(s_action_notice, "Worked by another city", sizeof(s_action_notice));
                } else if (towner != NULL && towner != pov && !gives_shared_tiles(towner, pov)) {
                    fc_strlcpy(s_action_notice, "Owned by another nation", sizeof(s_action_notice));
                } else if (unit_occupies_tile(ptile, pov) != NULL) {
                    fc_strlcpy(s_action_notice, "Enemy unit on tile", sizeof(s_action_notice));
                } else {
                    fc_strlcpy(s_action_notice, "Cannot work this tile", sizeof(s_action_notice));
                }
            } else if (city_specialists(pcity) == 0) {
                fc_strlcpy(s_action_notice, "No free specialist", sizeof(s_action_notice));
            } else {
                handle_city_make_worker(pov, cmd.a, cmd.b);
            }
            break;
        }
        case CMD_CITY_CHANGE_SPECIALIST: {
            struct city *pcity = player_city_by_number(pov, cmd.a);
            if (!pcity) {
                fc_strlcpy(s_action_notice, "City not found", sizeof(s_action_notice));
                break;
            }
            if (!is_normal_specialist_id(cmd.b) || !is_normal_specialist_id(cmd.c)) {
                fc_strlcpy(s_action_notice, "Invalid specialist", sizeof(s_action_notice));
            } else if (!city_can_use_specialist(pcity, cmd.c)) {
                fc_strlcpy(s_action_notice, "Specialist not allowed", sizeof(s_action_notice));
            } else if (pcity->specialists[cmd.b] == 0) {
                fc_strlcpy(s_action_notice, "No specialist to change", sizeof(s_action_notice));
            } else {
                handle_city_change_specialist(pov, cmd.a, cmd.b, cmd.c);
            }
            break;
        }
        // Diplomacy: each is a direct one-line call into
        // the matching network-facing handler - there's no lower-level
        // helper to bypass to here, since the treaty state machine itself
        // *is* the logic. Every handler
        // self-validates (null/self counterpart, no meeting open, illegal
        // clause, etc) and no-ops rather than crashing.
        case CMD_DIPLOMACY_INIT: {
            struct player *other = player_by_number(cmd.a);
            if (other) {
                clear_ai_reply(pov, player_name(other));
            }
            handle_diplomacy_init_meeting_req(pov, cmd.a);
            break;
        }
        case CMD_DIPLOMACY_CANCEL:
            handle_diplomacy_cancel_meeting_req(pov, cmd.a);
            break;
        case CMD_DIPLOMACY_ADD_CLAUSE:
            clear_ai_reply(pov, player_name(player_by_number(cmd.a))); // it was about the old treaty
            do_diplomacy_add_clause(pov, cmd.a, (ClauseGiver)cmd.d,
                                    (enum clause_type)cmd.b, cmd.c);
            break;
        case CMD_DIPLOMACY_REMOVE_CLAUSE:
            clear_ai_reply(pov, player_name(player_by_number(cmd.a)));
            do_diplomacy_remove_clause(pov, cmd.a, (ClauseGiver)cmd.d,
                                       (enum clause_type)cmd.b, cmd.c);
            break;
        case CMD_DIPLOMACY_ACCEPT:
            handle_diplomacy_accept_treaty_req(pov, cmd.a);
            break;
        case CMD_DIPLOMACY_CANCEL_PACT:
            do_diplomacy_cancel_pact(pov, cmd.a);
            break;
        case CMD_SPACESHIP_LAUNCH: {
            struct player_spaceship *ship = &pov->spaceship;
            if (!victory_enabled(VC_SPACERACE)) {
                fc_strlcpy(s_action_notice, "Space race is disabled", sizeof(s_action_notice));
            } else if (!player_primary_capital(pov)) {
                fc_strlcpy(s_action_notice, "Need a capital to launch", sizeof(s_action_notice));
            } else if (ship->state >= SSHIP_LAUNCHED) {
                fc_strlcpy(s_action_notice, "Spaceship already launched", sizeof(s_action_notice));
            } else if (ship->state != SSHIP_STARTED || ship->success_rate == 0.0) {
                fc_strlcpy(s_action_notice, "Spaceship is not ready", sizeof(s_action_notice));
            } else {
                handle_spaceship_launch(pov);
                if (ship->state == SSHIP_LAUNCHED) {
                    fc_strlcpy(s_action_notice, "Spaceship launched!", sizeof(s_action_notice));
                } else {
                    fc_strlcpy(s_action_notice, "Spaceship launch refused", sizeof(s_action_notice));
                }
            }
            break;
        }
        case CMD_SAVE_GAME: {
            // cwd is already sdmc:/3ds/freeciv/saves (init_freeciv()), so
            // this bare filename lands there.
            char name[64];
            if (s_save_name[0]) {
                fc_strlcpy(name, s_save_name, sizeof(name));
            } else {
                fc_snprintf(name, sizeof(name), "3ds-T%d", game.info.turn);
            }
            // Index the autosaves so far, then this save, so the load picker
            // lists it in the order it was made rather than in readdir order.
            // Nothing else is using get_save_files() now: ui_menu.c waits for
            // save_list.c before it starts a game.
            save_job_wait();
            SaveFile newest;
            get_save_files(&newest, 1);
            save_game(name, "User request", FALSE);
            get_save_files(&newest, 1);
            break;
        }
        }
    }
    s_acting_id = -1;
    s_notes_of = s_events_of;
}

struct player *get_pov_player(void)
{
    if (map_is_empty()) return NULL;

    int id = s_acting_id >= 0 ? s_acting_id : s_human_id;
    if (id >= 0) {
        struct player *chosen = player_by_number(id);
        if (chosen && !is_ai(chosen)) {
            return chosen;
        }
    }

    // Try to find the first human player
    players_iterate(pplayer) {
        if (!is_ai(pplayer) && !is_barbarian(pplayer)) {
            return pplayer;
        }
    } players_iterate_end;

    // Fallback: first alive player
    players_iterate(pplayer) {
        if (pplayer->is_alive) {
            return pplayer;
        }
    } players_iterate_end;

    return player_by_number(0);
}

// 0 for the first person, 1 for the second... -1 for an AI player.
static int human_index(const struct player *who)
{
    int n = 0;
    if (is_barbarian(who)) {
        return -1;
    }
    if (is_ai(who)) {
        return who == get_pov_player() ? 0 : -1; // a game without people
    }
    players_iterate(pplayer) {
        if (pplayer == who) {
            return n;
        }
        if (!is_ai(pplayer) && !is_barbarian(pplayer)) {
            n++;
        }
    } players_iterate_end;
    return -1;
}

int get_human_count(void)
{
    int n = 0;
    if (map_is_empty()) {
        return 0;
    }
    players_iterate(pplayer) {
        if (!is_ai(pplayer) && !is_barbarian(pplayer)) {
            n++;
        }
    } players_iterate_end;
    return n;
}

// Whether other has accepted a treaty that who has not answered yet.
static bool offer_waits(const struct player *who, const struct player *other)
{
    if (is_ai(who) || is_ai(other)) {
        return false;
    }
    const struct treaty *ptreaty = find_treaty((struct player *)who, (struct player *)other);
    if (!ptreaty || clause_list_size(ptreaty->clauses) == 0) {
        return false;
    }
    bool first = ptreaty->plr0 == who;
    return first ? (ptreaty->accept1 && !ptreaty->accept0) : (ptreaty->accept0 && !ptreaty->accept1);
}

int get_human_ids(int *out, int max)
{
    int n = 0;
    players_iterate(pplayer) {
        if (!is_ai(pplayer) && !is_barbarian(pplayer) && n < max) {
            out[n++] = player_number(pplayer);
        }
    } players_iterate_end;
    return n;
}

bool is_human_alive(int player_id)
{
    const struct player *pplayer = player_by_number(player_id);
    return pplayer && pplayer->is_alive;
}

int get_pov_player_id(void)
{
    const struct player *pov = get_pov_player();
    return pov ? player_number(pov) : -1;
}

bool get_next_human(bool new_turn, HumanInfo *out)
{
    memset(out, 0, sizeof(*out));
    struct player *pov = get_pov_player();
    int after = (new_turn || !pov) ? -1 : human_index(pov);
    players_iterate_alive(pplayer) {
        int index = human_index(pplayer);
        if (is_ai(pplayer) || index <= after) {
            continue;
        }
        out->player_id = player_number(pplayer);
        out->number = index + 1;
        fc_strlcpy(out->name, player_name(pplayer), sizeof(out->name));
        fc_strlcpy(out->nation, nation_plural_for_player(pplayer), sizeof(out->nation));
        players_iterate_alive(other) {
            if (other != pplayer && offer_waits(pplayer, other)) {
                out->offer = true;
            }
        } players_iterate_alive_end;
        return true;
    } players_iterate_alive_end;
    return false;
}

void get_person_title(char *buf, size_t n)
{
    struct player *pov = get_pov_player();
    buf[0] = '\0';
    if (pov && get_human_count() > 1) {
        fc_snprintf(buf, n, "%s, %s", player_name(pov), nation_plural_for_player(pov));
    }
}

void get_fallen_humans(char *buf, size_t n)
{
    buf[0] = '\0';
    players_iterate(pplayer) {
        if (!is_ai(pplayer) && !is_barbarian(pplayer) && !pplayer->is_alive) {
            if (buf[0]) {
                fc_strlcat(buf, ", ", n);
            }
            fc_strlcat(buf, player_name(pplayer), n);
        }
    } players_iterate_end;
}

bool is_pov_unit_owner(int unit_owner_index)
{
    struct player *pov = get_pov_player();
    return pov && unit_owner_index == player_index(pov);
}

// Diagnostic: who does the client think "you" are, and do you have units?
// Returns the pov player's unit count (-1 if no pov). Fills name/is_ai/index.
// Used to log why the camera can end up staring at black fog (POV DIAG).
int get_pov_summary(char *name_out, int name_len, bool *is_ai_out, int *index_out)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        if (name_out && name_len > 0) fc_strlcpy(name_out, "(none)", name_len);
        if (is_ai_out) *is_ai_out = false;
        if (index_out) *index_out = -1;
        return -1;
    }
    if (name_out && name_len > 0) {
        const char *nm = player_name(pov);
        fc_strlcpy(name_out, nm ? nm : "?", name_len);
    }
    if (is_ai_out)  *is_ai_out = is_ai(pov);
    if (index_out)  *index_out = player_index(pov);
    return unit_list_size(pov->units);
}

static bool is_tile_unknown_at(int x, int y, struct player *pov)
{
    struct tile *ptile = port_native_tile(x, y);
    if (!ptile) return false;
    return tile_get_known(ptile, pov) == TILE_UNKNOWN;
}

void get_tile_info(int x, int y, TileInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->terrain = get_tile_type(x, y);
    out->unit_owner = -1;
    out->unit_id = -1;
    out->city_owner = -1;
    out->city_id = -1;

    struct tile *ptile = port_native_tile(x, y);
    if (!ptile) {
        return;
    }

    struct city *pcity = tile_city(ptile);
    if (pcity) {
        out->city_owner = player_index(city_owner(pcity));
        out->city_id = pcity->id;
        out->city_size = city_size_get(pcity);
        if (city_styles && pcity->style >= 0) {
            fc_strlcpy(out->city_style, city_styles[pcity->style].graphic,
                       sizeof(out->city_style));
        }
        out->city_image = get_city_bonus(pcity, EFT_CITY_IMAGE);
        out->city_walls = get_city_bonus(pcity, EFT_VISIBLE_WALLS) > 0;
        out->city_occupied = unit_list_size(ptile->units) > 0;
        const char *cname = city_name_get(pcity);
        if (cname) {
            fc_strlcpy(out->city_name, cname, sizeof(out->city_name));
        }
    }

    if (ptile->units) {
        out->num_units = unit_list_size(ptile->units);
        if (out->num_units > 0) {
            // A ship stands for its passengers, on the map too.
            struct unit *punit = unit_list_get(ptile->units, 0);
            unit_list_iterate(ptile->units, top) {
                if (!unit_transported(top)) {
                    punit = top;
                    break;
                }
            } unit_list_iterate_end;
            if (punit) {
                out->unit_owner = player_index(unit_owner(punit));
                out->unit_id = punit->id;
                const char *uname = unit_rule_name(punit);
                if (uname) {
                    fc_strlcpy(out->unit_name, uname, sizeof(out->unit_name));
                }
            }
        }
    }

    // Populate extras/overlays
    extra_type_iterate(pextra) {
        if (tile_has_extra(ptile, pextra)) {
            const char *rname = extra_rule_name(pextra);
            if (strcasecmp(rname, "Road") == 0) out->has_road = true;
            else if (strcasecmp(rname, "Railroad") == 0) out->has_rail = true;
            else if (strcasecmp(rname, "Maglev") == 0) out->has_maglev = true;
            else if (strcasecmp(rname, "River") == 0) out->has_river = true;
            else if (strcasecmp(rname, "Mine") == 0) out->has_mine = true;
            else if (strcasecmp(rname, "Irrigation") == 0) out->has_irrigation = true;
            else if (strcasecmp(rname, "Farmland") == 0) out->has_farmland = true;
            else if (strcasecmp(rname, "Hut") == 0) out->has_village = true;
            else if (strcasecmp(rname, "Pollution") == 0) out->has_pollution = true;
            else if (strcasecmp(rname, "Fallout") == 0) out->has_fallout = true;
            else if (strcasecmp(rname, "Oil Well") == 0) out->has_oil_well = true;
            else if (strcasecmp(rname, "Fortress") == 0) out->has_fortress = true;
            else if (strcasecmp(rname, "Airbase") == 0) out->has_airbase = true;
            else if (strcasecmp(rname, "Buoy") == 0) out->has_buoy = true;
            else if (strcasecmp(rname, "Ruins") == 0) out->has_ruins = true;
        }
    } extra_type_iterate_end;

    if (ptile->resource) {
        const char *gtag = ptile->resource->graphic_str;
        if (gtag) {
            fc_strlcpy(out->resource_tag, gtag, sizeof(out->resource_tag));
        }
    }

    // Populate vision / FOW
    struct player *pov = get_pov_player();
    if (!pov) {
        out->visibility = 2; // Seen
        out->darkness_idx = 0;
    } else {
        out->visibility = tile_get_known(ptile, pov);

        // Calculate darkness_idx (transitions to unexplored)
        int N = is_tile_unknown_at(x, y - 1, pov);
        int S = is_tile_unknown_at(x, y + 1, pov);
        int E = is_tile_unknown_at(x + 1, y, pov);
        int W = is_tile_unknown_at(x - 1, y, pov);
        out->darkness_idx = N | (E << 1) | (S << 2) | (W << 3);
    }

    // Populate borders
    out->tile_owner = ptile->owner ? player_index(ptile->owner) : -1;
    if (out->tile_owner != -1) {
        struct tile *n_tile = mapstep(&(wld.map), ptile, DIR8_NORTH);
        int n_owner = (n_tile && n_tile->owner) ? player_index(n_tile->owner) : -1;
        out->border_n = (n_owner != out->tile_owner);

        struct tile *s_tile = mapstep(&(wld.map), ptile, DIR8_SOUTH);
        int s_owner = (s_tile && s_tile->owner) ? player_index(s_tile->owner) : -1;
        out->border_s = (s_owner != out->tile_owner);

        struct tile *e_tile = mapstep(&(wld.map), ptile, DIR8_EAST);
        int e_owner = (e_tile && e_tile->owner) ? player_index(e_tile->owner) : -1;
        out->border_e = (e_owner != out->tile_owner);

        struct tile *w_tile = mapstep(&(wld.map), ptile, DIR8_WEST);
        int w_owner = (w_tile && w_tile->owner) ? player_index(w_tile->owner) : -1;
        out->border_w = (w_owner != out->tile_owner);
    }
}

void get_tile_details(int x, int y, TileDetails *out)
{
    memset(out, 0, sizeof(*out));
    struct tile *ptile = port_native_tile(x, y);
    struct player *pov = get_pov_player();
    if (!ptile || !tile_terrain(ptile)
        || (pov && tile_get_known(ptile, pov) == TILE_UNKNOWN)) {
        return;
    }
    out->explored = true;
    fc_strlcpy(out->terrain, terrain_name_translation(tile_terrain(ptile)),
               sizeof(out->terrain));
    extra_type_iterate(pextra) {
        if (tile_has_extra(ptile, pextra)) {
            if (out->extras[0]) {
                fc_strlcat(out->extras, ", ", sizeof(out->extras));
            }
            fc_strlcat(out->extras, extra_name_translation(pextra), sizeof(out->extras));
        }
    } extra_type_iterate_end;
    out->food = city_tile_output(NULL, ptile, FALSE, O_FOOD);
    out->shields = city_tile_output(NULL, ptile, FALSE, O_SHIELD);
    out->trade = city_tile_output(NULL, ptile, FALSE, O_TRADE);
}

// --- Moves and fights on the map ---------------------------------------------
static UnitEvent *new_unit_event(int person)
{
    EventQueue *q = &s_events[person];
    if (person != s_events_of && !q->watched) {
        return NULL;
    }
    if ((q->head + 1) % UNIT_EVENTS == q->tail) {
        return NULL;
    }
    UnitEvent *ev = &q->events[q->head];
    memset(ev, 0, sizeof(*ev));
    return ev;
}

static void send_unit_event(int person)
{
    EventQueue *q = &s_events[person];
    __sync_synchronize(); // the event before the index
    q->head = (q->head + 1) % UNIT_EVENTS;
}

bool freeciv_take_unit_event(UnitEvent *out)
{
    EventQueue *q = &s_events[s_events_of];
    if (q->tail == q->head) {
        return false;
    }
    __sync_synchronize();
    *out = q->events[q->tail];
    __sync_synchronize();
    q->tail = (q->tail + 1) % UNIT_EVENTS;
    return true;
}

void freeciv_look_as(int player_id)
{
    const struct player *who = player_by_number(player_id);
    int person = who ? human_index(who) : -1;
    if (person < 0 || person >= MAX_HUMANS) {
        return;
    }
    s_human_id = player_id;
    s_notes_of = s_events_of = person;
}

void freeciv_set_turn_rules(int only_player, int unit_rest_s)
{
    s_on_turn = only_player;
    s_unit_rest_s = unit_rest_s;
}

void freeciv_watch_for(int player_id, bool on)
{
    const struct player *who = player_by_number(player_id);
    int person = who ? human_index(who) : -1;
    if (person >= 0 && person < MAX_HUMANS) {
        s_events[person].watched = on;
        s_events[person].tail = s_events[person].head;
        s_events[person].sound_tail = s_events[person].sound_head;
    }
}

void fc3ds_queue_audio_event(int event_type, int arg1, int arg2); // audio.c

// Something that who can hear. Each person has it at their own console.
static void add_sound(const struct player *who, int type, int a, int b)
{
    int person = human_index(who);
    if (person < 0 || person >= MAX_HUMANS) {
        return;
    }
    if (person == s_events_of) {
        fc3ds_queue_audio_event(type, a, b);
        return;
    }
    EventQueue *q = &s_events[person];
    int next = (q->sound_head + 1) % SOUND_EVENTS;
    if (q->watched && next != q->sound_tail) {
        q->sounds[q->sound_head] = (SoundEvent){ type, a, b };
        __sync_synchronize();
        q->sound_head = next;
    }
}

bool freeciv_take_sound(SoundEvent *out)
{
    EventQueue *q = &s_events[s_events_of];
    if (q->sound_tail == q->sound_head) {
        return false;
    }
    __sync_synchronize();
    *out = q->sounds[q->sound_tail];
    q->sound_tail = (q->sound_tail + 1) % SOUND_EVENTS;
    return true;
}

// Called from server/notify.c and unittools.c, see port-patches/.
void freeciv3ds_on_notify(const struct player *who, int event)
{
    if (who && !map_is_empty()) add_sound(who, event, 0, 0);
}

void freeciv_set_human(int player_id)
{
    freeciv_look_as(player_id);
    memset(&s_notes[s_notes_of], 0, sizeof(s_notes[s_notes_of]));
    s_events[s_events_of].tail = s_events[s_events_of].head;
}

static void fill_event_unit(EventUnit *out, const struct unit *punit, const struct tile *ptile)
{
    out->id = punit->id;
    out->owner = player_index(unit_owner(punit));
    out->hp = punit->hp;
    index_to_native_pos(&out->x, &out->y, tile_index(ptile));
    fc_strlcpy(out->name, unit_rule_name(punit), sizeof(out->name));
}

static bool event_is_seen(const struct player *who, const struct unit *punit, const struct tile *a,
                          const struct tile *b)
{
    return punit ? can_player_see_unit(who, punit)
                 : map_is_known_and_seen(a, who, V_MAIN) || map_is_known_and_seen(b, who, V_MAIN);
}

// Gives the event to everyone who sees it: moved for a move, else the two tiles.
static void add_unit_event(const UnitEvent *ev, const struct unit *moved, const struct tile *a,
                           const struct tile *b, int sound, int sound_a, int sound_b)
{
    players_iterate(pplayer) {
        int person = human_index(pplayer);
        UnitEvent *slot;
        if (person < 0 || person >= MAX_HUMANS || !event_is_seen(pplayer, moved, a, b)) {
            continue;
        }
        add_sound(pplayer, sound, sound_a, sound_b);
        if (!(slot = new_unit_event(person))) {
            continue;
        }
        *slot = *ev;
        send_unit_event(person);
    } players_iterate_end;
}

// Called from server/unittools.c and unithand.c, see port-patches/.
void freeciv3ds_on_unit_move(struct unit *punit, struct tile *from, struct tile *to)
{
    UnitEvent ev = { .type = UNIT_EVENT_MOVE };
    fill_event_unit(&ev.unit, punit, from);
    index_to_native_pos(&ev.to_x, &ev.to_y, tile_index(to));
    add_unit_event(&ev, punit, NULL, NULL, SOUND_EVENT_MOVE, utype_index(unit_type_get(punit)), 0);
}

void freeciv3ds_on_combat(struct unit *attacker, struct unit *defender)
{
    UnitEvent ev = { .type = UNIT_EVENT_COMBAT };
    fill_event_unit(&ev.unit, attacker, unit_tile(attacker));
    fill_event_unit(&ev.defender, defender, unit_tile(defender));
    add_unit_event(&ev, NULL, unit_tile(attacker), unit_tile(defender), SOUND_EVENT_COMBAT,
                   utype_index(unit_type_get(attacker)), utype_index(unit_type_get(defender)));
}

// --- Message log ------------------------------------------------------------
// Written on the server thread by the hook below, read by get_message_lines()
// only while the server is parked.
static MessageLine s_messages[MAX_HUMANS][MESSAGE_LOG_LINES];

static void add_message_line(int to, const char *text, int len)
{
    MessageLine *line = &s_messages[to][s_message_total[to]++ % MESSAGE_LOG_LINES];
    fc_strlcpy(line->text, text, MIN((size_t)len + 1, sizeof(line->text)));
    line->turn = game.info.turn;
}

// Called from server/notify.c (see port-patches/) for every message that Freeciv
// addresses to who. NULL is for everyone.
void freeciv3ds_on_message(const struct player *who, enum event_type event, const char *message)
{
    if (map_is_empty()) {
        return;
    }
    if (!who) {
        int people = get_human_count();
        players_iterate(pplayer) {
            if (people > 0 ? !is_ai(pplayer) : pplayer == get_pov_player()) {
                freeciv3ds_on_message(pplayer, event, message);
            }
        } players_iterate_end;
        return;
    }
    int to = human_index(who);
    if (to < 0 || to >= MAX_HUMANS) {
        return;
    }
    switch (event) {
    // Turn bookkeeping, server settings and debug output.
    case E_TURN_BELL:
    case E_NEXT_YEAR:
    case E_GAME_START:
        if (event == E_GAME_START) {
            s_game_end_reason[0] = '\0';
        }
        return;
    case E_REPORT:
    case E_BROADCAST_REPORT:
    case E_SETTING:
    case E_CONNECTION:
    case E_CHAT_MSG:
    case E_CHAT_ERROR:
    case E_MESSAGE_WALL:
    case E_AI_DEBUG:
    case E_LOG_ERROR:
    case E_LOG_FATAL:
    case E_DEPRECATION_WARNING:
    case E_BEGINNER_HELP:
        return;
    default:
        break;
    }

    char plain[256]; // city and unit names arrive as link markup
    featured_text_to_plain_text(message, plain, sizeof(plain), NULL, FALSE);
    if (event == E_DIPLOMACY) {
        capture_diplo_message(to, plain);
    }
    if (event == E_GAME_END) {
        if (strstr(plain, "conquest victory")) {
            fc_strlcpy(s_game_end_reason, "Conquest", sizeof(s_game_end_reason));
        } else if (strstr(plain, "cultural domination victory")) {
            fc_strlcpy(s_game_end_reason, "Culture", sizeof(s_game_end_reason));
        } else if (strstr(plain, "Allied victory")) {
            fc_strlcpy(s_game_end_reason, "Allied victory", sizeof(s_game_end_reason));
        } else if (strstr(plain, "World Peace victory")) {
            fc_strlcpy(s_game_end_reason, "World peace", sizeof(s_game_end_reason));
        } else if (strstr(plain, "Scenario victory")) {
            fc_strlcpy(s_game_end_reason, "Scenario victory", sizeof(s_game_end_reason));
        } else if (strstr(plain, "Team victory")) {
            fc_strlcpy(s_game_end_reason, "Team victory", sizeof(s_game_end_reason));
        } else if (strstr(plain, "turn limit was exceeded")) {
            fc_strlcpy(s_game_end_reason, "Last turn", sizeof(s_game_end_reason));
        } else if (strstr(plain, "Game ended in victory for")) {
            // In check_for_game_over() this message is only used for spacerace.
            fc_strlcpy(s_game_end_reason, "Spaceship", sizeof(s_game_end_reason));
        }
    }
    const char *p = plain;
    while (*p) {
        int len = strlen(p);
        if (len >= MESSAGE_LINE_LEN) {
            len = MESSAGE_LINE_LEN - 1;
            while (len > 0 && p[len] != ' ') {
                len--;
            }
            if (len == 0) {
                len = MESSAGE_LINE_LEN - 1; // one endless word
            }
        }
        add_message_line(to, p, len);
        p += len;
        while (*p == ' ') {
            p++;
        }
    }
}

int get_message_lines(MessageLine *out, int max)
{
    struct player *pov = get_pov_player();
    int who = pov ? human_index(pov) : -1;
    if (who < 0 || who >= MAX_HUMANS) {
        return 0;
    }
    int total = s_message_total[who];
    int n = MIN(MIN(max, total), MESSAGE_LOG_LINES);
    for (int i = 0; i < n; i++) {
        out[i] = s_messages[who][(total - n + i) % MESSAGE_LOG_LINES];
    }
    return n;
}

int select_pov_unit_on_tile(int x, int y, int current_id, bool advance)
{
    struct tile *ptile = port_native_tile(x, y);
    struct player *pov = get_pov_player();
    if (!ptile || !pov) {
        return -1;
    }
    int first = -1;
    bool found_current = false;
    // Ships come before their passengers.
    for (int aboard = 0; aboard < 2; aboard++) {
        unit_list_iterate(ptile->units, punit) {
            if (unit_owner(punit) != pov || unit_transported(punit) != aboard) {
                continue;
            }
            if (found_current) {
                return punit->id; // the one after current_id
            }
            if (first < 0) {
                first = punit->id;
            }
            if (punit->id == current_id) {
                if (!advance) {
                    return current_id;
                }
                found_current = true;
            }
        } unit_list_iterate_end;
    }
    return first;
}

int select_founder_on_tile(int x, int y)
{
    struct tile *ptile = port_native_tile(x, y);
    struct player *pov = get_pov_player();
    if (!ptile || !pov) {
        return -1;
    }
    unit_list_iterate(ptile->units, punit) {
        if (unit_owner(punit) == pov && unit_can_do_action(punit, ACTION_FOUND_CITY)) {
            return punit->id;
        }
    } unit_list_iterate_end;
    return select_pov_unit_on_tile(x, y, -1, false);
}

void tile_info_show_unit(TileInfo *info, int x, int y, int unit_id)
{
    struct unit *punit = unit_id >= 0 ? game_unit_by_number(unit_id) : NULL;
    struct tile *ptile = port_native_tile(x, y);
    if (!punit || !ptile || unit_tile(punit) != ptile) {
        return;
    }
    info->unit_owner = player_index(unit_owner(punit));
    info->unit_id = punit->id;
    fc_strlcpy(info->unit_name, unit_rule_name(punit), sizeof(info->unit_name));
    if (unit_transported(punit)) {
        fc_snprintf(info->unit_carry, sizeof(info->unit_carry), "Aboard %s",
                    unit_rule_name(unit_transport_get(punit)));
    } else if (get_transporter_capacity(punit) > 0) {
        fc_snprintf(info->unit_carry, sizeof(info->unit_carry), "Cargo %d/%d",
                    get_transporter_occupancy(punit), get_transporter_capacity(punit));
    } else {
        info->unit_carry[0] = '\0';
    }
    if (punit->ssa_controller == SSA_AUTOWORKER) {
        fc_strlcpy(info->unit_activity, "Auto work", sizeof(info->unit_activity));
    } else if (punit->ssa_controller == SSA_AUTOEXPLORE
               || punit->activity == ACTIVITY_EXPLORE) {
        fc_strlcpy(info->unit_activity, "Exploring", sizeof(info->unit_activity));
    } else if (punit->activity == ACTIVITY_IDLE) {
        info->unit_activity[0] = '\0';
    } else {
        fc_strlcpy(info->unit_activity,
                   punit->activity_target ? extra_rule_name(punit->activity_target)
                                          : unit_activity_name(punit->activity),
                   sizeof(info->unit_activity));
    }
}

void get_minimap_tile_info(int x, int y, MinimapTileInfo *out)
{
    out->terrain = get_tile_type(x, y);
    out->visibility = 2; // Default to Seen if no POV player exists
    out->unit_owner = -1;
    out->city_owner = -1;

    struct tile *ptile = port_native_tile(x, y);
    if (!ptile) {
        return;
    }

    struct player *pov = get_pov_player();
    if (pov) {
        out->visibility = tile_get_known(ptile, pov);
    }

    if (out->visibility > 0) {
        struct city *pcity = tile_city(ptile);
        if (pcity) {
            out->city_owner = player_index(city_owner(pcity));
        }

        if (out->visibility == 2 && ptile->units && unit_list_size(ptile->units) > 0) {
            struct unit *punit = unit_list_get(ptile->units, 0);
            if (punit) {
                out->unit_owner = player_index(unit_owner(punit));
            }
        }
    }
}

void get_city_info(int city_id, CityInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->city_id = city_id;

    struct player *pov = get_pov_player();
    if (!pov) {
        return;
    }
    struct city *pcity = player_city_by_number(pov, city_id);
    if (!pcity) {
        return;
    }

    out->valid = true;
    out->owner = player_index(pov);
    const char *cname = city_name_get(pcity);
    if (cname) {
        fc_strlcpy(out->name, cname, sizeof(out->name));
    }
    out->size = city_size_get(pcity);
    out->food_stock = pcity->food_stock;
    out->food_needed = city_granary_size(out->size);
    out->shield_stock = pcity->shield_stock;
    for (int i = 0; i < O_LAST; i++) {
        out->surplus[i] = pcity->surplus[i];
    }
    const char *pname = city_production_name_translation(pcity);
    if (pname) {
        fc_strlcpy(out->producing, pname, sizeof(out->producing));
    }
    out->prod_cost = city_production_build_shield_cost(pcity);
    out->prod_turns = city_production_turns_to_build(pcity, TRUE);
    out->grow_turns = city_turns_to_grow(pcity);
    out->happy = pcity->feel[CITIZEN_HAPPY][FEELING_FINAL];
    out->content = pcity->feel[CITIZEN_CONTENT][FEELING_FINAL];
    out->unhappy = pcity->feel[CITIZEN_UNHAPPY][FEELING_FINAL];
    out->angry = pcity->feel[CITIZEN_ANGRY][FEELING_FINAL];
    out->celebrating = city_celebrating(pcity);
    out->is_happy = city_happy(pcity);
    out->is_unhappy = city_unhappy(pcity);
    out->in_disorder = pcity->anarchy != 0;
    out->did_sell = pcity->did_sell;

    // Mirrors really_handle_city_buy()'s (server/cityhand.c) validity checks,
    // without performing the buy - so the panel can hide/disable the Buy
    // button before the player taps it, matching what the server would
    // actually accept.
    out->buy_cost = city_production_buy_gold_cost(pcity);
    out->can_buy = pcity->turn_founded != game.info.turn
                   && !pcity->did_buy
                   && !city_production_is_genus(pcity, IG_CONVERT)
                   && !(VUT_UTYPE == pcity->production.kind && pcity->anarchy != 0)
                   && out->buy_cost > 0
                   && out->buy_cost <= pov->economic.gold;

    // Garrison: the pov's units standing on the city tile, kept as parallel
    // id/name arrays (not just a joined string) so the city screen can both
    // display and resolve-to-take-out a specific entry, not just the first.
    // Clamped to CITY_MAX_GARRISON - large stacks just don't
    // enumerate past that; garrison_count reflects the clamped total.
    out->garrison_count = 0;
    struct tile *ctile = city_tile(pcity);
    if (ctile && ctile->units) {
        unit_list_iterate(ctile->units, punit) {
            if (unit_owner(punit) != pov) {
                continue;
            }
            if (out->garrison_count >= CITY_MAX_GARRISON) {
                break;
            }
            int idx = out->garrison_count;
            out->garrison_ids[idx] = punit->id;
            const char *un = unit_name_translation(punit);
            fc_strlcpy(out->garrison_names[idx], un ? un : "?", sizeof(out->garrison_names[idx]));
            out->garrison_count++;
        } unit_list_iterate_end;
    }
}

int get_city_buildables(int city_id, BuildOption *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }
    struct city *pcity = player_city_by_number(pov, city_id);
    if (!pcity) {
        return 0;
    }

    int n = 0;
    unit_type_iterate(putype) {
        if (n >= max) break;
        if (can_city_build_unit_now(&(wld.map), pcity, putype, RPT_CERTAIN)) {
            out[n].kind = VUT_UTYPE;
            out[n].value = utype_number(putype);
            const char *uname = utype_name_translation(putype);
            fc_strlcpy(out[n].name, uname ? uname : "?", sizeof(out[n].name));
            out[n].cost = utype_build_shield_cost(pcity, pov, putype);
            out[n].is_current = (pcity->production.kind == VUT_UTYPE
                                  && pcity->production.value.utype == putype);
            n++;
        }
    } unit_type_iterate_end;

    improvement_iterate(pimprove) {
        if (n >= max) break;
        if (can_city_build_improvement_now(pcity, pimprove, RPT_CERTAIN)) {
            out[n].kind = VUT_IMPROVEMENT;
            out[n].value = improvement_number(pimprove);
            const char *iname = improvement_name_translation(pimprove);
            fc_strlcpy(out[n].name, iname ? iname : "?", sizeof(out[n].name));
            out[n].cost = impr_build_shield_cost(pcity, pimprove);
            out[n].is_current = (pcity->production.kind == VUT_IMPROVEMENT
                                  && pcity->production.value.building == pimprove);
            n++;
        }
    } improvement_iterate_end;

    return n;
}

int get_city_worklist(int city_id, WorklistEntry *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }
    struct city *pcity = player_city_by_number(pov, city_id);
    if (!pcity) {
        return 0;
    }

    int n = 0;
    int len = worklist_length(&pcity->worklist);
    for (int i = 0; i < len && n < max; i++) {
        struct universal prod;
        if (!worklist_peek_ith(&pcity->worklist, &prod, i)) {
            break;
        }
        out[n].kind = prod.kind;
        out[n].value = (prod.kind == VUT_UTYPE) ? utype_number(prod.value.utype)
                                                 : improvement_number(prod.value.building);
        universal_name_translation(&prod, out[n].name, sizeof(out[n].name));
        n++;
    }
    return n;
}

int get_city_buildings(int city_id, CityBuilding *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }
    struct city *pcity = player_city_by_number(pov, city_id);
    if (!pcity) {
        return 0;
    }

    int n = 0;
    city_built_iterate(pcity, pimprove) {
        if (n >= max) break;
        CityBuilding *b = &out[n++];
        memset(b, 0, sizeof(*b));
        b->id = improvement_number(pimprove);
        const char *iname = improvement_name_translation(pimprove);
        fc_strlcpy(b->name, iname ? iname : "?", sizeof(b->name));
        b->upkeep = city_improvement_upkeep(pcity, pimprove);
        b->is_wonder = is_wonder(pimprove);
        b->sell_gold = b->is_wonder ? 0 : impr_sell_gold(pimprove);

        enum test_result res = test_player_sell_building_now(pov, pcity, pimprove);
        b->can_sell = (res == TR_SUCCESS);
        if (!b->can_sell) {
            if (b->is_wonder) {
                fc_strlcpy(b->reason, "wonder", sizeof(b->reason));
            } else if (res == TR_ALREADY_SOLD) {
                fc_strlcpy(b->reason, "sold this turn", sizeof(b->reason));
            } else {
                fc_strlcpy(b->reason, "cannot sell", sizeof(b->reason));
            }
        }
    } city_built_iterate_end;
    return n;
}

void get_city_tiles(int city_id, CityTilesInfo *out)
{
    memset(out, 0, sizeof(*out));
    struct player *pov = get_pov_player();
    if (!pov) {
        return;
    }
    struct city *pcity = player_city_by_number(pov, city_id);
    if (!pcity) {
        return;
    }

    struct tile *ctile = city_tile(pcity);
    int cx, cy;
    index_to_native_pos(&cx, &cy, tile_index(ctile));
    int rsq = city_map_radius_sq_get(pcity);
    int r = 0;
    while ((r + 1) * (r + 1) <= rsq) r++;

    out->valid = true;
    out->radius_sq = rsq;
    out->specialists = city_specialists(pcity);
    if (city_styles && pcity->style >= 0) {
        fc_strlcpy(out->city_style, city_styles[pcity->style].graphic,
                   sizeof(out->city_style));
    }
    out->city_image = get_city_bonus(pcity, EFT_CITY_IMAGE);

    // Emit in ascending (dx + dy) order so isometric drawing is back-to-front.
    for (int sum = -2 * r; sum <= 2 * r; sum++) {
        for (int dx = -r; dx <= r; dx++) {
            int dy = sum - dx;
            if (dy < -r || dy > r || dx * dx + dy * dy > rsq) {
                continue;
            }
            if (out->count >= CITY_MAX_TILES) {
                return;
            }
            CityTile *ct = &out->tiles[out->count++];
            memset(ct, 0, sizeof(*ct));
            ct->dx = dx;
            ct->dy = dy;
            ct->tile_id = -1;

            struct tile *ptile = port_native_tile(cx + dx, cy + dy);
            if (!ptile || !city_map_includes_tile(pcity, ptile)
                || tile_get_known(ptile, pov) == TILE_UNKNOWN) {
                ct->status = CITY_TILE_OFF;
                continue;
            }
            int tx, ty;
            index_to_native_pos(&tx, &ty, tile_index(ptile));
            ct->tile_id = tile_index(ptile);
            ct->food = city_tile_output_now(pcity, ptile, O_FOOD);
            ct->shields = city_tile_output_now(pcity, ptile, O_SHIELD);
            ct->trade = city_tile_output_now(pcity, ptile, O_TRADE);
            ct->terrain = get_tile_type(tx, ty);
            ct->water = ct->terrain == TERRAIN_OCEAN ? get_tile_water(tx, ty) : WATER_NONE;
            if (is_free_worked(pcity, ptile)) {
                ct->status = CITY_TILE_CENTER;
                ct->city_walls = get_city_bonus(pcity, EFT_VISIBLE_WALLS) > 0;
            } else if (tile_worked(ptile) == pcity) {
                ct->status = CITY_TILE_WORKED;
            } else if (tile_worked(ptile) != NULL) {
                ct->status = CITY_TILE_OTHER_CITY;
            } else if (!city_can_work_tile(pcity, ptile)) {
                ct->status = CITY_TILE_BLOCKED;
            } else {
                ct->status = CITY_TILE_FREE;
            }
            extra_type_iterate(pextra) {
                if (tile_has_extra(ptile, pextra)) {
                    const char *rname = extra_rule_name(pextra);
                    if (strcasecmp(rname, "River") == 0) ct->has_river = true;
                    else if (strcasecmp(rname, "Irrigation") == 0) ct->has_irrigation = true;
                    else if (strcasecmp(rname, "Farmland") == 0) ct->has_farmland = true;
                    else if (strcasecmp(rname, "Mine") == 0) ct->has_mine = true;
                    else if (strcasecmp(rname, "Road") == 0) ct->has_road = true;
                    else if (strcasecmp(rname, "Railroad") == 0) ct->has_rail = true;
                }
            } extra_type_iterate_end;
        }
    }
}

int get_city_specialists(int city_id, CitySpecialist *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }
    struct city *pcity = player_city_by_number(pov, city_id);
    if (!pcity) {
        return 0;
    }

    int n = 0;
    normal_specialist_type_iterate(sp) {
        if (n >= max) break;
        const struct specialist *psp = specialist_by_number(sp);
        CitySpecialist *s = &out[n++];
        memset(s, 0, sizeof(*s));
        s->id = sp;
        const char *sname = specialist_plural_translation(psp);
        const char *sabbrev = specialist_abbreviation_translation(psp);
        fc_strlcpy(s->name, sname ? sname : "?", sizeof(s->name));
        fc_strlcpy(s->abbrev, sabbrev ? sabbrev : "?", sizeof(s->abbrev));
        s->count = pcity->specialists[sp];
        s->lux = get_specialist_output(pcity, sp, O_LUXURY);
        s->sci = get_specialist_output(pcity, sp, O_SCIENCE);
        s->gold = get_specialist_output(pcity, sp, O_GOLD);
        s->allowed = city_can_use_specialist(pcity, sp);
    } normal_specialist_type_iterate_end;
    return n;
}

void get_civ_info(CivInfo *out)
{
    memset(out, 0, sizeof(*out));

    struct player *pov = get_pov_player();
    if (!pov) {
        return;
    }

    out->gold = pov->economic.gold;
    out->gold_per_turn = player_get_expected_income(pov);
    out->tax = pov->economic.tax;
    out->lux = pov->economic.luxury;
    out->sci = pov->economic.science;
    out->max_rate = get_player_bonus(pov, EFT_MAX_RATES);

    struct research *research = research_get(pov);
    out->researching = research->researching;
    const char *rname = research_advance_name_translation(research, research->researching);
    if (rname) {
        fc_strlcpy(out->research_name, rname, sizeof(out->research_name));
    }
    out->bulbs = research->bulbs_researched;
    out->bulbs_needed = research_total_bulbs_required(research, research->researching, FALSE);

    int bulbs_per_turn = 0;
    city_list_iterate(pov->cities, pcity) {
        bulbs_per_turn += pcity->surplus[O_SCIENCE];
    } city_list_iterate_end;

    if (out->bulbs >= out->bulbs_needed) {
        out->research_turns = 0;
    } else if (bulbs_per_turn > 0) {
        out->research_turns = (out->bulbs_needed - out->bulbs + bulbs_per_turn - 1) / bulbs_per_turn;
    } else {
        out->research_turns = -1; // no science surplus - undeterminable
    }

    struct government *gov = government_of_player(pov);
    out->government_id = gov ? government_number(gov) : -1;
    const char *gname = gov ? government_name_translation(gov) : NULL;
    if (gname) {
        fc_strlcpy(out->government_name, gname, sizeof(out->government_name));
    }

    // pplayer->target_government is set for the whole revolution (including
    // its anarchy period) and cleared back to NULL the instant
    // government_change() lands the new government - see server/plrhand.c.
    if (pov->target_government) {
        out->target_government_id = government_number(pov->target_government);
        int turns = pov->revolution_finishes - game.info.turn;
        out->revolution_turns = turns > 0 ? turns : 0;
    } else {
        out->target_government_id = -1;
        out->revolution_turns = 0;
    }
}

int get_governments(GovOption *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }

    int n = 0;
    governments_iterate(pgov) {
        if (n >= max) break;
        out[n].gov_id = government_number(pgov);
        const char *gname = government_name_translation(pgov);
        fc_strlcpy(out[n].name, gname ? gname : "?", sizeof(out[n].name));
        out[n].available = can_change_to_government(pov, pgov);
        n++;
    } governments_iterate_end;

    return n;
}

int get_other_players(PlayerOption *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }

    int n = 0;
    players_iterate(pplayer) {
        if (n >= max) break;
        if (pplayer == pov || is_barbarian(pplayer) || !pplayer->is_alive) {
            continue;
        }
        out[n].player_id = player_number(pplayer);
        const char *nm = player_name(pplayer);
        fc_strlcpy(out[n].name, nm ? nm : "?", sizeof(out[n].name));
        out[n].offer = offer_waits(pov, pplayer);
        out[n].diplstate = (int)player_diplstate_get(pov, pplayer)->type;
        n++;
    } players_iterate_end;

    return n;
}

// Short human-readable label for one treaty clause
// (DiploInfo.clauses[].desc) - covers the full enum, not just the four
// types this port's UI can add, since an AI counterpart's own
// proposal (e.g. a first-contact ceasefire, dai_diplomacy_suggest()) can
// appear in a treaty the pov player didn't initiate.
static void describe_clause(int type, int value, char *buf, size_t bufsz)
{
    switch (type) {
    case CLAUSE_ADVANCE: {
        const char *nm = advance_rule_name(advance_by_number(value));
        snprintf(buf, bufsz, "Tech: %s", nm ? nm : "?");
        break;
    }
    case CLAUSE_GOLD:
        snprintf(buf, bufsz, "%d Gold", value);
        break;
    case CLAUSE_MAP:
        fc_strlcpy(buf, "World Map", bufsz);
        break;
    case CLAUSE_SEAMAP:
        fc_strlcpy(buf, "Sea Map", bufsz);
        break;
    case CLAUSE_CITY: {
        struct city *pcity = game_city_by_number(value);
        const char *nm = pcity ? city_name_get(pcity) : NULL;
        snprintf(buf, bufsz, "City: %s", nm ? nm : "?");
        break;
    }
    case CLAUSE_CEASEFIRE:
        fc_strlcpy(buf, "Ceasefire", bufsz);
        break;
    case CLAUSE_PEACE:
        fc_strlcpy(buf, "Peace", bufsz);
        break;
    case CLAUSE_ALLIANCE:
        fc_strlcpy(buf, "Alliance", bufsz);
        break;
    case CLAUSE_VISION:
        fc_strlcpy(buf, "Shared Vision", bufsz);
        break;
    case CLAUSE_EMBASSY:
        fc_strlcpy(buf, "Embassy", bufsz);
        break;
    case CLAUSE_SHARED_TILES:
        fc_strlcpy(buf, "Shared Tiles", bufsz);
        break;
    default:
        fc_strlcpy(buf, "?", bufsz);
        break;
    }
}

void get_diplo_info(int counterpart_id, DiploInfo *out)
{
    memset(out, 0, sizeof(*out));
    out->counterpart_id = counterpart_id;

    struct player *pov = get_pov_player();
    struct player *other = player_by_number(counterpart_id);
    if (!pov || !other) {
        return;
    }

    struct treaty *ptreaty = find_treaty(pov, other);
    if (!ptreaty) {
        return; // no meeting open - active stays false
    }

    out->active = true;
    if (ptreaty->plr0 == pov) {
        out->accept_self = ptreaty->accept0;
        out->accept_other = ptreaty->accept1;
    } else {
        out->accept_self = ptreaty->accept1;
        out->accept_other = ptreaty->accept0;
    }

    int n = 0;
    clause_list_iterate(ptreaty->clauses, pclause) {
        if (n >= DIPLO_MAX_CLAUSES) break;
        out->clauses[n].type = (int)pclause->type;
        out->clauses[n].value = pclause->value;
        if (is_pact_clause(pclause->type)) {
            out->clauses[n].giver = CLAUSE_FROM_BOTH;
        } else if (pclause->from == pov) {
            out->clauses[n].giver = CLAUSE_FROM_SELF;
        } else {
            out->clauses[n].giver = CLAUSE_FROM_OTHER;
        }
        describe_clause(pclause->type, pclause->value,
                        out->clauses[n].desc, sizeof(out->clauses[n].desc));
        n++;
    } clause_list_iterate_end;
    out->clause_count = n;
}

static int cmp_treaty_option_text(const void *a, const void *b)
{
    const TreatyOption *oa = (const TreatyOption *)a;
    const TreatyOption *ob = (const TreatyOption *)b;
    return fc_strcasecmp(oa->text, ob->text);
}

static void add_treaty_opt(TreatyOption *out, int *n, int max,
                           ClauseGiver giver, int type, int value,
                           bool is_gold, bool selectable,
                           const char *text, const char *note)
{
    if (*n >= max) {
        return;
    }
    TreatyOption *o = &out[(*n)++];
    memset(o, 0, sizeof(*o));
    o->type = type;
    o->value = value;
    o->giver = giver;
    o->is_gold = is_gold;
    o->selectable = selectable;
    fc_strlcpy(o->text, text ? text : "", sizeof(o->text));
    fc_strlcpy(o->note, note ? note : "", sizeof(o->note));
}

int get_treaty_options(int counterpart_id, ClauseGiver giver, TreatyOption *out, int max)
{
    if (!out || max <= 0) {
        return 0;
    }
    struct player *pov = get_pov_player();
    struct player *other = player_by_number(counterpart_id);
    if (!pov || !other || pov == other) {
        return 0;
    }
    struct treaty *ptreaty = find_treaty(pov, other);
    if (!ptreaty) {
        return 0;
    }

    int n = 0;
    if (treaty_is_full(ptreaty)) {
        if (giver != CLAUSE_FROM_BOTH) {
            add_treaty_opt(out, &n, max, giver, -1, 0, false, false,
                           "The treaty is full. Remove a clause first.", "");
        }
        return n;
    }
    if (giver == CLAUSE_FROM_BOTH) {
        static const struct { enum clause_type type; const char *label; } PACTS[] = {
            { CLAUSE_CEASEFIRE, "Ceasefire" },
            { CLAUSE_PEACE,     "Peace" },
            { CLAUSE_ALLIANCE,  "Alliance" },
        };
        for (int i = 0; i < (int)ARRAY_SIZE(PACTS); i++) {
            if (treaty_pact_legal(pov, other, ptreaty, PACTS[i].type)) {
                add_treaty_opt(out, &n, max, CLAUSE_FROM_BOTH,
                               (int)PACTS[i].type, 0, false, true, PACTS[i].label, "");
            }
        }
        return n;
    }

    struct player *pfrom = (giver == CLAUSE_FROM_OTHER) ? other : pov;
    struct player *pto = (pfrom == pov) ? other : pov;
    bool know_other = (giver == CLAUSE_FROM_SELF) || team_has_embassy(pov->team, other);

    // Order: embassy, sea map, world map, shared vision, gold, then technologies.
    if (treaty_clause_reqs_ok(pfrom, pto, CLAUSE_EMBASSY)
        && !player_has_real_embassy(pto, pfrom)
        && !treaty_has_clause(ptreaty, pfrom, CLAUSE_EMBASSY, 0, false)) {
        add_treaty_opt(out, &n, max, giver, DIPLO_CLAUSE_EMBASSY, 0,
                       false, true, "Embassy", "");
    }
    if (treaty_clause_reqs_ok(pfrom, pto, CLAUSE_SEAMAP)
        && !treaty_has_clause(ptreaty, pfrom, CLAUSE_SEAMAP, 0, false)) {
        add_treaty_opt(out, &n, max, giver, DIPLO_CLAUSE_SEAMAP, 0,
                       false, true, "Sea Map", "");
    }
    if (treaty_clause_reqs_ok(pfrom, pto, CLAUSE_MAP)
        && !treaty_has_clause(ptreaty, pfrom, CLAUSE_MAP, 0, false)) {
        add_treaty_opt(out, &n, max, giver, DIPLO_CLAUSE_MAP, 0,
                       false, true, "World Map", "");
    }
    if (treaty_clause_reqs_ok(pfrom, pto, CLAUSE_VISION)
        && !gives_shared_vision(pfrom, pto)
        && !treaty_has_clause(ptreaty, pfrom, CLAUSE_VISION, 0, false)) {
        add_treaty_opt(out, &n, max, giver, DIPLO_CLAUSE_VISION, 0,
                       false, true, "Shared Vision", "");
    }

    if (treaty_clause_reqs_ok(pfrom, pto, CLAUSE_GOLD)) {
        if (!know_other) {
            add_treaty_opt(out, &n, max, giver, -1, 0, false, false,
                           "You need an embassy to see their gold", "");
        } else if (pfrom->economic.gold > 0
                   && !treaty_has_clause(ptreaty, pfrom, CLAUSE_GOLD, 0, false)) {
            char note[24];
            fc_snprintf(note, sizeof(note), "max %d", pfrom->economic.gold);
            add_treaty_opt(out, &n, max, giver, DIPLO_CLAUSE_GOLD,
                           pfrom->economic.gold, true, true, "Gold", note);
        }
    }

    if (treaty_clause_reqs_ok(pfrom, pto, CLAUSE_ADVANCE)) {
        if (!know_other) {
            add_treaty_opt(out, &n, max, giver, -1, 0, false, false,
                           "You need an embassy to see their technologies", "");
        } else {
            const struct research *gr = research_get(pfrom);
            const struct research *rr = research_get(pto);
            int tech_start = n;
            advance_iterate(padvance) {
                if (n >= max) break;
                Tech_type_id tech = advance_number(padvance);
                if (tech == A_NONE || !valid_advance_by_number(tech)) {
                    continue;
                }
                if (research_invention_state(gr, tech) != TECH_KNOWN) {
                    continue;
                }
                if (research_invention_state(rr, tech) == TECH_KNOWN) {
                    continue;
                }
                if (!research_invention_gettable(rr, tech, game.info.tech_trade_allow_holes)) {
                    continue;
                }
                if (treaty_has_clause(ptreaty, pfrom, CLAUSE_ADVANCE, tech, true)) {
                    continue;
                }
                const char *tname = research_advance_name_translation(gr, tech);
                add_treaty_opt(out, &n, max, giver, DIPLO_CLAUSE_ADVANCE, tech,
                               false, true, tname ? tname : "?", "Tech");
            } advance_iterate_end;
            if (n - tech_start > 1) {
                qsort(&out[tech_start], (size_t)(n - tech_start),
                      sizeof(TreatyOption), cmp_treaty_option_text);
            }
        }
    }
    return n;
}

// The state reads from the engine, so the panel can say what a cancel leads
// to even when the AI refused the meeting. Clear the rest, as get_diplo_info().
void get_diplo_state(int counterpart_id, DiploState *out)
{
    memset(out, 0, sizeof(*out));
    out->state = DS_NO_CONTACT;
    out->cancel_state = DS_NO_CONTACT;
    out->cancel = CANCEL_NOT_POSSIBLE;

    struct player *pov = get_pov_player();
    struct player *other = player_by_number(counterpart_id);
    if (!pov || !other || pov == other) {
        return;
    }

    struct player_diplstate *ds = player_diplstate_get(pov, other);
    out->state = (int)ds->type;
    // Only these two end by themselves, so only they have turns left.
    if (ds->type == DS_CEASEFIRE || ds->type == DS_ARMISTICE) {
        out->turns_left = ds->turns_left;
    }
    out->cancel_state = (int)cancel_pact_result(ds->type);
    switch (pplayer_can_cancel_treaty(pov, other)) {
    case DIPL_OK:
        out->cancel = CANCEL_ALLOWED;
        break;
    case DIPL_SENATE_BLOCKING:
        out->cancel = CANCEL_SENATE;
        break;
    default:
        break;
    }

    out->human = !is_ai(other);
    if (is_ai(other)) {
        const char *att = love_text(other->ai_common.love[player_index(pov)]);
        fc_strlcpy(out->attitude, att ? att : "", sizeof(out->attitude));
    }
    const char *oname = player_name(other);
    for (int i = 0; i < MAX_AI_REPLIES; i++) {
        if (oname && s_ai_replies[i].to == human_index(pov)
            && strcmp(s_ai_replies[i].name, oname) == 0) {
            fc_strlcpy(out->last_reply, s_ai_replies[i].text, sizeof(out->last_reply));
            break;
        }
    }
}

int get_researchable(TechOption *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }
    struct research *research = research_get(pov);

    int n = 0;
    advance_iterate(padvance) {
        if (n >= max) break;
        Tech_type_id tech = advance_number(padvance);
        if (research_invention_state(research, tech) == TECH_PREREQS_KNOWN) {
            out[n].tech = tech;
            const char *tname = research_advance_name_translation(research, tech);
            fc_strlcpy(out[n].name, tname ? tname : "?", sizeof(out[n].name));
            n++;
        }
    } advance_iterate_end;

    return n;
}

// Tier memo for get_tech_tree()'s compute_tech_tier() below - sized to
// A_LAST (common/tech.h) so any ruleset's real tech ids fit regardless of
// how many techs it defines. Recomputed from scratch (memset) on every
// get_tech_tree() call rather than invalidated incrementally - cheap at
// ~90 techs and this project's established pattern (every get_*_info()
// recomputes its derived state fresh each !busy frame rather than tracking
// staleness).
static int  s_tech_tier[A_LAST];
static bool s_tech_tier_done[A_LAST];

// tier(A_NONE) = 0 (the "no prerequisite" root); tier(t) = 1 + max(tier of
// its AR_ONE/AR_TWO prereqs, each treated as 0 if A_NONE). Freeciv's tech
// graph is a DAG by construction (a tech can only require techs that exist
// before it), so plain memoized recursion terminates without needing an
// in-progress cycle guard.
static int compute_tech_tier(Tech_type_id tech)
{
    if (tech == A_NONE) {
        return 0;
    }
    if (s_tech_tier_done[tech]) {
        return s_tech_tier[tech];
    }
    int t1 = compute_tech_tier(advance_required(tech, AR_ONE));
    int t2 = compute_tech_tier(advance_required(tech, AR_TWO));
    int tier = 1 + (t1 > t2 ? t1 : t2);
    s_tech_tier[tech] = tier;
    s_tech_tier_done[tech] = true;
    return tier;
}

int get_tech_tree(TechNode *out, int max)
{
    struct player *pov = get_pov_player();
    if (!pov) {
        return 0;
    }
    struct research *research = research_get(pov);

    memset(s_tech_tier_done, 0, sizeof(s_tech_tier_done));

    int n = 0;
    advance_iterate(padvance) {
        if (n >= max) break;
        Tech_type_id tech = advance_number(padvance);
        out[n].tech = tech;
        const char *tname = research_advance_name_translation(research, tech);
        fc_strlcpy(out[n].name, tname ? tname : "?", sizeof(out[n].name));
        out[n].state = (int)research_invention_state(research, tech);
        out[n].tier = compute_tech_tier(tech);
        n++;
    } advance_iterate_end;

    // Stable insertion sort by tier - keeps each tier's techs in their
    // original (tech-id) relative order while making every same-tier run
    // contiguous, which is what render.c's row-walk
    // depends on. n is small (~90 for classic), so O(n^2) is negligible.
    for (int i = 1; i < n; i++) {
        TechNode key = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].tier > key.tier) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = key;
    }

    return n;
}

static bool is_savegame_name(const char *name)
{
    static const char *SUFFIX = ".sav.gz";
    const size_t suffix_len = 7; // strlen(".sav.gz")
    size_t len = strlen(name);
    return len > suffix_len && strcmp(name + len - suffix_len, SUFFIX) == 0;
}

// --- Load-order index (port-owned recency truth) ----------------------------
// The picker shows the newest saves first, but the SD card can't tell us which
// those are: overwriting a file (every autosave does) keeps its old directory
// position, and st_mtime doesn't tell saves apart on this archive.
//
// So .saveindex records the order: one "<size> <name>" line per write, newest
// last. Opening the picker appends every save whose size differs from its latest
// line, because that means it was written since. A re-saved file practically
// always changes size, so this also covers autosaves without a hook in the
// server. Then the index is rewritten with one line per existing file.
#define SAVE_INDEX_PATH  "sdmc:/3ds/freeciv/saves/.saveindex"
#define SAVE_INDEX_CAP   1000 // saves beyond that are missing in the list

typedef struct { char name[64]; long size; } SaveIndexEntry;

// The size of the file that readdir() has just returned.
static long saves_file_size(DIR *d, const char *dir, const char *name)
{
#ifdef __3DS__
    // The listing already contains it. A stat() for each file took 44 ms on the
    // console, 8.6 s for 194 saves.
    const archive_dir_t *list = d->dirData->dirStruct;
    if (list->magic == ARCHIVE_DIRITER_MAGIC && list->index >= 0 && (size_t)list->index < list->size) {
        return (long)list->entry_data[list->index].fileSize;
    }
#endif
    char path[128];
    fc_snprintf(path, sizeof(path), "%s/%s", dir, name);
    struct stat st;
    return (stat(path, &st) == 0) ? (long)st.st_size : -1;
}

// Only the names that save_game_auto() makes: freeciv-T0087-Y-3914-auto.sav.gz,
// or -final for the end of a game. All others belong to the player.
static bool is_autosave_name(const char *name)
{
    int len = 0;
    if (sscanf(name, "freeciv-T%*d-Y%*d-%n", &len) < 0 || len == 0) {
        return false;
    }
    return !strcmp(name + len, "auto.sav.gz") || !strcmp(name + len, "final.sav.gz");
}

// Updates the index, and lists the newest `max` saves in out. `written` is a file
// that was just saved, or NULL: it becomes the newest even if its size is the same.
// Deletes up to `max_delete` of the oldest autosaves and counts them in *deleted.
static int scan_saves(SaveFile *out, int max, const char *written, int max_delete, int *deleted)
{
    static const char *SAVES_DIR = "sdmc:/3ds/freeciv/saves";
    static SaveIndexEntry idx[SAVE_INDEX_CAP];
    static char existing[SAVE_INDEX_CAP][64];
    int nidx = 0, nexist = 0;

    // 1. Load the existing order index (oldest-first).
    FILE *f = fopen(SAVE_INDEX_PATH, "r");
    if (f) {
        char line[160];
        while (nidx < SAVE_INDEX_CAP && fgets(line, sizeof(line), f)) {
            long sz;
            char nm[64];
            if (sscanf(line, "%ld %63s", &sz, nm) == 2) {
                idx[nidx].size = sz;
                fc_strlcpy(idx[nidx].name, nm, sizeof(idx[nidx].name));
                nidx++;
            }
        }
        fclose(f);
    }

    // 2. Scan the directory. Record every real save name (readdir is the
    //    authoritative existence check), and append a fresh index record when a
    //    file is new or its size changed since its latest record.
    DIR *dir = opendir(SAVES_DIR);
    if (!dir) {
        return 0;
    }
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (!is_savegame_name(ent->d_name)) {
            continue;
        }
        if (nexist < SAVE_INDEX_CAP) {
            fc_strlcpy(existing[nexist++], ent->d_name, sizeof(existing[0]));
        }
        long dsize = saves_file_size(dir, SAVES_DIR, ent->d_name);
        long last = 0;
        bool found = false;
        for (int i = nidx - 1; i >= 0; i--) {
            if (strcmp(idx[i].name, ent->d_name) == 0) {
                last = idx[i].size;
                found = true;
                break;
            }
        }
        // New file -> record it (size may be -1 if stat hiccuped; it still gets
        // an entry so it can never silently vanish from the picker). Known file
        // -> only bump to newest on a real, positive size change.
        bool bump = !found || (dsize >= 0 && dsize != last)
                    || (written && !strcmp(written, ent->d_name));
        if (bump && nidx < SAVE_INDEX_CAP) {
            idx[nidx].size = dsize;
            fc_strlcpy(idx[nidx].name, ent->d_name, sizeof(idx[nidx].name));
            nidx++;
        }
    }
    closedir(dir);

    // 3. Delete the oldest autosaves. A deleted file is no longer in existing[],
    //    so the steps below drop it.
    int autosaves = 0;
    for (int e = 0; e < nexist; e++) {
        autosaves += is_autosave_name(existing[e]);
    }
    for (int i = 0; i < nidx && autosaves > KEEP_AUTOSAVES && *deleted < max_delete; i++) {
        bool newer_record = false;
        for (int k = i + 1; k < nidx && !newer_record; k++) {
            newer_record = !strcmp(idx[k].name, idx[i].name);
        }
        if (newer_record || !is_autosave_name(idx[i].name)) {
            continue;
        }
        for (int e = 0; e < nexist; e++) {
            char path[128];
            if (strcmp(existing[e], idx[i].name) != 0) {
                continue;
            }
            fc_snprintf(path, sizeof(path), "%s/%s", SAVES_DIR, existing[e]);
            if (remove(path) == 0) {
                existing[e][0] = '\0';
                autosaves--;
                (*deleted)++;
            }
            break;
        }
    }

    // 4. Emit the newest `max` DISTINCT names that still exist (newest first).
    int n = 0;
    for (int i = nidx - 1; i >= 0 && n < max; i--) {
        bool dup = false;
        for (int j = 0; j < n; j++) {
            if (strcmp(out[j].filename, idx[i].name) == 0) { dup = true; break; }
        }
        if (dup) {
            continue;
        }
        bool exists = false;
        for (int e = 0; e < nexist; e++) {
            if (strcmp(existing[e], idx[i].name) == 0) { exists = true; break; }
        }
        if (!exists) {
            continue;
        }
        fc_strlcpy(out[n].filename, idx[i].name, sizeof(out[n].filename));
        n++;
    }

    // 5. Rewrite the index compacted: latest record per still-existing file, in
    //    chronological order.
    f = fopen(SAVE_INDEX_PATH, "w");
    if (f) {
        for (int i = 0; i < nidx; i++) {
            bool superseded = false;
            for (int k = i + 1; k < nidx; k++) {
                if (strcmp(idx[k].name, idx[i].name) == 0) { superseded = true; break; }
            }
            if (superseded) {
                continue;
            }
            bool exists = false;
            for (int e = 0; e < nexist; e++) {
                if (strcmp(existing[e], idx[i].name) == 0) { exists = true; break; }
            }
            if (!exists) {
                continue;
            }
            fprintf(f, "%ld %s\n", idx[i].size, idx[i].name);
        }
        fclose(f);
    }

    return n;
}

int get_save_files(SaveFile *out, int max)
{
    int deleted = 0;
    return scan_saves(out, max, NULL, 0, &deleted);
}

int saves_after_autosave(const char *name)
{
    char file[80];
    int deleted = 0;
    if (!name || !g_options.tidy_autosaves) {
        return 0;
    }
    fc_snprintf(file, sizeof(file), "%s.sav.gz", name);
    if (is_autosave_name(file)) {
        scan_saves(NULL, 0, file, TIDY_AT_ONCE, &deleted);
    }
    return deleted;
}

bool has_road_at(int x, int y)
{
    struct tile *ptile = port_native_tile(x, y);
    if (!ptile) return false;
    static struct extra_type *road_extra = NULL;
    if (!road_extra) road_extra = extra_type_by_rule_name("Road");
    return road_extra && tile_has_extra(ptile, road_extra);
}

bool has_rail_at(int x, int y)
{
    struct tile *ptile = port_native_tile(x, y);
    if (!ptile) return false;
    static struct extra_type *rail_extra = NULL;
    if (!rail_extra) rail_extra = extra_type_by_rule_name("Railroad");
    return rail_extra && tile_has_extra(ptile, rail_extra);
}

bool has_maglev_at(int x, int y)
{
    struct tile *ptile = port_native_tile(x, y);
    if (!ptile) return false;
    static struct extra_type *maglev_extra = NULL;
    if (!maglev_extra) maglev_extra = extra_type_by_rule_name("Maglev");
    return maglev_extra && tile_has_extra(ptile, maglev_extra);
}

bool has_river_at(int x, int y)
{
    struct tile *ptile = port_native_tile(x, y);
    if (!ptile) return false;
    static struct extra_type *river_extra = NULL;
    if (!river_extra) river_extra = extra_type_by_rule_name("River");
    return river_extra && tile_has_extra(ptile, river_extra);
}

