#include "performance.h"

#include <stdio.h>

volatile u64 g_perfStartCycles[PERF_COUNT] = {0};
volatile u64 g_perfAccumCycles[PERF_COUNT] = {0};
volatile u64 g_perfFrameCycles[PERF_COUNT] = {0};
volatile u32 g_perfSampleCount = 0;
u32 g_perfWriteIndex = 0;
volatile u64 g_perfSamples[MAX_PERF_SAMPLES][PERF_COUNT] = {{0}};

static const char* g_perfCatNames[PERF_COUNT] = {
    "Render",
    "GameLogic",
    "Spooling",
    "TotalFrame"
};

void PerfLogStats(void)
{
    if (g_perfSampleCount == 0)
        return;

    u32 count = g_perfSampleCount < MAX_PERF_SAMPLES ? g_perfSampleCount : MAX_PERF_SAMPLES;

    printf("\n=== Performance Stats (last %u frames) ===\n", count);
    for (int i = 0; i < PERF_COUNT; i++)
    {
        u64 avgCycles = PerfGetAvgCycles((PerfCategory)i);
        u64 avgUs = PerfCyclesToUs(avgCycles);
        printf("  %s: %llu cycles avg (%.2f ms / %.0f us)\n",
               g_perfCatNames[i], avgCycles, (double)avgUs / 1000.0, (double)avgUs);
    }

    // Calculate percentages of total frame
    u64 totalAvg = PerfGetAvgCycles(PERF_TOTAL_FRAME);
    if (totalAvg > 0)
    {
        printf("  Breakdown:\n");
        for (int i = 0; i < PERF_COUNT - 1; i++)
        {
            u64 catAvg = PerfGetAvgCycles((PerfCategory)i);
            double pct = (double)catAvg * 100.0 / (double)totalAvg;
            printf("    %s: %.1f%%\n", g_perfCatNames[i], pct);
        }
    }
    printf("=========================================\n\n");
}
