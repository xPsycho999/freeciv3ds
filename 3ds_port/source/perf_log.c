#include "perf_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define GAP_MS       1000.0f // longer is HOME or sleep, not a frame
#define SLOW_MS      20.0f   // missed the 60 frames a second
#define SHORT_MS     100.0f  // a step nobody notices
#define FEW_FRAMES   30      // too few for an average
#define TEXT_MAX     8192
#define LINE_MAX_LEN 200

typedef struct {
    unsigned frames, slow;
    float total; // of all frames, also the one that contains the write to the SD card
    float wall, wall_max, cpu, cpu_max, gpu, gpu_max;
} Times;

static Times s_times[PERF_KINDS];
static double s_now;  // ms since perf_start(), without the gaps
static char s_path[128];
static char s_text[TEXT_MAX];
static int s_len;
static bool s_after_save; // the next frame contains the write to the SD card

void perf_start(const char *dir)
{
    char old[sizeof(s_path)];
    snprintf(s_path, sizeof(s_path), "%s/perf.log", dir);
    snprintf(old, sizeof(old), "%s/perf-old.log", dir);
    remove(old);
    rename(s_path, old);
    memset(s_times, 0, sizeof(s_times));
    s_now = 0;
    s_len = 0;
    s_after_save = false;
}

void perf_printf(const char *fmt, ...)
{
    if (s_len > TEXT_MAX - LINE_MAX_LEN) {
        return; // full, because the file can't be written
    }
    int n = snprintf(s_text + s_len, LINE_MAX_LEN, "[%7.1f s] ", s_now / 1000.0);
    va_list args;
    va_start(args, fmt);
    int m = vsnprintf(s_text + s_len + n, LINE_MAX_LEN - n - 1, fmt, args);
    va_end(args);
    s_len += n + (m < LINE_MAX_LEN - n - 1 ? m : LINE_MAX_LEN - n - 2);
    s_text[s_len++] = '\n';
}

void perf_frame(PerfKind kind, float wall, float cpu, float gpu)
{
    if (wall > GAP_MS) {
        perf_printf("no frame for %.1f s (HOME, sleep, or the app hung)", wall / 1000.0f);
        return;
    }
    s_now += wall;
    Times *t = &s_times[kind];
    t->total += wall;
    if (s_after_save) {
        s_after_save = false;
        return;
    }
    t->frames++;
    t->wall += wall;
    t->cpu += cpu;
    t->gpu += gpu;
    if (wall > SLOW_MS) t->slow++;
    if (wall > t->wall_max) t->wall_max = wall;
    if (cpu > t->cpu_max) t->cpu_max = cpu;
    if (gpu > t->gpu_max) t->gpu_max = gpu;
}

static void print_times(const char *name, Times *t)
{
    perf_printf("  %s: %u frames, %.1f a second, %u slow, longest %.0f ms, CPU %.1f (max %.1f) ms, GPU %.1f (max %.1f) ms",
                name, t->frames, t->frames * 1000.0f / t->wall, t->slow, t->wall_max,
                t->cpu / t->frames, t->cpu_max, t->gpu / t->frames, t->gpu_max);
}

void perf_step(const char *what, float save_ms)
{
    Times *t = &s_times[PERF_BUSY];
    if (t->total >= SHORT_MS && t->frames > 0) {
        if (save_ms > 0.0f) {
            perf_printf("%s: %.0f ms, %.0f of it for the save", what, t->total, save_ms);
        } else {
            perf_printf("%s: %.0f ms", what, t->total);
        }
        print_times("meanwhile", t);
    }
    memset(t, 0, sizeof(*t));
}

void perf_summary(void)
{
    static const char *const NAMES[PERF_BUSY] = { "menu", "map", "panels" };
    for (int i = 0; i < PERF_BUSY; i++) {
        if (s_times[i].frames >= FEW_FRAMES) {
            print_times(NAMES[i], &s_times[i]);
            memset(&s_times[i], 0, sizeof(s_times[i]));
        }
    }
}

void perf_save(void)
{
    if (s_len == 0) {
        return;
    }
    FILE *f = fopen(s_path, "ab");
    if (!f) {
        return;
    }
    fwrite(s_text, 1, s_len, f);
    fclose(f);
    s_len = 0;
    s_after_save = true;
}
