#pragma once
#include <stdint.h>

// Monotonic deadlines, independent of CPU speed. No catch-up simulation burst
// after a loading screen, a slow frame, or a suspended application.
struct R2FramePacer
{
    uint64_t deadline;
    uint64_t period;

    explicit R2FramePacer(uint64_t ticksPerSecond)
        : deadline(0), period(ticksPerSecond / 30) {}

    uint64_t WaitTicks(uint64_t now) const
    {
        return deadline > now ? deadline - now : 0;
    }

    void Advance(uint64_t now)
    {
        if (!deadline || now >= deadline + period)
            deadline = now + period;
        else
            deadline += period;
    }
};
