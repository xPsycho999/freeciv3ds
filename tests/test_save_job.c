// Tests save_job.c without a 3DS: a "thread" here runs when somebody waits for
// it, so a function that does the work itself instead shows up.

#include <stdio.h>
#include <string.h>

#include <3ds.h>

#include "game_loop.h"
#include "save_job.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

static ThreadFunc s_entry; // the thread that hasn't run yet
static bool s_no_threads;
static char s_log[256];

Thread threadCreate(ThreadFunc entry, void *arg, size_t stack, int prio, int core, bool detached)
{
    if (s_no_threads) return NULL;
    CHECK(s_entry == NULL, "a second job while the first one runs");
    s_entry = entry;
    return (Thread)&s_entry;
}
void LightEvent_Init(LightEvent *e, int reset) { *e = 0; }
void LightEvent_Signal(LightEvent *e) { *e = 1; }
void LightEvent_Clear(LightEvent *e) { *e = 0; }
void LightEvent_Wait(LightEvent *e)
{
    if (!*e && s_entry) {
        ThreadFunc entry = s_entry;
        s_entry = NULL;
        entry(NULL);
    }
    CHECK(*e, "waits for ever");
}
Result svcGetThreadPriority(s32 *out, Handle h) { *out = 0x30; return 0; }
u64 svcGetSystemTick(void) { static u64 t; return t += 268000; }

static void write_save(void *arg)
{
    CHECK(save_job_is_here(), "the job doesn't know that it is the job");
    strcat(s_log, "write ");
    strcat(s_log, arg);
    strcat(s_log, ", ");
}
int saves_after_autosave(const char *name)
{
    strcat(s_log, "clean ");
    strcat(s_log, name);
    strcat(s_log, ", ");
    return 1;
}

static void fail_save(void *arg) { save_job_set_failed(); }

int main(void)
{
    save_job_init();
    save_job_wait(); // nothing runs yet
    CHECK(save_job_take_ms() == 0.0f, "a time without a job");

    char name[] = "auto-1";
    save_job_start(write_save, "A", name);
    CHECK(!s_log[0], "the turn waits for the save: %s", s_log);
    name[5] = 'x'; // the engine's buffer is gone by then
    save_job_wait();
    CHECK(!strcmp(s_log, "write A, clean auto-1, "), "the job did: %s", s_log);
    CHECK(save_job_take_ms() > 0.0f && save_job_take_ms() == 0.0f, "the time isn't given once");
    CHECK(!save_job_is_here(), "the engine thinks that it is the job");
    save_job_wait();

    // Two turns in a row: the second waits for the first, and none is lost.
    s_log[0] = '\0';
    save_job_start(write_save, "B", "auto-2");
    save_job_start(write_save, "C", "auto-3");
    CHECK(!strcmp(s_log, "write B, clean auto-2, "), "before the second save: %s", s_log);
    save_job_wait();
    CHECK(!strcmp(s_log, "write B, clean auto-2, write C, clean auto-3, "), "after both: %s", s_log);

    // Without memory for a thread the turn waits, but the save is there.
    s_log[0] = '\0';
    s_no_threads = true;
    save_job_start(write_save, "D", "auto-4");
    CHECK(!strcmp(s_log, "write D, clean auto-4, "), "without a thread: %s", s_log);
    save_job_wait();

    // A job that fails says so once.
    CHECK(!save_job_take_failed(), "a failure without one");
    s_no_threads = false;
    save_job_start(fail_save, NULL, "auto-5");
    save_job_wait();
    CHECK(save_job_take_failed() && !save_job_take_failed(), "the failure isn't given once");

    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}
