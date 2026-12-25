#ifndef GAME_LOOP_H
#define GAME_LOOP_H

#include <3ds.h>

typedef enum {
    TERRAIN_OCEAN,
    TERRAIN_GRASSLAND,
    TERRAIN_PLAINS,
    TERRAIN_DESERT,
    TERRAIN_TUNDRA,
    TERRAIN_SWAMP,
    TERRAIN_JUNGLE,
    TERRAIN_HILLS,
    TERRAIN_FOREST,
    TERRAIN_MOUNTAINS,
    TERRAIN_ARCTIC
} TerrainType;

// 8-way move directions for freeciv_request_unit_move(), independent of
// Freeciv's own direction8 enum so the UI doesn't need any freeciv headers.
typedef enum {
    MOVE_DIR_NORTH,
    MOVE_DIR_NORTHEAST,
    MOVE_DIR_EAST,
    MOVE_DIR_SOUTHEAST,
    MOVE_DIR_SOUTH,
    MOVE_DIR_SOUTHWEST,
    MOVE_DIR_WEST,
    MOVE_DIR_NORTHWEST
} MoveDir;

// Context-dependent unit actions for freeciv_request_unit_action().
typedef enum {
    // Toggle: Fortify if not already fortified/fortifying, else Sentry.
    UNIT_ACTION_FORTIFY_SENTRY,
    // Whatever the selected unit can usefully do in place: Found City for a
    // Settler, else Build Road/Irrigate/Mine (first available) for a Worker.
    // Leaves a message for freeciv_take_action_notice() unless it founded a
    // city, which is visible by itself.
    UNIT_ACTION_CONTEXT,
    // Immediately destroys the unit (no shield recovery - a direct wipe,
    // not the ruleset action-enabler-gated Disband Unit).
    UNIT_ACTION_DISBAND
} UnitActionKind;

// Snapshot of what occupies a single map tile, read from the in-process
// Freeciv server state. Owner fields are player indices, or -1 if absent.
typedef struct {
    TerrainType terrain;
    int  unit_owner;   // player index of the top unit, or -1
    int  unit_id;      // server-side id of the top unit, or -1
    int  num_units;
    int  city_owner;   // player index of the city, or -1
    int  city_id;      // server-side id of the city, or -1 (pass to get_city_info())
    int  city_size;
    char unit_name[48];
    char unit_activity[32]; // set by tile_info_show_unit() only; empty if idle
    char unit_carry[32];    // set by tile_info_show_unit() only; "Cargo 1/2", "Aboard Trireme" or empty
    char city_name[48];
    char city_style[32]; // ruleset graphic tag, such as "city.classical"
    int  city_image;     // 0 to 4, grows with the city
    bool city_walls;
    bool city_occupied;  // has units in it

    // Extras/Overlays
    bool has_river;
    bool has_road;
    bool has_rail;
    bool has_maglev;
    bool has_mine;
    bool has_irrigation;
    bool has_farmland;
    bool has_village;   // goody hut
    bool has_pollution;
    bool has_fallout;
    bool has_oil_well;
    bool has_fortress;
    bool has_airbase;
    bool has_buoy;
    bool has_ruins;

    char resource_tag[48]; // ruleset graphic tag for resource, empty if none

    // Vision / Fog of War
    int visibility;    // 0 = unknown, 1 = fogged (known unseen), 2 = seen (fully visible)
    int darkness_idx;  // 4-bit cardinal mask (0 to 15) for transition to unknown

    // Borders
    int tile_owner;    // player index of owner, or -1
    bool border_n;
    bool border_s;
    bool border_e;
    bool border_w;
} TileInfo;

typedef struct {
    TerrainType terrain;
    int visibility;
    int unit_owner;
    int city_owner;
} MinimapTileInfo;

// What a tile is worth, for the top screen. Separate from TileInfo because
// working out the yields is too slow to do for every tile drawn on the map.
typedef struct {
    bool explored;      // false: nothing below is filled in
    char terrain[32];
    char extras[80];    // "River, Road, Silk"; empty if there are none
    int  food, shields, trade;
} TileDetails;

// One line of the message log. Long messages are split over several lines.
#define MESSAGE_LINE_LEN 72
typedef struct {
    char text[MESSAGE_LINE_LEN];
    int  turn;
} MessageLine;


// Cap on how many garrisoned units a CityInfo snapshot can enumerate
// individually - population loop clamps to this.
#define CITY_MAX_GARRISON 16

// Snapshot of a pov-owned city's display state, read from the in-process
// Freeciv server state. Mirrors TileInfo's contract: filled only while
// !fc3ds_server_is_busy(), never held across frames as a raw pointer.
typedef struct {
    bool valid;              // false if city_id no longer resolves / not pov's
    int  city_id;
    char name[48];
    int  owner;              // player index
    int  size;
    int  food_stock, food_needed;
    int  shield_stock;
    int  surplus[6];         // indexed by O_FOOD,O_SHIELD,O_TRADE,O_GOLD,O_LUXURY,O_SCIENCE
    char producing[48];
    int  prod_cost;
    int  prod_turns;
    int  grow_turns;         // <0 => not growing (shrinking or stagnant)
    bool can_buy;
    int  buy_cost;
    int  garrison_count;                          // # of pov-owned units in the city, clamped to CITY_MAX_GARRISON
    int  garrison_ids[CITY_MAX_GARRISON];          // server-side unit ids, parallel to garrison_names
    char garrison_names[CITY_MAX_GARRISON][32];
    int  happy, content, unhappy, angry;           // from feel[CITIZEN_*][FEELING_FINAL]
    bool celebrating;                              // city_celebrating()
    bool is_happy;                                 // city_happy()
    bool is_unhappy;                               // city_unhappy()
    bool in_disorder;                              // pcity->anarchy != 0
    bool did_sell;                                 // pcity->did_sell (1 sale per city and turn)
} CityInfo;

// One entry in a city's list of currently-buildable units/improvements.
typedef struct {
    int  kind;        // enum universals_n: VUT_IMPROVEMENT or VUT_UTYPE
    int  value;        // improvement_number() / utype_number()
    char name[48];
    int  cost;
    bool is_current;   // matches pcity->production
} BuildOption;

// One entry in a city's worklist - same (kind, value) shape
// as BuildOption, since a worklist entry is a struct universal exactly like
// a buildable option is.
typedef struct {
    int  kind;
    int  value;
    char name[48];
} WorklistEntry;

// Snapshot of the pov player's civilization-level state (economy + research).
typedef struct {
    int  gold;
    int  gold_per_turn;
    int  tax, lux, sci;
    int  max_rate;
    int  researching;        // tech id; A_UNSET/A_FUTURE are valid values
    char research_name[48];
    int  bulbs, bulbs_needed;
    int  research_turns;     // -1 if undeterminable (no science surplus)
    int  government_id;         // Government_type_id of the current government
    char government_name[48];
    int  target_government_id;  // Government_type_id mid-revolution is switching to, -1 if none
    int  revolution_turns;      // turns until target_government_id takes effect, 0 if none
} CivInfo;

// Everything the top screen shows besides the selected tile's TileInfo.
#define HUD_MESSAGE_LINES 3
#define MESSAGE_LOG_LINES 200 // how far back the message history goes
typedef struct {
    CivInfo civ;
    TileDetails tile;
    MessageLine messages[HUD_MESSAGE_LINES]; // oldest first
    int message_count;
    char person[64]; // who has the console, empty if there is only one person
} HudInfo;

// One entry in the list of governments the pov player could revolt to.
// available mirrors can_change_to_government() so the
// panel can grey out (and refuse taps on) ones the player can't switch to.
typedef struct {
    int  gov_id;
    char name[48];
    bool available;
} GovOption;

// One entry in the list of techs the pov player could switch research to.
typedef struct {
    int  tech;
    char name[48];
} TechOption;

// One entry in the full tech tree - every tech in the
// ruleset, not just the currently-researchable subset TechOption covers.
// get_tech_tree() returns these tier-sorted (stable, ascending) so a
// consecutive run sharing the same tier is one displayable row - render.c's
// tiered tree view and its hit-test rely on that ordering, not just the
// tier field itself.
typedef struct {
    int  tech;
    char name[48];
    int  state;   // enum tech_state: TECH_UNKNOWN=0, TECH_PREREQS_KNOWN=1, TECH_KNOWN=2
    int  tier;    // 1 + max(tier of AR_ONE/AR_TWO prereqs), 0 prereqs -> tier 1
} TechNode;

// One entry in the list of other players the pov player could open a
// diplomacy meeting with. Excludes pov itself and
// barbarians (get_other_players()'s job, not the caller's).
typedef struct {
    int  player_id;
    char name[48];
    bool offer;     // another person at this console waits for an answer to a treaty
    int  diplstate; // enum diplstate_type: DS_ARMISTICE=0,WAR=1,CEASEFIRE=2,PEACE=3,ALLIANCE=4,NO_CONTACT=5
} PlayerOption;

// Who gives a treaty clause (or both for a symmetric pact).
typedef enum {
    CLAUSE_FROM_SELF = 0,
    CLAUSE_FROM_OTHER,
    CLAUSE_FROM_BOTH
} ClauseGiver;

// One clause in an open treaty. desc is a
// precomputed short label ("Peace", "50 Gold", ...) so the panel never
// needs freeciv's per-clause-type formatting logic.
#define DIPLO_MAX_CLAUSES 16
typedef struct {
    int         type;   // enum clause_type (common/diptreaty.h) - network-protocol-stable ids
    int         value;
    ClauseGiver giver;
    char        desc[48];
} ClauseInfo;

// Clause type ids for freeciv_request_diplomacy_add_clause()/_remove_clause()
// - mirror common/diptreaty.h's enum clause_type, which that header documents
// as "used in the network protocol" (so these numeric values are stable).
#define DIPLO_CLAUSE_ADVANCE   0
#define DIPLO_CLAUSE_GOLD      1
#define DIPLO_CLAUSE_MAP       2
#define DIPLO_CLAUSE_SEAMAP    3
#define DIPLO_CLAUSE_CEASEFIRE 5
#define DIPLO_CLAUSE_PEACE     6
#define DIPLO_CLAUSE_ALLIANCE  7
#define DIPLO_CLAUSE_VISION    8
#define DIPLO_CLAUSE_EMBASSY   9

// One row in the list of clauses that can be added to a treaty right now.
// Mirrors UnitMenuItem: the UI passes type/value/giver back unchanged.
// When is_gold is true, value holds the maximum gold the giver has.
// When selectable is false, the row is an information notice only.
typedef struct {
    int         type;
    int         value;
    ClauseGiver giver;
    bool        is_gold;
    bool        selectable;
    char        text[48];
    char        note[24];
} TreatyOption;

#define MAX_TREATY_OPTIONS 100

// Snapshot of the treaty meeting (if any) between the pov player and
// counterpart_id. active=false (rest zeroed) if no meeting is open -
// find_treaty() returning NULL, whether because none was ever opened or
// because the last one resolved/was canceled.
typedef struct {
    bool active;
    int  counterpart_id;
    bool accept_self, accept_other;
    int  clause_count;
    ClauseInfo clauses[DIPLO_MAX_CLAUSES];
} DiploInfo;

void init_freeciv(bool is_new_3ds);
void deinit_freeciv(void);

// Longest save name freeciv_request_save_game() keeps. The load picker's
// SaveFile.filename also has to fit ".sav.gz".
#define SAVE_NAME_MAX 40

// Queue an on-demand save of the current game under the given name.
// Characters Freeciv doesn't accept in a filename become '_'; a name with
// nothing usable in it falls back to "3ds-T<turn>". An existing save of the
// same name is overwritten. Runs on the server thread via save_game().
// Call only while !fc3ds_server_is_busy(): the name is passed outside the ring.
void freeciv_request_save_game(const char *name);

// One entry in the saves-directory listing for the load file-picker.
// filename is a bare name suitable for passing
// straight to fc3ds_server_begin_load_game() (fc3ds_server.h) - it is
// resolved against the same saves-dir cwd save_game() itself writes into.
typedef struct {
    char filename[64];
} SaveFile;

// A move or a fight that the player can see, for the animations on the map.
// Positions are map tiles as in get_tile_info().
typedef enum { UNIT_EVENT_MOVE, UNIT_EVENT_COMBAT } UnitEventType;
typedef struct {
    int  id;
    int  owner;    // player index
    int  x, y;     // before the move, or where it fights
    int  hp;       // after the fight: 0 for the one that lost
    char name[48]; // as in TileInfo.unit_name
} EventUnit;
typedef struct {
    UnitEventType type;
    EventUnit unit;     // the one that moved, or the attacker
    EventUnit defender; // UNIT_EVENT_COMBAT only
    int to_x, to_y;        // UNIT_EVENT_MOVE only. Can be far away, after a teleport
} UnitEvent;

// Takes the oldest event. Main thread only, but at any time, also while the
// server is busy: the engine puts each one here the moment it happens. When
// nobody takes them, new ones are lost.
bool freeciv_take_unit_event(UnitEvent *out);

// A sound for the person of freeciv_look_as() who is at another console: an event of the
// engine or one of these, for audio_sound_for(). This console's own go to audio.c.
enum { SOUND_EVENT_COMBAT = 1001, SOUND_EVENT_MOVE, SOUND_EVENT_WAKE };
typedef struct { int type, a, b; } SoundEvent;
bool freeciv_take_sound(SoundEvent *out);

// Enumerate sdmc:/3ds/freeciv/saves for *.sav.gz files, newest-first by
// mtime. Returns the count written, capped at max. Plain filesystem read -
// safe to call regardless of fc3ds_server_is_busy() (no Freeciv game state
// touched).
int get_save_files(SaveFile *out, int max);

// The engine makes an autosave every turn. Call this after each save, with the
// name given to save_game(). After an autosave it deletes the oldest ones, if the
// player wants that (Options.tidy_autosaves), and returns how many. At most
// TIDY_AT_ONCE, so that a card full of them doesn't stop one turn for long.
// Saves made with SAV are never deleted. Engine thread only.
#define KEEP_AUTOSAVES 20 // also in options.txt: autosaves=last20
#define TIDY_AT_ONCE   10
int saves_after_autosave(const char *name);

// Server lifecycle (start/pump/busy/ready/end-turn/shutdown/pause) lives in
// fc3ds_server.h - see that header for the cooperative-scheduling contract
// the main loop codes against.

void get_map_dimensions(int *w, int *h);

// True when the Freeciv map structure has not been created yet (map_is_empty())
// - e.g. during world generation on Turn 1 of a New Game, or before any game
// is loaded. render.c uses this to defer texture allocation until real map
// dimensions are available, preventing the 40x40 race-condition fallback.
bool game_map_is_empty(void);

// Whether the map wraps on each axis (WRAPX/WRAPY topology flags). The port
// renders/selects in native coordinates; callers use these to wrap seam-crossing
// neighbour lookups, touch mapping and the camera. False before the map exists.
bool map_wraps_x(void);
bool map_wraps_y(void);

// Current game turn (0 before the map/game exists).
int get_game_turn(void);

// Forget everything the client keeps about a game: messages, how it ended, queued
// commands and notices. Called on the server thread, between two games.
void freeciv3ds_forget_game(void);

// Game-end state and scoreboard snapshot (filled by get_game_result()).
typedef enum {
    GAME_RUNNING,
    GAME_WON,
    GAME_LOST,
    GAME_DEFEATED
} GameEndState;

#define GAME_RESULT_MAX_PLAYERS 6

typedef struct {
    int  player_id;   // for owner_color()
    char name[48];
    char nation[48];
    int  score;       // -1 while hidden during a running game (no embassy)
    bool score_known;
    bool alive;
    bool winner;
    bool is_human;
} ScoreLine;

typedef struct {
    GameEndState state;
    char reason[48];  // short certain reason from engine, or empty
    int  turn;
    char year[24];
    int  player_count;
    ScoreLine players[GAME_RESULT_MAX_PLAYERS];
} GameResult;

// Fill *out with the game's end state, turn/year and up to 6 players sorted
// by score. While the game runs, opponent scores require an embassy. After the
// game ends, all scores are shown. !busy only.
void get_game_result(GameResult *out);

// Spaceship snapshot (filled by get_spaceship()).
#define SPACESHIP_MAX_STRUCTURALS 32
#define SPACESHIP_MAX_COMPONENTS  16
#define SPACESHIP_MAX_MODULES     12
#define SPACESHIP_MAX_PLAYERS     16

typedef enum {
    SPACESHIP_NONE,
    SPACESHIP_BUILDING,
    SPACESHIP_LAUNCHED,
    SPACESHIP_ARRIVED
} SpaceshipState;

typedef struct {
    SpaceshipState state;
    int    player_id;
    char   owner_name[48];
    char   nation[48];
    bool   is_self;
    bool   has_capital;
    bool   spacerace_enabled;
    bool   can_launch;
    int    structurals, structurals_built, max_structurals;
    int    components_built, max_components;
    int    fuel, max_fuel;
    int    propulsion, max_propulsion;
    int    modules_built, max_modules;
    int    habitation, max_habitation;
    int    life_support, max_life_support;
    int    solar_panels, max_solar_panels;
    u32    structure_mask;   // bit i set if structural i is placed
    int    population;
    int    mass;
    int    support_pct;
    int    energy_pct;
    int    success_pct;
    double travel_time;      // years (from spaceship_calc_derived())
    int    launch_year;
    int    arrival_year;     // set when launched, arrived, or fuel+prop > 0
    char   arrival_text[24]; // formatted by textyear(), empty if unknown
    int    turns_left;       // -1 if not launched, 0 if arrived
} SpaceshipInfo;

// Fill *out with player_id's spaceship. Freeciv's send_spaceship_info() sends
// every player's full ship to all connections, so no embassy check applies.
// !busy only.
void get_spaceship(int player_id, SpaceshipInfo *out);

// Fill out_ids[0..return) with the pov player first, then every other player
// whose spaceship state is not SSHIP_NONE. !busy only.
int get_spaceship_players(int *out_ids, int max);

// Queue a launch request for the pov player's spaceship. The server thread
// auto-places finished parts, calls handle_spaceship_launch(), and writes a
// short result to freeciv_take_action_notice().
void freeciv_request_spaceship_launch(void);

// Terrain mock logic for the initial UI
TerrainType get_tile_type(int x, int y);

// How deep the water is, for the ocean sprites. Lakes and tiles off the map
// count as shallow.
typedef enum { WATER_NONE, WATER_SHALLOW, WATER_DEEP } WaterDepth;
WaterDepth get_tile_water(int x, int y);

// One building or wonder that a city currently has.
#define CITY_MAX_BUILDINGS 100
typedef struct {
    int  id;          // improvement_number()
    char name[48];
    int  upkeep;      // city_improvement_upkeep()
    int  sell_gold;   // impr_sell_gold()
    bool is_wonder;   // is_wonder()
    bool can_sell;    // test_player_sell_building_now() == TR_SUCCESS
    char reason[24];  // why can_sell is false, or empty
} CityBuilding;

// Tiles in a city's working radius, for the Citizens page.
#define CITY_MAX_TILES 37 // radius_sq up to 10; classic (radius_sq=5) has 21

typedef enum {
    CITY_TILE_OFF = 0,    // off map or unknown
    CITY_TILE_CENTER,     // the city itself (free worked; tap arranges all)
    CITY_TILE_WORKED,     // worked by this city
    CITY_TILE_FREE,       // available to work
    CITY_TILE_OTHER_CITY, // worked by another city
    CITY_TILE_BLOCKED     // enemy unit, foreign border, or unworkable
} CityTileStatus;

typedef struct {
    int            dx, dy;     // offset from the city tile (native coords)
    int            tile_id;    // tile_index() for freeciv_request_city_toggle_tile()
    CityTileStatus status;
    int            food, shields, trade;
    TerrainType    terrain;
    WaterDepth     water;
    bool           has_river;
    bool           has_irrigation;
    bool           has_farmland;
    bool           has_mine;
    bool           has_road;
    bool           has_rail;
    bool           city_walls;
} CityTile;

typedef struct {
    bool valid;
    int  radius_sq;
    int  count;
    int  specialists; // city_specialists()
    char city_style[32];
    int  city_image;
    CityTile tiles[CITY_MAX_TILES]; // sorted back-to-front by (dx + dy)
} CityTilesInfo;

// One normal specialist kind (classic has Entertainers, Scientists, Taxmen).
#define CITY_MAX_SPECIALISTS 8
typedef struct {
    int  id;             // Specialist_type_id
    char name[32];
    char abbrev[8];
    int  count;
    int  lux, sci, gold; // per-specialist output
    bool allowed;        // city_can_use_specialist()
} CitySpecialist;

// Fill *out with the terrain/unit/city state of tile (x, y).
void get_tile_info(int x, int y, TileInfo *out);
void get_minimap_tile_info(int x, int y, MinimapTileInfo *out);

// Fill *out with the given city's display state, if it exists and is owned
// by the pov player; otherwise out->valid = false and the rest is zeroed.
// !busy only - see the read-model contract in TileInfo's comment above.
void get_city_info(int city_id, CityInfo *out);

// Fill out[0..return) with what city_id can currently build (units then
// improvements). Returns the count written, capped at max. !busy only.
int get_city_buildables(int city_id, BuildOption *out, int max);

// Fill out[0..return) with city_id's current worklist, in build order.
// Returns the count written, capped at max. !busy only.
int get_city_worklist(int city_id, WorklistEntry *out, int max);

// Fill out[0..return) with the buildings and wonders city_id has, with upkeep,
// sell price, and whether the engine lets the player sell each one now.
// Returns the count written, capped at max. !busy only.
int get_city_buildings(int city_id, CityBuilding *out, int max);

// Fill *out with the tiles in city_id's working radius, sorted back-to-front
// by (dx + dy). out->valid is false if city_id doesn't resolve to a pov city.
// !busy only.
void get_city_tiles(int city_id, CityTilesInfo *out);

// Fill out[0..return) with the normal specialist kinds, their counts in
// city_id, their output, and whether city_can_use_specialist() allows each.
// Returns the count written, capped at max. !busy only.
int get_city_specialists(int city_id, CitySpecialist *out, int max);

// Queue selling a building in city_id. Runs through the engine's sell test
// and sets the action notice on sale or refusal.
void freeciv_request_city_sell(int city_id, int building_id);

// Queue toggling a tile in city_id's working radius: a worked tile becomes a
// specialist, a free tile gets a worker from a specialist, and the city center
// runs auto_arrange_workers(). Sets the action notice when refused.
void freeciv_request_city_toggle_tile(int city_id, int tile_id);

// Queue changing one specialist of type `from` to `to` in city_id. Sets the
// action notice when refused.
void freeciv_request_city_change_specialist(int city_id, int from, int to);

// Queue appending (kind, value) - a BuildOption's pair, see above - to the
// end of city_id's worklist. No-ops server-side if kind/value don't resolve
// to a real improvement/unit type.
void freeciv_request_city_worklist_append(int city_id, int kind, int value);

// Queue removing the worklist entry at index (0 = next after current
// production) from city_id's worklist. No-ops server-side if index is out
// of range.
void freeciv_request_city_worklist_remove(int city_id, int index);

// Fill *out with the pov player's economy/research state. !busy only.
void get_civ_info(CivInfo *out);

// !busy only, like get_civ_info().
void get_tile_details(int x, int y, TileDetails *out);

// Copy out the newest message lines, oldest first. Returns the count written.
// !busy only.
int get_message_lines(MessageLine *out, int max);

// Fill out[0..return) with the techs the pov player could set as their
// current research target right now. Returns the count written, capped at
// max. !busy only.
int get_researchable(TechOption *out, int max);

// Fill out[0..return) with every tech in the ruleset,
// tier-sorted ascending - see TechNode's comment for why the sort matters.
// Returns the count written, capped at max. !busy only. 100% additive on
// the write side: tapping a PREREQS_KNOWN node still uses the existing
// freeciv_request_set_research(), no new command needed.
int get_tech_tree(TechNode *out, int max);

// Fill out[0..return) with every government in the ruleset, marking which
// ones the pov player could currently revolt to. Returns the count written,
// capped at max. !busy only.
int get_governments(GovOption *out, int max);

// Queue a government-revolution request for the pov player. No-ops
// server-side (via handle_player_change_government()) if government isn't
// a valid id or can_change_to_government() rejects it.
void freeciv_request_set_government(int government);

// Fill out[0..return) with every other living player (excludes pov and
// barbarians), for the diplomacy player picker.
// Returns the count written, capped at max. !busy only.
int get_other_players(PlayerOption *out, int max);

// Fill *out with the pov/counterpart treaty meeting's state, if any. !busy
// only. See DiploInfo's comment for what active=false means.
void get_diplo_info(int counterpart_id, DiploInfo *out);

// Whether a cancel is possible now, as pplayer_can_cancel_treaty() says.
typedef enum {
    CANCEL_ALLOWED,      // the next step goes ahead
    CANCEL_SENATE,       // a senate blocks it until it has a reason to cancel
    CANCEL_NOT_POSSIBLE  // at war, no contact, a team mate, or a dead player
} CancelCheck;

// The diplomatic state with one counterpart, and what ending it would do.
// Filled whether or not a meeting is open, because the AI can refuse a
// meeting and war must still be possible then. turns_left is only set for
// ceasefire and armistice, which end by themselves.
typedef struct {
    int         state;       // enum diplstate_type, as PlayerOption.diplstate
    int         turns_left;
    int         cancel_state; // enum diplstate_type that one cancel leads to
    CancelCheck cancel;
    bool        human;           // the counterpart is another person at this console
    char        attitude[32];    // love_text() for an AI counterpart, else empty
    char        last_reply[160]; // last E_DIPLOMACY message from this AI, else empty
} DiploState;

// Fill *out with the pov/counterpart state. !busy only.
void get_diplo_state(int counterpart_id, DiploState *out);

// Queue opening a diplomacy meeting with counterpart. No-ops server-side
// (via handle_diplomacy_init_meeting_req()) if one is already open, no
// contact exists, or diplomacy is otherwise blocked (e.g. EFT_NO_DIPLOMACY).
void freeciv_request_diplomacy_init(int counterpart);

// Queue canceling the pov/counterpart meeting, if one is open. No-op
// (via handle_diplomacy_cancel_meeting_req()) otherwise.
void freeciv_request_diplomacy_cancel(int counterpart);

// Fill out[0..return) with the clauses that can be added right now for giver
// (CLAUSE_FROM_SELF, CLAUSE_FROM_OTHER, or CLAUSE_FROM_BOTH for pacts).
// Never offers a clause the engine would reject. Without an embassy or team,
// CLAUSE_FROM_OTHER hides the other side's gold and technologies and lists
// info rows explaining why. !busy only.
int get_treaty_options(int counterpart_id, ClauseGiver giver, TreatyOption *out, int max);

// Queue adding a clause with an explicit giver. For pacts, pass
// CLAUSE_FROM_BOTH (the engine treats pacts symmetrically).
void freeciv_request_diplomacy_add_clause(int counterpart, ClauseGiver giver,
                                               int clause_type, int value);

// Queue removing a clause with an explicit giver. For pacts, pass
// CLAUSE_FROM_BOTH so a pact proposed by the other side is removable too.
void freeciv_request_diplomacy_remove_clause(int counterpart, ClauseGiver giver,
                                                  int clause_type, int value);

// Queue toggling the pov player's acceptance of the pov/counterpart treaty
// (via handle_diplomacy_accept_treaty_req() - a TOGGLE, not a one-way set:
// calling this while already accepted un-accepts). No-op if no meeting is
// open. If both sides end up accepted, the treaty resolves server-side
// immediately and the meeting closes (DiploInfo.active goes false).
void freeciv_request_diplomacy_accept(int counterpart);

// Queue one step down from the pov/counterpart state: peace, ceasefire and
// armistice become war, an alliance becomes armistice. The senate can block
// it, and an open meeting is closed. The result is left as the notice for
// freeciv_take_action_notice().
void freeciv_request_diplomacy_cancel_pact(int counterpart);

// Find the first map tile that contains a point-of-view-owned unit. Returns
// false if the pov player has no units yet (e.g. not placed this frame) or
// no pov player exists.
bool find_pov_unit_tile(int *x, int *y);

// Find the current tile of the unit with the given server-side id. Returns
// false (leaving *x/*y untouched) if the unit no longer exists.
bool find_unit_tile_by_id(int unit_id, int *x, int *y);

// Pick which of the pov player's units on tile (x, y) to select, or -1 if
// none are there. current_id is kept if it is on the tile, unless advance is
// set, which moves on to the next one (wrapping) so repeated taps can reach
// every unit in a stack.
int select_pov_unit_on_tile(int x, int y, int current_id, bool advance);

// The pov player's unit on tile (x, y) that can found a city, else the same
// as select_pov_unit_on_tile(). For the start of a game, where the whole
// starting stack shares one tile with an Explorer on top.
int select_founder_on_tile(int x, int y);

// Make info describe the given unit instead of the top one of the stack, if
// that unit is on the tile info was read from. (x, y) is that tile.
void tile_info_show_unit(TileInfo *info, int x, int y, int unit_id);

// Copy out and clear the message left by the last UNIT_ACTION_CONTEXT.
// Returns false if there is none. Call only while !fc3ds_server_is_busy().
bool freeciv_take_action_notice(char *buf, size_t bufsz);

// --- The unit menu: everything a unit can do on a tile, chosen from a list ---

// Some actions need a second choice. Their row does nothing by itself.
typedef enum {
    MENU_OPENS_NOTHING, // the row is the whole choice
    MENU_OPENS_LIST,    // the rows of get_unit_menu_targets() come next
    MENU_OPENS_MAP      // a tap on the map picks the tile, for get_paradrop_row()
} MenuOpens;

// One row. The first four fields say what to do, and the UI passes them back
// unchanged. The rest is for the UI.
typedef struct {
    int  command;    // game_loop.c's own number
    int  target;     // id of a unit, a city or a tile, by command
    int  sub_target; // id of an extra, a building or a technology, or -1
    int  x, y;       // the tile the action is aimed at
    char text[40];   // "Build Road", "Establish Embassy"
    char note[24];   // "120 gold", or empty
    bool confirm;    // ask before doing it: it can't be undone, or it starts a war
    MenuOpens opens;
} UnitMenuItem;

#define MAX_UNIT_MENU 24
// There are 87 technologies. An airlift offers the nearest cities.
#define MAX_UNIT_TARGETS 96

// Fill out[0..return) with what the unit can do at tile (x, y): its own tile,
// or one next to it, such as a foreign city for a Diplomat. The most useful
// action for this unit comes first. The last row on its own tile is Disband.
// Fortify, sentry, moves and Goto have their own buttons and are not listed.
// !busy only.
int get_unit_menu(int unit_id, int x, int y, UnitMenuItem *out, int max);

// The second choice of a MENU_OPENS_LIST row: the buildings a Spy can sabotage,
// the technologies it can steal, or the cities a unit can be airlifted to, the
// nearest first. Pass the rows to freeciv_request_unit_menu(). !busy only.
int get_unit_menu_targets(int unit_id, const UnitMenuItem *row, UnitMenuItem *out, int max);

// The row that drops the unit onto tile (x, y). False if the unit can't land
// there, with the reason in why. It only uses what the player knows: a tile
// under fog of war can hold enemies that kill the unit, so its row asks first.
// !busy only.
bool get_paradrop_row(int unit_id, int x, int y, UnitMenuItem *out, char *why, size_t whysz);

// Queue a row of get_unit_menu(). The engine checks again whether it is still
// possible. Leaves a message for freeciv_take_action_notice().
void freeciv_request_unit_menu(int unit_id, const UnitMenuItem *item);

// A D-Pad step onto a tile where the unit can act but not move, such as a
// Diplomat into a foreign city, asks the UI to open the menu for that tile.
// Copies out and clears that request. False if there is none. !busy only.
bool freeciv_take_menu_request(int *unit_id, int *x, int *y);

// Read the given unit's pending goto destination, if any.
// Returns false (leaving *x/*y untouched) if the unit doesn't exist or has
// no goto_tile set (no pending route). Same !is_busy()-gated snapshot
// contract as find_unit_tile_by_id() above.
bool get_unit_goto_tile(int unit_id, int *x, int *y);

// Queue a one-tile move for the given unit. Applied asynchronously on the
// server thread (within ~1s) via freeciv3ds_process_pending_actions() -
// Freeciv game state must only ever be mutated on the server thread, never
// directly from the render/input thread this is called from.
void freeciv_request_unit_move(int unit_id, MoveDir dir);

// Queue a context action for the given unit - see UnitActionKind. Applied
// the same way and with the same server-thread-only constraint as
// freeciv_request_unit_move() above.
void freeciv_request_unit_action(int unit_id, UnitActionKind kind);

// Queue a multi-turn goto: build a path with the server's own pathfinder
// and hand it to the unit as orders, applied the same way
// as freeciv_request_unit_move() above. (tile_x, tile_y) is the destination
// in map coordinates (same space as sel_x/sel_y). No-op if the unit doesn't
// exist, isn't pov's, or no path exists to the destination - all decided
// server-side in the drain handler, never here.
void freeciv_request_unit_goto(int unit_id, int tile_x, int tile_y);

// Queue a production change for a pov-owned city. kind/value are an
// (enum universals_n, id) pair - see BuildOption. Applied asynchronously via
// handle_city_change() on the server thread, same contract as the unit
// requests above.
void freeciv_request_city_production(int city_id, int kind, int value);

// Queue a buy-current-production for a pov-owned city. No-ops server-side
// (via handle_city_buy()) if not affordable/already bought/etc.
void freeciv_request_city_buy(int city_id);

// Queue a research target change for the pov player. tech is a Tech_type_id
// (or A_FUTURE). No-ops server-side (via handle_player_research()) if the
// tech's prereqs aren't met.
void freeciv_request_set_research(int tech);

// Queue a tax/luxury/science rate change for the pov player. No-ops
// server-side (via handle_player_rates()) unless tax+lux+sci==100 and each
// is within the government's max rate.
void freeciv_request_set_rates(int tax, int lux, int sci);

// True if the tile's top unit (per TileInfo.unit_owner) belongs to the
// point-of-view player - i.e. it's a unit the player can select and move.
bool is_pov_unit_owner(int unit_owner_index);

// Direct server state helpers for overlays
bool has_road_at(int x, int y);
bool has_rail_at(int x, int y);
bool has_maglev_at(int x, int y);
bool has_river_at(int x, int y);

struct player *get_pov_player(void);

// --- Hotseat: several people take turns at one console ---
// All of them act in the same turn of the engine, one after the other. The client
// shows the game to one of them, the pov player. Everything here is !busy only.
#define MAX_HUMANS 4
typedef struct {
    int  player_id;
    int  number;     // 1 for the first person
    char name[48];
    char nation[48]; // plural, "Romans"
    bool offer;      // a treaty of another person waits for an answer
} HumanInfo;

int  get_human_count(void); // also those who are out of the game
// The next living person after the pov player in this turn, or the first one of a
// new turn. Returns false if there is none.
bool get_next_human(bool new_turn, HumanInfo *out);
// The player numbers of all people, in the order of the turns, also of those who are out.
int get_human_ids(int *out, int max);
bool is_human_alive(int player_id);
int get_pov_player_id(void); // -1 before the game
// "Player 2, Romans", or empty if there is only one person.
void get_person_title(char *buf, size_t n);
// The names of those who are out of the game, separated by commas.
void get_fallen_humans(char *buf, size_t n);
// Makes this person the pov player, and drops what the last one has not seen yet.
void freeciv_set_human(int player_id);
// The same without dropping anything: every get_ and take_ function answers for
// this person until the next call. For the people at other consoles.
void freeciv_look_as(int player_id);
// Keeps the moves and fights that this person sees for freeciv_take_unit_event().
// The pov player always gets them.
void freeciv_watch_for(int player_id, bool on);
// only_player: orders of other people do nothing, -1 if everybody may move.
// unit_rest_s: so many seconds after its last move a unit rests, if a new turn began in
// between. 0 is off. See turns.h. Only while the server is parked.
void freeciv_set_turn_rules(int only_player, int unit_rest_s);

typedef enum {
    CMD_UNIT_MOVE,        // a=unit_id, b=direction8
    CMD_UNIT_GOTO,        // a=unit_id, b=native x, c=native y
    CMD_UNIT_ACTION,      // a=unit_id, b=UnitActionKind
    CMD_UNIT_MENU,        // a=unit_id, b=menu command, c=target, d=sub_target
    CMD_CITY_PRODUCTION,  // a=city_id, b=universals_n kind, c=value
    CMD_CITY_BUY,         // a=city_id
    CMD_SET_RESEARCH,     // a=tech id
    CMD_SET_RATES,        // a=tax, b=lux, c=sci
    CMD_SET_GOVERNMENT,   // a=government id (Government_type_id)
    CMD_CITY_WORKLIST_APPEND,  // a=city_id, b=universals_n kind, c=value
    CMD_CITY_WORKLIST_REMOVE,  // a=city_id, b=index
    CMD_CITY_SELL,             // a=city_id, b=building_id
    CMD_CITY_TOGGLE_TILE,      // a=city_id, b=tile_index
    CMD_CITY_CHANGE_SPECIALIST, // a=city_id, b=from, c=to
    CMD_DIPLOMACY_INIT,          // a=counterpart player id
    CMD_DIPLOMACY_CANCEL,        // a=counterpart player id
    CMD_DIPLOMACY_ADD_CLAUSE,    // a=counterpart, b=clause_type, c=value, d=ClauseGiver
    CMD_DIPLOMACY_REMOVE_CLAUSE, // a=counterpart, b=clause_type, c=value, d=ClauseGiver
    CMD_DIPLOMACY_ACCEPT,        // a=counterpart player id
    CMD_DIPLOMACY_CANCEL_PACT,   // a=counterpart player id
    CMD_SPACESHIP_LAUNCH,        // no payload
    CMD_SAVE_GAME                // no payload; auto-named "3ds-T<turn>"
} PendingCmdKind;

// An order in the form in which it goes to the engine. The numbers come from the
// freeciv_request_ functions of the same build.
typedef struct {
    int kind; // PendingCmdKind
    int a, b, c, d;
} GameCommand;
// Gives an order in the name of a person at another console, where it may be wrong
// or forged. False if it is refused, or if there is no room for it right now.
bool freeciv_push_command(int player_id, const GameCommand *cmd);
// Every freeciv_request_*() then goes to send instead of the engine, for a guest without
// one. NULL ends it.
void freeciv_send_orders_to(bool (*send)(const GameCommand *cmd));

// Diagnostic: fills the pov player's name (up to name_len), whether it's AI,
// and its player index; returns its unit count (-1 if there is no pov player).
int get_pov_summary(char *name_out, int name_len, bool *is_ai_out, int *index_out);

#endif
