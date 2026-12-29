// Production detail control and a separately compiled, explicit test runner.
#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include "driver2.h"
#include "C/main.h"
#include "C/state.h"
#include "C/glaunch.h"
#include "C/pause.h"
#include "C/civ_ai.h"
#include "C/cop_ai.h"
#include "C/players.h"
#include "C/mission.h"
#include "C/system.h"
#include "Frontend/FEmain.h"
#include "runtime_control.h"
#include "adaptive_detail.h"
#include "frame_stats.h"
#include "psyx_3ds_c3d.h"
#include "performance.h"

extern int gDrawDistance;
extern int gR2CarLodDistance;
extern "C" void R2_3DS_SetFogEnabled(int enabled);
extern "C" void R2_3DS_Trace(const char* fmt, ...);
static R2AdaptiveDetail detail(REDRIVER2_3DS_MIN_DRAW_DISTANCE,
    REDRIVER2_3DS_DRAW_DISTANCE, REDRIVER2_3DS_START_DRAW_DISTANCE);
static int currentState = STATE_NONE;
static unsigned lastDrops = 0;

void R2RuntimeResetDetail()
{
    detail = R2AdaptiveDetail(REDRIVER2_3DS_MIN_DRAW_DISTANCE,
        REDRIVER2_3DS_DRAW_DISTANCE, REDRIVER2_3DS_START_DRAW_DISTANCE);
    gDrawDistance = detail.Distance();
    R2_3DS_SetFogEnabled(1);
}

#if REDRIVER2_3DS_BENCHMARK
struct TestCase { int id, type, mission, city, night, frames, action; };
static TestCase test;
static FILE* plan = NULL;
static bool opened = false, active = false, restarting = false;
static unsigned rendered = 0, menuIdle = 0;
static u64 previousPresent = 0, requestedAt = 0, firstFrameAt = 0;
static uint32_t lastIntervalUs = 0;
static R2FrameStats allStats, steadyStats;
struct SlowFrame { unsigned frame, work, render, logic, spool; int paused, distance; };
static SlowFrame slowFrames[256];
static unsigned slowFrameCount = 0;

static void Finish(const char* status)
{
    FILE* slow = fopen("sdmc:/3ds/redriver2/benchmark-slow.csv", "ab");
    if (slow)
    {
        fseek(slow,0,SEEK_END);
        if (ftell(slow)==0) fputs("case,frame,work_us,render_us,logic_us,spool_us,paused,distance\n",slow);
        for (unsigned i=0;i<slowFrameCount;i++)
        {
            const SlowFrame& s=slowFrames[i];
            fprintf(slow,"%d,%u,%u,%u,%u,%u,%d,%d\n",test.id,s.frame,s.work,s.render,s.logic,s.spool,s.paused,s.distance);
        }
        fclose(slow);
    }
    FILE* output = fopen("sdmc:/3ds/redriver2/benchmark-results.csv", "ab");
    if (output)
    {
        fseek(output,0,SEEK_END);
        if (ftell(output) == 0)
            fprintf(output,"case,type,requested_mission,actual_mission,city,night,action,frames,controlled,paused,load_ms,avg_fps,steady_fps,min_window_fps,p95_ms,p99_ms,max_ms,over35,over50,mean_work_ms,peak_work_ms,draw_min,draw_max,traffic_peak,cops_peak,missed_presents,dropped_vertices,status\n");
        fprintf(output,"%d,%d,%d,%d,%d,%d,%d,%u,%u,%u,%.1f,%.3f,%.3f,%.3f,%u,%u,%.3f,%u,%u,%.3f,%.3f,%d,%d,%d,%d,%u,%u,%s\n",
            test.id,test.type,test.mission,gCurrentMissionNumber,GameLevel,test.night,test.action,
            allStats.frames,allStats.controlled,allStats.paused,
            firstFrameAt ? (firstFrameAt-requestedAt)/CPU_TICKS_PER_MSEC : 0.0,
            allStats.Fps(),steadyStats.Fps(),
            allStats.minWindowFps < 10000 ? allStats.minWindowFps : 0,
            allStats.Percentile(95),allStats.Percentile(99),allStats.maxIntervalUs/1000.0,
            allStats.over35,allStats.over50,
            allStats.frames ? allStats.workUs/1000.0/allStats.frames : 0,
            allStats.maxWorkUs/1000.0,allStats.minDistance,allStats.maxDistance,
            allStats.maxTraffic,allStats.maxCops,allStats.missedPresents,allStats.droppedVertices,status);
        fclose(output);
    }
    R2_3DS_Trace("benchmark: case=%d mission=%d frames=%u fps=%.3f p99=%ums work=%.2fms status=%s",
        test.id,gCurrentMissionNumber,allStats.frames,allStats.Fps(),allStats.Percentile(99),
        allStats.frames ? allStats.workUs/1000.0/allStats.frames : 0,status);
    active = false;
    previousPresent = 0;
    menuIdle = 0;
    // Screenshots are taken between cases, outside measured gameplay.
    char imagePath[128];
    snprintf(imagePath,sizeof(imagePath),"sdmc:/3ds/redriver2/bench-case-%03d.ppm",test.id);
    R2C3D_SaveSnapshot(imagePath);
    snprintf(imagePath,sizeof(imagePath),"sdmc:/3ds/redriver2/bench-bottom-%03d.ppm",test.id);
    R2C3D_SaveSnapshot(imagePath,true);
}

static void Begin()
{
    allStats.Reset(); steadyStats.Reset();
    slowFrameCount = 0;
    rendered = 0; restarting = false;
    requestedAt = svcGetSystemTick(); firstFrameAt = previousPresent = 0;
    lastIntervalUs = 0;
    active = true;
    R2_3DS_Trace("benchmark: start case=%d type=%d mission=%d city=%d night=%d budget=%d action=%d",
        test.id,test.type,test.mission,test.city,test.night,test.frames,test.action);
    if (test.type < 0) return;
    NumPlayers = 1; GameLevel = test.city; gWantNight = test.night;
    gSubGameNumber = 0; AttractMode = gLoadedReplay = gHaveStoredData = 0;
    gInFrontend = 0; NoPlayerControl = 0;
    CurrentGameMode = WantedGameMode = GAMEMODE_NORMAL;
    GameType = test.type == GAME_MISSION ? GAME_REPLAYMISSION : (GAMETYPE)test.type;
    gCurrentMissionNumber = test.mission;
    SetState(STATE_GAMESTART);
}
#endif

void R2RuntimeState(int state)
{
    currentState = state;
    R2_3DS_SetGamePacing(state == STATE_GAMELOOP);
#if REDRIVER2_3DS_BENCHMARK
    if (!opened)
    {
        opened = true;
        plan = fopen("sdmc:/3ds/redriver2/benchmark-plan.csv", "rb");
        if (!plan) R2_3DS_Trace("benchmark: no plan; normal menu mode");
    }
    if (!plan) return;
    if (active && state == STATE_GAMECOMPLETE && test.action == 3 && restarting && rendered == 150)
    {
        WantedGameMode = GAMEMODE_RESTART;
        previousPresent = 0;
    }
    else if (active && state == STATE_GAMECOMPLETE)
    {
        Finish("engine_exit");
        WantedGameMode = GAMEMODE_QUIT;
    }
    if (active && state == STATE_GAMELOOP && rendered >= (unsigned)test.frames)
    {
        Finish("sample_complete");
        WantedGameMode = GAMEMODE_QUIT;
        SetState(STATE_GAMECOMPLETE);
    }
    else if (active && state == STATE_GAMELOOP && test.action == 3 && rendered >= 150 && !restarting)
    {
        restarting = true;
        previousPresent = 0;
        WantedGameMode = GAMEMODE_RESTART;
        SetState(STATE_GAMECOMPLETE);
        // Restart is part of this sample, not the end of a test case.
        currentState = STATE_GAMEINIT;
    }
    if (active && test.type < 0 && rendered >= (unsigned)test.frames)
        Finish("menu_complete");
    if (state != STATE_FRONTEND || active || ++menuIdle < 5) return;
    int fields = fscanf(plan,"%d,%d,%d,%d,%d,%d,%d\n",&test.id,&test.type,&test.mission,
        &test.city,&test.night,&test.frames,&test.action);
    if (fields != 7)
    {
        fclose(plan); plan = NULL;
        FILE* done = fopen("sdmc:/3ds/redriver2/benchmark.done", "wb");
        if (done) { fputs("complete\n",done); fclose(done); }
        R2_3DS_Trace("benchmark: plan complete");
        SetState(STATE_NONE);
        return;
    }
    Begin();
#endif
}

void R2RuntimePresent(bool presented, unsigned droppedVertices)
{
    lastDrops = droppedVertices;
#if REDRIVER2_3DS_BENCHMARK
    if (!active) return;
    allStats.droppedVertices += droppedVertices;
    lastIntervalUs = 0;
    if (!presented) { allStats.missedPresents++; return; }
    const u64 now = svcGetSystemTick();
    if (currentState != STATE_GAMELOOP && currentState != STATE_FRONTEND)
    {
        previousPresent = 0; return;
    }
    lastIntervalUs = previousPresent ? (uint32_t)((now-previousPresent)*1000000ULL/SYSCLOCK_ARM11) : 0;
    previousPresent = now;
    if (test.type < 0 && currentState == STATE_FRONTEND)
    {
        if (!firstFrameAt) firstFrameAt = now;
        allStats.Add(lastIntervalUs,0,gDrawDistance,false,false,0,0);
        if (++rendered > 60) steadyStats.Add(lastIntervalUs,0,gDrawDistance,false,false,0,0);
    }
#endif
    (void)presented;
}

void R2RuntimeGameFrame(uint64_t workTicks)
{
    const uint64_t wait = R2_3DS_FrameWaitTicks();
    const uint32_t workUs = (uint32_t)((workTicks > wait ? workTicks-wait : 0)*1000000ULL/SYSCLOCK_ARM11);
#ifdef __3DS__
    // Keep the far view normally.  After a genuinely slow frame, temporarily
    // switch only distant cars to their low-detail model; this protects the
    // next few frames while leaving the player and nearby cars unchanged.
    static unsigned fastFrames = 0;
    if (workUs > 30000)
    {
        gR2CarLodDistance = 1000;
        R2_3DS_SetFogEnabled(0);
        fastFrames = 0;
    }
    else if (workUs < 26000)
    {
        if (++fastFrames >= 30)
        {
            gR2CarLodDistance = 1600;
            R2_3DS_SetFogEnabled(1);
        }
    }
    else
        fastFrames = 0;
#endif
#if REDRIVER2_3DS_ADAPTIVE_DISTANCE
    gDrawDistance = detail.Observe(workUs, pauseflag != 0, lastDrops != 0);
#endif
#if REDRIVER2_3DS_BENCHMARK
    if (!active || test.type < 0) return;
    if (workUs > 40000 && slowFrameCount < 256)
    {
        SlowFrame& s=slowFrames[slowFrameCount++];
        const uint64_t renderTicks=PerfGetLastFrameCycles(PERF_RENDER);
        s.frame=rendered; s.work=workUs;
        s.render=PerfCyclesToUs(renderTicks > wait ? renderTicks-wait : 0);
        s.logic=PerfCyclesToUs(PerfGetLastFrameCycles(PERF_GAME_LOGIC));
        s.spool=PerfCyclesToUs(PerfGetLastFrameCycles(PERF_SPOOLING));
        s.paused=pauseflag; s.distance=gDrawDistance;
    }
    if (!firstFrameAt) firstFrameAt = svcGetSystemTick();
    allStats.Add(lastIntervalUs,workUs,gDrawDistance,pauseflag != 0,
        !pauseflag && !NoPlayerControl,numCivCars,numCopCars);
    if (++rendered > 60) steadyStats.Add(lastIntervalUs,workUs,gDrawDistance,pauseflag != 0,
        !pauseflag && !NoPlayerControl,numCivCars,numCopCars);
    // A hidden startup/simulation frame must not reuse a previous swap's time.
    lastIntervalUs = 0;
#endif
}

void R2RuntimePad(uint32_t* held, int16_t* circleX, int16_t* circleY)
{
#if REDRIVER2_3DS_BENCHMARK
    // Keep host keyboard activity from navigating automated menu samples.
    *held = 0; *circleX = *circleY = 0;
    if (!active || test.type < 0 || currentState != STATE_GAMELOOP) return;
    if (test.action == 2 && ((rendered >= 90 && rendered < 93) || (rendered >= 180 && rendered < 183)))
        *held = KEY_START;
    else if (test.action && !pauseflag && !NoPlayerControl)
    {
        *held = KEY_B;
        if (rendered > 90) *circleX = (rendered / 150) % 2 ? 80 : -80;
        if (rendered % 300 >= 270) *held |= KEY_A;
    }
#else
    (void)held; (void)circleX; (void)circleY;
#endif
}
