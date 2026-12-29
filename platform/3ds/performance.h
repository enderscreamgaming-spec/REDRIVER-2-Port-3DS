#ifndef PERFORMANCE_H
#define PERFORMANCE_H

// NOTE: do NOT include <3ds.h> here — libctru service headers use identifiers
// (e.g. `inval`) that collide with macros in the PSX headers (r3000.h).
#include <3ds/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#include <3ds/svc.h>
#include <3ds/os.h>

// Performance counter categories
typedef enum PerfCategory
{
    PERF_RENDER = 0,
    PERF_GAME_LOGIC = 1,
    PERF_SPOOLING = 2,
    PERF_TOTAL_FRAME = 3,
    PERF_COUNT
} PerfCategory;

#if REDRIVER2_3DS_DIAGNOSTICS || REDRIVER2_3DS_BENCHMARK
#define R2_PERF_ENABLED 1
#else
#define R2_PERF_ENABLED 0
#endif

#define MAX_PERF_SAMPLES 60

extern volatile u64 g_perfStartCycles[PERF_COUNT];
extern volatile u64 g_perfAccumCycles[PERF_COUNT];
extern volatile u64 g_perfFrameCycles[PERF_COUNT];
extern volatile u32 g_perfSampleCount;
extern u32 g_perfWriteIndex;
extern volatile u64 g_perfSamples[MAX_PERF_SAMPLES][PERF_COUNT];

// Initialize performance system
static inline void PerfInit(void)
{
#if R2_PERF_ENABLED
    for (int i = 0; i < PERF_COUNT; i++)
    {
        g_perfStartCycles[i] = 0;
        g_perfAccumCycles[i] = 0;
        g_perfFrameCycles[i] = 0;
    }
    g_perfSampleCount = 0;
    g_perfWriteIndex = 0;
#endif
}

// Start timing a category
static inline void PerfBegin(PerfCategory cat)
{
#if R2_PERF_ENABLED
    g_perfStartCycles[cat] = svcGetSystemTick();
#else
    (void)cat;
#endif
}

// End timing a category
static inline void PerfEnd(PerfCategory cat)
{
#if R2_PERF_ENABLED
    u64 end = svcGetSystemTick();
    if (g_perfStartCycles[cat])
        g_perfAccumCycles[cat] += end - g_perfStartCycles[cat];
    g_perfStartCycles[cat] = 0;
#else
    (void)cat;
#endif
}

// Call at end of frame to store accumulated times
static inline void PerfEndFrame(void)
{
#if R2_PERF_ENABLED
    for (int i = 0; i < PERF_COUNT; i++)
    {
        g_perfSamples[g_perfWriteIndex][i] = g_perfAccumCycles[i];
        g_perfFrameCycles[i] = g_perfAccumCycles[i];
        g_perfAccumCycles[i] = 0;
    }
    g_perfWriteIndex = (g_perfWriteIndex + 1) % MAX_PERF_SAMPLES;
    if (g_perfSampleCount < MAX_PERF_SAMPLES)
        g_perfSampleCount++;
#endif
}

// Get average cycles for a category over recent frames
static inline u64 PerfGetAvgCycles(PerfCategory cat)
{
    if (g_perfSampleCount == 0)
        return 0;

    u32 count = g_perfSampleCount < MAX_PERF_SAMPLES ? g_perfSampleCount : MAX_PERF_SAMPLES;
    u64 sum = 0;
    for (u32 i = 0; i < count; i++)
    {
        sum += g_perfSamples[i][cat];
    }
    return sum / count;
}

// Get cycles for last frame
static inline u64 PerfGetLastFrameCycles(PerfCategory cat)
{
    return g_perfFrameCycles[cat];
}

// Convert cycles to microseconds (ARM11 @ 268MHz)
static inline u64 PerfCyclesToUs(u64 cycles)
{
    return (cycles * 1000000ULL) / SYSCLOCK_ARM11;
}

// Convert cycles to milliseconds
static inline u64 PerfCyclesToMs(u64 cycles)
{
    return (cycles * 1000ULL) / SYSCLOCK_ARM11;
}

// Log performance stats
extern void PerfLogStats(void);

#ifdef __cplusplus
}
#endif

#endif // PERFORMANCE_H
