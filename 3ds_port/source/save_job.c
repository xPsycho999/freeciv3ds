#include "save_job.h"

#include <3ds.h>
#include <stdio.h>

#include "game_loop.h"

// Freeciv's fz_fprintf() alone puts 64 KB on the stack.
#define STACK_SIZE (160 * 1024)

static LightEvent s_idle; // signalled: nothing is being written
static s32 s_priority = 0x31;
static __thread bool s_here;

// Set by the server thread while the job is idle, then the job's own.
static void (*s_write)(void *arg);
static void *s_arg;
static char s_name[80];
static volatile float s_ms; // written before s_idle is signalled
static volatile bool s_failed;

void save_job_init(void)
{
    LightEvent_Init(&s_idle, RESET_STICKY);
    LightEvent_Signal(&s_idle);
    // Below the main thread, which draws, and on the same core: the engine has
    // the other one.
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    s_priority = priority + 1;
}

static void run(void *unused)
{
    u64 start = svcGetSystemTick();
    s_here = true;
    s_write(s_arg);
    int deleted = saves_after_autosave(s_name);
    if (deleted > 1) {
        printf("Deleted %d old autosaves\n", deleted);
    }
    s_here = false; // without a thread this was the server thread
    s_ms = (svcGetSystemTick() - start) / CPU_TICKS_PER_MSEC;
    LightEvent_Signal(&s_idle);
}

void save_job_start(void (*write)(void *arg), void *arg, const char *name)
{
    save_job_wait();
    s_write = write;
    s_arg = arg;
    snprintf(s_name, sizeof(s_name), "%s", name);
    LightEvent_Clear(&s_idle);
    if (!threadCreate(run, NULL, STACK_SIZE, s_priority, -2, true)) {
        run(NULL);
    }
}

void save_job_wait(void)
{
    LightEvent_Wait(&s_idle);
}

bool save_job_is_here(void)
{
    return s_here;
}

void save_job_set_failed(void)
{
    s_failed = true;
}

bool save_job_take_failed(void)
{
    bool failed = s_failed;
    if (failed) {
        s_failed = false;
    }
    return failed;
}

float save_job_take_ms(void)
{
    float ms = s_ms;
    s_ms = 0.0f;
    return ms;
}
