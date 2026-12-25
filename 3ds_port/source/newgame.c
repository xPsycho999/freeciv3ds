#include "newgame.h"

#include "nations.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define MAP_SIZE_DEFAULT 3 // MAP_DEFAULT_SIZE of the 3DS build, common/map.h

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
    const char *help;
} MapSizeInfo;

static const MapSizeInfo MAP_SIZES[NEWGAME_SIZE_COUNT] = {
    { "Small",  "Short ways and fast turns." },
    { "Normal", "The usual size." },
    { "Large",  "More room to grow. Slower turns." },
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
    { "Islands",    "ISLAND",  25, "SINGLE",   "An island for each player. Best on a Normal or Large map." },
    { "Continents", "FRACTAL", 30, "VARIABLE", "Several continents; players spread by size." },
    { "Pangaea",    "FRACTAL", 45, "ALL",      "One large landmass; all players share it." },
};

static const char *const ROW_LABELS[NEWGAME_ROW_COUNT] = {
    "Players",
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
    cfg->humans = 1;
    memset(cfg->nation, 0, sizeof(cfg->nation));
    memset(cfg->name, 0, sizeof(cfg->name));
    cfg->opponents = NEWGAME_DEFAULT_OPPONENTS;
    cfg->difficulty = NEWGAME_DIFF_EASY;
    cfg->map_size = NEWGAME_SIZE_NORMAL;
    cfg->land = NEWGAME_LAND_NORMAL;
}

int newgame_min_opponents(const NewGameConfig *cfg)
{
    return cfg->humans > 1 ? 0 : 1;
}

int newgame_max_opponents(const NewGameConfig *cfg)
{
    return NEWGAME_MAX_PLAYERS - cfg->humans;
}

int newgame_nation_taken_by(const NewGameConfig *cfg, int who, int nation)
{
    for (int i = 0; nation > 0 && i < who; i++) {
        if (cfg->nation[i] == nation) {
            return i;
        }
    }
    return -1;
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

int newgame_map_size(const NewGameConfig *cfg)
{
    switch (cfg->map_size) {
    case NEWGAME_SIZE_SMALL:
        return cfg->humans + cfg->opponents <= 3 ? 1 : 2; // room for a few cities each
    case NEWGAME_SIZE_LARGE:
        return 5; // the limit for the memory and the turn time of the console
    default:
        return MAP_SIZE_DEFAULT;
    }
}

void newgame_row_value(const NewGameConfig *cfg, NewGameRow row, char *buf, size_t n)
{
    switch (row) {
    case NEWGAME_ROW_HUMANS:
        snprintf(buf, n, cfg->humans == 1 ? "1" : "%d, one console", cfg->humans);
        break;
    case NEWGAME_ROW_NATION: {
        size_t len = 0;
        if (n > 0) buf[0] = '\0';
        for (int i = 0; i < cfg->humans && len < n; i++) {
            len += snprintf(buf + len, n - len, "%s%s", i ? ", " : "",
                            newgame_nation_name(cfg->nation[i]));
        }
        break;
    }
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
    case NEWGAME_ROW_HUMANS:
        if (cfg->humans == 1) {
            snprintf(buf, n, "You alone against the AI.");
        } else {
            snprintf(buf, n, "%d people take turns and pass the console on.", cfg->humans);
        }
        break;
    case NEWGAME_ROW_NATION:
        if (cfg->humans > 1) {
            snprintf(buf, n, "Tap the row. Each person chooses in turn.");
        } else if (cfg->nation[0] <= 0) {
            snprintf(buf, n, "Random nation. Tap row to browse all %d.", NATION_COUNT);
        } else {
            snprintf(buf, n, "Selected: %s. Tap row to change.", newgame_nation_name(cfg->nation[0]));
        }
        break;
    case NEWGAME_ROW_OPPONENTS:
        snprintf(buf, n, "%d AI opponent%s (%d players total).",
                 cfg->opponents, cfg->opponents == 1 ? "" : "s", cfg->opponents + cfg->humans);
        break;
    case NEWGAME_ROW_DIFFICULTY:
        snprintf(buf, n, "%s", DIFFICULTIES[cfg->difficulty].help);
        break;
    case NEWGAME_ROW_MAP_SIZE: {
        snprintf(buf, n, "%s About %d tiles.", MAP_SIZES[cfg->map_size].help,
                 newgame_map_size(cfg) * 1000);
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
    case NEWGAME_ROW_HUMANS:
        cfg->humans = 1 + wrap_index(cfg->humans - 1, NEWGAME_MAX_HUMANS, delta);
        if (cfg->opponents < newgame_min_opponents(cfg)) cfg->opponents = newgame_min_opponents(cfg);
        if (cfg->opponents > newgame_max_opponents(cfg)) cfg->opponents = newgame_max_opponents(cfg);
        break;
    case NEWGAME_ROW_NATION: // of the first person only, the others use the list
        cfg->nation[0] = wrap_index(cfg->nation[0], NATION_COUNT + 1, delta);
        break;
    case NEWGAME_ROW_OPPONENTS: {
        int min = newgame_min_opponents(cfg);
        cfg->opponents = min + wrap_index(cfg->opponents - min,
                                          newgame_max_opponents(cfg) - min + 1, delta);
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

// The name of a person as the script can hold it: plain letters, and different from the
// others, because Freeciv finds a player by the name.
static void person_name(const NewGameConfig *cfg, int who, char *buf, size_t n)
{
    size_t len = 0;
    for (const char *c = cfg->name[who]; *c && len + 1 < n; c++) {
        bool letter = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z');
        if (letter || (len > 0 && ((*c >= '0' && *c <= '9') || *c == ' ' || *c == '-' || *c == '_'))) buf[len++] = *c;
    }
    while (len > 0 && buf[len - 1] == ' ') len--;
    buf[len] = '\0';
    bool taken = len < 2 || !strcasecmp(buf, "new") || !strcasecmp(buf, "unassigned")
                 || !strncasecmp(buf, "Player", 6);
    for (int i = 0; i < who && !taken; i++) {
        char other[24];
        person_name(cfg, i, other, sizeof(other));
        taken = !strcasecmp(buf, other);
    }
    if (taken) snprintf(buf, n, "Player %d", who + 1);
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
            if (cfg->map_size != NEWGAME_SIZE_NORMAL) {
                ok = ok && fprintf(out, "set size %d\n", newgame_map_size(cfg)) > 0;
            }
            ok = ok && fputs(line, out) != EOF;
            continue;
        }
        if (line_starts_with(line, "set aifill ")) {
            saw_aifill = true;
            if (cfg->humans + cfg->opponents != 1 + NEWGAME_DEFAULT_OPPONENTS) {
                ok = ok && fprintf(out, "set aifill %d\n", cfg->humans + cfg->opponents) > 0;
            } else {
                ok = ok && fputs(line, out) != EOF;
            }
            continue;
        }
        bool create = line_is(line, "create Human");
        saw_create = saw_create || create;
        if (create || line_is(line, "aitoggle Human")) {
            // Several people have different names in every message.
            for (int i = 0; i < cfg->humans; i++) {
                char name[24] = "Human";
                if (cfg->humans > 1) {
                    person_name(cfg, i, name, sizeof(name));
                }
                if (!create) {
                    ok = ok && fprintf(out, "aitoggle %s\n", name) > 0;
                    continue;
                }
                const char *q = cfg->humans > 1 ? "\"" : "";
                int nation = newgame_nation_taken_by(cfg, i, cfg->nation[i]) < 0 ? cfg->nation[i] : 0;
                const char *rule = newgame_nation_rule_name(nation);
                ok = ok && fprintf(out, "create %s%s%s\n", q, name, q) > 0;
                if (rule) {
                    ok = ok && fprintf(out, "playernation %s%s%s \"%s\" %d\n", q, name, q,
                                       rule, newgame_nation_is_male(nation) ? 1 : 0) > 0;
                }
            }
            continue;
        }
        ok = ok && fputs(line, out) != EOF;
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
