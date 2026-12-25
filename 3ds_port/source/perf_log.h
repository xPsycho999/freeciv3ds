#ifndef PERF_LOG_H
#define PERF_LOG_H

#include <stdbool.h>

// Writes how fast the game runs on the console to perf.log: how long a turn
// takes, and the time for a frame in the menu, on the map and in a panel.
// The text stays in memory until perf_save(), because the SD card is slow.
// No 3DS headers, so that the PC tests can link this. Main thread only.

typedef enum { PERF_MENU, PERF_MAP, PERF_PANEL, PERF_BUSY, PERF_KINDS } PerfKind;

// Starts a new log in `dir`. The log of the last run stays as perf-old.log.
void perf_start(const char *dir);

// One frame: the time since the one before, and the time of the CPU and the GPU
// in it, all in ms.
void perf_frame(PerfKind kind, float wall, float cpu, float gpu);

// The engine is done with `what`, which took the PERF_BUSY frames since the last
// call. save_ms is the part of it that wrote a save, or 0. Short steps are not logged.
void perf_step(const char *what, float save_ms);

// Logs the frame times since the last call.
void perf_summary(void);

void perf_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Adds the text to the file.
void perf_save(void);

#endif // PERF_LOG_H
