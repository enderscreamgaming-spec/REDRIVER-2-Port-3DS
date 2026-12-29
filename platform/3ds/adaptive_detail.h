#pragma once
#include <stdint.h>

// Number of cells visited by DrawMapPSX, not a radius in metres.
class R2AdaptiveDetail
{
    int minimum, maximum, distance;
    uint32_t averageUs;
    unsigned warmup, cooldown, quiet, slow;
public:
    R2AdaptiveDetail(int low, int high, int initial)
        : minimum(low > 0 ? low : 1), maximum(high >= minimum ? high : minimum),
          distance(initial < minimum ? minimum : (initial > maximum ? maximum : initial)), averageUs(0),
          warmup(20), cooldown(0), quiet(0), slow(0) {}
    int Distance() const { return distance; }
    int Observe(uint32_t workUs, bool paused, bool dropped)
    {
        if (paused) return distance;
        averageUs = averageUs ? (averageUs * 7 + workUs) / 8 : workUs;
        if (warmup) { --warmup; return distance; }
        if (cooldown) --cooldown;
        slow = averageUs > 27000 ? slow + 1 : 0;
        if (dropped || workUs > 40000 || slow >= 3)
        {
            const int reduction = workUs > 40000 || dropped ? distance / 4 : 8;
            distance -= reduction > 4 ? reduction : 4;
            if (distance < minimum) distance = minimum;
            cooldown = 60;
            quiet = slow = 0;
        }
        else if (!cooldown && averageUs < 21000 && workUs < 27000)
        {
            if (++quiet >= 90)
            {
                distance += 4;
                if (distance > maximum) distance = maximum;
                quiet = 0;
            }
        }
        else quiet = 0;
        return distance;
    }
};
