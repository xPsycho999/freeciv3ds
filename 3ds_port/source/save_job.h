#ifndef SAVE_JOB_H
#define SAVE_JOB_H

#include <stdbool.h>

// Writes the autosave of a turn on a thread of its own, and then deletes old ones.
// The engine only collects the data, into a copy that belongs to the job, and plays
// on. On the console a turn was 30 % shorter without the rest.
//
// Everything else that reads or writes the folder of the saves must call
// save_job_wait() first. So must HOME: the system must not stop the app in the
// middle of a file.

// Once, on the main thread, before the engine starts.
void save_job_init(void);

// Server thread. Runs write(arg), and cleans up after the save `name`. Waits only
// if the last job still runs.
void save_job_start(void (*write)(void *arg), void *arg, const char *name);

// Returns when nothing is being written. Any thread but the job.
void save_job_wait(void);

// True inside the job.
bool save_job_is_here(void);

// The job calls it if the save could not be written.
void save_job_set_failed(void);

// True once after a job that failed. Any thread.
bool save_job_take_failed(void);

// How long the last job took in ms, once, or 0. Any thread.
float save_job_take_ms(void);

#endif // SAVE_JOB_H
