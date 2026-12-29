#include <3ds.h>
#include <3ds/svc.h>
#include <3ds/services/apt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "PsyX/PsyX_render.h"
#include "gpu/PsyX_GPU.h"
#include "psyx_3ds_c3d.h"
#include "texture_coords.h"
#include "runtime_control.h"

extern "C" void R2_3DS_Trace(const char* fmt, ...);

extern bool g_3dsGfxReady;
extern bool g_3dsSoftwareRecovery;

#ifndef REDRIVER2_3DS_SCALE_X10
#define REDRIVER2_3DS_SCALE_X10 15
#endif

#ifndef REDRIVER2_3DS_N3DS_SCALE_X10
#define REDRIVER2_3DS_N3DS_SCALE_X10 10
#endif

#if REDRIVER2_3DS_SCALE_X10 < 10
#undef REDRIVER2_3DS_SCALE_X10
#define REDRIVER2_3DS_SCALE_X10 10
#endif
#if REDRIVER2_3DS_SCALE_X10 > 40
#undef REDRIVER2_3DS_SCALE_X10
#define REDRIVER2_3DS_SCALE_X10 40
#endif
#if REDRIVER2_3DS_N3DS_SCALE_X10 < 10
#undef REDRIVER2_3DS_N3DS_SCALE_X10
#define REDRIVER2_3DS_N3DS_SCALE_X10 10
#endif
#if REDRIVER2_3DS_N3DS_SCALE_X10 > 40
#undef REDRIVER2_3DS_N3DS_SCALE_X10
#define REDRIVER2_3DS_N3DS_SCALE_X10 40
#endif

#ifndef REDRIVER2_3DS_FLIP_Y
#define REDRIVER2_3DS_FLIP_Y 1
#endif

#ifndef REDRIVER2_3DS_FAST_BLEND
#define REDRIVER2_3DS_FAST_BLEND 0
#endif

#ifndef REDRIVER2_3DS_TEXTURE_DETAIL
#define REDRIVER2_3DS_TEXTURE_DETAIL 0
#endif

#ifndef REDRIVER2_3DS_FOG
#define REDRIVER2_3DS_FOG 1
#endif

#ifndef REDRIVER2_3DS_FOG_R
#define REDRIVER2_3DS_FOG_R 76
#endif

#ifndef REDRIVER2_3DS_FOG_G
#define REDRIVER2_3DS_FOG_G 82
#endif

#ifndef REDRIVER2_3DS_FOG_B
#define REDRIVER2_3DS_FOG_B 88
#endif

#ifndef REDRIVER2_3DS_FOG_TOP_ALPHA
#define REDRIVER2_3DS_FOG_TOP_ALPHA 78
#endif

TextureID g_whiteTexture = 1;
TextureID g_vramTexture = 2;

int g_windowWidth = 400;
int g_windowHeight = 240;
int g_dbg_wireframeMode = 0;
int g_dbg_texturelessMode = 0;
int g_cfg_pgxpTextureCorrection = 0;
int g_cfg_pgxpZBuffer = 0;
int g_cfg_bilinearFiltering = 0;

struct CpuTexture
{
    TextureID id;
    int width;
    int height;
    u_char* rgba;
    int capacity;
    int overrideWidth;
    int overrideHeight;
    int mapsReady;
    unsigned short mapU[256];
    unsigned short mapV[256];
};

static const int FB_WIDTH = 400;
static const int FB_HEIGHT = 240;
static int s_topWidth = FB_WIDTH;
static int s_topHeight = FB_HEIGHT;
static const int MAX_CPU_TEXTURES = 64;

static unsigned short s_vram[VRAM_WIDTH * VRAM_HEIGHT];
static unsigned short s_colorBuffer[FB_WIDTH * FB_HEIGHT];
static unsigned short s_overlayBuffer[FB_WIDTH * FB_HEIGHT];
static unsigned char s_overlayAlpha[FB_WIDTH * FB_HEIGHT];
static int s_overlayMinX = FB_WIDTH;
static int s_overlayMinY = FB_HEIGHT;
static int s_overlayMaxX = -1;
static int s_overlayMaxY = -1;
static int s_overlayClearMinX = FB_WIDTH;
static int s_overlayClearMinY = FB_HEIGHT;
static int s_overlayClearMaxX = -1;
static int s_overlayClearMaxY = -1;
static CpuTexture s_textures[MAX_CPU_TEXTURES];
static unsigned int s_nextTextureId = 3;
static unsigned int s_nextShaderId = 1;

static const GrVertex* s_vertices = NULL;
static int s_vertexCount = 0;
extern int gInFrontend, gMapXOffset, gMapYOffset;
static int s_bottomMap=0;
void R2SetBottomMap(int enabled) { s_bottomMap=enabled; }
static TextureID s_currentTexture = 0;
static TexFormat s_currentTexFormat = TF_16_BIT;
static BlendMode s_currentBlendMode = BM_NONE;
static RECT16 s_currentClip = { 0, 0, s_topWidth, s_topHeight };
static RECT16 s_offscreenRect = { 0, 0, s_topWidth, s_topHeight };
static RECT16 s_previousFramebuffer = { 0, 0, 0, 0 };
static int s_clipEnabled = 0;
static int s_drawOffscreen = 0;
static int s_framebufferNeedsReadback = 0;
static int s_overrideTextureWidth = 0;
static int s_overrideTextureHeight = 0;
static u8* s_topFramebuffer = NULL;
static u64 s_rasterTicks = 0;
static u64 s_presentTicks = 0;
static u64 s_readbackTicks = 0;
static u64 s_perfExtra[4] = { 0 };
static unsigned s_lastGpuItems = 0;
static unsigned s_lastGpuVertices = 0;
static unsigned s_gpuDrawCalls = 0;
static unsigned s_offscreenDrawCalls = 0;
static unsigned s_offscreenTriangles = 0;
static unsigned s_lastGpuDrawCalls = 0;
static unsigned s_lastOffscreenTriangles = 0;
static unsigned s_gpuVertexDrops = 0;
static unsigned s_lastGpuVertexDrops = 0;
static unsigned s_presentedFrameCount = 0;
static bool s_fogEnabled = true;

extern "C" void R2_3DS_SetFogEnabled(int enabled)
{
    s_fogEnabled = enabled != 0;
}
static unsigned s_sceneDropStart = 0;

// ---- Citro3D deferred display list ----------------------------------------
// When the GPU backend is active, on-screen draws are recorded as items plus
// raw GrVertex copies in an arena, then replayed through Citro3D at
// GR_EndScene. Offscreen (VRAM) rendering stays on the software rasterizer.

#define R2_MAX_C3D_ITEMS 16384

static R2C3DItem s_c3dItems[R2_MAX_C3D_ITEMS];
static int s_c3dItemCount = 0;
// Replay used to scan the entire item list once for each LCD and pass.  Build
// stable per-screen index lists once so the hot loops only visit items that
// can actually be drawn on that screen.
static u16 s_screenItems[2][R2_MAX_C3D_ITEMS];
static int s_screenItemCount[2] = { 0, 0 };

static GrVertex* s_c3dArena = NULL;
static u32 s_c3dArenaCount = 0;
static u32 s_c3dArenaCapacity = 0;

static bool s_gpuActive = false;

static int TPageX(short page);
static int TPageY(short page);
static int ClutX(short clut);
static int ClutY(short clut);

static u64 R2_PackVramKey(int format, short page, short clut)
{
    return ((u64)(format & 3) << 58) |
           ((u64)(TPageX(page) & 0x3FF) << 48) |
           ((u64)(TPageY(page) & 0x3FF) << 38) |
           ((u64)(ClutX(clut) & 0x3FF) << 28) |
           ((u64)(ClutY(clut) & 0x3FF) << 18);
}

u64 R2_3DS_NowTicks(void)
{
    return svcGetSystemTick();
}

void R2_3DS_AddPerf(int slot, u64 delta)
{
    if ((unsigned)slot < 4)
        s_perfExtra[slot] += delta;
}

static int ClampInt(int value, int lo, int hi)
{
    if (value < lo)
        return lo;
    if (value > hi)
        return hi;
    return value;
}

static unsigned char ClampByte(int value)
{
    return (unsigned char)ClampInt(value, 0, 255);
}

static bool OverlayRectValid(int minX, int minY, int maxX, int maxY)
{
    return minX <= maxX && minY <= maxY;
}

static void ResetOverlayDirty()
{
    s_overlayMinX = FB_WIDTH;
    s_overlayMinY = FB_HEIGHT;
    s_overlayMaxX = -1;
    s_overlayMaxY = -1;
}

static void MarkOverlayDirty(int x, int y)
{
    if (x < s_overlayMinX)
        s_overlayMinX = x;
    if (y < s_overlayMinY)
        s_overlayMinY = y;
    if (x > s_overlayMaxX)
        s_overlayMaxX = x;
    if (y > s_overlayMaxY)
        s_overlayMaxY = y;
}

static void ResetOverlayClearRect()
{
    s_overlayClearMinX = FB_WIDTH;
    s_overlayClearMinY = FB_HEIGHT;
    s_overlayClearMaxX = -1;
    s_overlayClearMaxY = -1;
}

static void ClearPreviousOverlay()
{
    if (!OverlayRectValid(s_overlayClearMinX, s_overlayClearMinY, s_overlayClearMaxX, s_overlayClearMaxY))
        return;

    const int width = s_overlayClearMaxX - s_overlayClearMinX + 1;
    for (int y = s_overlayClearMinY; y <= s_overlayClearMaxY; y++)
        memset(&s_overlayAlpha[y * FB_WIDTH + s_overlayClearMinX], 0, width);

    ResetOverlayClearRect();
}

static int FogAlphaForScanline(int sy)
{
#if REDRIVER2_3DS_FOG
    const int fogEnd = (s_topHeight * 3) / 4;
    if (sy >= fogEnd || fogEnd <= 0)
        return 0;

    return ((fogEnd - sy) * REDRIVER2_3DS_FOG_TOP_ALPHA) / fogEnd;
#else
    (void)sy;
    return 0;
#endif
}

static void ApplySceneFog(unsigned char* r, unsigned char* g, unsigned char* b, int alpha)
{
#if REDRIVER2_3DS_FOG
    if (alpha <= 0)
        return;

    const int invAlpha = 255 - alpha;
    *r = ClampByte((*r * invAlpha + REDRIVER2_3DS_FOG_R * alpha) / 255);
    *g = ClampByte((*g * invAlpha + REDRIVER2_3DS_FOG_G * alpha) / 255);
    *b = ClampByte((*b * invAlpha + REDRIVER2_3DS_FOG_B * alpha) / 255);
#else
    (void)r;
    (void)g;
    (void)b;
    (void)alpha;
#endif
}

// Only 32 distinct inputs are ever used: framebuffer channels are 5-bit
// values shifted left by 3, so the LUT is indexed directly by the 5-bit
// channel instead of a 256-entry table.
static void BuildFogLut(int alpha, unsigned char* lutR, unsigned char* lutG, unsigned char* lutB)
{
#if REDRIVER2_3DS_FOG
    if (alpha <= 0)
    {
        for (int i = 0; i < 32; i++)
            lutR[i] = lutG[i] = lutB[i] = (unsigned char)(i << 3);
        return;
    }

    const int invAlpha = 255 - alpha;
    for (int i = 0; i < 32; i++)
    {
        const int v = i << 3;
        lutR[i] = ClampByte((v * invAlpha + REDRIVER2_3DS_FOG_R * alpha) / 255);
        lutG[i] = ClampByte((v * invAlpha + REDRIVER2_3DS_FOG_G * alpha) / 255);
        lutB[i] = ClampByte((v * invAlpha + REDRIVER2_3DS_FOG_B * alpha) / 255);
    }
#else
    for (int i = 0; i < 32; i++)
        lutR[i] = lutG[i] = lutB[i] = (unsigned char)(i << 3);
#endif
}

static bool VramRectIsValid(int x, int y, int w, int h)
{
    return x >= 0 && y >= 0 && w >= 0 && h >= 0 && x + w <= VRAM_WIDTH && y + h <= VRAM_HEIGHT;
}

static unsigned short PackRGB555(unsigned char r, unsigned char g, unsigned char b)
{
    return (unsigned short)(((r >> 3) & 0x1F) | (((g >> 3) & 0x1F) << 5) | (((b >> 3) & 0x1F) << 10));
}

static int Clamp5(int value)
{
    return ClampInt(value, 0, 31);
}

static unsigned short EnhanceTexturePaletteColor(unsigned short color)
{
#if REDRIVER2_3DS_TEXTURE_DETAIL
    const unsigned short stp = color & 0x8000;
    if ((color & 0x7FFF) == 0)
        return color;

    int r = color & 0x1F;
    int g = (color >> 5) & 0x1F;
    int b = (color >> 10) & 0x1F;
    const int luma = (r * 77 + g * 150 + b * 29) >> 8;

    r = luma + ((r - luma) * 9) / 8;
    g = luma + ((g - luma) * 9) / 8;
    b = luma + ((b - luma) * 9) / 8;

    r = 15 + ((r - 15) * 9) / 8;
    g = 15 + ((g - 15) * 9) / 8;
    b = 15 + ((b - 15) * 9) / 8;

    r = Clamp5(r);
    g = Clamp5(g);
    b = Clamp5(b);

    return (unsigned short)(stp | r | (g << 5) | (b << 10));
#else
    return color;
#endif
}

static bool IsTexturePaletteUpload(int dstX, int dstY, int w, int h)
{
#if !REDRIVER2_3DS_TEXTURE_DETAIL
    return false;
#else
    (void)h;
    return dstX >= 960 && dstY >= 256 && w > 0 && w <= 64;
#endif
}

static void UnpackRGB555(unsigned short color, unsigned char* r, unsigned char* g, unsigned char* b)
{
    *r = (unsigned char)((color & 0x1F) << 3);
    *g = (unsigned char)(((color >> 5) & 0x1F) << 3);
    *b = (unsigned char)(((color >> 10) & 0x1F) << 3);
}

static int TPageX(short page)
{
    return (page & 0x0F) << 6;
}

static int TPageY(short page)
{
    return ((page & 0x10) << 4) | ((page & 0x800) >> 2);
}

static int ClutX(short clut)
{
    return (clut & 0x3F) << 4;
}

static int ClutY(short clut)
{
    return clut >> 6;
}

static int s_lastTextureIndex = -1;

static CpuTexture* FindTexture(TextureID id)
{
    if (s_lastTextureIndex >= 0 && s_textures[s_lastTextureIndex].id == id)
        return &s_textures[s_lastTextureIndex];

    for (int i = 0; i < MAX_CPU_TEXTURES; i++)
    {
        if (s_textures[i].id == id)
        {
            s_lastTextureIndex = i;
            return &s_textures[i];
        }
    }

    return NULL;
}

static void PrepareCustomTexture(CpuTexture* texture)
{
    if (!texture || !texture->rgba || texture->width <= 0 || texture->height <= 0)
        return;
    if (texture->mapsReady && texture->overrideWidth == s_overrideTextureWidth && texture->overrideHeight == s_overrideTextureHeight)
        return;

    texture->overrideWidth = s_overrideTextureWidth;
    texture->overrideHeight = s_overrideTextureHeight;
    for (int i = 0; i < 256; i++)
    {
        int u = i;
        int v = i;
        if (s_overrideTextureWidth > 0)
            u = (u * texture->width) / s_overrideTextureWidth;
        if (s_overrideTextureHeight > 0)
            v = (v * texture->height) / s_overrideTextureHeight;
        texture->mapU[i] = (unsigned short)ClampInt(u, 0, texture->width - 1);
        texture->mapV[i] = (unsigned short)ClampInt(v, 0, texture->height - 1);
    }
    texture->mapsReady = 1;
}

static bool SampleCustomTextureFast(const CpuTexture* texture, int u, int v, unsigned char* r, unsigned char* g, unsigned char* b, unsigned char* a)
{
    if (!texture || !texture->rgba || texture->width <= 0 || texture->height <= 0)
        return false;

    int tu;
    int tv;
    if ((unsigned)u <= 255 && (unsigned)v <= 255)
    {
        tu = texture->mapU[u];
        tv = texture->mapV[v];
    }
    else
    {
        tu = u;
        tv = v;
        if (texture->overrideWidth > 0)
            tu = (tu * texture->width) / texture->overrideWidth;
        if (texture->overrideHeight > 0)
            tv = (tv * texture->height) / texture->overrideHeight;
        tu = ClampInt(tu, 0, texture->width - 1);
        tv = ClampInt(tv, 0, texture->height - 1);
    }

    const u_char* pixel = &texture->rgba[(tv * texture->width + tu) * 4];
    if (pixel[3] == 0)
        return false;

    *r = pixel[0];
    *g = pixel[1];
    *b = pixel[2];
    if (a)
        *a = pixel[3];
    return true;
}

struct VramTexParams
{
    TexFormat format;
    int tx;
    int ty;
    int clutX;
    int clutY;
    bool boundsOk;
};

// Samples a VRAM texture texel as a packed RGB555 value.
// Returns false for the transparent PSX color word 0x0000 and, when the texture
// page/clut is not provably inside VRAM, for out-of-range coordinates.
static inline bool SampleVramColorUnchecked(const VramTexParams& params, int u, int v, unsigned short* color)
{
    const int ty = params.ty + (v & 0xFF);
    int index = -1;
    switch (params.format)
    {
    case TF_4_BIT:
    {
        const int x = params.tx + ((u & 0xFF) >> 2);
        const unsigned short packed = s_vram[ty * VRAM_WIDTH + x];
        index = (packed >> ((u & 3) * 4)) & 0x0F;
        *color = s_vram[params.clutY * VRAM_WIDTH + params.clutX + index];
        break;
    }
    case TF_8_BIT:
    {
        const int x = params.tx + ((u & 0xFF) >> 1);
        const unsigned short packed = s_vram[ty * VRAM_WIDTH + x];
        index = (u & 1) ? ((packed >> 8) & 0xFF) : (packed & 0xFF);
        *color = s_vram[params.clutY * VRAM_WIDTH + params.clutX + index];
        break;
    }
    case TF_16_BIT:
    default:
        *color = s_vram[ty * VRAM_WIDTH + params.tx + (u & 0xFF)];
        break;
    }

    return *color != 0;
}

static bool SampleVramColor(const VramTexParams& params, int u, int v, unsigned short* color)
{
    if (params.boundsOk)
        return SampleVramColorUnchecked(params, u, v, color);

    const int ty = params.ty + (v & 0xFF);
    if (!params.boundsOk && (ty < 0 || ty >= VRAM_HEIGHT))
        return false;

    int index = -1;
    int x;
    switch (params.format)
    {
    case TF_4_BIT:
    {
        x = params.tx + ((u & 0xFF) >> 2);
        if (!params.boundsOk && (x < 0 || x >= VRAM_WIDTH))
            return false;

        const unsigned short packed = s_vram[ty * VRAM_WIDTH + x];
        index = (packed >> ((u & 3) * 4)) & 0x0F;
        {
            const int cx = params.clutX + index;
            const int cy = params.clutY;
            if (!params.boundsOk && (cy < 0 || cy >= VRAM_HEIGHT || cx < 0 || cx >= VRAM_WIDTH))
                return false;

            *color = s_vram[cy * VRAM_WIDTH + cx];
        }
        break;
    }
    case TF_8_BIT:
    {
        x = params.tx + ((u & 0xFF) >> 1);
        if (!params.boundsOk && (x < 0 || x >= VRAM_WIDTH))
            return false;

        const unsigned short packed = s_vram[ty * VRAM_WIDTH + x];
        index = (u & 1) ? ((packed >> 8) & 0xFF) : (packed & 0xFF);
        {
            const int cx = params.clutX + index;
            const int cy = params.clutY;
            if (!params.boundsOk && (cy < 0 || cy >= VRAM_HEIGHT || cx < 0 || cx >= VRAM_WIDTH))
                return false;

            *color = s_vram[cy * VRAM_WIDTH + cx];
        }
        break;
    }
    case TF_16_BIT:
    default:
    {
        x = params.tx + (u & 0xFF);
        if (!params.boundsOk && (x < 0 || x >= VRAM_WIDTH))
            return false;

        *color = s_vram[ty * VRAM_WIDTH + x];
        break;
    }
    }

    return *color != 0;
}

// Fused modulate + pack: min(255,(c5*m)>>4)>>3 == min(31,(c5*m)>>7) exactly,
// so the intermediate 8-bit clamp can be skipped entirely.
static inline unsigned short PackModulate555(unsigned short texColor, int mr, int mg, int mb)
{
    const int pr = ((texColor & 0x1F) * mr) >> 7;
    const int pg = (((texColor >> 5) & 0x1F) * mg) >> 7;
    const int pb = (((texColor >> 10) & 0x1F) * mb) >> 7;
    return (unsigned short)(ClampInt(pr, 0, 31) | (ClampInt(pg, 0, 31) << 5) | (ClampInt(pb, 0, 31) << 10));
}

static void Modulate(unsigned char* r, unsigned char* g, unsigned char* b, int mr, int mg, int mb)
{
    *r = ClampByte((*r * mr) >> 7);
    *g = ClampByte((*g * mg) >> 7);
    *b = ClampByte((*b * mb) >> 7);
}

static int PsxWidth()
{
    return activeDispEnv.disp.w > 0 ? activeDispEnv.disp.w : 320;
}

static int PsxHeight()
{
    return activeDispEnv.disp.h > 0 ? activeDispEnv.disp.h : 240;
}

static int ScreenXFromPsx(int x)
{
    const int psxW = PsxWidth();
    const int scaleX = (s_topWidth << 12) / psxW;
    const int outW = (psxW * scaleX) >> 12;
    const int offsetX = (s_topWidth - outW) / 2;

    return offsetX + ((x * scaleX) >> 12);
}

static int ScreenYFromPsx(int y)
{
    const int psxH = PsxHeight();
    const int scaleY = (s_topHeight << 12) / psxH;
    const int outH = (psxH * scaleY) >> 12;
    const int offsetY = (s_topHeight - outH) / 2;

    return offsetY + ((y * scaleY) >> 12);
}

static int ScreenXFromPsxNative(int x)
{
    const int psxW = PsxWidth();
    const int scaleX = (FB_WIDTH << 12) / psxW;
    const int outW = (psxW * scaleX) >> 12;
    const int offsetX = (FB_WIDTH - outW) / 2;

    return offsetX + ((x * scaleX) >> 12);
}

static int ScreenYFromPsxNative(int y)
{
    const int psxH = PsxHeight();
    const int scaleY = (FB_HEIGHT << 12) / psxH;
    const int outH = (psxH * scaleY) >> 12;
    const int offsetY = (FB_HEIGHT - outH) / 2;

    return offsetY + ((y * scaleY) >> 12);
}

static int FramebufferOffset(int x, int y)
{
#if REDRIVER2_3DS_FLIP_Y
    y = FB_HEIGHT - 1 - y;
#endif
    return 3 * (y + x * FB_HEIGHT);
}

static void StoreFramebufferPixel(int x, int y, unsigned char r, unsigned char g, unsigned char b)
{
    const int offset = FramebufferOffset(x, y);
    s_topFramebuffer[offset + 0] = b;
    s_topFramebuffer[offset + 1] = g;
    s_topFramebuffer[offset + 2] = r;
}

static void PutTopPixel(int x, int y, unsigned char r, unsigned char g, unsigned char b)
{
    if (x < 0 || y < 0 || x >= s_topWidth || y >= s_topHeight)
        return;

    s_colorBuffer[y * s_topWidth + x] = PackRGB555(r, g, b);
}

static void PutOverlayPixel(int x, int y, unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    if (x < 0 || y < 0 || x >= FB_WIDTH || y >= FB_HEIGHT || a == 0)
        return;

    const int index = y * FB_WIDTH + x;
    const unsigned char dstA = s_overlayAlpha[index];

    if (a >= 250 || dstA == 0)
    {
        s_overlayBuffer[index] = PackRGB555(r, g, b);
        s_overlayAlpha[index] = a;
        MarkOverlayDirty(x, y);
        return;
    }

    unsigned char dstR, dstG, dstB;
    UnpackRGB555(s_overlayBuffer[index], &dstR, &dstG, &dstB);

    const int invA = 255 - a;
    const int outA = a + (dstA * invA) / 255;
    if (outA <= 0)
        return;

    const int outR = (r * a + dstR * dstA * invA / 255) / outA;
    const int outG = (g * a + dstG * dstA * invA / 255) / outA;
    const int outB = (b * a + dstB * dstA * invA / 255) / outA;

    s_overlayBuffer[index] = PackRGB555((unsigned char)outR, (unsigned char)outG, (unsigned char)outB);
    s_overlayAlpha[index] = (unsigned char)ClampInt(outA, 0, 255);
    MarkOverlayDirty(x, y);
}

static void GetTopPixel(int x, int y, unsigned char* r, unsigned char* g, unsigned char* b)
{
    if (x < 0 || y < 0 || x >= s_topWidth || y >= s_topHeight)
    {
        *r = *g = *b = 0;
        return;
    }

    UnpackRGB555(s_colorBuffer[y * s_topWidth + x], r, g, b);
}

static void PresentRenderBuffer()
{
    if (!g_3dsGfxReady)
        return;

    u16 fbWidth = 0;
    u16 fbHeight = 0;
    s_topFramebuffer = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fbWidth, &fbHeight);
    if (!s_topFramebuffer)
        return;

    const u64 presentT0 = svcGetSystemTick();

    const int blockX = s_topWidth > 0 ? FB_WIDTH / s_topWidth : 1;
    const int blockY = s_topHeight > 0 ? FB_HEIGHT / s_topHeight : 1;
    const bool useBlocks =
        blockX * s_topWidth == FB_WIDTH && blockY * s_topHeight == FB_HEIGHT;

    if (useBlocks)
    {
        // Framebuffer is column-major: +1 in x costs FB_HEIGHT*3 bytes,
        // +1 in y costs 3 bytes (direction depends on FLIP_Y).
        const int colStep = 3 * FB_HEIGHT;
#if REDRIVER2_3DS_FLIP_Y
        const int rowStep = -3;
#else
        const int rowStep = 3;
#endif

        for (int sy = 0; sy < s_topHeight; sy++)
        {
            unsigned char lutR[32], lutG[32], lutB[32];
            BuildFogLut(FogAlphaForScanline(sy), lutR, lutG, lutB);
            const int y = sy * blockY;
            const unsigned short* srcRow = &s_colorBuffer[sy * s_topWidth];

            for (int sx = 0; sx < s_topWidth; sx++)
            {
                const unsigned short color = srcRow[sx];
                const unsigned char r = lutR[(color >> 10) & 0x1F];
                const unsigned char g = lutG[(color >> 5) & 0x1F];
                const unsigned char b = lutB[color & 0x1F];

                const int x = sx * blockX;
                const int xEnd = (sx == s_topWidth - 1) ? FB_WIDTH : x + blockX;
                int off = FramebufferOffset(x, y);
                for (int xx = x; xx < xEnd; xx++, off += colStep)
                {
                    u8* p = s_topFramebuffer + off;
                    for (int yy = 0; yy < blockY; yy++, p += rowStep)
                    {
                        p[0] = b;
                        p[1] = g;
                        p[2] = r;
                    }
                }
            }
        }
    }
    else
    {
        static int xs[FB_WIDTH], xe[FB_WIDTH], ys[FB_HEIGHT], ye[FB_HEIGHT];
        for (int i = 0; i < s_topWidth; i++)
        {
            xs[i] = (i * FB_WIDTH) / s_topWidth;
            xe[i] = ((i + 1) * FB_WIDTH) / s_topWidth;
        }
        for (int i = 0; i < s_topHeight; i++)
        {
            ys[i] = (i * FB_HEIGHT) / s_topHeight;
            ye[i] = ((i + 1) * FB_HEIGHT) / s_topHeight;
        }

        for (int sy = 0; sy < s_topHeight; sy++)
        {
            unsigned char lutR[32], lutG[32], lutB[32];
            BuildFogLut(FogAlphaForScanline(sy), lutR, lutG, lutB);
            const unsigned short* srcRow = &s_colorBuffer[sy * s_topWidth];

            for (int sx = 0; sx < s_topWidth; sx++)
            {
                const unsigned short color = srcRow[sx];
                const unsigned char r = lutR[(color >> 10) & 0x1F];
                const unsigned char g = lutG[(color >> 5) & 0x1F];
                const unsigned char b = lutB[color & 0x1F];

                for (int yy = ys[sy]; yy < ye[sy]; yy++)
                {
                    for (int xx = xs[sx]; xx < xe[sx]; xx++)
                        StoreFramebufferPixel(xx, yy, r, g, b);
                }
            }
        }
    }

    if (OverlayRectValid(s_overlayMinX, s_overlayMinY, s_overlayMaxX, s_overlayMaxY))
    {
        for (int y = s_overlayMinY; y <= s_overlayMaxY; y++)
        {
            for (int x = s_overlayMinX; x <= s_overlayMaxX; x++)
            {
                const int index = y * FB_WIDTH + x;
                const unsigned char alpha = s_overlayAlpha[index];
                if (alpha == 0)
                    continue;

                unsigned char r, g, b;
                UnpackRGB555(s_overlayBuffer[index], &r, &g, &b);

                if (alpha < 255)
                {
                    const int offset = FramebufferOffset(x, y);
                    const unsigned char dstB = s_topFramebuffer[offset + 0];
                    const unsigned char dstG = s_topFramebuffer[offset + 1];
                    const unsigned char dstR = s_topFramebuffer[offset + 2];

                    r = ClampByte((r * alpha + dstR * (255 - alpha)) / 255);
                    g = ClampByte((g * alpha + dstG * (255 - alpha)) / 255);
                    b = ClampByte((b * alpha + dstB * (255 - alpha)) / 255);
                }

                StoreFramebufferPixel(x, y, r, g, b);
            }
        }
    }

    s_overlayClearMinX = s_overlayMinX;
    s_overlayClearMinY = s_overlayMinY;
    s_overlayClearMaxX = s_overlayMaxX;
    s_overlayClearMaxY = s_overlayMaxY;

    s_presentTicks += svcGetSystemTick() - presentT0;
}

static void PutVramPixel(int x, int y, unsigned char r, unsigned char g, unsigned char b)
{
    if (x < 0 || y < 0 || x >= VRAM_WIDTH || y >= VRAM_HEIGHT)
        return;

    s_vram[y * VRAM_WIDTH + x] = PackRGB555(r, g, b);
}

static void GetVramPixel(int x, int y, unsigned char* r, unsigned char* g, unsigned char* b)
{
    if (x < 0 || y < 0 || x >= VRAM_WIDTH || y >= VRAM_HEIGHT)
    {
        *r = *g = *b = 0;
        return;
    }

    UnpackRGB555(s_vram[y * VRAM_WIDTH + x], r, g, b);
}

static void ApplyBlend(unsigned char* r, unsigned char* g, unsigned char* b, unsigned char dstR, unsigned char dstG, unsigned char dstB)
{
    switch (s_currentBlendMode)
    {
    case BM_AVERAGE:
        *r = ClampByte((dstR + *r) / 2);
        *g = ClampByte((dstG + *g) / 2);
        *b = ClampByte((dstB + *b) / 2);
        break;
    case BM_ADD:
        *r = ClampByte(dstR + *r);
        *g = ClampByte(dstG + *g);
        *b = ClampByte(dstB + *b);
        break;
    case BM_SUBTRACT:
        *r = ClampByte(dstR - *r);
        *g = ClampByte(dstG - *g);
        *b = ClampByte(dstB - *b);
        break;
    case BM_ADD_QUATER_SOURCE:
        *r = ClampByte(dstR + (*r / 4));
        *g = ClampByte(dstG + (*g / 4));
        *b = ClampByte(dstB + (*b / 4));
        break;
    case BM_NONE:
    default:
        break;
    }
}

static void PutPixel(int x, int y, unsigned char r, unsigned char g, unsigned char b)
{
#if !REDRIVER2_3DS_FAST_BLEND
    if (s_currentBlendMode != BM_NONE)
    {
        unsigned char dstR, dstG, dstB;
        GetTopPixel(x, y, &dstR, &dstG, &dstB);
        ApplyBlend(&r, &g, &b, dstR, dstG, dstB);
    }
#endif

    PutTopPixel(x, y, r, g, b);
}

static void PutVramPixelBlended(int x, int y, unsigned char r, unsigned char g, unsigned char b)
{
#if !REDRIVER2_3DS_FAST_BLEND
    if (s_currentBlendMode != BM_NONE)
    {
        unsigned char dstR, dstG, dstB;
        GetVramPixel(x, y, &dstR, &dstG, &dstB);
        ApplyBlend(&r, &g, &b, dstR, dstG, dstB);
    }
#endif

    PutVramPixel(x, y, r, g, b);
}

struct ScreenMap
{
    int scaleX;
    int scaleY;
    int offsetX;
    int offsetY;
    bool identity;
};

static void BuildScreenMap(int targetWidth, int targetHeight, ScreenMap& map)
{
    const int psxW = PsxWidth();
    const int psxH = PsxHeight();
    map.scaleX = (targetWidth << 12) / psxW;
    map.scaleY = (targetHeight << 12) / psxH;
    const int outW = (psxW * map.scaleX) >> 12;
    const int outH = (psxH * map.scaleY) >> 12;
    map.offsetX = (targetWidth - outW) / 2;
    map.offsetY = (targetHeight - outH) / 2;
    map.identity = false;
}

static int MapScreenX(const ScreenMap& map, int x)
{
    return map.identity ? x : map.offsetX + ((x * map.scaleX) >> 12);
}

static int MapScreenY(const ScreenMap& map, int y)
{
    return map.identity ? y : map.offsetY + ((y * map.scaleY) >> 12);
}

struct AreaRecip
{
    // Floating-point reciprocal, computed once per triangle. The old path
    // used a 64-bit multiply for every interpolated channel of every pixel;
    // that is especially expensive on ARM and under 3DS emulators.
    float inv;
};

static inline int DivByArea(const AreaRecip& ar, int n)
{
    return (int)((float)n * ar.inv);
}

struct RasterVertex
{
    int x;
    int y;
    int u;
    int v;
    int r;
    int g;
    int b;
    short page;
    short clut;
};

struct RasterContext
{
    ScreenMap map;
    int targetWidth;
    int targetHeight;
    bool nativeOverlay;
    bool drawOffscreen;
    bool drawTextured;
    bool useVramTexture;
    bool clipEnabled;
    int clipX0;
    int clipY0;
    int clipX1;
    int clipY1;
    TexFormat texFormat;
    RECT16 offscreenRect;
    CpuTexture* customTexture;
    VramTexParams vtp;
    bool blendNone;
};

static void BuildRasterContext(RasterContext& ctx)
{
    ctx.nativeOverlay =
        !s_drawOffscreen &&
        s_currentTexFormat == TF_32_BIT_RGBA &&
        s_currentTexture != 0 &&
        !g_dbg_texturelessMode;
    ctx.drawOffscreen = s_drawOffscreen;
    ctx.targetWidth = ctx.nativeOverlay ? FB_WIDTH : (ctx.drawOffscreen ? VRAM_WIDTH : s_topWidth);
    ctx.targetHeight = ctx.nativeOverlay ? FB_HEIGHT : (ctx.drawOffscreen ? VRAM_HEIGHT : s_topHeight);

    if (ctx.drawOffscreen)
    {
        ctx.map.identity = true;
        ctx.map.scaleX = ctx.map.scaleY = ctx.map.offsetX = ctx.map.offsetY = 0;
    }
    else
    {
        // Screen dimensions change rarely: cache the last computed map to
        // avoid two integer divisions per draw split.
        static int c_targetW = -1, c_targetH = -1, c_psxW = -1, c_psxH = -1;
        static ScreenMap c_map;
        const int psxW = PsxWidth();
        const int psxH = PsxHeight();
        if (c_targetW == ctx.targetWidth && c_targetH == ctx.targetHeight &&
            c_psxW == psxW && c_psxH == psxH)
        {
            ctx.map = c_map;
        }
        else
        {
            BuildScreenMap(ctx.targetWidth, ctx.targetHeight, c_map);
            ctx.map = c_map;
            c_targetW = ctx.targetWidth;
            c_targetH = ctx.targetHeight;
            c_psxW = psxW;
            c_psxH = psxH;
        }
    }

    ctx.clipEnabled = s_clipEnabled;
    ctx.clipX0 = ctx.clipY0 = ctx.clipX1 = ctx.clipY1 = 0;
    if (ctx.clipEnabled)
    {
        if (ctx.drawOffscreen)
        {
            ctx.clipX0 = s_currentClip.x;
            ctx.clipY0 = s_currentClip.y;
            ctx.clipX1 = s_currentClip.x + s_currentClip.w;
            ctx.clipY1 = s_currentClip.y + s_currentClip.h;
        }
        else
        {
            const int baseX = s_currentClip.x - activeDispEnv.disp.x;
            const int baseY = s_currentClip.y - activeDispEnv.disp.y;
            ctx.clipX0 = MapScreenX(ctx.map, baseX);
            ctx.clipY0 = MapScreenY(ctx.map, baseY);
            ctx.clipX1 = MapScreenX(ctx.map, baseX + s_currentClip.w);
            ctx.clipY1 = MapScreenY(ctx.map, baseY + s_currentClip.h);
        }
    }

    ctx.drawTextured =
        ((s_currentTexture == g_vramTexture || (s_currentTexFormat == TF_32_BIT_RGBA && s_currentTexture != 0)) &&
        !g_dbg_texturelessMode);
    ctx.texFormat = s_currentTexFormat;
    ctx.useVramTexture = ctx.drawTextured && s_currentTexture == g_vramTexture;
    ctx.customTexture = NULL;
    if (ctx.drawTextured && !ctx.useVramTexture)
    {
        ctx.customTexture = FindTexture(s_currentTexture);
        PrepareCustomTexture(ctx.customTexture);
    }

    ctx.offscreenRect = s_offscreenRect;
    ctx.blendNone = s_currentBlendMode == BM_NONE;

    ctx.vtp.format = TF_16_BIT;
    ctx.vtp.tx = 0;
    ctx.vtp.ty = 0;
    ctx.vtp.clutX = 0;
    ctx.vtp.clutY = 0;
}

static void DrawTriangle(const GrVertex& gv0, const GrVertex& gv1, const GrVertex& gv2, const RasterContext& ctx)
{
    RasterVertex v[3];
    const GrVertex* src[3] = { &gv0, &gv1, &gv2 };

    for (int i = 0; i < 3; i++)
    {
        v[i].x = MapScreenX(ctx.map, src[i]->x);
        v[i].y = MapScreenY(ctx.map, src[i]->y);
        v[i].u = src[i]->u;
        v[i].v = src[i]->v;
        v[i].r = src[i]->r;
        v[i].g = src[i]->g;
        v[i].b = src[i]->b;
        v[i].page = src[i]->page;
        v[i].clut = src[i]->clut;
    }

    const int area0 = (v[2].x - v[0].x) * (v[1].y - v[0].y) - (v[2].y - v[0].y) * (v[1].x - v[0].x);
    if (area0 == 0)
        return;

    int minX = ClampInt(v[0].x < v[1].x ? (v[0].x < v[2].x ? v[0].x : v[2].x) : (v[1].x < v[2].x ? v[1].x : v[2].x), 0, ctx.targetWidth - 1);
    int maxX = ClampInt(v[0].x > v[1].x ? (v[0].x > v[2].x ? v[0].x : v[2].x) : (v[1].x > v[2].x ? v[1].x : v[2].x), 0, ctx.targetWidth - 1);
    int minY = ClampInt(v[0].y < v[1].y ? (v[0].y < v[2].y ? v[0].y : v[2].y) : (v[1].y < v[2].y ? v[1].y : v[2].y), 0, ctx.targetHeight - 1);
    int maxY = ClampInt(v[0].y > v[1].y ? (v[0].y > v[2].y ? v[0].y : v[2].y) : (v[1].y > v[2].y ? v[1].y : v[2].y), 0, ctx.targetHeight - 1);

    if (ctx.clipEnabled)
    {
        minX = ClampInt(minX, ctx.clipX0, ctx.clipX1);
        maxX = ClampInt(maxX, ctx.clipX0, ctx.clipX1);
        minY = ClampInt(minY, ctx.clipY0, ctx.clipY1);
        maxY = ClampInt(maxY, ctx.clipY0, ctx.clipY1);
    }

    if (minX > maxX || minY > maxY)
        return;

    const bool flip = area0 < 0;
    const int area = flip ? -area0 : area0;
    const AreaRecip ar = { 1.0f / (float)area };

    const bool flatColor =
        v[0].r == v[1].r && v[0].r == v[2].r &&
        v[0].g == v[1].g && v[0].g == v[2].g &&
        v[0].b == v[1].b && v[0].b == v[2].b;
    const unsigned char flatR = ClampByte(v[0].r);
    const unsigned char flatG = ClampByte(v[0].g);
    const unsigned char flatB = ClampByte(v[0].b);
    const unsigned short flatPacked = PackRGB555(flatR, flatG, flatB);

    const bool flatUV =
        v[0].u == v[1].u && v[0].u == v[2].u &&
        v[0].v == v[1].v && v[0].v == v[2].v;
    const int flatU = v[0].u;
    const int flatV = v[0].v;

    const bool wantPacked = ctx.blendNone && !ctx.drawOffscreen;

    // Edge functions w_i(x,y) = x*edy - y*edx + ec, evaluated incrementally.
    // w0 = Edge(v1,v2), w1 = Edge(v2,v0), w2 = Edge(v0,v1); w0+w1+w2 == area.
    int edx[3], edy[3], ec[3];
    {
        const RasterVertex* e[3][2] = { { &v[1], &v[2] }, { &v[2], &v[0] }, { &v[0], &v[1] } };
        for (int i = 0; i < 3; i++)
        {
            const int dx = e[i][1]->x - e[i][0]->x;
            const int dy = e[i][1]->y - e[i][0]->y;
            int c = e[i][0]->y * dx - e[i][0]->x * dy;
            if (flip)
            {
                edx[i] = -dx;
                edy[i] = -dy;
                ec[i] = -c;
            }
            else
            {
                edx[i] = dx;
                edy[i] = dy;
                ec[i] = c;
            }
        }
    }

    int w0row = minX * edy[0] - minY * edx[0] + ec[0];
    int w1row = minX * edy[1] - minY * edx[1] + ec[1];

    // Barycentric numerators N_c = a0*w0 + a1*w1 + a2*w2 advanced by integer
    // adds only (exact same values as the per-pixel dot products).
    // Channel order: 0=r, 1=g, 2=b, 3=u, 4=v.
    const int va[5][3] = {
        { v[0].r, v[1].r, v[2].r },
        { v[0].g, v[1].g, v[2].g },
        { v[0].b, v[1].b, v[2].b },
        { v[0].u, v[1].u, v[2].u },
        { v[0].v, v[1].v, v[2].v }
    };
    int dNdx[5], dNdy[5], nCur[5], rowFix[5];
    const int rowPix = maxX + 1 - minX;
    for (int c = 0; c < 5; c++)
    {
        dNdx[c] = edy[0] * (va[c][0] - va[c][2]) + edy[1] * (va[c][1] - va[c][2]);
        dNdy[c] = edx[0] * (va[c][2] - va[c][0]) + edx[1] * (va[c][2] - va[c][1]);
        rowFix[c] = (int)(dNdy[c] - (long long)rowPix * dNdx[c]);
    }
    {
        const int w2s = area - w0row - w1row;
        for (int c = 0; c < 5; c++)
            nCur[c] = va[c][0] * w0row + va[c][1] * w1row + va[c][2] * w2s;
    }

    // Interpolation is only needed for channels that actually vary across
    // the triangle: RGB when colors differ, UV when textured and UVs differ.
    const bool needInterp = !flatColor || (ctx.drawTextured && !flatUV);

    VramTexParams vtp;
    if (ctx.useVramTexture)
    {
        vtp.format = ctx.texFormat;
        vtp.tx = TPageX(v[0].page);
        vtp.ty = TPageY(v[0].page);
        vtp.clutX = ClutX(v[0].clut);
        vtp.clutY = ClutY(v[0].clut);

        // When the whole texture page and CLUT are provably inside VRAM the
        // per-pixel bounds checks can be skipped entirely.
        const int pageW = (ctx.texFormat == TF_4_BIT) ? 64 : (ctx.texFormat == TF_8_BIT) ? 128 : 256;
        const int clutW = (ctx.texFormat == TF_4_BIT) ? 16 : (ctx.texFormat == TF_8_BIT) ? 256 : 0;
        vtp.boundsOk =
            vtp.tx >= 0 && vtp.ty >= 0 &&
            vtp.tx + pageW <= VRAM_WIDTH && vtp.ty + 256 <= VRAM_HEIGHT &&
            (clutW == 0 ||
             (vtp.clutX >= 0 && vtp.clutY >= 0 && vtp.clutY < VRAM_HEIGHT &&
              vtp.clutX + clutW <= VRAM_WIDTH));
    }
    else
    {
        vtp.format = TF_16_BIT;
        vtp.tx = vtp.ty = vtp.clutX = vtp.clutY = 0;
        vtp.boundsOk = false;
    }

    // Fast paths for the dominant cases: VRAM-textured or flat-shaded
    // triangles written with BM_NONE to the color buffer. They skip the
    // per-pixel covered/havePacked bookkeeping and the blend/offscreen/
    // custom-texture dispatch entirely.
    const bool fastVram = ctx.drawTextured && ctx.useVramTexture && ctx.blendNone && !ctx.drawOffscreen;
    const bool fastFlat = !ctx.drawTextured && ctx.blendNone && !ctx.drawOffscreen;

    // Flat UVs interpolate to a constant texel: sample it once per triangle.
    // If that texel is transparent every covered pixel is rejected, so the
    // whole triangle can be skipped.
    unsigned short flatTexColor = 0;
    unsigned short flatTexPacked = 0;
    if (fastVram && flatUV)
    {
        if (!SampleVramColor(vtp, flatU, flatV, &flatTexColor))
            return;
        if (flatColor)
            flatTexPacked = PackModulate555(flatTexColor, flatR, flatG, flatB);
    }

    // Flat vertex color means the modulation factors are constant: replace
    // the per-pixel multiply/clamp with a 32-entry lookup per channel.
    unsigned char modLUT[3][32];
    // Only worth it when the triangle covers enough pixels to amortize the
    // 96-entry setup; tiny triangles keep the direct multiply path.
    const bool useModLUT = fastVram && flatColor && !flatUV &&
        (maxX - minX + 1) * (maxY - minY + 1) >= 48;
    if (useModLUT)
    {
        for (int i = 0; i < 32; i++)
        {
            modLUT[0][i] = (unsigned char)ClampInt((i * flatR) >> 7, 0, 31);
            modLUT[1][i] = (unsigned char)ClampInt((i * flatG) >> 7, 0, 31);
            modLUT[2][i] = (unsigned char)ClampInt((i * flatB) >> 7, 0, 31);
        }
    }

    for (int y = minY; y <= maxY; y++)
    {
        int w0 = w0row;
        int w1 = w1row;
        bool inside = false;

        for (int x = minX; x <= maxX; x++)
        {
            const int w2 = area - w0 - w1;
            if (w0 >= 0 && w1 >= 0 && w2 >= 0)
            {
                inside = true;

                if (fastVram)
                {
                    unsigned short texColor;
                    const bool ok = flatUV ||
                        SampleVramColor(vtp, DivByArea(ar, nCur[3]), DivByArea(ar, nCur[4]), &texColor);
                    if (ok)
                    {
                        unsigned short px;
                        const unsigned short tc = flatUV ? flatTexColor : texColor;
                        if (flatUV && flatColor)
                        {
                            px = flatTexPacked;
                        }
                        else if (useModLUT)
                        {
                            px = (unsigned short)(modLUT[0][tc & 31] |
                                                  (modLUT[1][(tc >> 5) & 31] << 5) |
                                                  (modLUT[2][(tc >> 10) & 31] << 10));
                        }
                        else if (flatColor)
                        {
                            px = PackModulate555(tc, flatR, flatG, flatB);
                        }
                        else
                        {
                            px = PackModulate555(tc,
                                                 DivByArea(ar, nCur[0]),
                                                 DivByArea(ar, nCur[1]),
                                                 DivByArea(ar, nCur[2]));
                        }
                        s_colorBuffer[y * s_topWidth + x] = px;
                    }
                }
                else if (fastFlat)
                {
                    if (flatColor)
                    {
                        s_colorBuffer[y * s_topWidth + x] = flatPacked;
                    }
                    else
                    {
                        s_colorBuffer[y * s_topWidth + x] = PackRGB555(
                            ClampByte(DivByArea(ar, nCur[0])),
                            ClampByte(DivByArea(ar, nCur[1])),
                            ClampByte(DivByArea(ar, nCur[2])));
                    }
                }
                else
                {
                bool covered = true;
                unsigned char outR = 0, outG = 0, outB = 0;
                unsigned short packedPx = 0;
                bool havePacked = false;

                if (ctx.drawTextured)
                {
                    const int u = flatUV ? flatU : DivByArea(ar, nCur[3]);
                    const int tv = flatUV ? flatV : DivByArea(ar, nCur[4]);
                    int r = flatR;
                    int g = flatG;
                    int b = flatB;
                    unsigned char alpha = 255;

                    if (ctx.useVramTexture)
                    {
                        unsigned short texColor = 0;
                        if (!SampleVramColor(vtp, u, tv, &texColor))
                        {
                            covered = false;
                        }
                        else
                        {
                            if (!flatColor)
                            {
                                r = DivByArea(ar, nCur[0]);
                                g = DivByArea(ar, nCur[1]);
                                b = DivByArea(ar, nCur[2]);
                            }
                            if (wantPacked)
                            {
                                packedPx = PackModulate555(texColor, r, g, b);
                                havePacked = true;
                            }
                            else
                            {
                                outR = ClampByte(((texColor & 0x1F) * r) >> 4);
                                outG = ClampByte((((texColor >> 5) & 0x1F) * g) >> 4);
                                outB = ClampByte((((texColor >> 10) & 0x1F) * b) >> 4);
                            }
                        }
                    }
                    else
                    {
                        if (!ctx.customTexture ||
                            !SampleCustomTextureFast(ctx.customTexture, u, tv, &outR, &outG, &outB, &alpha))
                        {
                            covered = false;
                        }
                        else if (ctx.nativeOverlay && alpha < 48)
                        {
                            covered = false;
                        }
                        else
                        {
                            if (!flatColor)
                            {
                                r = DivByArea(ar, nCur[0]);
                                g = DivByArea(ar, nCur[1]);
                                b = DivByArea(ar, nCur[2]);
                            }
                            Modulate(&outR, &outG, &outB, r, g, b);
                        }
                    }

                    if (covered && ctx.nativeOverlay && !ctx.useVramTexture)
                    {
                        PutOverlayPixel(x, y, outR, outG, outB, alpha < 220 ? 220 : 255);
                        covered = false;
                    }
                }
                else
                {
                    int r = flatR;
                    int g = flatG;
                    int b = flatB;
                    if (!flatColor)
                    {
                        r = DivByArea(ar, nCur[0]);
                        g = DivByArea(ar, nCur[1]);
                        b = DivByArea(ar, nCur[2]);
                    }
                    if (wantPacked && flatColor)
                    {
                        packedPx = flatPacked;
                        havePacked = true;
                    }
                    else
                    {
                        outR = ClampByte(r);
                        outG = ClampByte(g);
                        outB = ClampByte(b);
                    }
                }

                if (covered)
                {
                    if (ctx.drawOffscreen)
                    {
                        PutVramPixelBlended(ctx.offscreenRect.x + x, ctx.offscreenRect.y + y, outR, outG, outB);
                    }
                    else if (ctx.blendNone)
                    {
                        s_colorBuffer[y * s_topWidth + x] = havePacked ? packedPx : PackRGB555(outR, outG, outB);
                    }
                    else
                    {
                        PutPixel(x, y, outR, outG, outB);
                    }
                }
                }
            }
            else if (inside)
            {
                if (needInterp)
                {
                    const int rem = maxX + 1 - x;
                    for (int c = 0; c < 5; c++)
                        nCur[c] += dNdx[c] * rem;
                }
                break;
            }

            w0 += edy[0];
            w1 += edy[1];
            if (needInterp)
            {
                for (int c = 0; c < 5; c++)
                    nCur[c] += dNdx[c];
            }
        }

        w0row -= edx[0];
        w1row -= edx[1];
        if (needInterp)
        {
            for (int c = 0; c < 5; c++)
                nCur[c] += rowFix[c];
        }
    }

    if (ctx.drawOffscreen && s_gpuActive)
        R2C3D_VramInvalidateRect(ctx.offscreenRect.x + minX, ctx.offscreenRect.y + minY,
                                 maxX - minX + 1, maxY - minY + 1);
}

// ==========================================================================
// Citro3D deferred renderer
// ==========================================================================

static void R2_FillItemCommon(R2C3DItem& item, u32 vertStart, u32 vertCount)
{
    item.vertStart = vertStart;
    item.vertCount = vertCount;
    item.kind = R2_ITEM_DRAW;
    item.bottomMap=s_bottomMap;
    item.blendMode = (u8)s_currentBlendMode;
    item.clipEnabled = (u8)s_clipEnabled;
    item.clipX = s_currentClip.x;
    item.clipY = s_currentClip.y;
    item.clipW = s_currentClip.w;
    item.clipH = s_currentClip.h;
    item.overrideW = (u16)s_overrideTextureWidth;
    item.overrideH = (u16)s_overrideTextureHeight;
    item.overlay = 0;
    item.textureId = 0;
    item.vramKey = 0;
    item.texFormat = (u8)s_currentTexFormat;
}

static bool R2_CanMergeItems(const R2C3DItem& a, const R2C3DItem& b)
{
    return a.kind == R2_ITEM_DRAW && b.kind == R2_ITEM_DRAW && a.bottomMap == b.bottomMap &&
        a.vertStart + a.vertCount == b.vertStart &&
        a.textureId == b.textureId && a.vramKey == b.vramKey &&
        a.texKind == b.texKind && a.texFormat == b.texFormat &&
        a.blendMode == b.blendMode && a.clipEnabled == b.clipEnabled &&
        a.overlay == b.overlay && a.overrideW == b.overrideW &&
        a.overrideH == b.overrideH &&
        (!a.clipEnabled ||
         (a.clipX == b.clipX && a.clipY == b.clipY &&
          a.clipW == b.clipW && a.clipH == b.clipH));
}

static void R2_AppendDrawItem(u32 vertStart, u32 vertCount, u8 texKind,
                              u32 textureId, u64 vramKey, u8 overlay)
{
    if (vertCount == 0 || s_c3dItemCount >= R2_MAX_C3D_ITEMS)
        return;

    R2C3DItem item;
    memset(&item, 0, sizeof(item));
    R2_FillItemCommon(item, vertStart, vertCount);
    item.texKind = texKind;
    item.textureId = textureId;
    item.vramKey = vramKey;
    item.overlay = overlay;

    if (s_c3dItemCount > 0 && R2_CanMergeItems(s_c3dItems[s_c3dItemCount - 1], item))
    {
        s_c3dItems[s_c3dItemCount - 1].vertCount += vertCount;
        return;
    }

    s_c3dItems[s_c3dItemCount++] = item;
}

static void R2_EmitDraw(u32 arenaBase, int startVertex, int endVertex, int runStart)
{
    if (endVertex <= runStart || s_c3dItemCount >= R2_MAX_C3D_ITEMS)
        return;

    R2_AppendDrawItem(arenaBase + (u32)(runStart - startVertex),
                      (u32)(endVertex - runStart), R2_TEX_NONE, 0, 0, 0);
}

static void R2_RecordDraw(int start_vertex, int triangles)
{
    const int end = start_vertex + triangles * 3;
    if (end > s_vertexCount || end <= start_vertex)
        return;

    const bool drawTextured =
        ((s_currentTexture == g_vramTexture || (s_currentTexFormat == TF_32_BIT_RGBA && s_currentTexture != 0)) &&
        !g_dbg_texturelessMode);
    const bool useVram = drawTextured && s_currentTexture == g_vramTexture;
    const bool custom = drawTextured && !useVram;

    // A missing custom texture rejects every pixel in the software path.
    if (custom && !FindTexture(s_currentTexture))
        return;

    const u32 vertTotal = (u32)(end - start_vertex);
    if (s_c3dArenaCount + vertTotal > s_c3dArenaCapacity ||
        s_c3dItemCount >= R2_MAX_C3D_ITEMS)
        return;

    const u32 arenaBase = s_c3dArenaCount;
    memcpy(&s_c3dArena[arenaBase], &s_vertices[start_vertex], vertTotal * sizeof(GrVertex));
    s_c3dArenaCount += vertTotal;

    if (useVram)
    {
        // VRAM page/CLUT are per-triangle attributes: emit one item per run
        // of identical texture keys so each GPU draw binds a single texture.
        u64 curKey = 0;
        int runStart = start_vertex;
        bool haveRun = false;
        for (int i = start_vertex; i < end; i += 3)
        {
            const GrVertex& v0 = s_vertices[i];
            const u64 key = R2_PackVramKey(s_currentTexFormat, v0.page, v0.clut);
            if (haveRun && key != curKey)
            {
                R2_AppendDrawItem(arenaBase + (u32)(runStart - start_vertex),
                                  (u32)(i - runStart), R2_TEX_VRAM, 0, curKey, 0);
                runStart = i;
            }
            curKey = key;
            haveRun = true;
        }
        if (haveRun)
        {
            R2_AppendDrawItem(arenaBase + (u32)(runStart - start_vertex),
                              (u32)(end - runStart), R2_TEX_VRAM, 0, curKey, 0);
        }
    }
    else
    {
        R2_AppendDrawItem(arenaBase, vertTotal,
                          custom ? R2_TEX_CUSTOM : R2_TEX_NONE,
                          custom ? s_currentTexture : 0, 0, custom ? 1 : 0);
    }
}

static void R2_RecordClear(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b)
{
    if (s_c3dItemCount >= R2_MAX_C3D_ITEMS)
        return;

    // Map PSX coords to the native 400x240 target (same as ScreenXFromPsxNative).
    int sx0 = ScreenXFromPsxNative(x);
    int sy0 = ScreenYFromPsxNative(y);
    int sx1 = ScreenXFromPsxNative(x + w);
    int sy1 = ScreenYFromPsxNative(y + h);

    sx0 = ClampInt(sx0, 0, FB_WIDTH - 1);
    sy0 = ClampInt(sy0, 0, FB_HEIGHT - 1);
    sx1 = ClampInt(sx1, 0, FB_WIDTH);
    sy1 = ClampInt(sy1, 0, FB_HEIGHT);
    if (sx1 <= sx0 || sy1 <= sy0)
        return;

    R2C3DItem& item = s_c3dItems[s_c3dItemCount++];
    memset(&item, 0, sizeof(item));
    item.kind = R2_ITEM_CLEAR;
        item.bottomMap=0;
    item.clearX0 = sx0;
    item.clearY0 = sy0;
    item.clearX1 = sx1;
    item.clearY1 = sy1;
    item.clearR = r;
    item.clearG = g;
    item.clearB = b;
}

// Spread the 3 low bits of v into bits 0, 2 and 4 (within-tile Morton axis).
static inline int R2_Spread3(int v)
{
    return (v & 1) | ((v & 2) << 1) | ((v & 4) << 2);
}

// Compose one texel for the PICA200 RGBA5551 layout: R in bits 11-15,
// G in bits 6-10, B in bits 1-5, alpha in bit 0. PSX RGB555 words use
// R bits 0-4, G bits 5-9, B bits 10-14 and bit15 for opaque/STP.
static inline unsigned short R2_ComposeColor(unsigned short c, int index)
{
    // PSX transparency is the color word 0x0000, at any palette index.
    // 0x8000 is visible black, not transparent.
    (void)index;
    if (c == 0)
        return 0;
    const unsigned short r = (unsigned short)(c & 0x1F);
    const unsigned short g = (unsigned short)((c >> 5) & 0x1F);
    const unsigned short b = (unsigned short)((c >> 10) & 0x1F);
    return (unsigned short)((r << 11) | (g << 6) | (b << 1) | 1);
}

// Direct 16-bit PSX pages are common in the city scene.  Their conversion is
// independent of the texture page, so build the complete 16-bit lookup once
// and turn the per-texel bit shuffling into a single cached read.
static unsigned short s_colorLut[65536];
static bool s_colorLutReady = false;
static inline void R2_EnsureColorLut()
{
    if (s_colorLutReady) return;
    for (unsigned i = 0; i < 65536; ++i)
        s_colorLut[i] = R2_ComposeColor((unsigned short)i, -1);
    s_colorLutReady = true;
}

static inline unsigned short R2_ReadVramSource(int format, const unsigned short* page,
                                               const unsigned short* palette, int sx, int sy)
{
    const unsigned short packed = page[sy * VRAM_WIDTH +
        (format == 0 ? sx >> 2 : format == 1 ? sx >> 1 : sx)];
    if (format == 0)
        return palette[(packed >> ((sx & 3) << 2)) & 15];
    if (format == 1)
        return palette[(packed >> ((sx & 1) << 3)) & 255];
    return s_colorLut[packed];
}

static void R2_ComposeVramTexture(int format, int tx, int ty, int clutX, int clutY, unsigned short* out)
{
    const bool pageOk = tx >= 0 && ty >= 0 && ty + 256 <= VRAM_HEIGHT &&
        tx + ((format == 0) ? 64 : (format == 1) ? 128 : 256) <= VRAM_WIDTH;
    const bool clutOk = clutX >= 0 && clutY >= 0 && clutY < VRAM_HEIGHT &&
        clutX + ((format == 0) ? 16 : (format == 1) ? 256 : 0) <= VRAM_WIDTH;

    if (!pageOk || ((format == 0 || format == 1) && !clutOk))
    {
        memset(out, 0, R2C3D_VRAM_TEX_SIZE * R2C3D_VRAM_TEX_SIZE * sizeof(unsigned short));
        return;
    }

    const unsigned short* page = s_vram + ty * VRAM_WIDTH + tx;
    const unsigned short* clut = (format == 0 || format == 1) ?
        s_vram + clutY * VRAM_WIDTH + clutX : NULL;
    // Convert each palette entry once, instead of once for each texel.
    unsigned short palette[256];
    if (clut)
        for (int i = 0, n = format == 0 ? 16 : 256; i < n; i++)
            palette[i] = R2_ComposeColor(clut[i], i);

    // PICA200 textures are stored in 8x8 Morton tiles. Downsample the PSX
    // 256x256 source page by two while writing a 128x128 GPU texture.
    static unsigned short xoff[R2C3D_VRAM_TEX_SIZE];
    static bool xoffInit = false;
    if (!xoffInit)
    {
        for (int x = 0; x < R2C3D_VRAM_TEX_SIZE; x++)
            xoff[x] = (unsigned short)(((x >> 3) << 6) | R2_Spread3(x & 7));
        xoffInit = true;
    }

    if (format == 2)
        R2_EnsureColorLut();
    for (int y = 0; y < R2C3D_VRAM_TEX_SIZE; ++y)
    {
        unsigned short* dst = out + ((y >> 3) << 10) + (R2_Spread3(y & 7) << 1);
        const int sy = y << 1;
        for (int x = 0; x < R2C3D_VRAM_TEX_SIZE; ++x)
            dst[xoff[x]] = R2_ReadVramSource(format, page, palette, x << 1, sy);
    }
}

void R2_3DS_PrepareLevelTextures()
{
    extern void R2GpsReset();
    R2GpsReset();
    extern unsigned short texture_pages[128], texture_cluts[128][32];
    extern unsigned char tpageloaded[128];
    extern int tpage_texamts[128];
    // Prepare a bounded subset while the level is loading. Keep half the
    // existing cache available for newly visible pages and animated palettes.
    if (!s_gpuActive || !R2C3D_BeginFrame(16)) return;
    unsigned prepared=0;
    static unsigned short pixels[256*256];
    for (int p=0;p<128 && prepared<64;p++)
    {
        if (!tpageloaded[p]) continue;
        const int palettes=tpage_texamts[p]<32 ? tpage_texamts[p] : 32;
        for (int c=0;c<palettes && prepared<64;c++)
        {
            const short page=texture_pages[p], clut=texture_cluts[p][c];
            const u64 key=R2_PackVramKey(0,page,clut);
            int need=0;
            R2C3D_VramGet(key,&need);
            if (!need) continue;
            R2_ComposeVramTexture(0,TPageX(page),TPageY(page),ClutX(clut),ClutY(clut),pixels);
            R2C3D_VramSetFootprint(key,0,TPageX(page),TPageY(page),ClutX(clut),ClutY(clut));
            R2C3D_VramUpload(key,pixels);
            prepared++;
        }
    }
    R2C3D_EndFrame();
}

static int R2_Clamp5Attr(int c8)
{
    // Map an 8-bit channel to the value that makes the RGBA5551 render
    // target store exactly floor(c8/8), matching PackRGB555's truncation.
    const int c5 = ClampByte(c8) >> 3;
    return (c5 * 255 + 15) / 31;
}

static void R2_ConvertItemVertices(const R2C3DItem& item, const ScreenMap& map, R2GpuVertex* vbo)
{
    const GrVertex* src = &s_c3dArena[item.vertStart];
    const int count = (int)item.vertCount;

    const int blendA =
        (item.blendMode == BM_AVERAGE) ? 128 :
        (item.blendMode == BM_ADD_QUATER_SOURCE) ? 64 : 255;

    CpuTexture* ctex = NULL;
    if (item.texKind == R2_TEX_CUSTOM)
        ctex = FindTexture(item.textureId);

    const bool flat = item.texKind == R2_TEX_NONE;

    for (int i = 0; i < count; i++)
    {
        const GrVertex& gv = src[i];
        R2GpuVertex& out = vbo[item.vertStart + i];

        out.x = (float)MapScreenX(map, gv.x);
        // Flip Y to compensate for 90-degree rotated framebuffer layout
        // (screen Y=0 top -> framebuffer Y=0 bottom after 90deg rotation)
        out.y = (float)(FB_HEIGHT - MapScreenY(map, gv.y));

        if (flat)
        {
            out.r = (u8)R2_Clamp5Attr(gv.r);
            out.g = (u8)R2_Clamp5Attr(gv.g);
            out.b = (u8)R2_Clamp5Attr(gv.b);
        }
        else
        {
            out.r = gv.r;
            out.g = gv.g;
            out.b = gv.b;
        }
        out.a = item.overlay ? 255 : (u8)blendA;

        if (item.texKind == R2_TEX_VRAM)
        {
            // Source PSX UVs address a 256-wide page.  The cached texture is
            // half-sized, so divide the source coordinate by two before the
            // 128-wide normalization (equivalent to the original /256 UV).
            out.u = (gv.u + 0.5f) / 256.0f;
            out.v = R2TopDownTextureV((gv.v + 0.5f) / 256.0f);
        }
        else if (item.texKind == R2_TEX_CUSTOM && ctex)
        {
            // Font UVs use a logical 255x255 PSX window; the 768x768 atlas
            // is padded to 1024x1024 on PICA200.
            out.u = R2CustomTextureUV(gv.u, item.overrideW, ctex->width);
            out.v = R2TopDownTextureV(R2CustomTextureUV(gv.v, item.overrideH, ctex->height));
        }
        else
        {
            out.u = 0.0f;
            out.v = 0.0f;
        }
    }
}

static void R2_EmitClearQuad(const R2C3DItem& item, R2GpuVertex* vbo, u32 base)
{
    const float x0 = (float)item.clearX0;
    const float y0 = (float)item.clearY0;
    const float x1 = (float)item.clearX1;
    const float y1 = (float)item.clearY1;
    const u8 r = (u8)R2_Clamp5Attr(item.clearR);
    const u8 g = (u8)R2_Clamp5Attr(item.clearG);
    const u8 b = (u8)R2_Clamp5Attr(item.clearB);

    const float xs[6] = { x0, x1, x0, x0, x1, x1 };
    const float ys[6] = { y0, y0, y1, y1, y0, y1 };

    for (int i = 0; i < 6; i++)
    {
        R2GpuVertex& v = vbo[base + i];
        v.x = xs[i];
        v.y = (float)FB_HEIGHT - ys[i];
        v.r = r; v.g = g; v.b = b; v.a = 255;
        v.u = 0.0f; v.v = 0.0f;
    }
}

static bool R2_ScissorForItem(const R2C3DItem& item, const ScreenMap& map, int* x0, int* y0, int* x1, int* y1)
{
    if (!item.clipEnabled)
        return true;

    const int bx = item.clipX - activeDispEnv.disp.x;
    const int by = item.clipY - activeDispEnv.disp.y;
    const int cx0 = MapScreenX(map, bx);
    const int cy0 = MapScreenY(map, by);
    const int cx1 = MapScreenX(map, bx + item.clipW);
    const int cy1 = MapScreenY(map, by + item.clipH);

    *x0 = ClampInt(cx0, 0, FB_WIDTH - 1);
    *y0 = ClampInt(cy0, 0, FB_HEIGHT - 1);
    *x1 = ClampInt(cx1 + 1, 0, FB_WIDTH);
    *y1 = ClampInt(cy1 + 1, 0, FB_HEIGHT);
    return *x1 > *x0 && *y1 > *y0;
}

static void R2_ReplayFrame()
{
    s_lastGpuItems = (unsigned)s_c3dItemCount;
    s_lastGpuVertices = (unsigned)s_c3dArenaCount;

    if (!s_gpuActive || s_c3dItemCount == 0)
    {
        s_c3dItemCount = 0;
        s_c3dArenaCount = 0;
        return;
    }

    const u64 replayT0 = svcGetSystemTick();

    // Reserve auxiliary vertices only for actual clear rectangles. Reserving
    // six vertices for every draw item made busy in-game frames request a VBO
    // far larger than the scene itself, causing allocation pressure and
    // eventually an invalid vertex write.
    u32 clearItemCount = 0;
    for (int i = 0; i < s_c3dItemCount; i++)
        if (!s_c3dItems[i].overlay && s_c3dItems[i].kind == R2_ITEM_CLEAR)
            clearItemCount++;

    const u32 auxVerts = clearItemCount * 6 + 16 + R2C3D_FPS_VERTICES;
    const u32 vertNeed = s_c3dArenaCount + auxVerts;
    if (!R2C3D_BeginFrame(vertNeed))
    {
        s_c3dItemCount = 0;
        s_c3dArenaCount = 0;
        return;
    }

    R2GpuVertex* vbo = R2C3D_VboData();
    if (!vbo)
    {
        R2C3D_EndFrame();
        s_c3dItemCount = 0;
        s_c3dArenaCount = 0;
        return;
    }

    const u32 vboCapacity = R2C3D_VboCapacity();
    const u32 sceneLimit = vboCapacity > auxVerts ?
        (s_c3dArenaCount < vboCapacity - auxVerts ? s_c3dArenaCount : vboCapacity - auxVerts) : 0;
    if (sceneLimit < s_c3dArenaCount)
        s_gpuVertexDrops += s_c3dArenaCount - sceneLimit;

    s_screenItemCount[0] = s_screenItemCount[1] = 0;
    for (int i = 0; i < s_c3dItemCount; ++i)
    {
        const R2C3DItem& item = s_c3dItems[i];
        // Frontend bottomMap==2 is the upper-screen list.  In gameplay,
        // bottomMap==1 is the lower GPS list; all other items are upper-screen.
        const int screen = gInFrontend ? (item.bottomMap == 2 ? 0 : 1) :
            (item.bottomMap == 1 ? 1 : 0);
        if (s_screenItemCount[screen] < R2_MAX_C3D_ITEMS)
            s_screenItems[screen][s_screenItemCount[screen]++] = (u16)i;
    }

    ScreenMap map;
    BuildScreenMap(FB_WIDTH, FB_HEIGHT, map);
    static unsigned short s_composeBuf[256 * 256];



    u32 clearCount = 0;
    for (int screen=0;screen<2;screen++) {
    // The lower screen is a secondary map display. Keep its last completed
    // image for three frames; the upper game view and game simulation remain
    // at the full presentation rate while most secondary-map work is avoided.
    if (screen==1 && !gInFrontend && (s_presentedFrameCount % 4U) != 0)
        continue;
    R2C3D_SelectScreen(screen!=0);
    if (screen==1) R2C3D_DrawMenuBackground(sceneLimit+clearItemCount*6+6);
    if (gInFrontend) {
        BuildScreenMap(screen==0 ? 400 : 320,240,map);
    } else if (screen==1) {
        map.scaleX=map.scaleY=14336; // 3.5x: 224 x 210 map, centred.
        map.offsetX=48-(gMapXOffset*map.scaleX>>12);
        map.offsetY=15-(gMapYOffset*map.scaleY>>12);
        map.identity=false;
    } else BuildScreenMap(400,240,map);

    // ---- pass 1: scene items (draws + inline clears, in order) ------------
    for (int n = 0; n < s_screenItemCount[screen]; n++)
    {
        const int i = s_screenItems[screen][n];
        const R2C3DItem& item = s_c3dItems[i];
        if (item.overlay)
            continue;

        if (item.kind == R2_ITEM_CLEAR)
        {
            if (gInFrontend && screen==1) continue;
            const u32 base = sceneLimit + clearCount * 6;
            R2_EmitClearQuad(item, vbo, base);
            R2C3D_SetScissor(0, 0, 0, 0, 0);
            R2C3D_SetTexEnv(0);
            R2C3D_SetAlphaTest(0);
            R2C3D_SetBlend(0);
            R2C3D_Draw((int)base, 6);
            clearCount++;
            continue;
        }

        int sx0, sy0, sx1, sy1;
        if (!R2_ScissorForItem(item, map, &sx0, &sy0, &sx1, &sy1))
            continue;
        if (item.vertStart >= sceneLimit || item.vertCount > sceneLimit - item.vertStart)
            continue;
        if (screen==1 && !gInFrontend)
        {
            // Some map primitives deliberately restore the full PSX draw area.
            // Keep every relocated primitive inside the enlarged map panel.
            if (!item.clipEnabled) { sx0=48; sy0=15; sx1=273; sy1=226; }
            sx0=ClampInt(sx0,48,273); sy0=ClampInt(sy0,15,226);
            sx1=ClampInt(sx1,48,273); sy1=ClampInt(sy1,15,226);
            if (sx1<=sx0 || sy1<=sy0) continue;
            R2C3D_SetScissor(1,sx0,sy0,sx1,sy1);
        }
        else R2C3D_SetScissor(item.clipEnabled, sx0, sy0, sx1, sy1);

        R2_ConvertItemVertices(item, map, vbo);

        if (item.texKind == R2_TEX_NONE)
        {
            R2C3D_SetTexEnv(0);
            R2C3D_SetAlphaTest(0);
            R2C3D_SetBlend((int)item.blendMode);
        }
        else
        {
            R2C3D_SetTexEnv(1);
            // 16-bit opaque PSX surfaces do not need a fragment discard. Keep
            // the alpha test for indexed and blended textures where texel 0 or
            // semitransparency is part of the original artwork.
            const bool needsAlpha = item.texKind == R2_TEX_CUSTOM ||
                item.texFormat != TF_16_BIT || item.blendMode != BM_NONE;
            R2C3D_SetAlphaTest(needsAlpha ? 1 : 0);
            R2C3D_SetBlend((int)item.blendMode);

            if (item.texKind == R2_TEX_VRAM)
            {
                int need = 0;
                R2C3D_VramGet(item.vramKey, &need);
                if (need)
                {
                    const int format = (int)((item.vramKey >> 58) & 3);
                    const int tx = (int)((item.vramKey >> 48) & 0x3FF);
                    const int ty = (int)((item.vramKey >> 38) & 0x3FF);
                    const int clutX = (int)((item.vramKey >> 28) & 0x3FF);
                    const int clutY = (int)((item.vramKey >> 18) & 0x3FF);
                    R2_ComposeVramTexture(format, tx, ty, clutX, clutY, s_composeBuf);
                    R2C3D_VramSetFootprint(item.vramKey, format, tx, ty, clutX, clutY);
                    R2C3D_VramUpload(item.vramKey, s_composeBuf);
                }
                if (!R2C3D_BindVramTex(item.vramKey))
                {
                    s_gpuVertexDrops += item.vertCount;
                    continue;
                }
            }
            else if (!R2C3D_CustomBind(item.textureId))
                continue;
        }

        R2C3D_Draw((int)item.vertStart, (int)item.vertCount);
    }

    // ---- fog pass ----------------------------------------------------------
#if REDRIVER2_3DS_FOG
    if (s_fogEnabled && screen==0 && !gInFrontend) {
        const int H = R2C3D_ColorH();
        const int fogEnd = (H * 3) / 4;
        if (fogEnd > 0)
        {
            R2C3D_SetOverlayBlend();
            R2C3D_SetTexEnv(0);
            R2C3D_SetAlphaTest(0);
            R2C3D_SetScissor(0, 0, 0, 0, 0);

            const u32 base = sceneLimit + clearItemCount * 6;
            if (base + 6 <= R2C3D_VboCapacity())
            {
                const u8 fr = (u8)REDRIVER2_3DS_FOG_R;
                const u8 fg = (u8)REDRIVER2_3DS_FOG_G;
                const u8 fb = (u8)REDRIVER2_3DS_FOG_B;
                const u8 topAlpha = (u8)REDRIVER2_3DS_FOG_TOP_ALPHA;
                R2GpuVertex* q = vbo + base;
                const float xs[6] = { 0.0f, (float)FB_WIDTH, 0.0f, 0.0f, (float)FB_WIDTH, (float)FB_WIDTH };
                const float ys[6] = { 0.0f, 0.0f, (float)fogEnd, (float)fogEnd, 0.0f, (float)fogEnd };
                const u8 alphas[6] = { topAlpha, topAlpha, 0, 0, topAlpha, 0 };
                for (int k = 0; k < 6; k++)
                {
                    q[k].x = xs[k]; q[k].y = (float)FB_HEIGHT - ys[k];
                    q[k].r = fr; q[k].g = fg; q[k].b = fb; q[k].a = alphas[k];
                    q[k].u = 0.0f; q[k].v = 0.0f;
                }
                R2C3D_Draw((int)base, 6);
            }
        }
    }
#endif

    // ---- pass 3: overlay items (custom RGBA textures, post-fog) -----------
    for (int n = 0; n < s_screenItemCount[screen]; n++)
    {
        const int i = s_screenItems[screen][n];
        const R2C3DItem& item = s_c3dItems[i];
        if (!item.overlay || item.kind != R2_ITEM_DRAW)
            continue;

        int sx0, sy0, sx1, sy1;
        if (!R2_ScissorForItem(item, map, &sx0, &sy0, &sx1, &sy1))
            continue;
        if (item.vertStart >= sceneLimit || item.vertCount > sceneLimit - item.vertStart)
            continue;
        R2C3D_SetScissor(item.clipEnabled, sx0, sy0, sx1, sy1);

        if (!R2C3D_CustomBind(item.textureId))
            continue;

        R2_ConvertItemVertices(item, map, vbo);
        R2C3D_SetTexEnv(1);
        R2C3D_SetAlphaTest(1);
        R2C3D_SetOverlayBlend();
        R2C3D_Draw((int)item.vertStart, (int)item.vertCount);
    }

    if (screen==1) R2C3D_DrawFps(sceneLimit+clearItemCount*6+16);
    } // top scene / bottom map or frontend
    R2C3D_EndFrame();
    s_presentedFrameCount++;
    s_rasterTicks += svcGetSystemTick() - replayT0;

    s_c3dItemCount = 0;
    s_c3dArenaCount = 0;
}

int GR_InitialiseRender(char* windowName, int width, int height, int fullscreen)
{
    (void)windowName;
    (void)fullscreen;

    g_windowWidth = width;
    g_windowHeight = height;

    bool isN3ds = false;
    APT_CheckNew3DS(&isN3ds);
    const int scaleX10 = isN3ds ? REDRIVER2_3DS_N3DS_SCALE_X10 : REDRIVER2_3DS_SCALE_X10;
    s_topWidth = (FB_WIDTH * 10) / scaleX10;
    s_topHeight = (FB_HEIGHT * 10) / scaleX10;
    if (s_topWidth < 16)
        s_topWidth = 16;
    if (s_topHeight < 16)
        s_topHeight = 16;

    memset(s_vram, 0, sizeof(s_vram));
    memset(s_textures, 0, sizeof(s_textures));
    gfxSetDoubleBuffering(GFX_TOP, true);

    // Citro3D backend: allocate the vertex arena and try to bring the GPU
    // renderer up. On any failure s_gpuActive stays false and every path
    // below falls back to the software rasterizer.
    s_gpuActive = false;
    s_c3dArena = NULL;
    s_c3dArenaCapacity = 0;
    for (u32 cap = 262144; !g_3dsSoftwareRecovery && cap >= 65536 && !s_c3dArena; cap >>= 1)
    {
        s_c3dArena = (GrVertex*)malloc((size_t)cap * sizeof(GrVertex));
        if (s_c3dArena)
            s_c3dArenaCapacity = cap;
    }
    if (s_c3dArena && R2C3D_Init())
        s_gpuActive = true;
    else
    {
        free(s_c3dArena);
        s_c3dArena = NULL;
        s_c3dArenaCapacity = 0;
    }

    printf("[3DS] renderer: citro3d-active=%d arena-vertices=%lu\n",
           s_gpuActive ? 1 : 0, (unsigned long)s_c3dArenaCapacity);

    return 1;
}

int GR_InitialisePSX()
{
    return 1;
}

void GR_ResetDevice()
{
}

void GR_Shutdown()
{
    R2C3D_Shutdown();
    free(s_c3dArena);
    s_c3dArena = NULL;
    s_c3dArenaCapacity = 0;
    s_gpuActive = false;

    for (int i = 0; i < MAX_CPU_TEXTURES; i++)
    {
        free(s_textures[i].rgba);
        s_textures[i].rgba = NULL;
        s_textures[i].id = 0;
    }
}

void GR_BeginScene()
{
    s_sceneDropStart = s_gpuVertexDrops;
    s_c3dItemCount = 0;
    s_c3dArenaCount = 0;
    R2C3D_VramFrameReset();
    if (!s_gpuActive)
        memset(s_colorBuffer, 0, sizeof(s_colorBuffer));
    ClearPreviousOverlay();
    ResetOverlayDirty();
}

void GR_EndScene()
{
    if (s_gpuActive)
        R2_ReplayFrame();
}

extern "C" void GR_SwapWindow()
{
    if (!g_3dsGfxReady)
        return;

    if (!s_gpuActive)
    {
        PresentRenderBuffer();
        gfxFlushBuffers();
        R2_3DS_PacePresentation();
        gfxSwapBuffers();
        s_presentedFrameCount++;
    }
    // GPU mode: Citro3D already displayed the frame via the render target.
    // Pace failed GPU attempts too, but count only actual submissions.
    R2_3DS_PacePresentation();
    static unsigned s_notifiedCount = 0;
    R2RuntimePresent(s_presentedFrameCount != s_notifiedCount,
        s_gpuVertexDrops - s_sceneDropStart);
    s_notifiedCount = s_presentedFrameCount;

    static unsigned s_lastPresentedCount = 0;
    static u64 s_lastReportMs = 0;

    const u64 nowMs = osGetTime();
    if (s_lastReportMs == 0)
    {
        s_lastReportMs = nowMs;
        s_lastPresentedCount = s_presentedFrameCount;
        return;
    }
    if (nowMs - s_lastReportMs < 1000)
        return;

    const u64 dt = nowMs - s_lastReportMs;
    const unsigned fps = (unsigned)(((s_presentedFrameCount - s_lastPresentedCount) * 1000ULL + dt/2) / dt);
    R2C3D_SetFps(fps);
    const double rasterMs = (double)s_rasterTicks / CPU_TICKS_PER_MSEC;
    const double presentMs = (double)s_presentTicks / CPU_TICKS_PER_MSEC;
    const double readbackMs = (double)s_readbackTicks / CPU_TICKS_PER_MSEC;
    const double extra0 = (double)s_perfExtra[0] / CPU_TICKS_PER_MSEC;
    const double extra1 = (double)s_perfExtra[1] / CPU_TICKS_PER_MSEC;
    const double otherMs = (double)dt - rasterMs - presentMs - readbackMs;
    s_lastGpuDrawCalls = s_gpuDrawCalls;
    s_lastOffscreenTriangles = s_offscreenTriangles;
    s_lastGpuVertexDrops = s_gpuVertexDrops;
    if (REDRIVER2_3DS_DIAGNOSTICS)
        R2_3DS_Trace(
        "[3DS] FPS:%u raster:%.1f present:%.1f readback:%.1f parse:%.1f step:%.1f other:%.1f ms/s gpu:%d gpuItems:%u gpuVerts:%u gpuDraw:%u offTri:%u dropped:%u\n",
        fps, rasterMs, presentMs, readbackMs, extra0, extra1, otherMs < 0.0 ? 0.0 : otherMs,
        s_gpuActive ? 1 : 0, s_lastGpuItems, s_lastGpuVertices,
        s_lastGpuDrawCalls, s_lastOffscreenTriangles, s_lastGpuVertexDrops);
    else if (!s_gpuActive)
        printf("\x1b[2J\x1b[1;1HREDRIVER2 3DS v8\nRenderer: %s\nGPU draws: %u  drops: %u\nFPS: %u / 30\n\n"
               "Circle Pad: Steer\nB: Accelerate    Y: Brake\nSTART: Pause\n", s_gpuActive ? "PICA200" : "Software (L)", s_lastGpuDrawCalls, s_lastGpuVertexDrops, fps);

    s_lastPresentedCount = s_presentedFrameCount;
    s_lastReportMs = nowMs;
    s_rasterTicks = 0;
    s_presentTicks = 0;
    s_readbackTicks = 0;
    for (int i = 0; i < 4; i++)
        s_perfExtra[i] = 0;
    s_gpuDrawCalls = 0;
    s_offscreenDrawCalls = 0;
    s_offscreenTriangles = 0;
    s_gpuVertexDrops = 0;
}

extern "C" void GR_SaveVRAM(const char* outputFileName, int x, int y, int width, int height, int bReadFromFrameBuffer)
{
    (void)outputFileName;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    (void)bReadFromFrameBuffer;
}

extern "C" void GR_CopyVRAM(unsigned short* src, int x, int y, int w, int h, int dst_x, int dst_y)
{
    if (!VramRectIsValid(dst_x, dst_y, w, h))
        return;

    int stride = w;
    if (!src)
    {
        if (!VramRectIsValid(x, y, w, h))
            return;

        src = s_vram;
        stride = VRAM_WIDTH;
    }

    src += x + y * stride;

    const bool enhancePalette = IsTexturePaletteUpload(dst_x, dst_y, w, h);
    for (int row = 0; row < h; row++)
    {
        unsigned short* dst = &s_vram[(dst_y + row) * VRAM_WIDTH + dst_x];
        const unsigned short* rowSrc = &src[row * stride];

        if (!enhancePalette)
        {
            memcpy(dst, rowSrc, w * sizeof(unsigned short));
            continue;
        }

        for (int col = 0; col < w; col++)
            dst[col] = EnhanceTexturePaletteColor(rowSrc[col]);
    }

    if (s_gpuActive)
        R2C3D_VramInvalidateRect(dst_x, dst_y, w, h);
}

extern "C" void GR_ReadVRAM(unsigned short* dst, int x, int y, int dst_w, int dst_h)
{
    if (!dst || !VramRectIsValid(x, y, dst_w, dst_h))
        return;

    for (int row = 0; row < dst_h; row++)
        memcpy(&dst[row * dst_w], &s_vram[(y + row) * VRAM_WIDTH + x], dst_w * sizeof(unsigned short));
}

extern "C" void GR_StoreFrameBuffer(int x, int y, int w, int h)
{
    if (!VramRectIsValid(x, y, w, h))
        return;

    s_previousFramebuffer.x = x;
    s_previousFramebuffer.y = y;
    s_previousFramebuffer.w = w;
    s_previousFramebuffer.h = h;
    s_framebufferNeedsReadback = 1;

    GR_ReadFramebufferDataToVRAM();
}

extern "C" void GR_UpdateVRAM()
{
}

extern "C" void GR_ReadFramebufferDataToVRAM()
{
    if (!s_framebufferNeedsReadback)
        return;

    s_framebufferNeedsReadback = 0;

    const int x = s_previousFramebuffer.x;
    const int y = s_previousFramebuffer.y;
    const int w = s_previousFramebuffer.w;
    const int h = s_previousFramebuffer.h;

    if (!VramRectIsValid(x, y, w, h) || w <= 0 || h <= 0)
        return;

    if (s_gpuActive)
    {
        // The screen lives in the Citro3D render target (RGBA5551, linear
        // memory): sync the GPU, then downsample it into VRAM exactly like
        // the software path did from s_colorBuffer.
        R2C3D_FrameSync();
        unsigned short* colorBuf = (unsigned short*)R2C3D_ColorBuf();
        const int cw = R2C3D_ColorW();
        const int ch = R2C3D_ColorH();
        if (colorBuf && cw > 0 && ch > 0)
        {
            ScreenMap gmap;
            BuildScreenMap(cw, ch, gmap);

            static int sxLut[1024];
            static int syLut[1024];
            const int psxW = PsxWidth();
            const int psxH = PsxHeight();
            for (int col = 0; col < w; col++)
            {
                const int sx = MapScreenX(gmap, (col * psxW) / w);
                sxLut[col] = (sx >= 0 && sx < cw) ? sx : -1;
            }
            for (int row = 0; row < h; row++)
            {
                const int sy = MapScreenY(gmap, (row * psxH) / h);
                syLut[row] = (sy >= 0 && sy < ch) ? sy : -1;
            }

            const u64 rbT0 = svcGetSystemTick();
            for (int row = 0; row < h; row++)
            {
                const int sy = syLut[row];
                const unsigned short* srcRow = sy >= 0 ? &colorBuf[sy * cw] : NULL;
                unsigned short* dst = &s_vram[(y + row) * VRAM_WIDTH + x];

                for (int col = 0; col < w; col++)
                {
                    const int sx = sxLut[col];
                    dst[col] = (srcRow && sx >= 0) ? (unsigned short)(srcRow[sx] & 0x7FFF)
                                                   : (unsigned short)0;
                }
            }
            s_readbackTicks += svcGetSystemTick() - rbT0;
            R2C3D_VramInvalidateRect(x, y, w, h);
            return;
        }
    }

    ScreenMap map;
    BuildScreenMap(s_topWidth, s_topHeight, map);

    static int sxLut[1024];
    static int syLut[1024];
    const bool useLut = w <= 1024 && h <= 1024;

    if (useLut)
    {
        const int psxW = PsxWidth();
        const int psxH = PsxHeight();
        for (int col = 0; col < w; col++)
        {
            const int sx = MapScreenX(map, (col * psxW) / w);
            sxLut[col] = (sx >= 0 && sx < s_topWidth) ? sx : -1;
        }
        for (int row = 0; row < h; row++)
        {
            const int sy = MapScreenY(map, (row * psxH) / h);
            syLut[row] = (sy >= 0 && sy < s_topHeight) ? sy : -1;
        }

        const u64 rbT0 = svcGetSystemTick();
        for (int row = 0; row < h; row++)
        {
            const int sy = syLut[row];
            const unsigned short* srcRow = sy >= 0 ? &s_colorBuffer[sy * s_topWidth] : NULL;
            unsigned short* dst = &s_vram[(y + row) * VRAM_WIDTH + x];

            for (int col = 0; col < w; col++)
            {
                const int sx = sxLut[col];
                dst[col] = (srcRow && sx >= 0) ? srcRow[sx] : (unsigned short)0;
            }
        }
        s_readbackTicks += svcGetSystemTick() - rbT0;
        return;
    }

    const u64 rbT0 = svcGetSystemTick();
    for (int row = 0; row < h; row++)
    {
        const int sy = MapScreenY(map, (row * PsxHeight()) / h);
        const bool rowValid = sy >= 0 && sy < s_topHeight;
        unsigned short* dst = &s_vram[(y + row) * VRAM_WIDTH + x];

        for (int col = 0; col < w; col++)
        {
            const int sx = MapScreenX(map, (col * PsxWidth()) / w);
            unsigned short color = 0;
            if (rowValid && sx >= 0 && sx < s_topWidth)
                color = s_colorBuffer[sy * s_topWidth + sx];
            dst[col] = color;
        }
    }
    s_readbackTicks += svcGetSystemTick() - rbT0;
}

extern "C" TextureID GR_CreateRGBATexture(int width, int height, u_char* data)
{
    if (!data || width <= 0 || height <= 0)
        return 0;

    for (int i = 0; i < MAX_CPU_TEXTURES; i++)
    {
        if (s_textures[i].id == 0)
        {
            const int size = width * height * 4;
            // Reuse the retained buffer when it is large enough: avoids a
            // malloc/free pair for every recreated texture.
            if (!s_textures[i].rgba || s_textures[i].capacity < size)
            {
                free(s_textures[i].rgba);
                s_textures[i].rgba = (u_char*)malloc(size);
                if (!s_textures[i].rgba)
                {
                    s_textures[i].capacity = 0;
                    return 0;
                }
                s_textures[i].capacity = size;
            }

            memcpy(s_textures[i].rgba, data, size);
            s_textures[i].width = width;
            s_textures[i].height = height;
            s_textures[i].mapsReady = 0;
            s_textures[i].id = s_nextTextureId++;
            if (s_gpuActive)
                R2C3D_CustomCreate(s_textures[i].id, width, height, s_textures[i].rgba);
            return s_textures[i].id;
        }
    }

    return 0;
}

extern "C" ShaderID GR_Shader_Compile(const char* source, int isPsxShader)
{
    (void)source;
    (void)isPsxShader;
    return s_nextShaderId++;
}

extern "C" void GR_SetShader(const ShaderID shader)
{
    (void)shader;
}

extern "C" void GR_Perspective3D(const float fov, const float width, const float height, const float zNear, const float zFar)
{
    (void)fov;
    (void)width;
    (void)height;
    (void)zNear;
    (void)zFar;
}

extern "C" void GR_Ortho2D(float left, float right, float bottom, float top, float znear, float zfar)
{
    (void)left;
    (void)right;
    (void)bottom;
    (void)top;
    (void)znear;
    (void)zfar;
}

extern "C" void GR_SetBlendMode(BlendMode blendMode)
{
    s_currentBlendMode = blendMode;
}

extern "C" void GR_SetPolygonOffset(float ofs)
{
    (void)ofs;
}

extern "C" void GR_SetStencilMode(int drawPrim)
{
    (void)drawPrim;
}

extern "C" void GR_EnableDepth(int enable)
{
    (void)enable;
}

extern "C" void GR_SetScissorState(int enable)
{
    s_clipEnabled = enable;
}

extern "C" void GR_SetOffscreenState(const RECT16* offscreenRect, int enable)
{
    s_drawOffscreen = enable;
    if (offscreenRect)
        s_offscreenRect = *offscreenRect;
}

extern "C" void GR_SetupClipMode(const RECT16* clipRect, int enable)
{
    s_clipEnabled = enable;
    if (clipRect)
        s_currentClip = *clipRect;
}

extern "C" void GR_SetViewPort(int x, int y, int width, int height)
{
    (void)x;
    (void)y;
    (void)width;
    (void)height;
}

extern "C" void GR_SetTexture(TextureID texture, TexFormat texFormat)
{
    s_currentTexture = texture;
    s_currentTexFormat = texFormat;
}

extern "C" void GR_SetOverrideTextureSize(int width, int height)
{
    s_overrideTextureWidth = width;
    s_overrideTextureHeight = height;
}

extern "C" void GR_SetWireframe(int enable)
{
    (void)enable;
}

extern "C" void GR_DestroyTexture(TextureID texture)
{
    CpuTexture* cpuTexture = FindTexture(texture);
    if (!cpuTexture)
        return;

    // Keep the pixel buffer allocated: GR_CreateRGBATexture reuses it when
    // a new texture fits, avoiding malloc/free churn.
    if (s_gpuActive)
        R2C3D_CustomDestroy(texture);
    cpuTexture->id = 0;
    cpuTexture->mapsReady = 0;
}

extern "C" void GR_Clear(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b)
{
    if (s_drawOffscreen)
    {
        if (!VramRectIsValid(x, y, w, h))
            return;

        const unsigned short color = PackRGB555(r, g, b);
        for (int row = 0; row < h; row++)
        {
            unsigned short* dst = &s_vram[(y + row) * VRAM_WIDTH + x];
            for (int col = 0; col < w; col++)
                dst[col] = color;
        }
        if (s_gpuActive)
            R2C3D_VramInvalidateRect(x, y, w, h);

        return;
    }

    if (s_gpuActive)
    {
        R2_RecordClear(x, y, w, h, r, g, b);
        return;
    }

    int sx0 = ScreenXFromPsx(x);
    int sy0 = ScreenYFromPsx(y);
    int sx1 = ScreenXFromPsx(x + w);
    int sy1 = ScreenYFromPsx(y + h);

    sx0 = ClampInt(sx0, 0, s_topWidth - 1);
    sy0 = ClampInt(sy0, 0, s_topHeight - 1);
    sx1 = ClampInt(sx1, 0, s_topWidth);
    sy1 = ClampInt(sy1, 0, s_topHeight);

    const unsigned short color = PackRGB555(r, g, b);
    const int rowLen = sx1 - sx0;
    for (int py = sy0; py < sy1; py++)
    {
        unsigned short* dst = &s_colorBuffer[py * s_topWidth + sx0];
        // Fast path: clearing to black (the most common case) is a single memset.
        if (color == 0)
        {
            memset(dst, 0, rowLen * sizeof(unsigned short));
            continue;
        }
        for (int px = sx0; px < sx1; px++)
            *dst++ = color;
    }
}

extern "C" void GR_ClearVRAM(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b)
{
    if (!VramRectIsValid(x, y, w, h))
        return;

    const unsigned short color = PackRGB555(r, g, b);
    for (int row = 0; row < h; row++)
    {
        unsigned short* dst = &s_vram[(y + row) * VRAM_WIDTH + x];
        for (int col = 0; col < w; col++)
            dst[col] = color;
    }
    if (s_gpuActive)
        R2C3D_VramInvalidateRect(x, y, w, h);
}

extern "C" void GR_UpdateVertexBuffer(const GrVertex* vertices, int count)
{
    s_vertices = vertices;
    s_vertexCount = count;
}

extern "C" void GR_DrawTriangles(int start_vertex, int triangles)
{
    if (!s_vertices || triangles <= 0 || start_vertex < 0)
        return;

    const int end = start_vertex + triangles * 3;
    if (end > s_vertexCount)
        return;

    if (s_gpuActive && !s_drawOffscreen)
    {
        s_gpuDrawCalls++;
        R2_RecordDraw(start_vertex, triangles);
        return;
    }

    if (s_drawOffscreen)
    {
        s_offscreenDrawCalls++;
        s_offscreenTriangles += (unsigned)triangles;
    }

    RasterContext ctx;
    BuildRasterContext(ctx);

    const u64 t0 = svcGetSystemTick();
    for (int i = start_vertex; i < end; i += 3)
        DrawTriangle(s_vertices[i], s_vertices[i + 1], s_vertices[i + 2], ctx);
    s_rasterTicks += svcGetSystemTick() - t0;
}

extern "C" void GR_PushDebugLabel(const char* label)
{
    (void)label;
}

extern "C" void GR_PopDebugLabel()
{
}
