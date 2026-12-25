#include "engine_times.h"

#include <3ds.h>
#include <stdbool.h>
#include <stdio.h>

#include "perf_log.h"
#include "save_job.h"

#include "fc_config.h"
#include "cm.h"
#include "ioz.h"
#include "registry.h"
#include "ruleload.h"

// The time of a part is without the parts that it calls. Server thread only,
// except while it is parked.
enum {
    PART_OTHER, PART_SAVE_COLLECT, PART_SAVE_WRITE, PART_TIDY,
    PART_READ, PART_LOAD, PART_RULES, PART_WORLD,
    PART_DANGER, PART_AI_UNITS, PART_AI_CITIES, PART_AI_MILITARY,
    PART_AI_TECH, PART_AI_DATA, PART_ADV_DATA, PART_DIPLOMACY, PART_WORKERS,
    PART_CITY_TURN, PART_CITIZENS, PART_UNIT_TURN, PART_SEND,
    PARTS
};
static const char *const NAMES[PARTS] = {
    "other", "save: collect", "save: pack and write", "delete old saves",
    "read a file", "load the game", "rules", "make the world",
    "AI danger", "AI units", "AI cities", "AI military",
    "AI tech", "AI data", "advisor data", "AI diplomacy", "auto workers",
    "city turn", "arrange citizens", "unit turn", "send cities",
};
static u64 s_ticks[PARTS];
static unsigned s_calls[PARTS];
static int s_part;
static u64 s_since;

static int enter(int part)
{
    u64 now = svcGetSystemTick();
    int before = s_part;
    s_ticks[before] += now - s_since;
    s_calls[part]++;
    s_part = part;
    s_since = now;
    return before;
}

static void leave(int before)
{
    u64 now = svcGetSystemTick();
    s_ticks[s_part] += now - s_since;
    s_part = before;
    s_since = now;
}

int engine_times_enter(TimesOwn part) { return enter(PART_SAVE_COLLECT + part); }
void engine_times_leave(int before) { leave(before); }

void engine_times_log(void)
{
    // Not PART_OTHER: it also contains the time in which the engine was parked.
    char line[160];
    int len = 0;
    s_ticks[PART_OTHER] = 0;
    for (;;) {
        int top = 0;
        for (int i = 1; i < PARTS; i++) {
            if (s_ticks[i] > s_ticks[top]) top = i;
        }
        float ms = s_ticks[top] / CPU_TICKS_PER_MSEC;
        if (ms < 20.0f) {
            break;
        }
        len += snprintf(line + len, sizeof(line) - len, "%s%s %.0f (%ux)", len ? ", " : "",
                        NAMES[top], ms, s_calls[top]);
        s_ticks[top] = 0;
        if (len > 110) {
            perf_printf("  parts: %s", line);
            len = 0;
        }
    }
    if (len) {
        perf_printf("  parts: %s", line);
    }
    for (int i = 0; i < PARTS; i++) {
        s_ticks[i] = 0;
        s_calls[i] = 0;
    }
    s_since = svcGetSystemTick();
}

struct ai_type;
struct player;
struct city;
struct civ_map;
struct unit_type;
struct section_file;
struct tile;

#define TIMED(part, name, params, args) \
    void __real_##name params; \
    void __wrap_##name params; \
    void __wrap_##name params \
    { \
        int before = enter(part); \
        __real_##name args; \
        leave(before); \
    }
#define TIMED_RESULT(part, type, name, params, args) \
    type __real_##name params; \
    type __wrap_##name params; \
    type __wrap_##name params \
    { \
        int before = enter(part); \
        type result = __real_##name args; \
        leave(before); \
        return result; \
    }

TIMED_RESULT(PART_READ, struct section_file *, secfile_load, (const char *file, bool dup), (file, dup))

bool __real_secfile_save(const struct section_file *sf, const char *file, int level, enum fz_method method);
bool __wrap_secfile_save(const struct section_file *sf, const char *file, int level, enum fz_method method);
bool __wrap_secfile_save(const struct section_file *sf, const char *file, int level, enum fz_method method)
{
    if (save_job_is_here()) {
        // The parts belong to the server thread. So do the messages of the game,
        // which Freeciv writes to if this returns false.
        if (!__real_secfile_save(sf, file, level, method)) {
            printf("The autosave %s failed: %s\n", file, secfile_error());
        }
        return true;
    }
    int before = enter(PART_SAVE_WRITE);
    bool ok = __real_secfile_save(sf, file, level, method);
    leave(before);
    return ok;
}

TIMED(PART_LOAD, savegame_load, (struct section_file *sf), (sf))
TIMED_RESULT(PART_RULES, bool, load_rulesets,
             (const char *restore, const char *alt, bool compat, rs_conversion_logger logger,
              bool act, bool buffer_script, bool luadata),
             (restore, alt, compat, logger, act, buffer_script, luadata))
TIMED_RESULT(PART_WORLD, bool, map_fractal_generate, (bool autosize, struct unit_type *ut), (autosize, ut))

// Development versions of Freeciv check their own data all the time. The checks
// change nothing, and the tests on the PC run them, so the console goes without.
void __wrap_real_sanity_check(const char *file, const char *func, int line);
void __wrap_real_sanity_check(const char *file, const char *func, int line) {}
void __wrap_real_sanity_check_city(struct city *c, const char *file, const char *func, int line);
void __wrap_real_sanity_check_city(struct city *c, const char *file, const char *func, int line) {}
void __wrap_real_sanity_check_tile(struct tile *t, const char *file, const char *func, int line);
void __wrap_real_sanity_check_tile(struct tile *t, const char *file, const char *func, int line) {}

TIMED(PART_DANGER, dai_assess_danger_player,
      (struct ai_type *ait, const struct civ_map *nmap, struct player *p), (ait, nmap, p))
TIMED(PART_AI_UNITS, dai_manage_units, (struct ai_type *ait, struct player *p), (ait, p))
TIMED(PART_AI_CITIES, dai_manage_cities, (struct ai_type *ait, struct player *p), (ait, p))
TIMED(PART_AI_TECH, dai_manage_tech, (struct ai_type *ait, struct player *p), (ait, p))
TIMED(PART_AI_DATA, dai_data_phase_begin, (struct ai_type *ait, struct player *p, bool fresh), (ait, p, fresh))
TIMED(PART_DIPLOMACY, dai_diplomacy_actions, (struct ai_type *ait, struct player *p), (ait, p))
TIMED_RESULT(PART_AI_MILITARY, struct adv_choice *, military_advisor_choose_build,
             (struct ai_type *ait, const struct civ_map *nmap, struct player *p, struct city *c, void *ul_cb),
             (ait, nmap, p, c, ul_cb))
TIMED_RESULT(PART_ADV_DATA, bool, adv_data_phase_init, (struct player *p, bool fresh), (p, fresh))
TIMED(PART_WORKERS, auto_workers_player, (struct player *p), (p))
TIMED(PART_CITY_TURN, update_city_activities, (struct player *p), (p))
TIMED(PART_CITIZENS, cm_query_result,
      (struct city *c, const struct cm_parameter *param, struct cm_result *result, bool negative_ok),
      (c, param, result, negative_ok))
TIMED(PART_UNIT_TURN, update_unit_activities, (struct player *p), (p))
TIMED(PART_SEND, send_player_cities, (struct player *p), (p))
