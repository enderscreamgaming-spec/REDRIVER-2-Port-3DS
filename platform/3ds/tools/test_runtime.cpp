#include "../frame_pacer.h"
#include "../vram_cache_state.h"
#include "../texture_coords.h"
#include "../adaptive_detail.h"
#include "../frame_stats.h"
#include <assert.h>
#include <stdio.h>

int main()
{
    R2AdaptiveDetail detail(36,96,64);
    for (int i=0;i<1000;i++) detail.Observe(10000,false,false);
    assert(detail.Distance()==96);
    for (int i=0;i<200;i++) detail.Observe(45000,false,false);
    assert(detail.Distance()==36);
    for (int i=0;i<1000;i++) detail.Observe(1000,true,false);
    assert(detail.Distance()==36); // pause never increases detail
    R2AdaptiveDetail steadyDetail(36,96,64);
    for (int i=0;i<1000;i++) steadyDetail.Observe(24000,false,false);
    assert(steadyDetail.Distance()==64); // hysteresis prevents oscillation
    R2AdaptiveDetail invalidDetail(36,20,500);
    assert(invalidDetail.Distance()==36);
    R2AdaptiveDetail dropDetail(36,96,64);
    for (int i=0;i<20;i++) dropDetail.Observe(10000,false,false);
    assert(dropDetail.Observe(10000,false,true)==48);
    R2FrameStats stats;
    stats.Reset();
    for (int i=0;i<300;i++) stats.Add(33333,10000,64,false,true,12,4);
    assert(stats.Fps()>29.99 && stats.Fps()<30.01);
    assert(stats.Percentile(99)==34 && stats.over35==0 && stats.controlled==300);
    stats.Add(70000,45000,36,false,true,14,6);
    assert(stats.over35==1 && stats.over50==1 && stats.maxIntervalUs==70000);
    assert(stats.minDistance==36 && stats.maxCops==6);
    R2VramCacheState entries[2] = {};
    int slot = R2CacheVictim(entries, 1);
    assert(slot == 0);
    entries[slot].occupied = true;
    entries[slot].key = 42;
    entries[slot].lastFrame = 1;
    // A reserved, not-yet-uploaded texture must be found by the upload path.
    assert(R2CacheFind(entries, 42) == slot);
    assert(!entries[slot].valid);
    entries[slot].valid = true;
    entries[slot].pageX0 = 64; entries[slot].pageX1 = 128;
    entries[slot].pageY0 = 0; entries[slot].pageY1 = 256;
    entries[slot].clutX0 = 512; entries[slot].clutX1 = 528;
    entries[slot].clutY0 = 300; entries[slot].clutY1 = 301;
    // Adjacent writes and other palettes must not invalidate this texture.
    entries[slot].Invalidate(128, 0, 129, 1);
    entries[slot].Invalidate(512, 301, 528, 302);
    assert(entries[slot].valid);
    // Palette updates invalidate even across frame boundaries.
    entries[slot].Invalidate(527, 300, 528, 301);
    assert(!entries[slot].valid);
    assert(R2CacheFind(entries, 42) == slot);
    entries[slot].valid = true;
    // Re-uploaded entries stay clean without a new write, across frames.
    entries[slot].lastFrame = 2;
    assert(entries[slot].valid);
    entries[slot].Invalidate(64, 255, 65, 256);
    assert(!entries[slot].valid);
    entries[1].occupied = true; entries[1].lastFrame = 2;
    assert(R2CacheVictim(entries, 2) == -1); // GPU references are pinned
    entries[0].lastFrame = 1;
    assert(R2CacheVictim(entries, 2) == 0);

    R2FramePacer pacer(30000); // 1000 ticks/frame, exact arithmetic
    assert(pacer.WaitTicks(100) == 0);
    pacer.Advance(100);
    assert(pacer.WaitTicks(400) == 700); // 30% work leaves 70% waiting
    pacer.Advance(1100);
    assert(pacer.deadline == 2100);
    assert(pacer.WaitTicks(2300) == 0); // slow work adds no forced delay
    pacer.Advance(2300);
    assert(pacer.deadline == 3100);
    pacer.Advance(100000); // suspend/loading never causes a catch-up burst
    assert(pacer.deadline == 101000);
    assert(pacer.WaitTicks(100100) == 900);

    // Simulate 10 seconds of ordinary work: 300 frame periods, no drift.
    R2FramePacer steady(30000);
    uint64_t now = 100;
    steady.Advance(now);
    for (int i = 0; i < 300; i++)
    {
        now += 300;
        now += steady.WaitTicks(now);
        steady.Advance(now);
    }
    assert(now == 300100);
    assert(R2PaddedTextureSize(1) == 8);
    assert(R2PaddedTextureSize(768) == 1024);
    assert(R2CustomTextureUV(127.5f, 255, 768) == 384.5f / 1024.0f);
    assert(R2CustomTextureUV(48.0f, 96, 96) == 48.5f / 128.0f);
    // Model PICA's row selection for every row of a PSX texture page.
    for (int row = 0; row < 256; row++)
    {
        const float v = R2TopDownTextureV((row + 0.5f) / 256.0f);
        assert(255 - (int)(v * 256.0f) == row);
    }
    const float fontV = R2TopDownTextureV(R2CustomTextureUV(127.5f, 255, 768));
    assert(1023 - (int)(fontV * 1024.0f) == 384);
    const R2FramebufferRect full = R2RotateScreenScissor(0, 0, 400, 240, 400, 240);
    assert(full.x0 == 0 && full.y0 == 0 && full.x1 == 240 && full.y1 == 400);
    const R2FramebufferRect minimap = R2RotateScreenScissor(311, 180, 395, 237, 400, 240);
    assert(minimap.x0 == 3 && minimap.y0 == 5 && minimap.x1 == 60 && minimap.y1 == 89);
    for (int y = 0; y < 240; y++)
        for (int x = 0; x < 400; x++)
        {
            const bool screenInside = x >= 311 && x < 395 && y >= 180 && y < 237;
            // From the actual tilted projection: clipX = y/120-1,
            // clipY = 1-x/200, with vertex Y = 240-screenY.
            const int fx = 239 - y, fy = 399 - x;
            const bool framebufferInside = fx >= minimap.x0 && fx < minimap.x1 &&
                fy >= minimap.y0 && fy < minimap.y1;
            assert(screenInside == framebufferInside);
        }
    // End-of-frame deadlines absorb varying workload below the frame budget.
    R2FramePacer outputPacer(30000);
    now = 100;
    outputPacer.Advance(now);
    for (int i=0;i<300;i++)
    {
        const uint64_t previous = now;
        now += 100 + (i*37)%700;
        now += outputPacer.WaitTicks(now);
        outputPacer.Advance(now);
        assert(now-previous==1000);
    }
    puts("PASS: adaptive distance, frame statistics, texture/cache/scissor correctness, variable-work pacing");
}
