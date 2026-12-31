// Just enough of libctru's 3ds.h to compile game_loop.c on a PC.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t s32;
typedef int64_t s64;
typedef s32 Result;
#define R_FAILED(rc) ((rc) < 0)
static inline Result socInit(u32 *buf, u32 size) { return 0; }
static inline Result socExit(void) { return 0; }

#include <time.h>
static inline u64 osGetTime(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (u64)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// Threads: only the types. A test that uses save_job.c defines the functions.
typedef u32 Handle;
#define CUR_THREAD_HANDLE 0xFFFF8000
#define CPU_TICKS_PER_MSEC 268111.856
typedef struct Thread_tag *Thread;
typedef void (*ThreadFunc)(void *);
typedef int LightEvent;
#define RESET_ONESHOT 0
#define RESET_STICKY 1
Thread threadCreate(ThreadFunc entry, void *arg, size_t stack, int prio, int core, bool detached);
void LightEvent_Init(LightEvent *e, int reset);
void LightEvent_Signal(LightEvent *e);
void LightEvent_Clear(LightEvent *e);
void LightEvent_Wait(LightEvent *e);
int LightEvent_TryWait(LightEvent *e);
int LightEvent_WaitTimeout(LightEvent *e, s64 ns);
Result threadJoin(Thread thread, u64 ns);
Result svcGetThreadPriority(s32 *out, Handle h);
u64 svcGetSystemTick(void);

// HOME and sleep. A test that uses fc3ds_server.c defines the function.
typedef enum { APTHOOK_ONSUSPEND, APTHOOK_ONRESTORE, APTHOOK_ONSLEEP, APTHOOK_ONWAKEUP,
               APTHOOK_ONEXIT } APT_HookType;
typedef void (*aptHookFn)(APT_HookType hook, void *param);
typedef struct { aptHookFn callback; } aptHookCookie;
void aptHook(aptHookCookie *cookie, aptHookFn callback, void *param);
