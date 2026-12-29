#include "renderer_backend.h"
#include "psyx_3ds_c3d.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>

// Defined in PsyX_GPU.cpp
extern DISPENV activeDispEnv;

static RendererBackendType s_backendType = RENDERER_SOFTWARE;
static RendererBackend s_softwareBackend = {0};
static RendererBackend s_citro3dBackend = {0};
static bool s_backendsInitialized = false;

// Forward declarations for software renderer functions (from psyx_3ds_render_stub.cpp)
// These five are defined without extern "C" in psyx_3ds_render_stub.cpp.
extern int GR_InitialiseRender(char* windowName, int width, int height, int fullscreen);
extern int GR_InitialisePSX();
extern void GR_Shutdown();
extern void GR_BeginScene();
extern void GR_EndScene();
extern "C" void GR_SwapWindow();
extern "C" void GR_SaveVRAM(const char* outputFileName, int x, int y, int width, int height, int bReadFromFrameBuffer);
extern "C" void GR_CopyVRAM(unsigned short* src, int x, int y, int w, int h, int dst_x, int dst_y);
extern "C" void GR_ReadVRAM(unsigned short* dst, int x, int y, int dst_w, int dst_h);
extern "C" void GR_StoreFrameBuffer(int x, int y, int w, int h);
extern "C" void GR_UpdateVRAM();
extern "C" void GR_ReadFramebufferDataToVRAM();
extern "C" TextureID GR_CreateRGBATexture(int width, int height, u_char* data);
extern "C" ShaderID GR_Shader_Compile(const char* source, int isPsxShader);
extern "C" void GR_SetShader(const ShaderID shader);
extern "C" void GR_Perspective3D(const float fov, const float width, const float height, const float zNear, const float zFar);
extern "C" void GR_Ortho2D(float left, float right, float bottom, float top, float znear, float zfar);
extern "C" void GR_SetBlendMode(BlendMode blendMode);
extern "C" void GR_SetPolygonOffset(float ofs);
extern "C" void GR_SetStencilMode(int drawPrim);
extern "C" void GR_EnableDepth(int enable);
extern "C" void GR_SetScissorState(int enable);
extern "C" void GR_SetOffscreenState(const RECT16* offscreenRect, int enable);
extern "C" void GR_SetupClipMode(const RECT16* clipRect, int enable);
extern "C" void GR_SetViewPort(int x, int y, int width, int height);
extern "C" void GR_SetTexture(TextureID texture, TexFormat texFormat);
extern "C" void GR_SetOverrideTextureSize(int width, int height);
extern "C" void GR_SetWireframe(int enable);
extern "C" void GR_DestroyTexture(TextureID texture);
extern "C" void GR_Clear(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b);
extern "C" void GR_UpdateVertexBuffer(const GrVertex* vertices, int count);
extern "C" void GR_DrawTriangles(int start_vertex, int triangles);
extern "C" void GR_PushDebugLabel(const char* label);
extern "C" void GR_PopDebugLabel();

extern bool g_3dsGfxReady;

// Software backend implementations
static int Software_Init(void)
{
    GR_InitialiseRender((char*)"REDRIVER2 3DS", 400, 240, 0);
    GR_InitialisePSX();
    return 1;
}

static void Software_Shutdown(void)
{
    GR_Shutdown();
}

static int Software_BeginFrame(int vertexCount)
{
    (void)vertexCount;
    GR_BeginScene();
    return 1;
}

static void Software_EndFrame(void)
{
    GR_EndScene();
}

static void Software_FrameSync(void)
{
    GR_SwapWindow();
}

static void Software_SetBlendMode(BlendMode blendMode)
{
    GR_SetBlendMode(blendMode);
}

static void Software_SetScissor(int enabled, int x0, int y0, int x1, int y1)
{
    (void)x0; (void)y0; (void)x1; (void)y1;
    GR_SetScissorState(enabled);
}

static void Software_SetTexture(TextureID texture, TexFormat texFormat)
{
    GR_SetTexture(texture, texFormat);
}

static void Software_SetOverrideTextureSize(int width, int height)
{
    GR_SetOverrideTextureSize(width, height);
}

static void Software_SetupClipMode(const RECT16* clipRect, int enable)
{
    GR_SetupClipMode(clipRect, enable);
}

static void Software_SetOffscreenState(const RECT16* offscreenRect, int enable)
{
    GR_SetOffscreenState(offscreenRect, enable);
}

static void Software_DrawTriangles(int startVertex, int triangleCount)
{
    GR_DrawTriangles(startVertex, triangleCount);
}

static void Software_UpdateVertexBuffer(const GrVertex* vertices, int count)
{
    GR_UpdateVertexBuffer(vertices, count);
}

static void Software_Clear(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b)
{
    GR_Clear(x, y, w, h, r, g, b);
}

static void Software_SwapWindow(void)
{
    GR_SwapWindow();
}

static void Software_CopyVRAM(unsigned short* src, int x, int y, int w, int h, int dst_x, int dst_y)
{
    GR_CopyVRAM(src, x, y, w, h, dst_x, dst_y);
}

static void Software_ReadVRAM(unsigned short* dst, int x, int y, int dst_w, int dst_h)
{
    GR_ReadVRAM(dst, x, y, dst_w, dst_h);
}

static void Software_StoreFrameBuffer(int x, int y, int w, int h)
{
    GR_StoreFrameBuffer(x, y, w, h);
}

static void Software_UpdateVRAM(void)
{
    GR_UpdateVRAM();
}

static void Software_ReadFramebufferDataToVRAM(void)
{
    GR_ReadFramebufferDataToVRAM();
}

static TextureID Software_CreateRGBATexture(int width, int height, u_char* data)
{
    return GR_CreateRGBATexture(width, height, data);
}

static void Software_DestroyTexture(TextureID texture)
{
    GR_DestroyTexture(texture);
}

static ShaderID Software_ShaderCompile(const char* source, int isPsxShader)
{
    return GR_Shader_Compile(source, isPsxShader);
}

static void Software_SetShader(ShaderID shader)
{
    GR_SetShader(shader);
}

static void Software_Perspective3D(float fov, float width, float height, float zNear, float zFar)
{
    GR_Perspective3D(fov, width, height, zNear, zFar);
}

static void Software_Ortho2D(float left, float right, float bottom, float top, float znear, float zfar)
{
    GR_Ortho2D(left, right, bottom, top, znear, zfar);
}

static void Software_SetPolygonOffset(float ofs)
{
    GR_SetPolygonOffset(ofs);
}

static void Software_SetStencilMode(int drawPrim)
{
    GR_SetStencilMode(drawPrim);
}

static void Software_EnableDepth(int enable)
{
    GR_EnableDepth(enable);
}

static void Software_SetViewPort(int x, int y, int width, int height)
{
    GR_SetViewPort(x, y, width, height);
}

static void Software_SetWireframe(int enable)
{
    GR_SetWireframe(enable);
}

static void Software_PushDebugLabel(const char* label)
{
    GR_PushDebugLabel(label);
}

static void Software_PopDebugLabel(void)
{
    GR_PopDebugLabel();
}

// Citro3D backend implementations
static int Citro3D_Init(void)
{
    // The render stub owns the VRAM, deferred item arena and s_gpuActive
    // state. Initializing only the low-level C3D object leaves the whole game
    // on the software rasterizer even though the GPU backend is selected.
    if (!GR_InitialiseRender((char*)"REDRIVER2 3DS", 400, 240, 0) ||
        !GR_InitialisePSX())
    {
        printf("[Citro3D] Failed to initialize, falling back to software renderer\n");
        GR_Shutdown();
        return 0;
    }
    printf("[Citro3D] Initialized successfully\n");
    return 1;
}

static void Citro3D_Shutdown(void)
{
    GR_Shutdown();
}

static int Citro3D_BeginFrame(int vertexCount)
{
    if (!R2C3D_BeginFrame(vertexCount))
        return 0;
    return 1;
}

static void Citro3D_EndFrame(void)
{
    R2C3D_EndFrame();
}

static void Citro3D_FrameSync(void)
{
    R2C3D_FrameSync();
}

static void Citro3D_SetBlendMode(BlendMode blendMode)
{
    R2C3D_SetBlend(blendMode);
}

static void Citro3D_SetScissor(int enabled, int x0, int y0, int x1, int y1)
{
    R2C3D_SetScissor(enabled, x0, y0, x1, y1);
}

static void Citro3D_SetTexture(TextureID texture, TexFormat texFormat)
{
    // Handled by the render stub via VramGet/CustomBind
    (void)texture;
    (void)texFormat;
}

static void Citro3D_SetOverrideTextureSize(int width, int height)
{
    (void)width;
    (void)height;
}

static void Citro3D_SetupClipMode(const RECT16* clipRect, int enable)
{
    if (!enable || !clipRect)
    {
        R2C3D_SetScissor(0, 0, 0, 0, 0);
        return;
    }
    // Clip rect is in PSX coordinates, need to convert
    // This is a simplified version - the full conversion happens in the stub
    R2C3D_SetScissor(1, clipRect->x, clipRect->y, clipRect->x + clipRect->w, clipRect->y + clipRect->h);
}

static void Citro3D_SetOffscreenState(const RECT16* offscreenRect, int enable)
{
    (void)offscreenRect;
    (void)enable;
    // Offscreen rendering to VRAM not yet implemented in Citro3D path
}

static void Citro3D_DrawTriangles(int startVertex, int triangleCount)
{
    R2C3D_Draw(startVertex, triangleCount * 3);
}

static void Citro3D_UpdateVertexBuffer(const GrVertex* vertices, int count)
{
    // Convert GrVertex array to R2GpuVertex array
    R2GpuVertex* vbo = R2C3D_VboData();
    if (!vbo)
        return;

    // PSX -> native 400x240 mapping (same math as ScreenXFromPsxNative in the
    // software stub, inlined here so this file does not depend on stub internals).
    const int psxW = activeDispEnv.disp.w > 0 ? activeDispEnv.disp.w : 320;
    const int psxH = activeDispEnv.disp.h > 0 ? activeDispEnv.disp.h : 240;
    const int scaleX = (400 << 12) / psxW;
    const int scaleY = (240 << 12) / psxH;
    const int outW = (psxW * scaleX) >> 12;
    const int outH = (psxH * scaleY) >> 12;
    const int offsetX = (400 - outW) / 2;
    const int offsetY = (240 - outH) / 2;

    for (int i = 0; i < count; i++)
    {
        const GrVertex* src = &vertices[i];
        R2GpuVertex* dst = &vbo[i];

        dst->x = (float)(offsetX + ((src->x * scaleX) >> 12));
        dst->y = (float)(offsetY + ((src->y * scaleY) >> 12));
        dst->r = (u8)src->r;
        dst->g = (u8)src->g;
        dst->b = (u8)src->b;
        dst->a = 255;
        dst->u = (float)src->u / 255.0f;
        dst->v = (float)src->v / 255.0f;
    }
}

static void Citro3D_Clear(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b)
{
    (void)x; (void)y; (void)w; (void)h; (void)r; (void)g; (void)b;
    // Clearing is done in BeginFrame
}

static void Citro3D_SwapWindow(void)
{
    // Frame is presented in FrameSync
}

static void Citro3D_CopyVRAM(unsigned short* src, int x, int y, int w, int h, int dst_x, int dst_y)
{
    // Not yet implemented - would need to update VRAM texture cache
    (void)src; (void)x; (void)y; (void)w; (void)h; (void)dst_x; (void)dst_y;
}

static void Citro3D_ReadVRAM(unsigned short* dst, int x, int y, int dst_w, int dst_h)
{
    (void)dst; (void)x; (void)y; (void)dst_w; (void)dst_h;
}

static void Citro3D_StoreFrameBuffer(int x, int y, int w, int h)
{
    (void)x; (void)y; (void)w; (void)h;
}

static void Citro3D_UpdateVRAM(void)
{
}

static void Citro3D_ReadFramebufferDataToVRAM(void)
{
}

static TextureID Citro3D_CreateRGBATexture(int width, int height, u_char* data)
{
    // Custom texture IDs start from 3
    static TextureID nextId = 3;
    TextureID id = nextId++;
    R2C3D_CustomCreate(id, width, height, data);
    return id;
}

static void Citro3D_DestroyTexture(TextureID texture)
{
    R2C3D_CustomDestroy(texture);
}

static ShaderID Citro3D_ShaderCompile(const char* source, int isPsxShader)
{
    (void)source; (void)isPsxShader;
    return 1;
}

static void Citro3D_SetShader(ShaderID shader)
{
    (void)shader;
}

static void Citro3D_Perspective3D(float fov, float width, float height, float zNear, float zFar)
{
    (void)fov; (void)width; (void)height; (void)zNear; (void)zFar;
}

static void Citro3D_Ortho2D(float left, float right, float bottom, float top, float znear, float zfar)
{
    (void)left; (void)right; (void)bottom; (void)top; (void)znear; (void)zfar;
}

static void Citro3D_SetPolygonOffset(float ofs)
{
    (void)ofs;
}

static void Citro3D_SetStencilMode(int drawPrim)
{
    (void)drawPrim;
}

static void Citro3D_EnableDepth(int enable)
{
    (void)enable;
}

static void Citro3D_SetViewPort(int x, int y, int width, int height)
{
    (void)x; (void)y; (void)width; (void)height;
}

static void Citro3D_SetWireframe(int enable)
{
    (void)enable;
}

static void Citro3D_PushDebugLabel(const char* label)
{
    (void)label;
}

static void Citro3D_PopDebugLabel(void)
{
}

// Initialize backends
static void InitBackends(void)
{
    if (s_backendsInitialized)
        return;

    // Software backend
    s_softwareBackend.init = Software_Init;
    s_softwareBackend.shutdown = Software_Shutdown;
    s_softwareBackend.beginFrame = Software_BeginFrame;
    s_softwareBackend.endFrame = Software_EndFrame;
    s_softwareBackend.frameSync = Software_FrameSync;
    s_softwareBackend.setBlendMode = Software_SetBlendMode;
    s_softwareBackend.setScissor = Software_SetScissor;
    s_softwareBackend.setTexture = Software_SetTexture;
    s_softwareBackend.setOverrideTextureSize = Software_SetOverrideTextureSize;
    s_softwareBackend.setupClipMode = Software_SetupClipMode;
    s_softwareBackend.setOffscreenState = Software_SetOffscreenState;
    s_softwareBackend.drawTriangles = Software_DrawTriangles;
    s_softwareBackend.updateVertexBuffer = Software_UpdateVertexBuffer;
    s_softwareBackend.clear = Software_Clear;
    s_softwareBackend.swapWindow = Software_SwapWindow;
    s_softwareBackend.copyVRAM = Software_CopyVRAM;
    s_softwareBackend.readVRAM = Software_ReadVRAM;
    s_softwareBackend.storeFrameBuffer = Software_StoreFrameBuffer;
    s_softwareBackend.updateVRAM = Software_UpdateVRAM;
    s_softwareBackend.readFramebufferDataToVRAM = Software_ReadFramebufferDataToVRAM;
    s_softwareBackend.createRGBATexture = Software_CreateRGBATexture;
    s_softwareBackend.destroyTexture = Software_DestroyTexture;
    s_softwareBackend.shaderCompile = Software_ShaderCompile;
    s_softwareBackend.setShader = Software_SetShader;
    s_softwareBackend.perspective3D = Software_Perspective3D;
    s_softwareBackend.ortho2D = Software_Ortho2D;
    s_softwareBackend.setPolygonOffset = Software_SetPolygonOffset;
    s_softwareBackend.setStencilMode = Software_SetStencilMode;
    s_softwareBackend.enableDepth = Software_EnableDepth;
    s_softwareBackend.setViewPort = Software_SetViewPort;
    s_softwareBackend.setWireframe = Software_SetWireframe;
    s_softwareBackend.pushDebugLabel = Software_PushDebugLabel;
    s_softwareBackend.popDebugLabel = Software_PopDebugLabel;

    // Citro3D backend
    s_citro3dBackend.init = Citro3D_Init;
    s_citro3dBackend.shutdown = Citro3D_Shutdown;
    s_citro3dBackend.beginFrame = Citro3D_BeginFrame;
    s_citro3dBackend.endFrame = Citro3D_EndFrame;
    s_citro3dBackend.frameSync = Citro3D_FrameSync;
    s_citro3dBackend.setBlendMode = Citro3D_SetBlendMode;
    s_citro3dBackend.setScissor = Citro3D_SetScissor;
    s_citro3dBackend.setTexture = Citro3D_SetTexture;
    s_citro3dBackend.setOverrideTextureSize = Citro3D_SetOverrideTextureSize;
    s_citro3dBackend.setupClipMode = Citro3D_SetupClipMode;
    s_citro3dBackend.setOffscreenState = Citro3D_SetOffscreenState;
    s_citro3dBackend.drawTriangles = Citro3D_DrawTriangles;
    s_citro3dBackend.updateVertexBuffer = Citro3D_UpdateVertexBuffer;
    s_citro3dBackend.clear = Citro3D_Clear;
    s_citro3dBackend.swapWindow = Citro3D_SwapWindow;
    s_citro3dBackend.copyVRAM = Citro3D_CopyVRAM;
    s_citro3dBackend.readVRAM = Citro3D_ReadVRAM;
    s_citro3dBackend.storeFrameBuffer = Citro3D_StoreFrameBuffer;
    s_citro3dBackend.updateVRAM = Citro3D_UpdateVRAM;
    s_citro3dBackend.readFramebufferDataToVRAM = Citro3D_ReadFramebufferDataToVRAM;
    s_citro3dBackend.createRGBATexture = Citro3D_CreateRGBATexture;
    s_citro3dBackend.destroyTexture = Citro3D_DestroyTexture;
    s_citro3dBackend.shaderCompile = Citro3D_ShaderCompile;
    s_citro3dBackend.setShader = Citro3D_SetShader;
    s_citro3dBackend.perspective3D = Citro3D_Perspective3D;
    s_citro3dBackend.ortho2D = Citro3D_Ortho2D;
    s_citro3dBackend.setPolygonOffset = Citro3D_SetPolygonOffset;
    s_citro3dBackend.setStencilMode = Citro3D_SetStencilMode;
    s_citro3dBackend.enableDepth = Citro3D_EnableDepth;
    s_citro3dBackend.setViewPort = Citro3D_SetViewPort;
    s_citro3dBackend.setWireframe = Citro3D_SetWireframe;
    s_citro3dBackend.pushDebugLabel = Citro3D_PushDebugLabel;
    s_citro3dBackend.popDebugLabel = Citro3D_PopDebugLabel;

    s_backendsInitialized = true;
}

RendererBackendType Renderer_GetBackendType(void)
{
    return s_backendType;
}

void Renderer_SetBackendType(RendererBackendType type)
{
    s_backendType = type;
}

RendererBackend* Renderer_GetBackend(void)
{
    InitBackends();
    return (s_backendType == RENDERER_CITRO3D) ? &s_citro3dBackend : &s_softwareBackend;
}

int Renderer_Initialize(void)
{
    InitBackends();
    RendererBackend* backend = Renderer_GetBackend();
    if (!backend->init)
        return 0;
    return backend->init();
}

void Renderer_Shutdown(void)
{
    RendererBackend* backend = Renderer_GetBackend();
    if (backend->shutdown)
        backend->shutdown();
}
