#include <3ds.h>
#include <libcd.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "PsyX/PsyX_globals.h"
#include "PsyX/PsyX_public.h"
#include "PsyX/PsyX_render.h"
#include "PsyX_main.h"
#include "gpu/PsyX_GPU.h"
#include "pad/PsyX_pad.h"
#include "renderer_backend.h"
#include "frame_pacer.h"
#include "runtime_control.h"
#include "psyx_3ds_c3d.h"
#include "audio/PsyX_SPUAL.h"

extern int GR_InitialiseRender(char* windowName, int width, int height, int fullscreen);
extern int GR_InitialisePSX();
extern void GR_Shutdown();
extern void GR_BeginScene();
extern void GR_EndScene();

#ifndef REDRIVER2_3DS_FRAMEBUFFER_READBACK
#define REDRIVER2_3DS_FRAMEBUFFER_READBACK 0
#endif

bool g_3dsGfxReady = false;
bool g_3dsSoftwareRecovery = false;
static bool s_psyxShutdownComplete = false;

int g_swapInterval = 1;
int g_enableSwapInterval = 1;
int g_skipSwapInterval = 0;
int g_cfg_swapInterval = 1;
int g_activeKeyboardControllers = 0x1;
unsigned int g_swapTime = 0;

PsyXKeyboardMapping g_cfg_keyboardMapping = {};
PsyXControllerMapping g_cfg_controllerMapping = {};
GameOnTextInputHandler g_cfg_gameOnTextInput = NULL;
GameDebugKeysHandlerFunc g_dbg_gameDebugKeys = NULL;
GameDebugMouseHandlerFunc g_dbg_gameDebugMouse = NULL;

int g_dbg_polygonSelected = 0;
int g_vmode = -1;

extern void (*vsync_callback)(void);

static int s_vblankCount = 0;
static char s_sceneBegun = 0;
static u64 s_clockOrigin = 0;
static R2FramePacer s_gamePacer(SYSCLOCK_ARM11);
static bool s_gamePacing = false, s_pacedThisFrame = false, s_calibrated = false;
static u64 s_frameWaitTicks = 0;

static void PumpVBlanks()
{
    const u64 now = svcGetSystemTick();
    if (!s_clockOrigin)
        s_clockOrigin = now;
    const int count = (int)((now - s_clockOrigin) / (SYSCLOCK_ARM11 / 60));
    // Keep the counter in wall time, but bound callback work after suspend.
    int pending = count - s_vblankCount;
    s_vblankCount = count;
    if (pending > 4)
        pending = 4;
    while (pending-- > 0)
    {
        if (vsync_callback)
            vsync_callback();
        PsyX_CDFS_StepSpooler();
    }
}

void R2_3DS_WaitForGameFrame(void)
{
    s_frameWaitTicks = 0;
    s_pacedThisFrame = false;
    if (!s_calibrated)
    {
        // Measure the display clock once, before timed gameplay. Half-refresh
        // avoids a periodic beat between a nominal 30 Hz timer and the LCD.
        gspWaitForVBlank();
        const u64 start = svcGetSystemTick();
        for (int i = 0; i < 8; ++i) gspWaitForVBlank();
        const u64 period = (svcGetSystemTick() - start) / 4;
        if (period > SYSCLOCK_ARM11 / 32 && period < SYSCLOCK_ARM11 / 28)
            s_gamePacer.period = period;
        s_calibrated = true;
    }
    PumpVBlanks();
}

void R2_3DS_SetGamePacing(bool enabled)
{
    if (enabled != s_gamePacing) s_gamePacer.deadline = 0;
    s_gamePacing = enabled;
}

uint64_t R2_3DS_FrameWaitTicks() { return s_frameWaitTicks; }

void R2_3DS_PacePresentation()
{
    if (!s_gamePacing || s_pacedThisFrame) return;
    const u64 start = svcGetSystemTick();
    u64 now = start;
    u64 wait;
    while ((wait = s_gamePacer.WaitTicks(now)) != 0)
    {
        svcSleepThread((s64)((wait * 1000000000ULL + SYSCLOCK_ARM11 - 1) / SYSCLOCK_ARM11));
        now = svcGetSystemTick();
    }
    s_gamePacer.Advance(now);
    s_frameWaitTicks += now - start;
    s_pacedThisFrame = true;
}

static void PsyX_LogV(const char* prefix, const char* fmt, va_list args)
{
    if (R2C3D_BottomActive()) return;
    if (prefix)
        fputs(prefix, stdout);

    vprintf(fmt, args);
    fflush(stdout);
}

extern "C" void PsyX_Log(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PsyX_LogV(NULL, fmt, args);
    va_end(args);
}

extern "C" void PsyX_Log_Info(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PsyX_LogV("[info] ", fmt, args);
    va_end(args);
}

extern "C" void PsyX_Log_Warning(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PsyX_LogV("[warn] ", fmt, args);
    va_end(args);
}

extern "C" void PsyX_Log_Error(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PsyX_LogV("[error] ", fmt, args);
    va_end(args);
}

extern "C" void PsyX_Log_Success(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    PsyX_LogV("[ok] ", fmt, args);
    va_end(args);
}

extern "C" void PsyX_Initialise(char* windowName, int screenWidth, int screenHeight, int fullscreen)
{
    s_psyxShutdownComplete = false;
    gfxInit(GSP_BGR8_OES, GSP_BGR8_OES, false);
    gfxSet3D(false);
    consoleInit(GFX_BOTTOM, NULL);
    g_3dsGfxReady = true;
    gfxSetDoubleBuffering(GFX_TOP, true);
    GSPGPU_SetLcdForceBlack(0);

#ifndef REDRIVER2_3DS_RENDERER_BACKEND
#define REDRIVER2_3DS_RENDERER_BACKEND 0
#endif

    // Start immediately. Clear both LCD buffers while the renderer loads.
    for (int i=0;i<2;i++)
    {
        u8* fb=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL);
        if (fb) memset(fb,0,400*240*3);
        gfxFlushBuffers();
        gfxScreenSwapBuffers(GFX_TOP,false);
        gspWaitForVBlank();
    }
    bool softwareRecovery=false;
    FILE* recovery=fopen("sdmc:/3ds/redriver2/software.flag","rb");
    if (recovery) { softwareRecovery=true; fclose(recovery); }
    g_3dsSoftwareRecovery = softwareRecovery;
    if (REDRIVER2_3DS_RENDERER_BACKEND == 1 && !softwareRecovery)
    {
        Renderer_SetBackendType(RENDERER_CITRO3D);
        PsyX_Log_Info("Using Citro3D hardware-accelerated renderer\n");
    }
    else
    {
        Renderer_SetBackendType(RENDERER_SOFTWARE);
        PsyX_Log_Info("Using software renderer\n");
    }

    if (!Renderer_Initialize())
    {
        PsyX_Log_Error("Renderer initialization failed!\n");
    }

    ClearSplits();


    PsyX_Log_Info("Initialised %s at %dx%d\n", windowName, screenWidth, screenHeight);
}

extern "C" void PsyX_Shutdown(void)
{
    if (s_psyxShutdownComplete)
        return;

    // Stop audio before tearing down graphics/services. This also frees all
    // NDSP/CSND wave buffers while their service handles are still valid.
    PsyX_SPUAL_ShutdownSound();
    Renderer_Shutdown();

    if (g_3dsGfxReady)
    {
        gfxExit();
        g_3dsGfxReady = false;
    }
    s_psyxShutdownComplete = true;
}

extern "C" void PsyX_GetScreenSize(int* screenWidth, int* screenHeight)
{
    if (screenWidth)
        *screenWidth = g_windowWidth;
    if (screenHeight)
        *screenHeight = g_windowHeight;
}

extern "C" void PsyX_SetCursorPosition(int x, int y)
{
    (void)x;
    (void)y;
}

extern "C" void PsyX_SetCursorRelative(int enable)
{
    (void)enable;
}

extern "C" char PsyX_BeginScene(void)
{
    if (s_sceneBegun)
        return 0;

    GR_BeginScene();

    if (activeDrawEnv.isbg)
        GR_Clear(activeDrawEnv.clip.x, activeDrawEnv.clip.y, activeDrawEnv.clip.w, activeDrawEnv.clip.h, activeDrawEnv.r0, activeDrawEnv.g0, activeDrawEnv.b0);

    s_sceneBegun = 1;
    return 1;
}

extern "C" void PsyX_EndScene(void)
{
    if (!s_sceneBegun)
        return;

    s_sceneBegun = 0;
    GR_EndScene();
#if REDRIVER2_3DS_FRAMEBUFFER_READBACK
    GR_StoreFrameBuffer(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
#endif
    GR_SwapWindow();
}

extern "C" void PsyX_UpdateInput(void)
{
    PsyX_Pad_InternalPadUpdates();
}

extern "C" int PsyX_LookupKeyboardMapping(const char* str, int default_value)
{
    (void)str;
    return default_value;
}

extern "C" int PsyX_LookupGameControllerMapping(const char* str, int default_value)
{
    (void)str;
    return default_value;
}

extern "C" void PsyX_GetPSXWidescreenMappedViewport(RECT16* rect)
{
    rect->x = activeDispEnv.disp.x;
    rect->y = activeDispEnv.disp.y;
    rect->w = activeDispEnv.disp.w;
    rect->h = activeDispEnv.disp.h;
}

extern "C" void PsyX_WaitForTimestep(int count)
{
    for (int i = 0; i < count; i++)
    {
        gspWaitForVBlank();
        PumpVBlanks();
    }
}

extern "C" void PsyX_EnableSwapInterval(int enable)
{
    g_enableSwapInterval = enable;
}

extern "C" void PsyX_SetSwapInterval(int interval)
{
    g_swapInterval = interval;
}

extern "C" int PsyX_Sys_SetVMode(int mode)
{
    int old = g_vmode;
    g_vmode = mode;
    return old;
}

extern "C" int PsyX_Sys_GetVBlankCount()
{
    return s_vblankCount;
}
