#ifndef NEWGAME_H
#define NEWGAME_H

#include <stdbool.h>
#include <stddef.h>

#define NEWGAME_SCRIPT_PATH       "sdmc:/3ds/freeciv/newgame.serv"
#define NEWGAME_DEFAULT_OPPONENTS 4    // start.serv sets aifill 5: 1 human + 4 AI
#define NEWGAME_MIN_OPPONENTS     1
#define NEWGAME_MAX_OPPONENTS     5    // 3DS build caps maxplayers at 6
#define NEWGAME_MAP_AREA_CAP      5500 // keeps set_sizes() <= 90x60 = 5400 tiles (< 6000)

typedef enum {
    NEWGAME_DIFF_NOVICE = 0,
    NEWGAME_DIFF_EASY,
    NEWGAME_DIFF_NORMAL,
    NEWGAME_DIFF_HARD,
    NEWGAME_DIFF_CHEATING,
    NEWGAME_DIFF_COUNT
} NewGameDifficulty;

typedef enum {
    NEWGAME_SIZE_SMALL = 0,
    NEWGAME_SIZE_NORMAL,
    NEWGAME_SIZE_LARGE,
    NEWGAME_SIZE_COUNT
} NewGameMapSize;

typedef enum {
    NEWGAME_LAND_NORMAL = 0,
    NEWGAME_LAND_ISLANDS,
    NEWGAME_LAND_CONTINENTS,
    NEWGAME_LAND_PANGAEA,
    NEWGAME_LAND_COUNT
} NewGameLand;

typedef enum {
    NEWGAME_ROW_NATION = 0,
    NEWGAME_ROW_OPPONENTS,
    NEWGAME_ROW_DIFFICULTY,
    NEWGAME_ROW_MAP_SIZE,
    NEWGAME_ROW_LAND,
    NEWGAME_ROW_START,
    NEWGAME_ROW_COUNT
} NewGameRow;

typedef struct {
    int nation;                   // 0 = Random, 1..newgame_nation_count()
    int opponents;                // NEWGAME_MIN_OPPONENTS..NEWGAME_MAX_OPPONENTS
    NewGameDifficulty difficulty; // default: NEWGAME_DIFF_EASY
    NewGameMapSize map_size;      // default: NEWGAME_SIZE_NORMAL
    NewGameLand land;             // default: NEWGAME_LAND_NORMAL
} NewGameConfig;

void newgame_defaults(NewGameConfig *cfg);

int newgame_nation_count(void);
const char *newgame_nation_name(int index);      // 0 -> "Random"
const char *newgame_nation_rule_name(int index); // NULL for 0 (Random)
bool newgame_nation_is_male(int index);          // true for 0
int newgame_find_nation(const char *rule_name);  // returns 1..count, or 0 if not found

const char *newgame_difficulty_name(NewGameDifficulty d);
const char *newgame_difficulty_cmd(NewGameDifficulty d);
const char *newgame_map_size_name(NewGameMapSize s);
const char *newgame_land_name(NewGameLand l);
const char *newgame_row_label(NewGameRow row);
void newgame_row_value(const NewGameConfig *cfg, NewGameRow row, char *buf, size_t n);
void newgame_row_help(const NewGameConfig *cfg, NewGameRow row, char *buf, size_t n);

void newgame_step_row(NewGameConfig *cfg, NewGameRow row, int delta);

// Landmass percentage used by the land preset (30 = Freeciv default).
int newgame_landmass(NewGameLand l);
// Computes tilesperplayer for MAPSIZE_PLAYER, capped so area <= NEWGAME_MAP_AREA_CAP.
// Returns 0 for NEWGAME_SIZE_NORMAL (keep start.serv default).
int newgame_tilesperplayer(const NewGameConfig *cfg);

// Reads base_path (start.serv) and writes the customized script to out_path.
// With default config, the output matches base_path byte-for-byte.
// Returns false (and removes out_path) on error.
bool newgame_write_script(const NewGameConfig *cfg, const char *base_path, const char *out_path);

#endif // NEWGAME_H
