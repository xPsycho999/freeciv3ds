#include "newgame.h"

#include "nations.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    const char *name;
    const char *cmd;
    const char *help;
} DifficultyInfo;

static const DifficultyInfo DIFFICULTIES[NEWGAME_DIFF_COUNT] = {
    { "Novice",   "novice",   "Very forgiving AI opponents for learning the game." },
    { "Easy",     "easy",     "Default difficulty. Gentle AI with handicaps." },
    { "Normal",   "normal",   "Balanced AI without extra bonuses or penalties." },
    { "Hard",     "hard",     "Stronger AI that plays to win without cheating." },
    { "Cheating", "cheating", "AI receives strong resource and science bonuses." },
};

typedef struct {
    const char *name;
    int tpp; // target land tiles per player (0 = keep start.serv default)
    const char *help;
} MapSizeInfo;

static const MapSizeInfo MAP_SIZES[NEWGAME_SIZE_COUNT] = {
    { "Small",  100, "Smaller map scaled per player. Faster turns." },
    { "Normal", 0,   "Default map size (same as start.serv)." },
    { "Large",  280, "Larger map scaled per player, capped below 6000 tiles." },
};

typedef struct {
    const char *name;
    const char *generator;
    int landmass;
    const char *startpos;
    const char *help;
} LandInfo;

static const LandInfo LANDS[NEWGAME_LAND_COUNT] = {
    { "Normal",     NULL,      30, NULL,       "Default random map (same as start.serv)." },
    { "Islands",    "ISLAND",  25, "SINGLE",   "One island per player, separated by ocean." },
    { "Continents", "FRACTAL", 30, "VARIABLE", "Several continents; players spread by size." },
    { "Pangaea",    "FRACTAL", 45, "ALL",      "One large landmass; all players share it." },
};

static const char *const ROW_LABELS[NEWGAME_ROW_COUNT] = {
    "Nation",
    "Opponents",
    "Difficulty",
    "Map size",
    "Land",
    "Start",
};

static int wrap_index(int val, int count, int delta)
{
    int next = (val + delta) % count;
    return next < 0 ? next + count : next;
}

void newgame_defaults(NewGameConfig *cfg)
{
    cfg->nation = 0;
    cfg->opponents = NEWGAME_DEFAULT_OPPONENTS;
    cfg->difficulty = NEWGAME_DIFF_EASY;
    cfg->map_size = NEWGAME_SIZE_NORMAL;
    cfg->land = NEWGAME_LAND_NORMAL;
}

int newgame_nation_count(void)
{
    return NATION_COUNT;
}

const char *newgame_nation_name(int index)
{
    if (index <= 0 || index > NATION_COUNT) {
        return "Random";
    }
    return NATIONS[index - 1].display_name;
}

const char *newgame_nation_rule_name(int index)
{
    if (index <= 0 || index > NATION_COUNT) {
        return NULL;
    }
    return NATIONS[index - 1].rule_name;
}

bool newgame_nation_is_male(int index)
{
    if (index <= 0 || index > NATION_COUNT) {
        return true;
    }
    return NATIONS[index - 1].is_male;
}

int newgame_find_nation(const char *rule_name)
{
    if (!rule_name) {
        return 0;
    }
    for (int i = 0; i < NATION_COUNT; i++) {
        if (strcmp(NATIONS[i].rule_name, rule_name) == 0) {
            return i + 1;
        }
    }
    return 0;
}

const char *newgame_difficulty_name(NewGameDifficulty d)
{
    if (d < 0 || d >= NEWGAME_DIFF_COUNT) {
        d = NEWGAME_DIFF_EASY;
    }
    return DIFFICULTIES[d].name;
}

const char *newgame_difficulty_cmd(NewGameDifficulty d)
{
    if (d < 0 || d >= NEWGAME_DIFF_COUNT) {
        d = NEWGAME_DIFF_EASY;
    }
    return DIFFICULTIES[d].cmd;
}

const char *newgame_map_size_name(NewGameMapSize s)
{
    if (s < 0 || s >= NEWGAME_SIZE_COUNT) {
        s = NEWGAME_SIZE_NORMAL;
    }
    return MAP_SIZES[s].name;
}

const char *newgame_land_name(NewGameLand l)
{
    if (l < 0 || l >= NEWGAME_LAND_COUNT) {
        l = NEWGAME_LAND_NORMAL;
    }
    return LANDS[l].name;
}

const char *newgame_row_label(NewGameRow row)
{
    if (row < 0 || row >= NEWGAME_ROW_COUNT) {
        return "";
    }
    return ROW_LABELS[row];
}

int newgame_landmass(NewGameLand l)
{
    if (l < 0 || l >= NEWGAME_LAND_COUNT) {
        l = NEWGAME_LAND_NORMAL;
    }
    return LANDS[l].landmass;
}

int newgame_tilesperplayer(const NewGameConfig *cfg)
{
    if (cfg->map_size < 0 || cfg->map_size >= NEWGAME_SIZE_COUNT) {
        return 0;
    }
    int base = MAP_SIZES[cfg->map_size].tpp;
    if (base == 0) {
        return 0;
    }
    int players = 1 + cfg->opponents;
    if (players < 2) players = 2;
    int land = newgame_landmass(cfg->land);
    // Keep (players * tpp * 100 / land) <= NEWGAME_MAP_AREA_CAP so 3DS memory
    // and turn time stay bounded even with 5 opponents and low landmass.
    int cap = (NEWGAME_MAP_AREA_CAP * land) / (players * 100);
    if (cap < 1) cap = 1;
    if (cap > 1000) cap = 1000;
    return base < cap ? base : cap;
}

static void approx_map_dims(const NewGameConfig *cfg, int *out_x, int *out_y)
{
    int tpp = newgame_tilesperplayer(cfg);
    double area;
    if (tpp == 0) {
        area = 3000.0; // MAP_DEFAULT_SIZE on 3DS (common/map.h)
    } else {
        int players = 1 + cfg->opponents;
        int land = newgame_landmass(cfg->land);
        area = (double)(players * tpp * 100) / (double)land;
    }
    int i_size = (int)(sqrt(area / 24.0) + 0.49);
    int x = 6 * i_size;
    int y = 4 * i_size;
    if (x < 16) x = 16;
    if (y < 16) y = 16;
    *out_x = x;
    *out_y = y;
}

void newgame_row_value(const NewGameConfig *cfg, NewGameRow row, char *buf, size_t n)
{
    switch (row) {
    case NEWGAME_ROW_NATION:
        snprintf(buf, n, "%s", newgame_nation_name(cfg->nation));
        break;
    case NEWGAME_ROW_OPPONENTS:
        snprintf(buf, n, "%d", cfg->opponents);
        break;
    case NEWGAME_ROW_DIFFICULTY:
        snprintf(buf, n, "%s", newgame_difficulty_name(cfg->difficulty));
        break;
    case NEWGAME_ROW_MAP_SIZE:
        snprintf(buf, n, "%s", newgame_map_size_name(cfg->map_size));
        break;
    case NEWGAME_ROW_LAND:
        snprintf(buf, n, "%s", newgame_land_name(cfg->land));
        break;
    case NEWGAME_ROW_START:
    default:
        if (n > 0) buf[0] = '\0';
        break;
    }
}

void newgame_row_help(const NewGameConfig *cfg, NewGameRow row, char *buf, size_t n)
{
    switch (row) {
    case NEWGAME_ROW_NATION:
        if (cfg->nation <= 0) {
            snprintf(buf, n, "Random nation. Tap row to browse all %d.", NATION_COUNT);
        } else {
            snprintf(buf, n, "Selected: %s. Tap row to change.", newgame_nation_name(cfg->nation));
        }
        break;
    case NEWGAME_ROW_OPPONENTS:
        snprintf(buf, n, "%d AI opponent%s (%d players total).",
                 cfg->opponents, cfg->opponents == 1 ? "" : "s", cfg->opponents + 1);
        break;
    case NEWGAME_ROW_DIFFICULTY:
        snprintf(buf, n, "%s", DIFFICULTIES[cfg->difficulty].help);
        break;
    case NEWGAME_ROW_MAP_SIZE: {
        int x, y;
        approx_map_dims(cfg, &x, &y);
        snprintf(buf, n, "%s (%dx%d = %d tiles)",
                 MAP_SIZES[cfg->map_size].help, x, y, x * y);
        break;
    }
    case NEWGAME_ROW_LAND:
        snprintf(buf, n, "%s", LANDS[cfg->land].help);
        break;
    case NEWGAME_ROW_START:
    default:
        snprintf(buf, n, "Press A or tap Start to generate the world.");
        break;
    }
}

void newgame_step_row(NewGameConfig *cfg, NewGameRow row, int delta)
{
    switch (row) {
    case NEWGAME_ROW_NATION:
        cfg->nation = wrap_index(cfg->nation, NATION_COUNT + 1, delta);
        break;
    case NEWGAME_ROW_OPPONENTS: {
        int span = NEWGAME_MAX_OPPONENTS - NEWGAME_MIN_OPPONENTS + 1;
        cfg->opponents = NEWGAME_MIN_OPPONENTS
                         + wrap_index(cfg->opponents - NEWGAME_MIN_OPPONENTS, span, delta);
        break;
    }
    case NEWGAME_ROW_DIFFICULTY:
        cfg->difficulty = (NewGameDifficulty)wrap_index(cfg->difficulty, NEWGAME_DIFF_COUNT, delta);
        break;
    case NEWGAME_ROW_MAP_SIZE:
        cfg->map_size = (NewGameMapSize)wrap_index(cfg->map_size, NEWGAME_SIZE_COUNT, delta);
        break;
    case NEWGAME_ROW_LAND:
        cfg->land = (NewGameLand)wrap_index(cfg->land, NEWGAME_LAND_COUNT, delta);
        break;
    case NEWGAME_ROW_START:
    default:
        break;
    }
}

static bool line_is(const char *line, const char *target)
{
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        len--;
    }
    return strlen(target) == len && strncmp(line, target, len) == 0;
}

static bool line_starts_with(const char *line, const char *prefix)
{
    return strncmp(line, prefix, strlen(prefix)) == 0;
}

bool newgame_write_script(const NewGameConfig *cfg, const char *base_path, const char *out_path)
{
    if (!cfg || !base_path || !out_path) {
        return false;
    }
    FILE *in = fopen(base_path, "r");
    if (!in) {
        return false;
    }
    FILE *out = fopen(out_path, "w");
    if (!out) {
        fclose(in);
        return false;
    }

    bool saw_create = false;
    bool saw_aifill = false;
    bool saw_start = false;
    bool ok = true;
    char line[512];

    while (ok && fgets(line, sizeof(line), in)) {
        if (line_is(line, "start")) {
            saw_start = true;
            // After aitoggle Human, so only AI players and game.info.skill_level change.
            if (cfg->difficulty != NEWGAME_DIFF_EASY) {
                ok = ok && fprintf(out, "%s\n", newgame_difficulty_cmd(cfg->difficulty)) > 0;
            }
            if (cfg->land != NEWGAME_LAND_NORMAL) {
                const LandInfo *l = &LANDS[cfg->land];
                ok = ok && fprintf(out, "set generator %s\nset landmass %d\nset startpos %s\n",
                                   l->generator, l->landmass, l->startpos) > 0;
            }
            int tpp = newgame_tilesperplayer(cfg);
            if (tpp > 0) {
                ok = ok && fprintf(out, "set mapsize PLAYER\nset tilesperplayer %d\n", tpp) > 0;
            }
            ok = ok && fputs(line, out) != EOF;
            continue;
        }
        if (line_starts_with(line, "set aifill ")) {
            saw_aifill = true;
            if (cfg->opponents != NEWGAME_DEFAULT_OPPONENTS) {
                ok = ok && fprintf(out, "set aifill %d\n", 1 + cfg->opponents) > 0;
            } else {
                ok = ok && fputs(line, out) != EOF;
            }
            continue;
        }
        ok = ok && fputs(line, out) != EOF;
        if (line_is(line, "create Human")) {
            saw_create = true;
            const char *rule = newgame_nation_rule_name(cfg->nation);
            if (rule) {
                ok = ok && fprintf(out, "playernation Human \"%s\" %d\n",
                                   rule, newgame_nation_is_male(cfg->nation) ? 1 : 0) > 0;
            }
        }
    }

    ok = ok && !ferror(in) && !ferror(out) && saw_create && saw_aifill && saw_start;
    fclose(in);
    if (fclose(out) != 0) {
        ok = false;
    }
    if (!ok) {
        unlink(out_path);
    }
    return ok;
}
