#include "save_list.h"

#include <3ds.h>

#include "perf_log.h"
#include "render.h"
#include "save_job.h"

#define STACK_SIZE (16 * 1024)

// Written by the thread. The main thread reads them after threadJoin() only.
static SaveFile s_files[MAX_SAVE_FILES];
static int s_count;
static float s_ms;

static Thread s_thread;    // NULL: nothing is being read
static LightEvent s_done;

static void read_saves(void *arg)
{
    save_job_wait(); // it can still write the last autosave of the game before
    u64 start = svcGetSystemTick();
    s_count = get_save_files(s_files, MAX_SAVE_FILES);
    s_ms = (svcGetSystemTick() - start) / CPU_TICKS_PER_MSEC;
    LightEvent_Signal(&s_done);
}

void save_list_wait(void)
{
    if (!s_thread) {
        return;
    }
    threadJoin(s_thread, U64_MAX);
    threadFree(s_thread);
    s_thread = NULL;
    perf_printf("list of saves read in %.0f ms", s_ms);
}

void save_list_start(void)
{
    save_list_wait();
    LightEvent_Init(&s_done, RESET_STICKY);
    // Below the main thread, on the same core: it mostly waits for the SD card.
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    s_thread = threadCreate(read_saves, NULL, STACK_SIZE, priority + 1, -2, false);
    if (!s_thread) {
        read_saves(NULL);
    }
}

const SaveFile *save_list_get(int *count)
{
    *count = 0;
    if (s_thread) {
        if (!LightEvent_TryWait(&s_done)) {
            return NULL;
        }
        save_list_wait();
    }
    *count = s_count;
    return s_files;
}
