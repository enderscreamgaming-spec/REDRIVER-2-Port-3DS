#pragma once
#include <stdint.h>
#include <string.h>

struct R2FrameStats
{
    unsigned frames, intervals, over35, over50, paused, controlled;
    unsigned missedPresents, droppedVertices;
    uint64_t intervalUs, workUs;
    uint32_t maxIntervalUs, maxWorkUs, histogram[201];
    unsigned windowFrames;
    uint64_t windowUs;
    double minWindowFps;
    int minDistance, maxDistance, maxTraffic, maxCops;
    void Reset()
    {
        memset(this, 0, sizeof(*this));
        minDistance = 100000;
        minWindowFps = 100000.0;
    }
    void Add(uint32_t interval, uint32_t work, int detail, bool isPaused,
             bool hasControl, int traffic, int cops)
    {
        frames++;
        workUs += work;
        if (work > maxWorkUs) maxWorkUs = work;
        if (isPaused) paused++;
        if (hasControl) controlled++;
        if (detail < minDistance) minDistance = detail;
        if (detail > maxDistance) maxDistance = detail;
        if (traffic > maxTraffic) maxTraffic = traffic;
        if (cops > maxCops) maxCops = cops;
        if (!interval) return;
        intervals++;
        intervalUs += interval;
        if (interval > maxIntervalUs) maxIntervalUs = interval;
        over35 += interval > 35000;
        over50 += interval > 50000;
        const unsigned bin = (interval + 999) / 1000;
        histogram[bin > 200 ? 200 : bin]++;
        windowUs += interval;
        windowFrames++;
        if (windowUs >= 1000000)
        {
            const double fps = windowFrames * 1000000.0 / windowUs;
            if (fps < minWindowFps) minWindowFps = fps;
            windowUs = windowFrames = 0;
        }
    }
    double Fps() const { return intervalUs ? intervals * 1000000.0 / intervalUs : 0; }
    unsigned Percentile(unsigned percent) const
    {
        const unsigned target = (intervals * percent + 99) / 100;
        if (!target) return 0;
        unsigned cumulative = 0;
        for (unsigned i = 0; i <= 200; i++)
            if ((cumulative += histogram[i]) >= target) return i;
        return 200;
    }
};
