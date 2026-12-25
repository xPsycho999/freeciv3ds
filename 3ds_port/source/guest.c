#include "guest.h"
#include "audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "advice.h"
#include "fc3ds_server.h"
#include "multiplayer.h"

#define REMOTE_CALL(name) extern __typeof__(name) __real_##name, __wrap_##name;
#include "remote_calls.h"
#undef REMOTE_CALL

#define WAIT_MS     600 // for the first answer. A frame of the host and the way there and back
#define KEEP_FRAMES 300 // an answer that nobody reads any more
#define EVENTS      64

typedef struct {
    RemoteQuery query; // kind is Q_NONE if the slot is free
    bool     answered;
    int      result;
    uint8_t *data;
    size_t   size;
    uint32_t used; // frame
} Slot;

static bool           s_on = false;
static NetLink       *s_link;
static RemoteWorld    s_world;
static RemoteState    s_state;
static bool           s_shown = false; // the map was complete once
static RemoteMapTile *s_tiles;
static Slot           s_slots[REMOTE_QUERIES];
static uint32_t       s_frame;
static UnitEvent      s_events[EVENTS];
static int            s_event_count;
static char           s_notice[64];
static int            s_menu[3];
static bool           s_has_menu;
static union { uint8_t bytes[REMOTE_ANSWER_MAX]; int64_t align; } s_unpacked;

static bool send_order(const GameCommand *cmd)
{
    if (cmd->kind == CMD_SAVE_GAME) {
        snprintf(s_notice, sizeof(s_notice), "Only the host can save the game");
        return false;
    }
    return net_send(s_link, 0, MSG_ORDER, cmd, sizeof(*cmd));
}

static void free_slot(Slot *slot)
{
    free(slot->data);
    memset(slot, 0, sizeof(*slot));
}

bool guest_begin(NetLink *link, const RemoteWorld *world)
{
    guest_end();
    if (world->w <= 0 || world->h <= 0 || world->w > 65535 || world->h > 65535
        || world->w * world->h > 65535) {
        return false;
    }
    s_tiles = malloc(world->w * world->h * sizeof(s_tiles[0]));
    if (!s_tiles) {
        return false;
    }
    RemoteMapTile blank = remote_blank_tile();
    blank.info.darkness_idx = 15;
    for (int i = 0; i < world->w * world->h; i++) s_tiles[i] = blank;
    s_link = link;
    s_world = *world;
    memset(&s_state, 0, sizeof(s_state));
    s_state.busy = true;
    s_state.seconds_left = -1;
    s_on = true;
    freeciv_send_orders_to(send_order);
    return true;
}

void guest_end(void)
{
    for (int i = 0; i < REMOTE_QUERIES; i++) free_slot(&s_slots[i]);
    free(s_tiles);
    s_tiles = NULL;
    s_on = s_shown = s_has_menu = false;
    s_link = NULL;
    s_event_count = 0;
    s_notice[0] = '\0';
    freeciv_send_orders_to(NULL);
}

bool guest_on(void)
{
    return s_on;
}

const RemoteState *guest_state(void)
{
    return &s_state;
}

// --- Messages of the host -----------------------------------------------------

static bool take_tiles(const uint8_t *data, size_t size)
{
    const RemoteMapTile blank = remote_blank_tile();
    size_t i = 0;
    while (i < size) {
        uint16_t head[2];
        if (size - i < sizeof(head)) return false;
        memcpy(head, data + i, sizeof(head));
        i += sizeof(head);
        RemoteMapTile t;
        if (head[0] >= s_world.w * s_world.h || head[1] > size - i
            || !remote_unpack(data + i, head[1], &t, sizeof(t))) {
            return false;
        }
        i += head[1];
        for (size_t k = 0; k < sizeof(t); k++) ((uint8_t *)&t)[k] ^= ((const uint8_t *)&blank)[k];
        s_tiles[head[0]] = t;
    }
    return true;
}

static bool take_answer(const uint8_t *data, size_t size)
{
    int32_t head[2];
    if (size < sizeof(head)) {
        return false;
    }
    memcpy(head, data, sizeof(head));
    if (head[0] < 0 || head[0] >= REMOTE_QUERIES) {
        return false;
    }
    Slot *slot = &s_slots[head[0]];
    long n = remote_unpack_some(data + sizeof(head), size - sizeof(head), s_unpacked.bytes, sizeof(s_unpacked));
    if (n < 0) {
        return false;
    }
    if (slot->query.kind == Q_NONE) {
        return true; // given back in the meantime
    }
    uint8_t *copy = malloc(n > 0 ? n : 1);
    if (!copy) {
        return true; // the old answer stays
    }
    memcpy(copy, s_unpacked.bytes, n);
    free(slot->data);
    slot->data = copy;
    slot->size = n;
    slot->result = head[1];
    slot->answered = true;
    return true;
}

bool guest_message(int type, const void *data, size_t size)
{
    if (!s_on) {
        return false;
    }
    switch (type) {
    case MSG_TILES:
        return take_tiles(data, size);
    case MSG_ANSWER:
        return take_answer(data, size);
    case MSG_STATE:
        if (size != sizeof(s_state)) return false;
        memcpy(&s_state, data, size);
        s_state.waits_for[sizeof(s_state.waits_for) - 1] = '\0';
        s_shown = s_shown || s_state.complete;
        return true;
    case MSG_EVENT:
        if (size != sizeof(UnitEvent)) return false;
        if (s_event_count == EVENTS) { // only a picture is lost
            memmove(&s_events[0], &s_events[1], (EVENTS - 1) * sizeof(s_events[0]));
            s_event_count--;
        }
        memcpy(&s_events[s_event_count++], data, size);
        return true;
    case MSG_SOUND:
        if (size == 1 && *(const uint8_t *)data < SOUND_COUNT) audio_play((SoundID)*(const uint8_t *)data);
        return size == 1;
    case MSG_NOTICE:
        snprintf(s_notice, sizeof(s_notice), "%.*s", (int)size, (const char *)data);
        return true;
    case MSG_MENU:
        if (size != sizeof(s_menu)) return false;
        memcpy(s_menu, data, size);
        s_has_menu = true;
        return true;
    default:
        return false;
    }
}

static void send_query(int index)
{
    uint8_t msg[sizeof(int32_t) + sizeof(RemoteQuery)];
    int32_t head = index;
    memcpy(msg, &head, sizeof(head));
    memcpy(msg + sizeof(head), &s_slots[index].query, sizeof(RemoteQuery));
    net_send(s_link, 0, MSG_QUERY, msg, sizeof(msg));
}

void guest_poll(void)
{
    s_frame++;
    for (int i = 0; s_on && i < REMOTE_QUERIES; i++) {
        if (s_slots[i].query.kind != Q_NONE && s_frame - s_slots[i].used > KEEP_FRAMES) {
            free_slot(&s_slots[i]);
            send_query(i); // tells the host to forget it
        }
    }
}

// --- Questions to the host ----------------------------------------------------

static Slot *find_slot(const RemoteQuery *q, bool *is_new)
{
    Slot *best = &s_slots[0];
    for (int i = 0; i < REMOTE_QUERIES; i++) {
        Slot *slot = &s_slots[i];
        if (memcmp(&slot->query, q, sizeof(*q)) == 0) {
            *is_new = false;
            return slot;
        }
        if (best->query.kind != Q_NONE
            && (slot->query.kind == Q_NONE || s_frame - slot->used > s_frame - best->used)) {
            best = slot;
        }
    }
    free_slot(best);
    best->query = *q;
    *is_new = true;
    return best;
}

// Copies the answer to out, size bytes at most, and returns the result of the function.
// Only the first time it waits for the host: after that the host sends each change by
// itself, before it says that it is no longer busy.
static int ask(RemoteQuery q, void *out, size_t size)
{
    bool is_new;
    if (out) memset(out, 0, size);
    Slot *slot = find_slot(&q, &is_new);
    slot->used = s_frame;
    if (is_new) {
        send_query(slot - s_slots);
        if (!s_state.busy) mp_wait_for(&slot->answered, WAIT_MS); // else it comes later
        if (!s_on) return 0; // the host has left
    }
    if (!slot->answered) {
        return 0;
    }
    if (out) memcpy(out, slot->data, slot->size < size ? slot->size : size);
    return slot->result;
}

// The fields that are not named are zero, but the gaps between them must be too.
static RemoteQuery query(QueryKind kind, int a, int b, int c, int d)
{
    RemoteQuery q;
    memset(&q, 0, sizeof(q));
    q.kind = kind;
    q.a = a;
    q.b = b;
    q.c = c;
    q.d = d;
    return q;
}

#define ASK_LIST(kind, a, b, c) ask(query(kind, a, b, c, max), out, max > 0 ? max * sizeof(out[0]) : 0)
#define GUEST(name, args) if (!s_on) return __real_##name args

int __wrap_get_advice(Advice *out, int max) { GUEST(get_advice, (out, max)); return ASK_LIST(Q_ADVICE, 0, 0, 0); }
int __wrap_get_city_buildables(int id, BuildOption *out, int max)
{ GUEST(get_city_buildables, (id, out, max)); return ASK_LIST(Q_BUILDABLES, id, 0, 0); }
int __wrap_get_city_buildings(int id, CityBuilding *out, int max)
{ GUEST(get_city_buildings, (id, out, max)); return ASK_LIST(Q_BUILDINGS, id, 0, 0); }
int __wrap_get_city_worklist(int id, WorklistEntry *out, int max)
{ GUEST(get_city_worklist, (id, out, max)); return ASK_LIST(Q_WORKLIST, id, 0, 0); }
int __wrap_get_city_specialists(int id, CitySpecialist *out, int max)
{ GUEST(get_city_specialists, (id, out, max)); return ASK_LIST(Q_SPECIALISTS, id, 0, 0); }
int __wrap_get_governments(GovOption *out, int max) { GUEST(get_governments, (out, max)); return ASK_LIST(Q_GOVERNMENTS, 0, 0, 0); }
int __wrap_get_message_lines(MessageLine *out, int max) { GUEST(get_message_lines, (out, max)); return ASK_LIST(Q_MESSAGES, 0, 0, 0); }
int __wrap_get_other_players(PlayerOption *out, int max) { GUEST(get_other_players, (out, max)); return ASK_LIST(Q_PLAYERS, 0, 0, 0); }
int __wrap_get_researchable(TechOption *out, int max) { GUEST(get_researchable, (out, max)); return ASK_LIST(Q_RESEARCHABLE, 0, 0, 0); }
int __wrap_get_tech_tree(TechNode *out, int max) { GUEST(get_tech_tree, (out, max)); return ASK_LIST(Q_TECH_TREE, 0, 0, 0); }
int __wrap_get_spaceship_players(int *out, int max) { GUEST(get_spaceship_players, (out, max)); return ASK_LIST(Q_SPACESHIP_PLAYERS, 0, 0, 0); }
int __wrap_get_treaty_options(int id, ClauseGiver giver, TreatyOption *out, int max)
{ GUEST(get_treaty_options, (id, giver, out, max)); return ASK_LIST(Q_TREATY_OPTIONS, id, giver, 0); }
int __wrap_get_unit_menu(int unit, int x, int y, UnitMenuItem *out, int max)
{ GUEST(get_unit_menu, (unit, x, y, out, max)); return ASK_LIST(Q_UNIT_MENU, unit, x, y); }

int __wrap_get_unit_menu_targets(int unit, const UnitMenuItem *row, UnitMenuItem *out, int max)
{
    GUEST(get_unit_menu_targets, (unit, row, out, max));
    RemoteQuery q = query(Q_UNIT_TARGETS, unit, 0, 0, max);
    q.item = *row;
    return ask(q, out, max > 0 ? max * sizeof(out[0]) : 0);
}

void __wrap_get_city_info(int id, CityInfo *out) { GUEST(get_city_info, (id, out)); ask(query(Q_CITY, id, 0, 0, 0), out, sizeof(*out)); }
void __wrap_get_city_tiles(int id, CityTilesInfo *out) { GUEST(get_city_tiles, (id, out)); ask(query(Q_CITY_TILES, id, 0, 0, 0), out, sizeof(*out)); }
void __wrap_get_civ_info(CivInfo *out) { GUEST(get_civ_info, (out)); ask(query(Q_CIV, 0, 0, 0, 0), out, sizeof(*out)); }
void __wrap_get_diplo_info(int id, DiploInfo *out) { GUEST(get_diplo_info, (id, out)); ask(query(Q_DIPLO_INFO, id, 0, 0, 0), out, sizeof(*out)); }
void __wrap_get_diplo_state(int id, DiploState *out) { GUEST(get_diplo_state, (id, out)); ask(query(Q_DIPLO_STATE, id, 0, 0, 0), out, sizeof(*out)); }
void __wrap_get_game_result(GameResult *out) { GUEST(get_game_result, (out)); ask(query(Q_RESULT, 0, 0, 0, 0), out, sizeof(*out)); }
void __wrap_get_spaceship(int id, SpaceshipInfo *out) { GUEST(get_spaceship, (id, out)); ask(query(Q_SPACESHIP, id, 0, 0, 0), out, sizeof(*out)); }
void __wrap_get_tile_details(int x, int y, TileDetails *out) { GUEST(get_tile_details, (x, y, out)); ask(query(Q_TILE_DETAILS, x, y, 0, 0), out, sizeof(*out)); }

void __wrap_get_person_title(char *buf, size_t n)
{
    GUEST(get_person_title, (buf, n));
    char title[64];
    ask(query(Q_TITLE, 0, 0, 0, 0), title, sizeof(title));
    snprintf(buf, n, "%s", title);
}

int __wrap_get_pov_summary(char *name, int name_len, bool *is_ai, int *index)
{
    GUEST(get_pov_summary, (name, name_len, is_ai, index));
    RemotePov pov;
    int units = ask(query(Q_POV, 0, 0, 0, 0), &pov, sizeof(pov));
    if (name && name_len > 0) snprintf(name, name_len, "%s", pov.name);
    if (is_ai) *is_ai = pov.ai;
    if (index) *index = s_world.player_index;
    return units;
}

bool __wrap_get_paradrop_row(int unit, int x, int y, UnitMenuItem *out, char *why, size_t n)
{
    GUEST(get_paradrop_row, (unit, x, y, out, why, n));
    RemoteParadrop drop;
    bool ok = ask(query(Q_PARADROP, unit, x, y, 0), &drop, sizeof(drop)) != 0;
    *out = drop.row;
    snprintf(why, n, "%s", drop.why);
    return ok;
}

// As the functions themselves, these leave x and y alone if there is no such tile.
static bool ask_tile(RemoteQuery q, int *x, int *y)
{
    RemoteTile2 t;
    if (!ask(q, &t, sizeof(t))) {
        return false;
    }
    *x = t.x;
    *y = t.y;
    return true;
}

bool __wrap_find_pov_unit_tile(int *x, int *y) { GUEST(find_pov_unit_tile, (x, y)); return ask_tile(query(Q_FIND_OWN_UNIT, 0, 0, 0, 0), x, y); }
bool __wrap_find_unit_tile_by_id(int id, int *x, int *y)
{ GUEST(find_unit_tile_by_id, (id, x, y)); return id >= 0 && ask_tile(query(Q_FIND_UNIT, id, 0, 0, 0), x, y); }
bool __wrap_get_unit_goto_tile(int id, int *x, int *y)
{ GUEST(get_unit_goto_tile, (id, x, y)); return id >= 0 && ask_tile(query(Q_GOTO, id, 0, 0, 0), x, y); }

// 0 is a wrong unit, so no answer must be -1.
static int ask_unit(RemoteQuery q)
{
    int id = ask(q, NULL, 0);
    return id > 0 ? id : -1;
}

int __wrap_select_founder_on_tile(int x, int y) { GUEST(select_founder_on_tile, (x, y)); return ask_unit(query(Q_FIND_FOUNDER, x, y, 0, 0)); }
int __wrap_select_pov_unit_on_tile(int x, int y, int current, bool advance)
{ GUEST(select_pov_unit_on_tile, (x, y, current, advance)); return ask_unit(query(Q_SELECT_UNIT, x, y, current, advance)); }

// --- The map ------------------------------------------------------------------

static const RemoteMapTile *tile_at(int x, int y)
{
    if (s_world.wrap_x) x = ((x % s_world.w) + s_world.w) % s_world.w;
    if (s_world.wrap_y) y = ((y % s_world.h) + s_world.h) % s_world.h;
    return x >= 0 && x < s_world.w && y >= 0 && y < s_world.h ? &s_tiles[y * s_world.w + x] : NULL;
}

void __wrap_get_map_dimensions(int *w, int *h) { GUEST(get_map_dimensions, (w, h)); *w = s_world.w; *h = s_world.h; }
bool __wrap_game_map_is_empty(void) { GUEST(game_map_is_empty, ()); return !s_shown; }
bool __wrap_map_wraps_x(void) { GUEST(map_wraps_x, ()); return s_world.wrap_x; }
bool __wrap_map_wraps_y(void) { GUEST(map_wraps_y, ()); return s_world.wrap_y; }
bool __wrap_is_pov_unit_owner(int index) { GUEST(is_pov_unit_owner, (index)); return index == s_world.player_index; }

void __wrap_get_tile_info(int x, int y, TileInfo *out)
{
    GUEST(get_tile_info, (x, y, out));
    const RemoteMapTile *t = tile_at(x, y);
    *out = t ? t->info : remote_blank_tile().info;
}

void __wrap_get_minimap_tile_info(int x, int y, MinimapTileInfo *out)
{
    GUEST(get_minimap_tile_info, (x, y, out));
    const RemoteMapTile *t = tile_at(x, y);
    *out = t ? t->mini : remote_blank_tile().mini;
}

TerrainType __wrap_get_tile_type(int x, int y)
{ GUEST(get_tile_type, (x, y)); const RemoteMapTile *t = tile_at(x, y); return t ? (TerrainType)t->type : TERRAIN_OCEAN; }
WaterDepth __wrap_get_tile_water(int x, int y)
{ GUEST(get_tile_water, (x, y)); const RemoteMapTile *t = tile_at(x, y); return t ? (WaterDepth)t->water : WATER_SHALLOW; }
bool __wrap_has_road_at(int x, int y) { GUEST(has_road_at, (x, y)); const RemoteMapTile *t = tile_at(x, y); return t && t->road; }
bool __wrap_has_rail_at(int x, int y) { GUEST(has_rail_at, (x, y)); const RemoteMapTile *t = tile_at(x, y); return t && t->rail; }
bool __wrap_has_maglev_at(int x, int y) { GUEST(has_maglev_at, (x, y)); const RemoteMapTile *t = tile_at(x, y); return t && t->maglev; }
bool __wrap_has_river_at(int x, int y) { GUEST(has_river_at, (x, y)); const RemoteMapTile *t = tile_at(x, y); return t && t->river; }

// The tile itself is here already. Only what the unit on top does is asked for.
void __wrap_tile_info_show_unit(TileInfo *info, int x, int y, int unit)
{
    GUEST(tile_info_show_unit, (info, x, y, unit));
    TileInfo with;
    if (unit < 0 || info->num_units == 0) {
        return;
    }
    ask(query(Q_TILE_WITH_UNIT, x, y, unit, 0), &with, sizeof(with));
    if (with.num_units > 0) *info = with;
}

// --- The state ----------------------------------------------------------------

int __wrap_get_game_turn(void) { GUEST(get_game_turn, ()); return s_state.turn; }
bool __wrap_fc3ds_server_is_busy(void) { GUEST(fc3ds_server_is_busy, ()); return s_state.busy || !s_shown; }
bool __wrap_fc3ds_server_is_ready(void) { GUEST(fc3ds_server_is_ready, ()); return s_shown; }

bool __wrap_freeciv_take_action_notice(char *buf, size_t n)
{
    GUEST(freeciv_take_action_notice, (buf, n));
    if (!s_notice[0]) {
        return false;
    }
    snprintf(buf, n, "%s", s_notice);
    s_notice[0] = '\0';
    return true;
}

bool __wrap_freeciv_take_menu_request(int *unit, int *x, int *y)
{
    GUEST(freeciv_take_menu_request, (unit, x, y));
    if (!s_has_menu) {
        return false;
    }
    if (unit) *unit = s_menu[0];
    if (x) *x = s_menu[1];
    if (y) *y = s_menu[2];
    s_has_menu = false;
    return true;
}

bool __wrap_freeciv_take_unit_event(UnitEvent *out)
{
    GUEST(freeciv_take_unit_event, (out));
    if (s_event_count == 0) {
        return false;
    }
    *out = s_events[0];
    s_event_count--;
    memmove(&s_events[0], &s_events[1], s_event_count * sizeof(s_events[0]));
    return true;
}
