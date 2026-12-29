#ifndef RENDERER_BACKEND_H
#define RENDERER_BACKEND_H

#include "PsyX/PsyX_render.h"

#ifdef __cplusplus
extern "C" {
#endif

// Renderer backend types
typedef enum RendererBackendType
{
    RENDERER_SOFTWARE = 0,
    RENDERER_CITRO3D = 1,
} RendererBackendType;

// Backend API
typedef struct RendererBackend
{
    // Initialize the backend
    int (*init)(void);

    // Shutdown the backend
    void (*shutdown)(void);

    // Begin frame
    int (*beginFrame)(int vertexCount);

    // End frame
    void (*endFrame)(void);

    // Frame sync
    void (*frameSync)(void);

    // Set blend mode
    void (*setBlendMode)(BlendMode blendMode);

    // Set scissor
    void (*setScissor)(int enabled, int x0, int y0, int x1, int y1);

    // Set texture
    void (*setTexture)(TextureID texture, TexFormat texFormat);

    // Set override texture size
    void (*setOverrideTextureSize)(int width, int height);

    // Set clip mode
    void (*setupClipMode)(const RECT16* clipRect, int enable);

    // Set offscreen state
    void (*setOffscreenState)(const RECT16* offscreenRect, int enable);

    // Draw triangles
    void (*drawTriangles)(int startVertex, int triangleCount);

    // Update vertex buffer
    void (*updateVertexBuffer)(const GrVertex* vertices, int count);

    // Clear
    void (*clear)(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b);

    // Swap window
    void (*swapWindow)(void);

    // VRAM operations
    void (*copyVRAM)(unsigned short* src, int x, int y, int w, int h, int dst_x, int dst_y);
    void (*readVRAM)(unsigned short* dst, int x, int y, int dst_w, int dst_h);
    void (*storeFrameBuffer)(int x, int y, int w, int h);
    void (*updateVRAM)(void);
    void (*readFramebufferDataToVRAM)(void);

    // Texture management
    TextureID (*createRGBATexture)(int width, int height, u_char* data);
    void (*destroyTexture)(TextureID texture);

    // Shader (stub for compatibility)
    ShaderID (*shaderCompile)(const char* source, int isPsxShader);
    void (*setShader)(ShaderID shader);

    // Other
    void (*perspective3D)(float fov, float width, float height, float zNear, float zFar);
    void (*ortho2D)(float left, float right, float bottom, float top, float znear, float zfar);
    void (*setPolygonOffset)(float ofs);
    void (*setStencilMode)(int drawPrim);
    void (*enableDepth)(int enable);
    void (*setViewPort)(int x, int y, int width, int height);
    void (*setWireframe)(int enable);
    void (*pushDebugLabel)(const char* label);
    void (*popDebugLabel)(void);
} RendererBackend;

// Get active backend
RendererBackendType Renderer_GetBackendType(void);

// Set backend type (call before initialization)
void Renderer_SetBackendType(RendererBackendType type);

// Get the backend instance
RendererBackend* Renderer_GetBackend(void);

// Initialize active backend
int Renderer_Initialize(void);

// Shutdown active backend
void Renderer_Shutdown(void);

#ifdef __cplusplus
}
#endif

#endif // RENDERER_BACKEND_H