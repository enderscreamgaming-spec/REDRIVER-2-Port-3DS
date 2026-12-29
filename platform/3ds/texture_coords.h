#pragma once

static inline int R2PaddedTextureSize(int size)
{
    int padded = 8; // PICA200's minimum texture dimension
    while (padded < size)
        padded <<= 1;
    return padded;
}

static inline float R2CustomTextureUV(float coordinate, int logicalSize, int actualSize)
{
    const int logical = logicalSize > 0 ? logicalSize : actualSize;
    return (coordinate * (float)actualSize / (float)logical + 0.5f) /
        (float)R2PaddedTextureSize(actualSize);
}

// CPU uploads store row zero first; PICA samples row height-1 at V=0.
// Apply this to V only, including the transparent padding of custom atlases.
static inline float R2TopDownTextureV(float coordinate)
{
    return 1.0f - coordinate;
}

struct R2FramebufferRect
{
    int x0, y0, x1, y1;
};

static inline R2FramebufferRect R2RotateScreenScissor(int x0, int y0, int x1, int y1, int screenWidth, int screenHeight)
{
    const R2FramebufferRect rect = { screenHeight - y1, screenWidth - x1,
        screenHeight - y0, screenWidth - x0 };
    return rect;
}
