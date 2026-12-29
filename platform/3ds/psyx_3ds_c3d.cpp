// Citro3D/PICA200 backend for the REDRIVER2 3DS port.
// This file is pure GPU plumbing: frame state, the linear vertex buffer,
// the VRAM/custom texture caches and Citro3D draw submission.
// All PSX-specific knowledge (VRAM layout, screen mapping, vertex conversion)
// lives in psyx_3ds_render_stub.cpp.

// devkitARM's libstdc++ lacks <cmath>; make the C-compat headers (math.h,
// stdio.h, ...) resolve to the plain C headers instead of the std:: wrappers.
#define _GLIBCXX_INCLUDE_NEXT_C_HEADERS 1

#include <3ds.h>
#include <3ds/svc.h>
#include <3ds/allocator/linear.h>
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psyx_3ds_c3d.h"
#include "vram_cache_state.h"
#include "texture_coords.h"
#include "shaders/psx_shbin.h"
#include "assets/menu_background.h"
extern "C" {
extern const u8 psx_shbin[];
extern const u32 psx_shbin_size;
}

extern "C" void R2_3DS_Trace(const char* fmt, ...);

static u32 s_currentFrame = 0;


#define R2C3D_SCREEN_W 400
#define R2C3D_SCREEN_H 240

// The 3DS top screen framebuffer is stored sideways: 240 pixels wide by 400
// pixels tall in memory. The GPU renders directly into that rotated layout and
// the projection matrix (Mtx_OrthoTilt) handles the 90-degree rotation.
#define R2C3D_FB_W GSP_SCREEN_WIDTH       // 240
#define R2C3D_FB_H GSP_SCREEN_HEIGHT_TOP  // 400

// TEV environment presets.
enum
{
    R2_ENV_FLAT = 0,   // untextured: color = vertex color
    R2_ENV_TEX  = 1,   // textured: color = tex * vertex color (x2), alpha = texA * vA
    R2_ENV_COUNT
};

static bool s_active = false;
static bool s_failed = false;
static bool s_frameActive = false;
static int s_projectionUniform = -1;

static shaderProgram_s s_program;
static DVLB_s* s_dvlb = NULL;
static C3D_RenderTarget* s_target = NULL;
static C3D_RenderTarget* s_bottomTarget = NULL;
static C3D_Tex s_menuBackground;
static bool s_menuBackgroundReady=false;
static int s_screenWidth=400;
static bool s_bottomActive=false;
// The lower map is deliberately rendered every other game frame.  Keep the
// already-presented LCD buffer when it was not redrawn; resubmitting the same
// RGB8 buffer still costs a full PPF transfer on Old3DS.
static bool s_bottomDirty=false;
static u16 s_consoleScratch[320*240];
bool R2C3D_BottomActive() { return s_bottomActive; }
static void R2C3D_BootStage(const char* stage)
{
    printf("GPU: %s\n",stage);
    fflush(stdout);
    gfxFlushBuffers();
    R2_3DS_Trace("GPU boot: %s",stage);
}
static const u32 s_displayTransferFlags =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB8) |
    GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);

static LightEvent s_transferDone;
static void R2C3D_TransferDone(void*) { LightEvent_Signal(&s_transferDone); }

static void R2C3D_StopOnGpuError(const char* stage)
{
    if (s_bottomActive) consoleInit(GFX_BOTTOM,NULL);
    R2C3D_BootStage(stage);
    printf("\nGPU arrete: delai depasse / erreur.\nPhoto de cet ecran SVP.\nSTART: fermer le programme\n");
    fflush(stdout);
    gfxFlushBuffers();
    // Do not call Citro3D cleanup or its APT suspend hook with a stuck queue.
    // Keep input polling alive and let the OS reclaim the process on START.
    for (;;)
    {
        hidScanInput();
        if (hidKeysDown() & KEY_START) svcExitProcess();
        svcSleepThread(16000000);
    }
}

static bool R2C3D_BeginFrameBounded()
{
    const u64 deadline=svcGetSystemTick()+2ULL*SYSCLOCK_ARM11;
    do
    {
        if (C3D_FrameBegin(C3D_FRAME_NONBLOCK)) return true;
        svcSleepThread(100000);
    } while (svcGetSystemTick()<deadline);
    R2C3D_StopOnGpuError("TIMEOUT file GPU (avant transfert)");
    return false;
}

static void R2C3D_PresentCompletedTarget(C3D_RenderTarget* target, gfxScreen_t screen)
{
    static bool firstTransfer=true;
    // The target is deliberately not linked to Citro3D's asynchronous LCD
    // callback. Wait for rendering, transfer, then publish the completed buffer.
    u32* destination=(u32*)gfxGetFramebuffer(screen,GFX_LEFT,NULL,NULL);
    if (!destination || !target) return;
    const u32 dimensions=GX_BUFFER_DIM(target->frameBuf.width,target->frameBuf.height);
    if (firstTransfer) R2C3D_BootStage("rendu OK, transfert RGBA8");
    LightEvent_Clear(&s_transferDone);
    // Submit directly, outside Citro3D's queue: its synchronous helper waits
    // indefinitely and does not expose a failed GSP submission to the caller.
    u32 command[8]={0x01000103,(u32)target->frameBuf.colorBuf,(u32)destination,
        dimensions,dimensions,s_displayTransferFlags,0,0};
    Result result=gspSubmitGxCommand(command);
    if (R_FAILED(result))
    {
        R2_3DS_Trace("display submit rc=0x%08lx",(unsigned long)result);
        R2C3D_StopOnGpuError("ERREUR soumission transfert");
    }
    if (LightEvent_WaitTimeout(&s_transferDone,2000000000LL)!=0)
        R2C3D_StopOnGpuError("TIMEOUT transfert PPF (rendu OK)");
    if (firstTransfer) R2C3D_BootStage("transfert OK, presentation");
    gfxScreenSwapBuffers(screen,false);
    firstTransfer=false;
}
static C3D_AttrInfo s_attrInfo;
static C3D_BufInfo s_bufInfo;
static C3D_TexEnv s_env[R2_ENV_COUNT];

// Linear vertex buffer (grown on demand, never shrunk).
static R2GpuVertex* s_vbo = NULL;
static u32 s_vboCapacity = 0;   // in vertices
static u32 s_vboFrameBytes = 0; // bytes written by the current frame
static const u32 s_vboStride = sizeof(R2GpuVertex);

// ---- VRAM texture cache -------------------------------------------------
// Key: format(2) | tx(10) | ty(10) | clutX(10) | clutY(10)
#ifndef REDRIVER2_3DS_VRAM_CACHE_SIZE
#define REDRIVER2_3DS_VRAM_CACHE_SIZE 128
#endif
#define R2_VRAM_CACHE_SIZE REDRIVER2_3DS_VRAM_CACHE_SIZE

struct R2VramTexEntry : R2VramCacheState
{
    C3D_Tex* tex;
};

static R2VramTexEntry s_vramCache[R2_VRAM_CACHE_SIZE];
// ---- custom texture cache ----------------------------------------------
#define R2_CUSTOM_CACHE_SIZE 64

struct R2CustomTexEntry
{
    u32 id;
    C3D_Tex* tex;
    bool valid;
};

static R2CustomTexEntry s_customCache[R2_CUSTOM_CACHE_SIZE];
static int s_customCacheNext = 0;

// ---- cached render state (avoid redundant command-buffer writes) --------
static int s_lastBlend = -1;
static int s_lastScissor = -1;
static int s_lastScissorRect[4] = { -1, -1, -1, -1 };
static int s_lastTexMode = -1;
static int s_lastBoundTex = -1;
static bool s_lastAlphaTest = false;
// -------------------------------------------------------------------------

static void R2C3D_BuildTexEnvs()
{
    // FLAT: rgb = vertex color, alpha = vertex alpha.
    C3D_TexEnvInit(&s_env[R2_ENV_FLAT]);
    C3D_TexEnvSrc(&s_env[R2_ENV_FLAT], C3D_Both, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(&s_env[R2_ENV_FLAT], C3D_Both, GPU_REPLACE);

    // TEX: rgb = texture * vertex color * 2 (matches PSX (c5*m)>>7 modulation),
    //       alpha = texture alpha * vertex alpha.
    C3D_TexEnvInit(&s_env[R2_ENV_TEX]);
    C3D_TexEnvSrc(&s_env[R2_ENV_TEX], C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(&s_env[R2_ENV_TEX], C3D_RGB, GPU_MODULATE);
    C3D_TexEnvScale(&s_env[R2_ENV_TEX], C3D_RGB, GPU_TEVSCALE_2);
    C3D_TexEnvSrc(&s_env[R2_ENV_TEX], C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(&s_env[R2_ENV_TEX], C3D_Alpha, GPU_MODULATE);
}

static bool R2C3D_InitShader()
{
    s_dvlb = DVLB_ParseFile((u32*)psx_shbin, psx_shbin_size);
    if (!s_dvlb || s_dvlb->numDVLE < 1)
        return false;

    if (shaderProgramInit(&s_program) != 0)
        return false;
    if (shaderProgramSetVsh(&s_program, &s_dvlb->DVLE[0]) != 0)
        return false;

    C3D_BindProgram(&s_program);
    s_projectionUniform = shaderInstanceGetUniformLocation(s_program.vertexShader, "projMtx");
    if (s_projectionUniform < 0) return false;
    return true;
}

static bool R2C3D_EnsureVbo(u32 vertCount)
{
    if (vertCount <= s_vboCapacity)
        return true;

    // Grow geometrically and retain the working buffer if allocation fails.
    // BeginFrame has already waited for the previous GPU command list.
    u32 want = s_vboCapacity ? s_vboCapacity : 8192;
    while (want < vertCount)
        want *= 2;
    R2GpuVertex* grown = (R2GpuVertex*)linearAlloc((size_t)want * s_vboStride);
    if (!grown && want != vertCount)
    {
        want = vertCount;
        grown = (R2GpuVertex*)linearAlloc((size_t)want * s_vboStride);
    }
    if (!grown)
        return s_vbo != NULL;
    if (s_vbo)
        linearFree(s_vbo);
    s_vbo = grown;
    s_vboCapacity = want;
    BufInfo_Init(&s_bufInfo);
    BufInfo_Add(&s_bufInfo, s_vbo, s_vboStride, 3, 0x210);
    C3D_SetBufInfo(&s_bufInfo);
    return true;
}

bool R2C3D_Active()
{
    return s_active;
}

bool R2C3D_Init()
{
    if (s_active || s_failed)
        return s_active;

    R2C3D_BootStage("initialisation Citro3D");
    if (!C3D_Init(1 << 20)) // 1 MiB command buffer
    {
        s_failed = true;
        return false;
    }

    AttrInfo_Init(&s_attrInfo);
    AttrInfo_AddLoader(&s_attrInfo, 0, GPU_FLOAT, 2);         // v0 position xy
    AttrInfo_AddLoader(&s_attrInfo, 1, GPU_UNSIGNED_BYTE, 4); // v1 color rgba
    AttrInfo_AddLoader(&s_attrInfo, 2, GPU_FLOAT, 2);         // v2 texcoord uv
    C3D_SetAttrInfo(&s_attrInfo);

    R2C3D_BootStage("chargement shader");
    if (!R2C3D_InitShader())
    {
        s_failed = true;
        C3D_Fini();
        return false;
    }

    R2C3D_BootStage("creation framebuffer");
    // REDRIVER2 uses painter order and never reads depth or stencil. Avoid
    // allocating and writing a depth buffer on the bandwidth-limited Old3DS.
    s_target = C3D_RenderTargetCreate(R2C3D_FB_W, R2C3D_FB_H,
                                      GPU_RB_RGB8, -1);
    if (!s_target)
    {
        s_failed = true;
        C3D_Fini();
        return false;
    }
    s_bottomTarget=C3D_RenderTargetCreate(240,320,GPU_RB_RGB8,-1);
    if (!s_bottomTarget) { C3D_RenderTargetDelete(s_target); s_target=NULL; C3D_Fini(); s_failed=true; return false; }
    gfxSetDoubleBuffering(GFX_BOTTOM,true);
    // Match the native RGBA8/D24S8 target used by the SDK examples.
    // Output is transferred explicitly by R2C3D_PresentCompletedTarget.
    LightEvent_Init(&s_transferDone,RESET_STICKY);
    gspSetEventCallback(GSPGPU_EVENT_PPF,R2C3D_TransferDone,NULL,false);

    R2C3D_BuildTexEnvs();

    memset(s_vramCache, 0, sizeof(s_vramCache));
    memset(s_customCache, 0, sizeof(s_customCache));

    s_active = true;
    s_menuBackgroundReady=C3D_TexInit(&s_menuBackground,256,128,GPU_RGBA5551);
    if (s_menuBackgroundReady) {
        C3D_TexUpload(&s_menuBackground,menuBackground);
        C3D_TexFlush(&s_menuBackground);
        C3D_TexSetFilter(&s_menuBackground,GPU_LINEAR,GPU_LINEAR);
        C3D_TexSetWrap(&s_menuBackground,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    }
    R2C3D_BootStage("initialisation OK");
    return true;
}

void R2C3D_Shutdown()
{
    if (!s_active)
        return;

    // EndFrame submits asynchronously; always retire an active frame before
    // releasing textures, buffers, or the C3D context. The old condition was
    // inverted and could free resources while the GPU still referenced them.
    if (s_frameActive)
    {
        C3D_FrameEnd(0);
        s_frameActive = false;
    }
    else if (C3D_FrameBegin(0))
    {
        C3D_FrameEnd(0);
    }
    gspWaitForP3D();
    // Do not leave a PPF callback pointing at a renderer being destroyed.
    gspSetEventCallback(GSPGPU_EVENT_PPF, NULL, NULL, false);

    for (int i = 0; i < R2_VRAM_CACHE_SIZE; i++)
        if (s_vramCache[i].tex)
        {
            C3D_TexDelete(s_vramCache[i].tex);
            free(s_vramCache[i].tex);
        }
    for (int i = 0; i < R2_CUSTOM_CACHE_SIZE; i++)
        if (s_customCache[i].tex)
        {
            C3D_TexDelete(s_customCache[i].tex);
            free(s_customCache[i].tex);
        }

    if (s_menuBackgroundReady) C3D_TexDelete(&s_menuBackground);
    s_menuBackgroundReady=false;
    if (s_bottomTarget) C3D_RenderTargetDelete(s_bottomTarget);
    s_bottomTarget=NULL;
    if (s_target)
        C3D_RenderTargetDelete(s_target);
    s_target = NULL;
    if (s_vbo)
    {
        linearFree(s_vbo);
        s_vbo = NULL;
        s_vboCapacity = 0;
        s_vboFrameBytes = 0;
    }
    shaderProgramFree(&s_program);
    if (s_dvlb)
        DVLB_Free(s_dvlb);
    s_dvlb = NULL;
    C3D_Fini();
    s_active = false;
    s_frameActive = false;
}

bool R2C3D_BeginFrame(u32 vertCount)
{
    if (s_frameActive)
        return false;

    s_currentFrame++;

    // Wait for GPU completion before resizing/writing its previous VBO or
    // updating cached textures. NONBLOCK used to drop complete game frames.
    if (!R2C3D_BeginFrameBounded())
    {
        return false;
    }
    if (!R2C3D_EnsureVbo(vertCount))
    {
        C3D_FrameEnd(0);
        return false;
    }
    s_vboFrameBytes = vertCount * s_vboStride;
    C3D_BindProgram(&s_program);
    C3D_SetAttrInfo(&s_attrInfo);
    C3D_SetBufInfo(&s_bufInfo);
    s_screenWidth=400;
    C3D_FrameDrawOn(s_target);
    s_frameActive = true;

    // C3D_FrameDrawOn already sets the viewport to the render target's rotated
    // dimensions (240x400); do NOT override it with landscape 400x240.
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    // Painter ordering: accept all fragments and write only the color buffer.
    C3D_DepthMap(true, -1.0f, 0.0f);
    // No REDRIVER2 primitive uses depth ordering; painter order is preserved
    // by the recorded draw list. Keep the depth unit completely disabled.
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_EarlyDepthTest(false, GPU_EARLYDEPTH_GREATER, 0);
    C3D_StencilTest(false, GPU_ALWAYS, 0, 0xff, 0xff);
    C3D_FragOpMode(GPU_FRAGOPMODE_GL);
    for (int stage=1; stage<6; ++stage)
        C3D_TexEnvInit(C3D_GetTexEnv(stage));
    C3D_CullFace(GPU_CULL_NONE);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);

    // Ortho projection in screen pixels (0..400, 0..240, y down) rotated 90
    // degrees counter-clockwise to land in the sideways 240x400 framebuffer.
    // Y is NOT flipped in projection; we handle Y-flip in vertex coordinates instead.
    // This avoids scissor/coordinate issues with Y-flip in projection matrix.
    C3D_Mtx mtx;
    Mtx_OrthoTilt(&mtx, 0.0f, (float)R2C3D_SCREEN_W, 0.0f, (float)R2C3D_SCREEN_H,
                  1.0f, -1.0f, false);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_projectionUniform, &mtx);

    // Clear to black (matches the software memset of the color buffer).
    C3D_RenderTargetClear(s_target, C3D_CLEAR_COLOR, 0, 0);

    s_lastBlend = -1;
    s_lastScissor = 0;
    for (int i = 0; i < 4; i++)
        s_lastScissorRect[i] = -1;
    s_lastTexMode = -1;
    s_lastBoundTex = -1;
    s_lastAlphaTest = false;
    return true;
}

void R2C3D_SelectScreen(bool bottom)
{
    s_screenWidth=bottom ? 320 : 400;
    C3D_FrameDrawOn(bottom ? s_bottomTarget : s_target);
    C3D_Mtx mtx;
    Mtx_OrthoTilt(&mtx,0.0f,(float)s_screenWidth,0.0f,240.0f,1.0f,-1.0f,false);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,s_projectionUniform,&mtx);
    C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
    s_lastScissor=-1;
    if (bottom) {
        if (!s_bottomActive)
        {
            // consoleInit switches the LCD to RGB565 and retains a framebuffer
            // pointer. Give remaining legacy printf calls private storage before
            // handing both display buffers to the RGB8 GPU transfer path.
            PrintConsole* textConsole=consoleSelect(NULL);
            if (textConsole) textConsole->frameBuffer=s_consoleScratch;
            consoleSelect(textConsole);
            gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
            gfxSetDoubleBuffering(GFX_BOTTOM,true);
        }
        s_bottomActive=true;
        s_bottomDirty=true;
        C3D_RenderTargetClear(s_bottomTarget,C3D_CLEAR_COLOR,0x989074ff,0);
    }
}

void R2C3D_DrawMenuBackground(u32 base)
{
    if (!s_menuBackgroundReady || base+6>s_vboCapacity) return;
    const float xs[6]={0,320,0,0,320,320},ys[6]={0,0,240,240,0,240};
    for (int i=0;i<6;i++) {
        R2GpuVertex& v=s_vbo[base+i];v.x=xs[i];v.y=240-ys[i];
        v.r=v.g=v.b=128;v.a=255;
        v.u=(0.5f+(xs[i]/320.0f)*(menuBackgroundWidth-1))/256.0f;
        v.v=1.0f-(0.5f+(ys[i]/240.0f)*(menuBackgroundHeight-1))/128.0f;
    }
    R2C3D_SetScissor(0,0,0,0,0);
    R2C3D_SetBlend(0);R2C3D_SetAlphaTest(0);R2C3D_SetTexEnv(1);
    C3D_TexBind(0,&s_menuBackground);
    s_lastBoundTex=-1;
    R2C3D_Draw(base,6);
}

static int s_displayFps = -1;
void R2C3D_SetFps(unsigned fps) { s_displayFps = fps > 99 ? 99 : (int)fps; }

void R2C3D_DrawFps(u32 base)
{
    if (base > s_vboCapacity || R2C3D_FPS_VERTICES > s_vboCapacity-base) return;
    static const u16 digits[10]={075557,026227,071747,071717,055711,074717,074757,071111,075757,075717};
    const u16 glyphs[6]={074744,075744,074717,0,
        s_displayFps<0 ? (u16)000700 : digits[s_displayFps/10],
        s_displayFps<0 ? (u16)000700 : digits[s_displayFps%10]};
    u32 count=0;
    auto quad=[&](float x,float y,float w,float h,u8 r,u8 g,u8 b) {
        const float xs[6]={x,x+w,x,x,x+w,x+w},ys[6]={y,y,y+h,y+h,y,y+h};
        for (int i=0;i<6;i++) {
            R2GpuVertex& v=s_vbo[base+count++];
            v.x=xs[i];v.y=240-ys[i];v.r=r;v.g=g;v.b=b;v.a=255;v.u=v.v=0;
        }
    };
    quad(266,0,54,14,24,24,20);
    for (int c=0;c<6;c++) for (int y=0;y<5;y++) for (int x=0;x<3;x++)
        if (glyphs[c] & (1u<<((4-y)*3+2-x)))
            quad(270+c*8+x*2,2+y*2,2,2,255,235,165);
    R2C3D_SetScissor(0,0,0,0,0);
    R2C3D_SetBlend(0);R2C3D_SetAlphaTest(0);R2C3D_SetTexEnv(0);
    R2C3D_Draw(base,count);
}

void R2C3D_EndFrame()
{
    if (!s_frameActive)
        return;
    s_frameActive = false;
    extern void R2_3DS_PacePresentation();
    R2_3DS_PacePresentation();
    // Flush only the bytes written this frame. Textures are flushed when they
    // are uploaded, so the global linear-heap flush is unnecessary and very
    // expensive on Old3DS.
    if (s_vbo && s_vboFrameBytes)
        GSPGPU_FlushDataCache(s_vbo, s_vboFrameBytes);
    C3D_FrameEnd(GX_CMDLIST_FLUSH);
    // Retire both screens together. This empty frame has no CPU buffer writes,
    // so only command-list flushing is needed; avoid two more full-heap flushes.
    R2C3D_BeginFrameBounded();
    C3D_FrameEnd(GX_CMDLIST_FLUSH);
    R2C3D_PresentCompletedTarget(s_target,GFX_TOP);
    if (s_bottomActive && s_bottomDirty)
    {
        R2C3D_PresentCompletedTarget(s_bottomTarget,GFX_BOTTOM);
        s_bottomDirty=false;
    }

}

void R2C3D_FrameSync()
{
    C3D_FrameSync();
}

bool R2C3D_SaveSnapshot(const char* path, bool bottom)
{
    if (!s_active || s_frameActive) return false;
    C3D_FrameSync(); C3D_FrameSync();
    const int screenWidth=bottom ? 320 : 400;
    u16 width, height;
    const u8* display = gfxGetFramebuffer(bottom ? GFX_BOTTOM : GFX_TOP,GFX_LEFT,&width,&height);
    if (!display) return false;
    GSPGPU_InvalidateDataCache(display,screenWidth*240*3);
    FILE* file = fopen(path,"wb");
    if (!file) return false;
    fprintf(file,"P6\n%d 240\n255\n",screenWidth);
    u8 row[400*3];
    for (int y=0;y<240;y++)
    {
        for (int x=0;x<screenWidth;x++)
        {
            const u8* pixel=display+(x*240+239-y)*3;
            row[x*3]=pixel[2]; row[x*3+1]=pixel[1]; row[x*3+2]=pixel[0];
        }
        fwrite(row,1,screenWidth*3,file);
    }
    fclose(file);
    return true;
}

R2GpuVertex* R2C3D_VboData()
{
    return s_vbo;
}

u32 R2C3D_VboCapacity()
{
    return s_vboCapacity;
}

// ---- per-draw state ------------------------------------------------------

void R2C3D_SetBlend(int blendMode)
{
    if (blendMode == s_lastBlend)
        return;
    s_lastBlend = blendMode;

    switch (blendMode)
    {
    case 1: // BM_AVERAGE: src*0.5 + dst*0.5 via vertex alpha = 0.5
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
                      GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                      GPU_ONE, GPU_ZERO);
        break;
    case 2: // BM_ADD
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
                      GPU_ONE, GPU_ONE, GPU_ONE, GPU_ZERO);
        break;
    case 3: // BM_SUBTRACT: dst - src
        C3D_AlphaBlend(GPU_BLEND_REVERSE_SUBTRACT, GPU_BLEND_ADD,
                      GPU_ONE, GPU_ONE, GPU_ONE, GPU_ZERO);
        break;
    case 4: // BM_ADD_QUATER_SOURCE: dst + src*0.25 via vertex alpha
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
                      GPU_SRC_ALPHA, GPU_ONE, GPU_ONE, GPU_ZERO);
        break;
    case 0: // BM_NONE
    default:
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
                      GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        break;
    }
}

void R2C3D_SetOverlayBlend()
{
    // Custom RGBA overlays always composite src-over (software PutOverlayPixel
    // ignores the blend mode), alpha = texture alpha (vertex alpha = 255).
    if (s_lastBlend == -2)
        return;
    s_lastBlend = -2;
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
                  GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                  GPU_ONE, GPU_ZERO);
}

void R2C3D_SetScissor(int enabled, int x0, int y0, int x1, int y1)
{
    if (!enabled)
    {
        if (s_lastScissor == 0)
            return;
        s_lastScissor = 0;
        C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
        return;
    }

    if (s_lastScissor == 1 &&
        s_lastScissorRect[0] == x0 && s_lastScissorRect[1] == y0 &&
        s_lastScissorRect[2] == x1 && s_lastScissorRect[3] == y1)
        return;

    // Clip to the real 240x400 framebuffer bounds and rotate the screen-space
    // rectangle (x: 0..400, y: 0..240) into framebuffer space:
    //   fb_x = screen_height - screen_y, fb_y = screen_width - screen_x.
    // Vertex Y is inverted before the tilted projection, so clipping must
    // invert the same axis. Otherwise a bottom-right minimap clips at top-right.
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s_screenWidth) x1 = s_screenWidth;
    if (y1 > R2C3D_SCREEN_H) y1 = R2C3D_SCREEN_H;
    if (x1 <= x0 || y1 <= y0)
        return;

    s_lastScissor = 1;
    s_lastScissorRect[0] = x0;
    s_lastScissorRect[1] = y0;
    s_lastScissorRect[2] = x1;
    s_lastScissorRect[3] = y1;
    const R2FramebufferRect rect = R2RotateScreenScissor(x0, y0, x1, y1,
        s_screenWidth, R2C3D_SCREEN_H);
    C3D_SetScissor(GPU_SCISSOR_NORMAL,
        (u32)rect.x0, (u32)rect.y0, (u32)rect.x1, (u32)rect.y1);
}

void R2C3D_SetTexEnv(int mode) // 0=flat, 1=textured
{
    if (mode == s_lastTexMode)
        return;
    s_lastTexMode = mode;
    C3D_SetTexEnv(0, &s_env[mode ? R2_ENV_TEX : R2_ENV_FLAT]);
}

void R2C3D_SetAlphaTest(int on)
{
    if (on == (int)s_lastAlphaTest)
        return;
    s_lastAlphaTest = on;
    // Fragment alpha > 0: rejects fully transparent texels (VRAM index-0
    // black texels and remapped custom alphas), passes everything else.
    C3D_AlphaTest(on != 0, GPU_GREATER, 0);
}

void R2C3D_Draw(int first, int count)
{
    C3D_DrawArrays(GPU_TRIANGLES, first, count);
}

// ---- VRAM texture cache ---------------------------------------------------

static int R2_VramFindSlot(u64 key)
{
    return R2CacheFind(s_vramCache, key);
}

void* R2C3D_VramGet(u64 key, int* needCompose)
{
    int slot = R2_VramFindSlot(key);
    if (slot < 0)
    {
        slot = R2CacheVictim(s_vramCache, s_currentFrame);
        if (slot < 0)
        {
            *needCompose = 0;
            return NULL;
        }
        R2VramTexEntry& e = s_vramCache[slot];
        // Reuse the allocation, but keep the reservation searchable until the
        // upload succeeds. Invalidate the binding even if the slot is reused.
        e.key = key;
        e.occupied = true;
        e.valid = false;
        s_lastBoundTex = -1;
    }

    R2VramTexEntry& e = s_vramCache[slot];
    e.lastFrame = s_currentFrame;
    *needCompose = !e.valid;
    return e.valid ? e.tex : NULL;
}
void R2C3D_VramSetFootprint(u64 key, int format, int tx, int ty, int clutX, int clutY)
{
    int slot = R2_VramFindSlot(key);
    if (slot < 0)
        return;

    R2VramTexEntry& e = s_vramCache[slot];
    // Page region actually read: 256x256 texels, but indexed formats read
    // half/quarter width in VRAM pixels.
    int pageW = (format == 0 /*TF_4*/) ? 64 : (format == 1 /*TF_8*/) ? 128 : 256;
    e.pageX0 = tx; e.pageY0 = ty;
    e.pageX1 = tx + pageW; e.pageY1 = ty + 256;
    if (format == 0)
    {
        e.clutX0 = clutX; e.clutX1 = clutX + 16; e.clutY0 = clutY; e.clutY1 = clutY + 1;
    }
    else if (format == 1)
    {
        e.clutX0 = clutX; e.clutX1 = clutX + 256; e.clutY0 = clutY; e.clutY1 = clutY + 1;
    }
    else
    {
        e.clutX0 = e.clutX1 = e.clutY0 = e.clutY1 = 0;
    }
}

void R2C3D_VramUpload(u64 key, const void* rgba5551)
{
    int slot = R2_VramFindSlot(key);
    if (slot < 0)
        return;

    R2VramTexEntry& e = s_vramCache[slot];
    if (!e.tex)
    {
        e.tex = (C3D_Tex*)malloc(sizeof(C3D_Tex));
        if (!e.tex)
            return;
        if (!C3D_TexInit(e.tex, R2C3D_VRAM_TEX_SIZE, R2C3D_VRAM_TEX_SIZE, GPU_RGBA5551))
        {
            free(e.tex);
            e.tex = NULL;
            return;
        }
        C3D_TexSetFilter(e.tex, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(e.tex, GPU_REPEAT, GPU_REPEAT);
    }
    C3D_TexUpload(e.tex, rgba5551);
    C3D_TexFlush(e.tex);
    e.valid = true;
    e.lastFrame = s_currentFrame;
}

bool R2C3D_BindVramTex(u64 key)
{
    int slot = R2_VramFindSlot(key);
    if (slot < 0 || !s_vramCache[slot].valid || !s_vramCache[slot].tex)
        return false;
    if ((slot + 1) == s_lastBoundTex)
        return true;
    s_lastBoundTex = slot + 1;
    C3D_TexBind(0, s_vramCache[slot].tex);
    return true;
}

void R2C3D_VramInvalidateRect(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    // Invalidate immediately, including writes between scenes. An upload
    // clears only its own stale flag, so it is composed once per VRAM change.
    for (int i = 0; i < R2_VRAM_CACHE_SIZE; i++)
        s_vramCache[i].Invalidate(x, y, x + w, y + h);
}

void R2C3D_VramFrameReset()
{
    // Invalidation persists across scene boundaries; nothing to discard.
}
// ---- custom RGBA textures -------------------------------------------------

static int R2_CustomFindSlot(u32 id)
{
    for (int i = 0; i < R2_CUSTOM_CACHE_SIZE; i++)
        if (s_customCache[i].valid && s_customCache[i].id == id)
            return i;
    return -1;
}

static void R2_FreeCustomSlot(int slot)
{
    if (s_customCache[slot].tex)
    {
        if (!s_frameActive && C3D_FrameBegin(0))
            C3D_FrameEnd(0);
        C3D_TexDelete(s_customCache[slot].tex);
        free(s_customCache[slot].tex);
    }
    s_customCache[slot].tex = NULL;
    s_customCache[slot].valid = false;
    s_customCache[slot].id = 0;
    s_lastBoundTex = -1;
}

void R2C3D_CustomCreate(u32 id, int width, int height, const u8* rgba)
{
    if (id == 0 || !rgba || width <= 0 || height <= 0 || width > 1024 || height > 1024)
        return;

    int slot = R2_CustomFindSlot(id);
    if (slot < 0)
    {
        slot = s_customCacheNext;
        s_customCacheNext = (s_customCacheNext + 1) % R2_CUSTOM_CACHE_SIZE;
        R2_FreeCustomSlot(slot);
    }

    // PICA200 requires power-of-two dimensions: pad with transparent black.
    const int pw = R2PaddedTextureSize(width);
    const int ph = R2PaddedTextureSize(height);
    const int imgSize = pw * ph * 4;
    u8* padded = (u8*)malloc(imgSize);
    if (!padded)
        return;
    memset(padded, 0, imgSize);

    // Remap alpha to the exact software quantization
    // (a<48 -> reject(0), a<220 -> 220, else 255) so the GPU blend reproduces
    // PutOverlayPixel's effective alpha bit-for-bit.
    static u8 alphaLut[256];
    static bool lutReady = false;
    if (!lutReady)
    {
        for (int i = 0; i < 256; i++)
            alphaLut[i] = i < 48 ? 0 : (i < 220 ? 220 : 255);
        lutReady = true;
    }

    // PICA200 textures are stored in 8x8 Morton tiles, and GPU_RGBA8 texels
    // are 32-bit little-endian 0xRRGGBBAA (memory bytes: A, B, G, R).
    static const u8 spread3[8] = { 0, 1, 4, 5, 16, 17, 20, 21 };
    u16 xoff[1024];
    for (int x = 0; x < pw; x++)
        xoff[x] = (u16)(((x >> 3) << 6) | spread3[x & 7]);

    const int tilesPerRow = pw >> 3;
    for (int y = 0; y < height; y++)
    {
        const u8* src = rgba + (size_t)y * width * 4;
        const size_t rowBase = ((size_t)(y >> 3) * (size_t)tilesPerRow) * 64 * 4 +
                               (size_t)(spread3[y & 7] << 1) * 4;
        for (int x = 0; x < width; x++)
        {
            u8* d = padded + rowBase + (size_t)xoff[x] * 4;
            d[0] = alphaLut[src[x * 4 + 3]];
            d[1] = src[x * 4 + 2];
            d[2] = src[x * 4 + 1];
            d[3] = src[x * 4 + 0];
        }
    }

    C3D_Tex* tex = (C3D_Tex*)malloc(sizeof(C3D_Tex));
    if (!tex || !C3D_TexInit(tex, (u16)pw, (u16)ph, GPU_RGBA8))
    {
        free(tex);
        free(padded);
        return;
    }
    C3D_TexSetFilter(tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexUpload(tex, padded);
    C3D_TexFlush(tex);
    free(padded);

    R2_FreeCustomSlot(slot);
    s_customCache[slot].tex = tex;
    s_customCache[slot].id = id;
    s_customCache[slot].valid = true;
}

void R2C3D_CustomDestroy(u32 id)
{
    int slot = R2_CustomFindSlot(id);
    if (slot < 0)
        return;
    R2_FreeCustomSlot(slot);
}

// Returns the C3D_Tex for a custom texture id, or NULL when missing.
// The caller must skip drawing the item in that case (software rejects all
// pixels of a missing custom texture).
void* R2C3D_CustomBind(u32 id)
{
    int slot = R2_CustomFindSlot(id);
    if (slot < 0 || !s_customCache[slot].tex)
        return NULL;
    if ((1000 + slot) != s_lastBoundTex)
    {
        s_lastBoundTex = 1000 + slot;
        C3D_TexBind(0, s_customCache[slot].tex);
    }
    return s_customCache[slot].tex;
}

// ---- readback ------------------------------------------------------------
// The render target is stored sideways (240 wide x 400 tall), so expose the
// logical screen dimensions (400x240) plus a screen-space pixel accessor.

u8* R2C3D_ColorBuf()
{
    return s_target ? (u8*)s_target->frameBuf.colorBuf : NULL;
}

int R2C3D_ColorW()
{
    return R2C3D_SCREEN_W;
}

int R2C3D_ColorH()
{
    return R2C3D_SCREEN_H;
}

// Returns the RGBA5551 pixel at screen coordinates (sx: 0..399, sy: 0..239).
// In the rotated framebuffer, screen (sx, sy) maps to framebuffer (x=sy, y=sx)
// i.e. linear index sx * 240 + sy.
u16 R2C3D_ScreenPixel(int sx, int sy)
{
    if (!s_target || sx < 0 || sy < 0 || sx >= R2C3D_SCREEN_W || sy >= R2C3D_SCREEN_H)
        return 0;
    const u16* buf = (const u16*)s_target->frameBuf.colorBuf;
    return buf[(size_t)sx * R2C3D_FB_W + (size_t)sy];
}
