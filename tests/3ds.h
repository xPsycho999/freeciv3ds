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
