#pragma once
#include <stdint.h>

struct R2VramCacheState
{
    uint64_t key;
    bool occupied; // reservation exists even before the first upload
    bool valid;    // uploaded pixels still match the VRAM mirror
    uint32_t lastFrame;
    int pageX0, pageY0, pageX1, pageY1;
    int clutX0, clutY0, clutX1, clutY1;

    static bool Overlaps(int ax0, int ay0, int ax1, int ay1,
                         int bx0, int by0, int bx1, int by1)
    {
        return ax0 < bx1 && bx0 < ax1 && ay0 < by1 && by0 < ay1;
    }

    void Invalidate(int x0, int y0, int x1, int y1)
    {
        if (occupied && valid &&
            (Overlaps(pageX0, pageY0, pageX1, pageY1, x0, y0, x1, y1) ||
             Overlaps(clutX0, clutY0, clutX1, clutY1, x0, y0, x1, y1)))
            valid = false;
    }
};

template<class Entry, unsigned N>
static int R2CacheFind(const Entry (&entries)[N], uint64_t key)
{
    for (unsigned i = 0; i < N; i++)
        if (entries[i].occupied && entries[i].key == key)
            return (int)i;
    return -1;
}

template<class Entry, unsigned N>
static int R2CacheVictim(const Entry (&entries)[N], uint32_t frame)
{
    int oldest = -1;
    for (unsigned i = 0; i < N; i++)
    {
        if (!entries[i].occupied)
            return (int)i;
        // Never overwrite texture storage referenced by this command list.
        if (entries[i].lastFrame != frame &&
            (oldest < 0 || entries[i].lastFrame < entries[oldest].lastFrame))
            oldest = (int)i;
    }
    return oldest;
}
