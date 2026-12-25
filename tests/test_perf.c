// Checks 3ds_port/source/perf_log.c on a PC. Run it with scripts/check.sh.
#include <stdio.h>
#include <string.h>

#include "perf_log.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                   printf(__VA_ARGS__); putchar('\n'); } \
} while (0)

static char s_file[65536];
static const char *read_log(const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(s_file, 1, sizeof(s_file) - 1, f) : 0;
    if (f) fclose(f);
    s_file[n] = '\0';
    return s_file;
}
#define HAS(text) CHECK(strstr(log, text), "no \"%s\" in:\n%s", text, log)
#define HAS_NOT(text) CHECK(!strstr(log, text), "\"%s\" in:\n%s", text, log)

static void frames(PerfKind kind, int n, float wall)
{
    for (int i = 0; i < n; i++) perf_frame(kind, wall, 4.0f, 6.0f);
}

int main(int argc, char *argv[])
{
    const char *dir = argc > 1 ? argv[1] : ".";
    const char *log;

    perf_start(dir);
    frames(PERF_MAP, 99, 16.0f);
    perf_frame(PERF_MAP, 48.0f, 30.0f, 9.0f);
    frames(PERF_PANEL, 5, 16.0f); // too few to say anything
    frames(PERF_BUSY, 200, 16.0f);
    perf_step("turn 14", 420.0f);
    perf_summary();
    perf_save();
    log = read_log(dir, "perf.log");
    HAS("turn 14: 3200 ms, 420 of it for the save");
    HAS("map: 100 frames, 61.3 a second, 1 slow, longest 48 ms, CPU 4.3 (max 30.0) ms, GPU 6.0 (max 9.0) ms");
    HAS_NOT("panels");

    // A short step, like a unit's move, is not logged, and doesn't count for the next one.
    frames(PERF_BUSY, 3, 16.0f);
    perf_step("command", 0.0f);
    frames(PERF_BUSY, 10, 16.0f);
    perf_step("turn 15", 0.0f);
    perf_save();
    log = read_log(dir, "perf.log");
    HAS("turn 14"); // still there
    HAS("turn 15: 160 ms\n");
    HAS_NOT("command");

    // HOME during a turn is not a part of its time. The write to the card isn't a slow frame.
    perf_frame(PERF_BUSY, 90.0f, 80.0f, 6.0f); // after perf_save()
    frames(PERF_BUSY, 10, 16.0f);
    perf_frame(PERF_BUSY, 5300.0f, 4.0f, 6.0f);
    perf_step("turn 16", 0.0f);
    perf_save();
    log = read_log(dir, "perf.log");
    HAS("turn 16: 250 ms\n");
    HAS("no frame for 5.3 s");
    HAS("meanwhile: 10 frames, 62.5 a second, 0 slow, longest 16 ms, CPU 4.0 (max 4.0) ms");

    // Without a card the text is cut, not written past its end.
    perf_start("/nonexistent");
    for (int i = 0; i < 1000; i++) perf_printf("%0250d", i);
    perf_save();

    // The next run keeps the last log.
    perf_start(dir);
    perf_printf("second run");
    perf_save();
    log = read_log(dir, "perf.log");
    HAS("second run");
    HAS_NOT("turn 14");
    log = read_log(dir, "perf-old.log");
    HAS("turn 14");

    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
