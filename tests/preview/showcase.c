// Edits the server's state with the engine's setters. Change the grids below to
// show something else. Each scene is a 7x7 block, the part that both views show
// on one screen; its edge terrain continues around it.
#include "fc_config.h"
#include <stdio.h>

#include "city.h"
#include "extras.h"
#include "game.h"
#include "improvement.h"
#include "map.h"
#include "player.h"
#include "style.h"
#include "terrain.h"
#include "tile.h"
#include "unit.h"
#include "unitlist.h"
#include "unittype.h"

#include "citytools.h"
#include "maphand.h"
#include "unittools.h"

#include "showcase.h"

extern struct player *get_pov_player(void);

#define CORE  7
#define HALF  (CORE / 2)
#define PITCH 13 // from one scene's centre to the next

// Terrain: a glacier, t tundra, m mountains, h hills, s swamp, g grassland,
// p plains, d desert, j jungle, f forest, o ocean, O deep ocean, l lake.
// Extras: R river, r/q the terrain's first/second resource, + road, = rail,
// # maglev, i irrigation, F farmland, M mine, W oil well, P pollution,
// X fallout, H hut, T fortress, A airbase.
static const struct {
    const char *name, *terrain[CORE], *extras[CORE];
} SCENES[SHOWCASE_SCENES] = {
    { "terrain",
      { "aattmmh",
        "attmmhh",
        "ssggppd",
        "jjglgpd",
        "jffggpd",
        "ffggooo",
        "ggooOOO" },
      { "r.q.r.q",
        ".r.qRr.",
        "r.RRR.r",
        "q.q.R.q",
        ".r.qRr.",
        "r.q....",
        "..r.q.r" } },
    { "works",
      { "gggpppp",
        "gggpppp",
        "gggpppp",
        "ggpgggg",
        "pppghhm",
        "pppgddd",
        "pppgpgg" },
      { "+++i===",
        "+++F===",
        "+++i===",
        "+HPXTA.",
        "###iMMM",
        "###FWWW",
        "###PiFX" } },
    { "cities",
      { "ggppgoo",
        "gggggoo",
        "pggfgoo",
        "gghggOO",
        "ggggdoO",
        "fgggpoo",
        "ggjggoo" },
      { ".A.....",
        ".......",
        ".......",
        ".......",
        ".......",
        ".......",
        "......." } },
};

static const char *terrain_for(char c)
{
    switch (c) {
    case 'a': return "Glacier";
    case 't': return "Tundra";
    case 'm': return "Mountains";
    case 'h': return "Hills";
    case 's': return "Swamp";
    case 'g': return "Grassland";
    case 'p': return "Plains";
    case 'd': return "Desert";
    case 'j': return "Jungle";
    case 'f': return "Forest";
    case 'O': return "Deep Ocean";
    case 'l': return "Lake";
    default:  return "Ocean";
    }
}

static struct tile *scene_tile(int scene, int dx, int dy)
{
    return native_pos_to_tile(&(wld.map), PITCH / 2 + scene * PITCH + dx,
                              wld.map.ysize / 2 + dy);
}

static void add_extra(struct tile *ptile, const char *name)
{
    struct extra_type *pextra = extra_type_by_rule_name(name);
    if (pextra) {
        tile_add_extra(ptile, pextra);
    } else {
        fprintf(stderr, "showcase: no extra \"%s\"\n", name);
    }
}

static void place_extra(struct tile *ptile, char c)
{
    struct terrain *pterrain = tile_terrain(ptile);
    switch (c) {
    case 'R': add_extra(ptile, "River"); break;
    case '#':
        // The classic ruleset, which the client plays, has no maglev.
        if (extra_type_by_rule_name("Maglev")) add_extra(ptile, "Maglev");
        // fall through
    case '=': add_extra(ptile, "Railroad"); // fall through
    case '+': add_extra(ptile, "Road"); break;
    case 'F': add_extra(ptile, "Farmland"); // fall through
    case 'i': add_extra(ptile, "Irrigation"); break;
    case 'M': add_extra(ptile, "Mine"); break;
    case 'W': add_extra(ptile, "Oil Well"); break;
    case 'P': add_extra(ptile, "Pollution"); break;
    case 'X': add_extra(ptile, "Fallout"); break;
    case 'H': add_extra(ptile, "Hut"); break;
    case 'T': add_extra(ptile, "Fortress"); break;
    case 'A': add_extra(ptile, "Airbase"); break;
    case 'r':
    case 'q': {
        int n = 0;
        while (pterrain->resources[n]) n++;
        if (n) tile_set_resource(ptile, pterrain->resources[c == 'q' ? n - 1 : 0]);
        break;
    }
    }
}

static void paint(void)
{
    whole_map_iterate(&(wld.map), ptile) {
        unit_list_iterate_safe(ptile->units, punit) {
            wipe_unit(punit, ULR_EDITOR, NULL);
        } unit_list_iterate_safe_end;
        if (tile_city(ptile)) {
            remove_city(tile_city(ptile));
        }
    } whole_map_iterate_end;

    whole_map_iterate(&(wld.map), ptile) {
        int x, y;
        index_to_native_pos(&x, &y, tile_index(ptile));
        int scene = x / PITCH, dx = x - scene * PITCH - PITCH / 2, dy = y - wld.map.ysize / 2;
        char c = 'o', extra = '.';
        if (scene < SHOWCASE_SCENES) {
            int cx = CLIP(-HALF, dx, HALF), cy = CLIP(-HALF, dy, HALF);
            c = SCENES[scene].terrain[cy + HALF][cx + HALF];
            if (cx == dx && cy == dy) {
                extra = SCENES[scene].extras[dy + HALF][dx + HALF];
            }
        }
        extra_type_iterate(pextra) {
            if (tile_has_extra(ptile, pextra)) tile_remove_extra(ptile, pextra);
        } extra_type_iterate_end;
        tile_set_resource(ptile, NULL);
        tile_set_terrain(ptile, terrain_by_rule_name(terrain_for(c)));
        place_extra(ptile, extra);
    } whole_map_iterate_end;
}

static void add_city(struct player *pplayer, int dx, int dy, const char *name, int size,
                     int style, bool walls)
{
    struct tile *ptile = scene_tile(2, dx, dy);
    create_city(pplayer, ptile, name, NULL);
    struct city *pcity = tile_city(ptile);
    city_size_set(pcity, size);
    pcity->style = style % game.control.num_city_styles;
    if (walls) {
        city_add_improvement(pcity, improvement_by_rule_name("City Walls"));
    }
}

static struct unit *add_unit(struct player *pplayer, int dx, int dy, const char *type)
{
    struct unit_type *ptype = unit_type_by_rule_name(type);
    if (!ptype) {
        fprintf(stderr, "showcase: no unit \"%s\"\n", type);
        return NULL;
    }
    return create_unit(pplayer, scene_tile(2, dx, dy), ptype, 0, 0, -1);
}

// A Warriors aboard a Trireme on the sea of the terrain scene.
static int add_ship_with_passenger(struct player *pov)
{
    struct tile *ptile = scene_tile(0, 2, 2);
    struct unit *ship = create_unit(pov, ptile, unit_type_by_rule_name("Trireme"), 0, 0, -1);
    struct unit *cargo = create_unit_full(pov, ptile, unit_type_by_rule_name("Warriors"),
                                          0, 0, -1, -1, ship);
    return cargo ? cargo->id : -1;
}

static int populate(struct player *pov, struct player *other)
{
    add_city(pov, -3, -2, "Hamlet", 1, 0, false);
    add_city(pov, -2, 0, "Walltown", 5, 1, true);
    add_city(pov, -3, 2, "Midburg", 12, 2, false);
    add_city(pov, -2, 3, "Fogton", 4, 3, true);
    add_city(other, 0, -2, "Castle", 8, 3, true);
    add_city(other, 1, 0, "Metro", 16, 4, false);
    add_city(other, 0, 2, "Capital", 20, 5, true);

    struct unit *sel = add_unit(pov, -1, -1, "Phalanx");
    add_unit(pov, -1, -3, "Warriors");
    add_unit(pov, -1, 1, "Horsemen");
    add_unit(pov, -1, 3, "Armor");
    add_unit(pov, -3, 0, "Settlers");
    add_unit(pov, -2, 1, "Diplomat");
    add_unit(pov, -2, 1, "Caravan");
    add_unit(pov, -2, -3, "Fighter");
    add_unit(other, 1, -3, "Legion");
    add_unit(other, 1, -1, "Knights");
    add_unit(other, 1, 2, "Artillery");
    add_unit(other, 0, 1, "Workers");
    add_unit(pov, 2, -2, "Trireme");
    add_unit(pov, 2, 0, "Ironclad");
    add_unit(pov, 3, -1, "Transport");
    add_unit(other, 2, -3, "Caravel");
    add_unit(other, 3, 1, "Battleship");
    add_unit(other, 2, 1, "Submarine");

    // A goto in progress, for the destination marker.
    if (sel) {
        sel->has_orders = TRUE;
        sel->goto_tile = scene_tile(2, 0, -1);
    }
    return sel ? sel->id : -1;
}

// In the cities scene, who owns what, what is under fog and what is unknown.
static void borders_and_sight(struct player *pov, struct player *other)
{
    whole_map_iterate(&(wld.map), ptile) {
        int x, y;
        index_to_native_pos(&x, &y, tile_index(ptile));
        int dx = x - 2 * PITCH - PITCH / 2, dy = y - wld.map.ysize / 2;
        bool cities = x / PITCH == 2;
        bool owned = cities && abs(dy) <= HALF && dx >= -HALF && dx <= 1;
        tile_set_owner(ptile, owned ? (dx < 0 ? pov : other) : NULL, NULL);

        bool unknown = cities && dx >= 2 && dy >= 2;
        bool fogged = cities && (dx >= 3 || dy >= 3);
        if (unknown) {
            map_clear_known(ptile, pov);
        } else {
            map_set_known(ptile, pov);
        }
        map_get_player_tile(ptile, pov)->seen_count[V_MAIN] = !fogged && !unknown;
    } whole_map_iterate_end;
}

bool showcase_setup(Scene scenes[SHOWCASE_SCENES])
{
    struct player *pov = get_pov_player(), *other = NULL;
    players_iterate(pplayer) {
        if (!other && pplayer != pov) other = pplayer;
    } players_iterate_end;

    if (wld.map.xsize < SHOWCASE_SCENES * PITCH || wld.map.ysize < CORE + 4 || !other) {
        fprintf(stderr, "showcase: needs a %dx%d map and two players, not %dx%d\n",
                SHOWCASE_SCENES * PITCH, CORE + 4, wld.map.xsize, wld.map.ysize);
        return false;
    }

    if (!extra_type_by_rule_name("Maglev")) {
        printf("showcase: this ruleset has no maglev, its block is rail\n");
    }
    paint();
    int sel = populate(pov, other);
    int passenger = add_ship_with_passenger(pov);
    borders_and_sight(pov, other);

    for (int i = 0; i < SHOWCASE_SCENES; i++) {
        scenes[i] = (Scene){ SCENES[i].name, PITCH / 2 + i * PITCH, wld.map.ysize / 2,
                             i == 2 ? sel : i == 0 ? passenger : -1 };
    }
    return true;
}
