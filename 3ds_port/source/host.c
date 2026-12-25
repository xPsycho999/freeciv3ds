#include "host.h"
#include "audio.h"

#include <stdlib.h>
#include <string.h>

#include "advice.h"

// The functions themselves, not what a guest would get: see remote_calls.h.
#define REMOTE_CALL(name) extern __typeof__(name) __real_##name;
bool fc3ds_server_is_busy(void);
bool fc3ds_server_is_ready(void);
#include "remote_calls.h"
#undef REMOTE_CALL
#define REAL(name) __real_##name

#define TILES_PER_FRAME 400          // to look at, for each guest
#define TILES_MESSAGE   (6 * 1024)   // bytes in one message
#define NEAR_EVENT      3            // tiles around a move that can change with it

typedef struct {
    RemoteQuery query; // kind is Q_NONE in a free slot
    uint32_t    hash;  // of the last answer
} Slot;

typedef struct {
    bool      on;
    int       player_id;
    int       w, h;
    uint32_t *hash;     // of each tile, as the guest has it
    int       next;     // the tile to look at next
    int       to_check; // so many tiles until all of them were looked at again
    bool      complete; // the guest has seen the whole map once
    bool      renew;    // look at the queries again
    int       renew_next;
    Slot      slots[REMOTE_QUERIES];
    bool        state_waits;
    RemoteState state;
} Guest;

static Guest s_guests[NET_MAX_PEERS];

static union { uint8_t bytes[REMOTE_ANSWER_MAX]; int64_t align; } s_answer;
static uint8_t s_message[NET_MAX_MESSAGE];

// --- Queries ------------------------------------------------------------------

typedef struct { int32_t result; size_t size; } Answer;

#define LIST(call, type) do { \
        int max = q->d < (int)(REMOTE_ANSWER_MAX / sizeof(type)) ? q->d : (int)(REMOTE_ANSWER_MAX / sizeof(type)); \
        type *out = (type *)s_answer.bytes; \
        if (max > 0) an.result = call; \
        if (an.result > max) an.result = max; \
        if (an.result > 0) an.size = an.result * sizeof(type); \
    } while (0)
#define STRUCT(type) type *out = (type *)s_answer.bytes; an.size = sizeof(type)

// Fills s_answer. Lists have the most entries that the guest has room for in q->d.
static Answer answer(const RemoteQuery *q)
{
    Answer an = { 0, 0 };
    memset(&s_answer, 0, sizeof(s_answer)); // the gaps in the structs too, for the hash
    switch ((QueryKind)q->kind) {
    case Q_ADVICE:      LIST(REAL(get_advice)(out, max), Advice); break;
    case Q_BUILDABLES:  LIST(REAL(get_city_buildables)(q->a, out, max), BuildOption); break;
    case Q_BUILDINGS:   LIST(REAL(get_city_buildings)(q->a, out, max), CityBuilding); break;
    case Q_GOVERNMENTS: LIST(REAL(get_governments)(out, max), GovOption); break;
    case Q_MESSAGES:    LIST(REAL(get_message_lines)(out, max), MessageLine); break;
    case Q_PLAYERS:     LIST(REAL(get_other_players)(out, max), PlayerOption); break;
    case Q_RESEARCHABLE: LIST(REAL(get_researchable)(out, max), TechOption); break;
    case Q_SPACESHIP_PLAYERS: LIST(REAL(get_spaceship_players)(out, max), int); break;
    case Q_SPECIALISTS: LIST(REAL(get_city_specialists)(q->a, out, max), CitySpecialist); break;
    case Q_TECH_TREE:   LIST(REAL(get_tech_tree)(out, max), TechNode); break;
    case Q_TREATY_OPTIONS:
        LIST(REAL(get_treaty_options)(q->a, (ClauseGiver)q->b, out, max), TreatyOption);
        break;
    case Q_UNIT_MENU:   LIST(REAL(get_unit_menu)(q->a, q->b, q->c, out, max), UnitMenuItem); break;
    case Q_UNIT_TARGETS: LIST(REAL(get_unit_menu_targets)(q->a, &q->item, out, max), UnitMenuItem); break;
    case Q_WORKLIST:    LIST(REAL(get_city_worklist)(q->a, out, max), WorklistEntry); break;

    case Q_CITY:        { STRUCT(CityInfo); REAL(get_city_info)(q->a, out); break; }
    case Q_CITY_TILES:  { STRUCT(CityTilesInfo); REAL(get_city_tiles)(q->a, out); break; }
    case Q_CIV:         { STRUCT(CivInfo); REAL(get_civ_info)(out); break; }
    case Q_DIPLO_INFO:  { STRUCT(DiploInfo); REAL(get_diplo_info)(q->a, out); break; }
    case Q_DIPLO_STATE: { STRUCT(DiploState); REAL(get_diplo_state)(q->a, out); break; }
    case Q_RESULT:      { STRUCT(GameResult); REAL(get_game_result)(out); break; }
    case Q_SPACESHIP:   { STRUCT(SpaceshipInfo); REAL(get_spaceship)(q->a, out); break; }
    case Q_TILE_DETAILS: { STRUCT(TileDetails); REAL(get_tile_details)(q->a, q->b, out); break; }
    case Q_TILE_WITH_UNIT: {
        STRUCT(TileInfo);
        REAL(get_tile_info)(q->a, q->b, out);
        REAL(tile_info_show_unit)(out, q->a, q->b, q->c);
        break;
    }
    case Q_TITLE: {
        an.size = 64;
        REAL(get_person_title)((char *)s_answer.bytes, an.size);
        break;
    }
    case Q_POV: {
        STRUCT(RemotePov);
        an.result = REAL(get_pov_summary)(out->name, sizeof(out->name), &out->ai, &out->index);
        break;
    }
    case Q_PARADROP: {
        STRUCT(RemoteParadrop);
        an.result = REAL(get_paradrop_row)(q->a, q->b, q->c, &out->row, out->why, sizeof(out->why));
        break;
    }
    case Q_FIND_UNIT:     { STRUCT(RemoteTile2); an.result = REAL(find_unit_tile_by_id)(q->a, &out->x, &out->y); break; }
    case Q_FIND_OWN_UNIT: { STRUCT(RemoteTile2); an.result = REAL(find_pov_unit_tile)(&out->x, &out->y); break; }
    case Q_GOTO:          { STRUCT(RemoteTile2); an.result = REAL(get_unit_goto_tile)(q->a, &out->x, &out->y); break; }
    case Q_FIND_FOUNDER:  an.result = REAL(select_founder_on_tile)(q->a, q->b); break;
    case Q_SELECT_UNIT:   an.result = REAL(select_pov_unit_on_tile)(q->a, q->b, q->c, q->d != 0); break;
    case Q_NONE:
    case Q_COUNT:
        break;
    }
    return an;
}

// Sends the answer if it is new to the guest. False if the line is full.
static bool send_answer(NetLink *link, int guest, int index, bool first)
{
    Slot *slot = &s_guests[guest].slots[index];
    Answer an = answer(&slot->query);
    uint32_t hash = remote_hash(s_answer.bytes, an.size) ^ (uint32_t)an.result * 2654435761u;
    if (!first && hash == slot->hash) {
        return true;
    }
    int32_t head[2] = { index, an.result };
    memcpy(s_message, head, sizeof(head));
    size_t n = remote_pack(s_answer.bytes, an.size, s_message + sizeof(head), sizeof(s_message) - sizeof(head));
    if (!net_send(link, guest, MSG_ANSWER, s_message, sizeof(head) + n)) {
        return false;
    }
    slot->hash = hash;
    return true;
}

static bool take_query(NetLink *link, int guest, const void *data, size_t size)
{
    int32_t index;
    RemoteQuery q;
    if (size != sizeof(index) + sizeof(q)) {
        return false;
    }
    memcpy(&index, data, sizeof(index));
    memcpy(&q, (const uint8_t *)data + sizeof(index), sizeof(q));
    if (index < 0 || index >= REMOTE_QUERIES || q.kind < Q_NONE || q.kind >= Q_COUNT) {
        return false;
    }
    q.item.text[sizeof(q.item.text) - 1] = '\0';
    s_guests[guest].slots[index].query = q;
    // If the line is full, the next look at all queries sends it.
    if (q.kind != Q_NONE && !send_answer(link, guest, index, true)) {
        s_guests[guest].slots[index].hash = 0;
        s_guests[guest].renew = true;
        s_guests[guest].renew_next = 0;
    }
    return true;
}

// --- The map ------------------------------------------------------------------

static RemoteMapTile read_tile(int x, int y)
{
    RemoteMapTile t = remote_blank_tile();
    TileInfo info;
    memset(&info, 0, sizeof(info));
    REAL(get_tile_info)(x, y, &info);
    // The guest gets no more than its screen can show. Only the edge of the unknown is
    // drawn, with the coast behind it.
    if (info.visibility == 0 && info.darkness_idx == 15) {
        t.info.darkness_idx = 15;
        return t;
    }
    t.type = REAL(get_tile_type)(x, y);
    t.water = REAL(get_tile_water)(x, y);
    t.river = REAL(has_river_at)(x, y);
    t.mini.terrain = info.terrain;
    t.mini.visibility = info.visibility;
    if (info.visibility == 0) {
        t.info.terrain = info.terrain;
        t.info.has_river = info.has_river;
        t.info.darkness_idx = info.darkness_idx;
        return t;
    }
    if (info.visibility == 1) {
        info.unit_owner = info.unit_id = -1;
        info.num_units = 0;
        memset(info.unit_name, 0, sizeof(info.unit_name));
        info.city_occupied = false;
    }
    t.info = info;
    memset(&t.mini, 0, sizeof(t.mini));
    REAL(get_minimap_tile_info)(x, y, &t.mini);
    t.road = REAL(has_road_at)(x, y);
    t.rail = REAL(has_rail_at)(x, y);
    t.maglev = REAL(has_maglev_at)(x, y);
    return t;
}

// Tiles go out as what is different from a blank one: mostly zeros.
static size_t pack_tile(const RemoteMapTile *t, uint8_t *out, size_t max)
{
    RemoteMapTile blank = remote_blank_tile();
    uint8_t diff[sizeof(RemoteMapTile)];
    for (size_t i = 0; i < sizeof(diff); i++) diff[i] = ((const uint8_t *)t)[i] ^ ((const uint8_t *)&blank)[i];
    return remote_pack(diff, sizeof(diff), out, max);
}

typedef struct { size_t size; int count; uint16_t index[256]; uint32_t hash[256]; } Batch;
static Batch s_batch;

// The hashes count only once the message is on its way.
static bool send_batch(NetLink *link, int guest)
{
    if (s_batch.count > 0) {
        if (!net_send(link, guest, MSG_TILES, s_message, s_batch.size)) {
            s_batch.count = 0;
            s_batch.size = 0;
            return false;
        }
        for (int i = 0; i < s_batch.count; i++) s_guests[guest].hash[s_batch.index[i]] = s_batch.hash[i];
    }
    s_batch.count = 0;
    s_batch.size = 0;
    return true;
}

// Each tile in the message: uint16 index, uint16 size, packed data.
static bool check_tile(NetLink *link, int guest, int index)
{
    Guest *g = &s_guests[guest];
    RemoteMapTile t = read_tile(index % g->w, index / g->w);
    uint32_t hash = remote_hash(&t, sizeof(t));
    if (hash == g->hash[index]) {
        return true;
    }
    if ((s_batch.size > TILES_MESSAGE || s_batch.count == 256) && !send_batch(link, guest)) {
        return false;
    }
    uint8_t *to = s_message + s_batch.size;
    uint16_t head[2] = { (uint16_t)index, 0 };
    head[1] = (uint16_t)pack_tile(&t, to + sizeof(head), sizeof(RemoteMapTile) * 2);
    memcpy(to, head, sizeof(head));
    s_batch.size += sizeof(head) + head[1];
    s_batch.index[s_batch.count] = (uint16_t)index;
    s_batch.hash[s_batch.count++] = hash;
    return true;
}

static void check_around(NetLink *link, int guest, int cx, int cy)
{
    Guest *g = &s_guests[guest];
    for (int dy = -NEAR_EVENT; dy <= NEAR_EVENT; dy++) {
        for (int dx = -NEAR_EVENT; dx <= NEAR_EVENT; dx++) {
            int x = cx + dx, y = cy + dy;
            if (REAL(map_wraps_x)()) x = (x + g->w) % g->w;
            if (REAL(map_wraps_y)()) y = (y + g->h) % g->h;
            if (x >= 0 && x < g->w && y >= 0 && y < g->h) check_tile(link, guest, y * g->w + x);
        }
    }
}

// --- Guests -------------------------------------------------------------------

void host_drop_guest(int guest)
{
    Guest *g = &s_guests[guest];
    if (g->on) freeciv_watch_for(g->player_id, false);
    free(g->hash);
    memset(g, 0, sizeof(*g));
}

void host_drop_all(void)
{
    for (int i = 0; i < NET_MAX_PEERS; i++) host_drop_guest(i);
}

static int own_player_id(void)
{
    // freeciv_look_as() changes the answer, so this comes first in every function.
    return get_pov_player_id();
}

bool host_add_guest(NetLink *link, int guest, int player_id)
{
    host_drop_guest(guest);
    Guest *g = &s_guests[guest];
    REAL(get_map_dimensions)(&g->w, &g->h);
    g->hash = calloc(g->w * g->h, sizeof(g->hash[0])); // no tile has the hash 0, in practice
    if (!g->hash || g->w * g->h > 65535) {
        free(g->hash);
        memset(g, 0, sizeof(*g));
        return false;
    }
    g->on = true;
    g->player_id = player_id;
    g->to_check = g->w * g->h;
    freeciv_watch_for(player_id, true);

    int own = own_player_id();
    freeciv_look_as(player_id);
    RemoteWorld world = { g->w, g->h, REAL(map_wraps_x)(), REAL(map_wraps_y)(), player_id, -1 };
    REAL(get_pov_summary)(NULL, 0, NULL, &world.player_index);
    // The camera of the guest starts at the first unit, so that part comes first.
    int x, y;
    bool found = REAL(find_pov_unit_tile)(&x, &y);
    bool ok = net_send(link, guest, MSG_WORLD, &world, sizeof(world));
    if (ok && found) {
        check_around(link, guest, x, y);
        send_batch(link, guest);
    }
    freeciv_look_as(own);
    if (!ok) host_drop_guest(guest);
    return ok;
}

bool host_message(NetLink *link, int guest, int type, const void *data, size_t size)
{
    Guest *g = &s_guests[guest];
    if (!g->on) {
        return false;
    }
    if (type == MSG_ORDER) {
        GameCommand cmd;
        if (size != sizeof(cmd)) return false;
        memcpy(&cmd, data, sizeof(cmd));
        freeciv_push_command(g->player_id, &cmd);
        return true;
    }
    if (type == MSG_QUERY) {
        int own = own_player_id();
        freeciv_look_as(g->player_id);
        bool ok = take_query(link, guest, data, size);
        freeciv_look_as(own);
        return ok;
    }
    return false;
}

void host_send_state(NetLink *link, int guest, const RemoteState *state)
{
    (void)link;
    s_guests[guest].state = *state;
    s_guests[guest].state_waits = s_guests[guest].on;
}

static void send_news(NetLink *link, int guest)
{
    Guest *g = &s_guests[guest];
    UnitEvent ev;
    char notice[64];
    int menu[3];
    SoundEvent se;
    while (freeciv_take_sound(&se)) {
        uint8_t id = (uint8_t)audio_sound_for(se.type, se.a, se.b);
        if (id < SOUND_COUNT) net_send(link, guest, MSG_SOUND, &id, 1);
    }
    while (REAL(freeciv_take_unit_event)(&ev)) {
        net_send(link, guest, MSG_EVENT, &ev, sizeof(ev));
        check_around(link, guest, ev.unit.x, ev.unit.y);
        if (ev.type == UNIT_EVENT_MOVE) check_around(link, guest, ev.to_x, ev.to_y);
        else check_around(link, guest, ev.defender.x, ev.defender.y);
    }
    send_batch(link, guest);
    if (REAL(freeciv_take_action_notice)(notice, sizeof(notice))) {
        net_send(link, guest, MSG_NOTICE, notice, strlen(notice) + 1);
    }
    if (REAL(freeciv_take_menu_request)(&menu[0], &menu[1], &menu[2])) {
        net_send(link, guest, MSG_MENU, menu, sizeof(menu));
    }
    g->to_check = g->w * g->h;
    g->renew = true;
    g->renew_next = 0;
}

void host_poll(NetLink *link, bool busy, bool stepped)
{
    int own = busy ? -1 : own_player_id();
    for (int i = 0; i < NET_MAX_PEERS; i++) {
        Guest *g = &s_guests[i];
        if (!g->on) {
            continue;
        }
        if (!busy) {
            freeciv_look_as(g->player_id);
            if (stepped) send_news(link, i);
            while (g->renew && g->renew_next < REMOTE_QUERIES) {
                if (g->slots[g->renew_next].query.kind != Q_NONE && !send_answer(link, i, g->renew_next, false)) break;
                g->renew_next++;
            }
            if (g->renew_next == REMOTE_QUERIES) g->renew = false;
            for (int k = 0; k < TILES_PER_FRAME && g->to_check > 0; k++) {
                if (!check_tile(link, i, g->next)) break;
                g->next = (g->next + 1) % (g->w * g->h);
                g->to_check--;
            }
            // A full line loses the batch, so look at all of the tiles once more.
            if (!send_batch(link, i)) {
                g->to_check = g->w * g->h;
            } else if (g->to_check == 0 && !g->complete) {
                g->complete = true;
                g->state_waits = true; // the guest can show the game now
            }
        }
        // After the answers: who reads "not busy" may ask at once, and finds them new.
        if (g->state_waits && (busy || !g->renew)) {
            g->state.complete = g->complete;
            g->state_waits = !net_send(link, i, MSG_STATE, &g->state, sizeof(g->state));
        }
    }
    if (!busy) freeciv_look_as(own);
}
