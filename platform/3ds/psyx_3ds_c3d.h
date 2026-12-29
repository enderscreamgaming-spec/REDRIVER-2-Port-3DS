#pragma once

#include <stdint.h>
#include <3ds/types.h>

#define R2C3D_VRAM_TEX_SIZE 128

// GPU vertex layout consumed by the PICA200 vertex shader (psx.v.pica):
//   v0 = position float2 (screen pixels, y down), v1 = color ubyte4 (normalized),
//   v2 = texcoord float2 (normalized). Stride 20 bytes, attr permutation 0x210.
struct R2GpuVertex
{
    float x, y;          // 0..7   -> v0 (loader 0, float2)
    u8 r, g, b, a;       // 8..11  -> v1 (loader 1, ubyte4)
    float u, v;          // 12..19 -> v2 (loader 2, float2)
};

// Display-list item kinds recorded during the frame and replayed at EndScene.
enum R2C3DItemKind
{
    R2_ITEM_DRAW = 0,    // triangle draw (scene or overlay depending on texKind)
    R2_ITEM_CLEAR = 1,   // screen-space clear rectangle
};

// Texture kinds for draw items.
enum R2C3DTexKind
{
    R2_TEX_NONE = 0,     // untextured (vertex color only)
    R2_TEX_VRAM = 1,     // composed PSX VRAM page+CLUT texture
    R2_TEX_CUSTOM = 2,   // RGBA texture created via GR_CreateRGBATexture (overlay)
};

struct R2C3DItem
{
    u32 vertStart;       // first vertex index in the recorded arena
    u32 vertCount;       // vertex count (multiple of 3)
    u32 textureId;       // TextureID for R2_TEX_CUSTOM
    u64 vramKey;         // packed (format,tx,ty,clutX,clutY) for R2_TEX_VRAM
    u8  kind;            // R2_ITEM_*
    u8  texKind;         // R2_TEX_*
    u8  texFormat;       // TexFormat (TF_*) for VRAM items
    u8  blendMode;       // BlendMode (BM_*) for scene items
    u8  clipEnabled;
    u8 bottomMap;
    u8  overlay;         // deferred to post-fog pass (custom RGBA textures)
    u16 overrideW;       // override texture window (custom textures)
    u16 overrideH;
    int clipX, clipY, clipW, clipH; // raw clip rect captured at record time
    // CLEAR items:
    int clearX0, clearY0, clearX1, clearY1; // mapped screen coords
    u8  clearR, clearG, clearB;
};

// ---- Citro3D backend API (psyx_3ds_c3d.cpp) -------------------------------
// Texture handles are opaque to callers (Citro3D's C3D_Tex is an anonymous
// typedef, so it cannot be forward-declared here).

bool R2C3D_Active();
bool R2C3D_Init();
void R2C3D_Shutdown();

// Frame lifecycle: call BeginFrame once per presented frame with the total
// vertex count to be converted (arena + clear/fog quads). Returns false when
// resources are missing. Waits for previous GPU work before reusing its buffers.
bool R2C3D_BeginFrame(u32 vertCount);
void R2C3D_EndFrame();
void R2C3D_SelectScreen(bool bottom);
void R2C3D_DrawMenuBackground(u32 base);
static const u32 R2C3D_FPS_VERTICES = 6 + 6*15*6;
void R2C3D_SetFps(unsigned fps);
void R2C3D_DrawFps(u32 base);
bool R2C3D_BottomActive();
void R2C3D_FrameSync();
bool R2C3D_SaveSnapshot(const char* path, bool bottom=false);


R2GpuVertex* R2C3D_VboData();
u32 R2C3D_VboCapacity();

// Per-draw state (cheap cached setters).
void R2C3D_SetBlend(int blendMode);      // BlendMode BM_*
void R2C3D_SetOverlayBlend();            // fixed src-over for custom textures
void R2C3D_SetScissor(int enabled, int x0, int y0, int x1, int y1);
void R2C3D_SetTexEnv(int mode);          // 0=flat, 1=textured
void R2C3D_SetAlphaTest(int on);
void R2C3D_Draw(int firstVertex, int vertexCount);

// VRAM texture cache. Compose in the stub (it owns s_vram), then:
//   tex = R2C3D_VramGet(key, &needCompose)
//   if (needCompose) { R2C3D_VramSetFootprint(...); R2C3D_VramUpload(key, px); }
//   R2C3D_BindVramTex(key);
void* R2C3D_VramGet(u64 key, int* needCompose);
void R2C3D_VramSetFootprint(u64 key, int format, int tx, int ty, int clutX, int clutY);
void R2C3D_VramUpload(u64 key, const void* rgba5551);
bool R2C3D_BindVramTex(u64 key);
void R2C3D_VramInvalidateRect(int x, int y, int w, int h);
void R2C3D_VramFrameReset();

// Custom RGBA textures.
void R2C3D_CustomCreate(u32 id, int width, int height, const u8* rgba);
void R2C3D_CustomDestroy(u32 id);
void* R2C3D_CustomBind(u32 id); // NULL -> caller must skip the item

// Render-target readback (RGBA5551 pixels, screen space, for the VRAM mirror).
u8* R2C3D_ColorBuf();
int R2C3D_ColorW();
int R2C3D_ColorH();
u16 R2C3D_ScreenPixel(int sx, int sy);
