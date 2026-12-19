#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")

// ============================================================================
// Syringe 0.7.3.0 ABI (verified against Ares.dll & gamemd.exe 1.001 UC)
// ============================================================================
#pragma pack(push, 1)
struct SyringeHandshakeInfo {
    int cbSize;
    int num_hooks;
    unsigned int checksum;
    DWORD exeFilesize;
    DWORD exeTimestamp;
    DWORD exeCRC;
    int cchMessage;
    char* Message;
};

struct REGISTERS {
    WORD origin;
    WORD flags;
    DWORD _EDI;
    DWORD _ESI;
    DWORD _EBP;
    DWORD _ESP;
    DWORD _EBX;
    DWORD _EDX;
    DWORD _ECX;
    DWORD _EAX;
};
#pragma pack(pop)

// ============================================================================
// Verified gamemd.exe (YR 1.001 UC, CRC 0x1B499086) addresses & helpers
// ============================================================================
static constexpr DWORD ADDR_SESSION_TYPE    = 0x00A8B238; // int (0=Campaign, 5=Skirmish)
static constexpr DWORD ADDR_SESSION_PTR     = 0x00A8B230; // SessionClass* (+0x62C = paused/menu)
static constexpr DWORD ADDR_GAME_ACTIVE     = 0x00A8E9A0; // byte
static constexpr DWORD ADDR_GAME_FOCUSED    = 0x00A8ED80; // byte
static constexpr DWORD ADDR_SUPPRESS_FLAG   = 0x00A8EDA0; // int
static constexpr DWORD ADDR_GAME_SPEED      = 0x00A8EB60; // int (0=uncapped .. 6=slowest)
static constexpr DWORD ADDR_SPEED_CONTROL   = 0x00A8EDDC; // byte
static constexpr DWORD ADDR_FRAME_DELAY     = 0x00887350; // int (16ms ticks)
static constexpr DWORD ADDR_SPECIAL_PAUSE   = 0x00A83D49; // byte
static constexpr DWORD ADDR_DIALOG_FLAG1    = 0x00A8ECD0; // byte
static constexpr DWORD ADDR_DIALOG_FLAG2    = 0x008B41C0; // byte
static constexpr DWORD ADDR_DIALOG_FLAG3    = 0x00A83D48; // byte
static constexpr DWORD ADDR_GSCREEN         = 0x0087F7E8; // MouseClass / GScreenClass singleton
static constexpr DWORD ADDR_TACTICAL_PTR    = 0x00887324; // TacticalClass*
static constexpr DWORD ADDR_SCROLL_FLAGS    = 0x00ABCE14; // bitfield: 0x0001=U,0x0010=D,0x0100=L,0x1000=R
static constexpr DWORD ADDR_SCROLL_BASE_PX  = 0x0082A030; // int (21)
static constexpr DWORD ADDR_SCROLL_FAST_MUL = 0x0082A034; // float (2.5f)
static constexpr DWORD ADDR_KEY_FAST_UP     = 0x00A8EC08; // Key/Command index
static constexpr DWORD ADDR_KEY_FAST_DN     = 0x00A8EC0C;
static constexpr DWORD ADDR_KEY_JUMP1       = 0x00A8EC00;
static constexpr DWORD ADDR_KEY_JUMP2       = 0x00A8EC04;
static constexpr DWORD ADDR_KEYBOARD_PTR    = 0x0087F770; // KeyboardClass*
static constexpr DWORD ADDR_TACTICAL_W      = 0x0087F8DC;
static constexpr DWORD ADDR_TACTICAL_H      = 0x0087F8E0;
static constexpr DWORD ADDR_PRIMARY_SURF    = 0x00887300;
static constexpr DWORD ADDR_HIDDEN_SURF     = 0x0088731C;
static constexpr DWORD ADDR_IN_MAIN_LOOP    = 0x00ABCD58;

// FPS stats globals (updated identically to 0x55E33B..0x55E3FD)
static constexpr DWORD ADDR_FPS_CURR        = 0x00ABCD40;
static constexpr DWORD ADDR_FPS_LAST        = 0x00ABCD44;
static constexpr DWORD ADDR_FPS_SUM         = 0x00ABCD48;
static constexpr DWORD ADDR_FPS_PERIODS     = 0x00ABCD4C;
static constexpr DWORD ADDR_FPS_TIMER_START = 0x00ABCD88;
static constexpr DWORD ADDR_FPS_TIMER_OBJ   = 0x00ABCD8C;
static constexpr DWORD ADDR_FPS_TIMER_DELAY = 0x00ABCD90;
static constexpr DWORD ADDR_FPS_TIMER_INIT  = 0x00ABCD94;

// Return addresses
static constexpr DWORD RET_AFTER_WAIT_MAIN  = 0x0055DE9F;
static constexpr DWORD RET_AFTER_WAIT_PAUSE = 0x0055D859;
static constexpr DWORD RET_AFTER_SCROLL     = 0x0055DD9B;
static constexpr DWORD RET_MODAL_IDLE_FALSE = 0x0062315F;

// Game function pointers
using FnVoid               = void(__cdecl*)();
using FnWaitVanilla        = void(__cdecl*)();
using FnProcessInput       = void(__fastcall*)(DWORD* pKey);
using FnGScreenInput       = void(__thiscall*)(void* self, DWORD* pKey, int* pMouseX, int* pMouseY);
using FnGScreenRender      = void(__thiscall*)(void* self);
using FnGScreenRedraw      = void(__thiscall*)(void* self, int flag);
using FnMapShift           = char(__stdcall*)(int dir, int* pPixels, char bFlag); // ret 0Ch (actually __thiscall on 0x87F7E8, wait: 0x4A9840 doesn't use ECX!)
using FnKeyboardDown       = char(__thiscall*)(void* kbd, DWORD key);
using FnTacticalVFunc      = void(__thiscall*)(void* self);
using FnTacticalScroll     = void(__thiscall*)(void* self, int dir, int pixels);

static const FnVoid           Game_CallBack         = reinterpret_cast<FnVoid>(0x0048D080);
static const FnVoid           Game_ProcessMessages  = reinterpret_cast<FnVoid>(0x005D4D50);
static const FnWaitVanilla    Game_WaitVanilla      = reinterpret_cast<FnWaitVanilla>(0x0055E160);
static const FnProcessInput   Game_ProcessInput     = reinterpret_cast<FnProcessInput>(0x0055DEE0);
static const FnGScreenInput   Game_GScreenInput     = reinterpret_cast<FnGScreenInput>(0x004F4320);
static const FnGScreenRender  Game_GScreenRender    = reinterpret_cast<FnGScreenRender>(0x004F4480);
static const FnGScreenRedraw  Game_FlagToRedraw     = reinterpret_cast<FnGScreenRedraw>(0x004F42F0);
static const FnKeyboardDown   Game_KeyboardDown     = reinterpret_cast<FnKeyboardDown>(0x0054F5C0);
static const FnTacticalScroll Game_TacticalScroll   = reinterpret_cast<FnTacticalScroll>(0x006D8530);

// Safe memory helpers
template <typename T>
static inline T Read(DWORD addr) {
    return *reinterpret_cast<const volatile T*>(addr);
}
template <typename T>
static inline void Write(DWORD addr, T val) {
    *reinterpret_cast<volatile T*>(addr) = val;
}

static inline bool IsSinglePlayerSession() {
    int st = Read<int>(ADDR_SESSION_TYPE);
    return (st == 0 || st == 5);
}

static inline bool IsGameplayInputSafe() {
    if (!Read<BYTE>(ADDR_GAME_ACTIVE)) return false;
    if (!Read<BYTE>(ADDR_GAME_FOCUSED)) return false;
    if (Read<int>(ADDR_SUPPRESS_FLAG) != 0) return false;
    if (Read<BYTE>(ADDR_SPECIAL_PAUSE)) return false;
    if (Read<BYTE>(ADDR_DIALOG_FLAG1)) return false;
    if (Read<BYTE>(ADDR_DIALOG_FLAG2)) return false;
    if (Read<BYTE>(ADDR_DIALOG_FLAG3)) return false;
    DWORD sess = Read<DWORD>(ADDR_SESSION_PTR);
    if (sess && Read<int>(sess + 0x62C) != 0) return false;
    if (!Read<DWORD>(ADDR_TACTICAL_PTR)) return false;
    if (!Read<DWORD>(ADDR_PRIMARY_SURF) || !Read<DWORD>(ADDR_HIDDEN_SURF)) return false;
    return true;
}

// ============================================================================
// Configuration & State
// ============================================================================
struct Config {
    bool enabled = true;
    int targetRenderFPS = 60;
    bool smoothScroll = true;
    double scrollSpeedScale = 1.0;
    bool fixModalIdleCPU = true;
    bool exactFramePacing = true;
    bool debugLog = true;
};

static Config g_cfg;
static bool g_cfgLoaded = false;
static bool g_inHook = false;
static bool g_smoothScrollHandledThisTick = false;

static LARGE_INTEGER g_qpcFreq = {};
static double g_nextSimSec = 0.0;
static double g_lastScrollSec = 0.0;
static double g_nextRenderSec = 0.0;
static double g_scrollAccumPx[4] = { 0.0, 0.0, 0.0, 0.0 }; // U, R, D, L
static int g_lastGameSpeed = -1;

// Telemetry counters
static double g_logLastSec = 0.0;
static DWORD g_statSimFrames = 0;
static DWORD g_statExtraRenders = 0;
static DWORD g_statScrollSteps = 0;
static DWORD g_statModalWaits = 0;
static double g_statRenderMsSum = 0.0;
static double g_statRenderMsMax = 0.0;
static FILE* g_logFile = nullptr;
static bool g_timerPeriodSet = false;

static double NowSec() {
    if (g_qpcFreq.QuadPart == 0) {
        QueryPerformanceFrequency(&g_qpcFreq);
    }
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / static_cast<double>(g_qpcFreq.QuadPart);
}

static void EnsureConfig() {
    if (g_cfgLoaded) return;
    g_cfgLoaded = true;
    QueryPerformanceFrequency(&g_qpcFreq);

    char iniPath[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, iniPath, MAX_PATH);
    char* slash = std::strrchr(iniPath, '\\');
    if (slash) *(slash + 1) = '\0';
    std::strcat(iniPath, "MOSmoothLoop.ini");

    g_cfg.enabled          = GetPrivateProfileIntA("MOSmoothLoop", "Enabled", 1, iniPath) != 0;
    g_cfg.targetRenderFPS  = GetPrivateProfileIntA("MOSmoothLoop", "TargetRenderFPS", 60, iniPath);
    g_cfg.smoothScroll     = GetPrivateProfileIntA("MOSmoothLoop", "SmoothScroll", 1, iniPath) != 0;
    g_cfg.fixModalIdleCPU  = GetPrivateProfileIntA("MOSmoothLoop", "FixModalIdleCPU", 1, iniPath) != 0;
    g_cfg.exactFramePacing = GetPrivateProfileIntA("MOSmoothLoop", "ExactFramePacing", 1, iniPath) != 0;
    g_cfg.debugLog         = GetPrivateProfileIntA("MOSmoothLoop", "DebugLog", 1, iniPath) != 0;

    char buf[64] = {};
    GetPrivateProfileStringA("MOSmoothLoop", "ScrollSpeedScale", "1.0", buf, sizeof(buf), iniPath);
    g_cfg.scrollSpeedScale = std::atof(buf);
    if (g_cfg.scrollSpeedScale <= 0.1 || g_cfg.scrollSpeedScale > 5.0) g_cfg.scrollSpeedScale = 1.0;

    if (g_cfg.targetRenderFPS < 20) g_cfg.targetRenderFPS = 20;
    if (g_cfg.targetRenderFPS > 240) g_cfg.targetRenderFPS = 240;

    if (!g_timerPeriodSet) {
        timeBeginPeriod(1);
        g_timerPeriodSet = true;
    }

    if (g_cfg.debugLog) {
        char logPath[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, logPath, MAX_PATH);
        char* s2 = std::strrchr(logPath, '\\');
        if (s2) *(s2 + 1) = '\0';
        std::strcat(logPath, "mo_smooth.log");
        g_logFile = std::fopen(logPath, "w");
        if (g_logFile) {
            std::fprintf(g_logFile,
                "MOSmoothLoop initialized: enabled=%d targetRenderFPS=%d smoothScroll=%d scrollScale=%.2f fixModalIdle=%d exactPacing=%d\n",
                g_cfg.enabled, g_cfg.targetRenderFPS, g_cfg.smoothScroll, g_cfg.scrollSpeedScale,
                g_cfg.fixModalIdleCPU, g_cfg.exactFramePacing);
            std::fflush(g_logFile);
        }
    }
    g_logLastSec = NowSec();
}

static void MaybeLogStats(double now, int gameSpeed) {
    if (!g_logFile) return;
    double dt = now - g_logLastSec;
    if (dt >= 2.0) {
        double avgRenderMs = g_statExtraRenders ? (g_statRenderMsSum / g_statExtraRenders) : 0.0;
        std::fprintf(g_logFile,
            "[t=%.1fs] sess=%d spd=%d delay=%d | sim=%.1f/s extraRender=%.1f/s scrollSteps=%.1f/s modalWaits=%lu | renderAvg=%.2fms renderMax=%.2fms\n",
            now, Read<int>(ADDR_SESSION_TYPE), gameSpeed, Read<int>(ADDR_FRAME_DELAY),
            g_statSimFrames / dt, g_statExtraRenders / dt, g_statScrollSteps / dt,
            static_cast<unsigned long>(g_statModalWaits), avgRenderMs, g_statRenderMsMax);
        std::fflush(g_logFile);
        g_logLastSec = now;
        g_statSimFrames = 0;
        g_statExtraRenders = 0;
        g_statScrollSteps = 0;
        g_statModalWaits = 0;
        g_statRenderMsSum = 0.0;
        g_statRenderMsMax = 0.0;
    }
}

// Replicate gamemd.exe 0x55E33B..0x55E3FD FPS statistics block verbatim
static void UpdateVanillaFpsStats() {
    BYTE init = Read<BYTE>(ADDR_FPS_TIMER_INIT);
    if ((init & 1) == 0) {
        Write<BYTE>(ADDR_FPS_TIMER_INIT, init | 1);
        DWORD ticks = timeGetTime() >> 4;
        Write<DWORD>(ADDR_FPS_TIMER_START, ticks);
        Write<DWORD>(ADDR_FPS_TIMER_DELAY, 0);
    }
    DWORD start = Read<DWORD>(ADDR_FPS_TIMER_START);
    DWORD delay = Read<DWORD>(ADDR_FPS_TIMER_DELAY);
    DWORD rem = delay;
    if (start != 0xFFFFFFFF) {
        DWORD now = timeGetTime() >> 4;
        DWORD elapsed = now - start;
        if (static_cast<int>(elapsed) >= static_cast<int>(delay)) {
            rem = 0;
        } else {
            rem = delay - elapsed;
        }
    }
    if (rem == 0) {
        DWORD curr = Read<DWORD>(ADDR_FPS_CURR);
        DWORD sum = Read<DWORD>(ADDR_FPS_SUM) + curr;
        DWORD periods = Read<DWORD>(ADDR_FPS_PERIODS) + 1;
        Write<DWORD>(ADDR_FPS_LAST, curr);
        Write<DWORD>(ADDR_FPS_CURR, 0);
        if (sum > 0x7FFFFFFF) {
            Write<DWORD>(ADDR_FPS_SUM, 0);
            Write<DWORD>(ADDR_FPS_PERIODS, 0);
        } else {
            Write<DWORD>(ADDR_FPS_SUM, sum);
            Write<DWORD>(ADDR_FPS_PERIODS, periods);
        }
        Write<DWORD>(ADDR_FPS_TIMER_START, timeGetTime() >> 4);
        Write<DWORD>(ADDR_FPS_TIMER_DELAY, 60); // 60 * 16ms = 960ms
    }
}

// Perform smooth fractional pixel scrolling at render rate (mirrors 0x55DCA3..0x55DD9B)
static bool ApplySmoothScroll(double dt) {
    if (!g_cfg.smoothScroll || !IsGameplayInputSafe()) return false;
    void* tac = reinterpret_cast<void*>(Read<DWORD>(ADDR_TACTICAL_PTR));
    if (!tac) return false;

    DWORD flags = Read<DWORD>(ADDR_SCROLL_FLAGS);
    bool bLeft  = (flags & 0x0100) != 0;
    bool bRight = (flags & 0x1000) != 0;
    bool bUp    = (flags & 0x0001) != 0;
    bool bDown  = (flags & 0x0010) != 0;

    if (!bLeft && !bRight && !bUp && !bDown) {
        g_scrollAccumPx[0] = g_scrollAccumPx[1] = g_scrollAccumPx[2] = g_scrollAccumPx[3] = 0.0;
        return false;
    }

    // Clamp dt so hitches never teleport the camera
    if (dt < 0.0) dt = 0.0;
    if (dt > 0.1) dt = 0.1;

    void* kbd = reinterpret_cast<void*>(Read<DWORD>(ADDR_KEYBOARD_PTR));
    double stepPx = static_cast<double>(Read<int>(ADDR_SCROLL_BASE_PX));
    if (kbd) {
        bool jump = Game_KeyboardDown(kbd, Read<DWORD>(ADDR_KEY_JUMP1)) != 0
                 || Game_KeyboardDown(kbd, Read<DWORD>(ADDR_KEY_JUMP2)) != 0;
        bool fast = Game_KeyboardDown(kbd, Read<DWORD>(ADDR_KEY_FAST_UP)) != 0
                 || Game_KeyboardDown(kbd, Read<DWORD>(ADDR_KEY_FAST_DN)) != 0;
        if (jump) {
            int w = Read<int>(ADDR_TACTICAL_W);
            int h = Read<int>(ADDR_TACTICAL_H);
            stepPx = static_cast<double>((w > h ? w : h) << 8);
        } else if (fast) {
            stepPx = std::floor(stepPx * static_cast<double>(Read<float>(ADDR_SCROLL_FAST_MUL)));
        }
    }

    // Reference rate: 31.25 Hz (vanilla GameSpeed=2 = 32ms/tick) so camera speed feels consistent at ALL GameSpeed settings
    double pxPerSec = stepPx * 31.25 * g_cfg.scrollSpeedScale;
    bool moved = false;

    const bool active[4] = { bUp, bRight, bDown, bLeft };
    const int dirs[4]    = { 0,   2,      4,     6     };
    for (int i = 0; i < 4; ++i) {
        if (active[i]) {
            g_scrollAccumPx[i] += pxPerSec * dt;
            int whole = static_cast<int>(g_scrollAccumPx[i]);
            if (whole > 0) {
                g_scrollAccumPx[i] -= static_cast<double>(whole);
                Game_TacticalScroll(tac, dirs[i], whole);
                moved = true;
            }
        } else {
            g_scrollAccumPx[i] = 0.0;
        }
    }
    if (moved) {
        // NOTE: Do NOT call FlagToRedraw(gscreen, 1) here!
        // Setting GScreen+0x0C = 1 destroys TacticalClass's incremental tile-shift cache
        // and forces a full 1752x1080 software redraw (~26-28ms vs ~4ms).
        // Vanilla 0x55DD2A..0x55DD96 calls TacticalClass::Scroll alone.
        g_statScrollSteps++;
    }
    return moved;
}

static void WaitUntil(double targetSec, bool allowMsgWake) {
    for (;;) {
        double remMs = (targetSec - NowSec()) * 1000.0;
        if (remMs <= 0.0) break;
        if (remMs > 2.0) {
            DWORD ms = static_cast<DWORD>(remMs - 1.2);
            if (ms < 1) ms = 1;
            if (allowMsgWake) {
                DWORD wr = MsgWaitForMultipleObjects(0, nullptr, FALSE, ms, QS_ALLINPUT);
                if (wr == WAIT_OBJECT_0) break; // Input arrived - wake immediately!
            } else {
                Sleep(ms);
            }
        } else {
            SwitchToThread();
        }
    }
}

static void RunExtraRenderPass(double now, double scrollDt) {
    // Same safety order as Westwood's multiplayer wait loop (0x55E23F..0x55E276),
    // enhanced with Win32 message pumping and smooth render-rate scrolling.
    Game_ProcessMessages();
    if (!IsGameplayInputSafe()) return;

    DWORD key = 0;
    int mx = 0, my = 0;
    Game_GScreenInput(reinterpret_cast<void*>(ADDR_GSCREEN), &key, &mx, &my);
    Game_ProcessInput(&key);

    // Bail cleanly if input opened a modal menu, paused, or deactivated gameplay
    if (!IsGameplayInputSafe()) return;

    ApplySmoothScroll(scrollDt);

    void* tac = reinterpret_cast<void*>(Read<DWORD>(ADDR_TACTICAL_PTR));
    if (tac) {
        void** vtbl = *reinterpret_cast<void***>(tac);
        FnTacticalVFunc fn5C = reinterpret_cast<FnTacticalVFunc>(vtbl[0x5C / 4]);
        if (fn5C) fn5C(tac);
    }

    double t0 = NowSec();
    Game_GScreenRender(reinterpret_cast<void*>(ADDR_GSCREEN));
    double ms = (NowSec() - t0) * 1000.0;
    g_statExtraRenders++;
    g_statRenderMsSum += ms;
    if (ms > g_statRenderMsMax) g_statRenderMsMax = ms;
    (void)now;
}

static void RunSinglePlayerWaitAndRender(bool isPauseLoop) {
    EnsureConfig();
    double now = NowSec();
    int delayTicks = Read<int>(ADDR_FRAME_DELAY);
    if (delayTicks < 0) delayTicks = 0;
    if (delayTicks > 12) delayTicks = 12;
    int gameSpeed = Read<int>(ADDR_GAME_SPEED);

    g_statSimFrames++;

    // Speed changed or uninitialized or hit a long stall (>250ms): reset accumulators cleanly
    double simPeriodSec = static_cast<double>(delayTicks) * 0.016;
    if (!g_cfg.exactFramePacing) {
        // Fallback: yield without QPC drift accumulation
        g_nextSimSec = now + simPeriodSec;
    } else if (g_nextSimSec == 0.0 || gameSpeed != g_lastGameSpeed || (now - g_nextSimSec) > 0.25 || (g_nextSimSec - now) > 0.5) {
        g_nextSimSec = now + simPeriodSec;
        g_lastGameSpeed = gameSpeed;
    } else {
        g_nextSimSec += simPeriodSec;
    }

    if (g_lastScrollSec == 0.0 || (now - g_lastScrollSec) > 0.25) {
        g_lastScrollSec = now;
    }

    const double renderPeriodSec = 1.0 / static_cast<double>(g_cfg.targetRenderFPS);

    // Keep render phase uniformly anchored across Main_Loop ticks instead of resetting
    // on Wait_MainLoop_Hook entry (prevents uneven 5ms/15ms/11ms scroll sub-steps).
    if (g_nextRenderSec == 0.0 || (now - g_nextRenderSec) > (renderPeriodSec * 2.0) || (g_nextRenderSec - now) > 0.25) {
        g_nextRenderSec = now + renderPeriodSec;
    } else if (g_nextRenderSec < now) {
        g_nextRenderSec += renderPeriodSec;
    }
    g_smoothScrollHandledThisTick = (!isPauseLoop && g_cfg.smoothScroll && IsGameplayInputSafe());

    // Main decoupled wait loop until next simulation tick deadline
    if (delayTicks > 0) {
        for (;;) {
            now = NowSec();
            double simRem = g_nextSimSec - now;
            if (simRem <= 0.0) break;

            Game_CallBack();

            if (!isPauseLoop && IsGameplayInputSafe()) {
                // Skip extra mid-tick renders when simulation is already >= 62.5 Hz (delayTicks <= 1),
                // avoiding needless CPU contention on GameSpeed=1 while keeping GameSpeed=2..6 silky smooth.
                if (delayTicks >= 2 && now >= g_nextRenderSec && simRem > 0.0025) {
                    double sdt = now - g_lastScrollSec;
                    g_lastScrollSec = now;
                    RunExtraRenderPass(now, sdt);
                    g_nextRenderSec += renderPeriodSec;
                    if (g_nextRenderSec < now) {
                        g_nextRenderSec = now + renderPeriodSec;
                    }
                    continue;
                }
                double nextWake = (g_nextRenderSec < g_nextSimSec) ? g_nextRenderSec : g_nextSimSec;
                WaitUntil(nextWake, true);
            } else {
                // Pause menu or unfocused: keep CPU low and wake immediately on input
                if (!Read<BYTE>(ADDR_GAME_ACTIVE)) break;
                double pauseWake = now + (isPauseLoop ? renderPeriodSec : 0.016);
                if (g_nextSimSec < pauseWake) pauseWake = g_nextSimSec;
                WaitUntil(pauseWake, true);
                if (isPauseLoop && Read<BYTE>(ADDR_GAME_FOCUSED)) {
                    Game_ProcessMessages();
                }
            }
        }
    }

    // Queue the final smooth-scroll sub-step right as we return to Main_Loop so the
    // upcoming Main_Loop GScreenClass::Render (0x55D8F2) advances TacticalPos evenly
    // instead of duplicating the previous frame's camera position.
    if (!isPauseLoop && g_cfg.smoothScroll && IsGameplayInputSafe()) {
        double exitNow = NowSec();
        double sdt = exitNow - g_lastScrollSec;
        g_lastScrollSec = exitNow;
        if (sdt > 0.001) {
            ApplySmoothScroll(sdt);
        }
    }

    UpdateVanillaFpsStats();
    MaybeLogStats(NowSec(), gameSpeed);
}

// ============================================================================
// Syringe Exports
// ============================================================================
extern "C" __declspec(dllexport) HRESULT __cdecl SyringeHandshake(SyringeHandshakeInfo* pInfo) {
    if (!pInfo) return E_POINTER;
    if (pInfo->exeTimestamp == 0x3BDF544E && pInfo->exeCRC == 0x1B499086) {
        if (pInfo->Message && pInfo->cchMessage > 0) {
            std::snprintf(pInfo->Message, pInfo->cchMessage,
                "MOSmoothLoop 1.0: Single-player render/input/scroll decoupling ready.");
        }
        return S_OK;
    }
    if (pInfo->Message && pInfo->cchMessage > 0) {
        std::snprintf(pInfo->Message, pInfo->cchMessage,
            "MOSmoothLoop: Unsupported gamemd.exe (expected YR 1.001 UC CRC 0x1B499086).");
    }
    return S_FALSE;
}

extern "C" __declspec(dllexport) DWORD __cdecl Wait_MainLoop_Hook(REGISTERS* /*R*/) {
    EnsureConfig();
    if (!g_cfg.enabled || !IsSinglePlayerSession() || g_inHook) {
        g_smoothScrollHandledThisTick = false;
        return 0; // Run vanilla call 0x55E160
    }
    g_inHook = true;
    RunSinglePlayerWaitAndRender(false);
    g_inHook = false;
    return RET_AFTER_WAIT_MAIN;
}

extern "C" __declspec(dllexport) DWORD __cdecl Wait_PauseLoop_Hook(REGISTERS* /*R*/) {
    EnsureConfig();
    if (!g_cfg.enabled || !IsSinglePlayerSession() || g_inHook) {
        return 0;
    }
    g_inHook = true;
    RunSinglePlayerWaitAndRender(true);
    g_inHook = false;
    return RET_AFTER_WAIT_PAUSE;
}

extern "C" __declspec(dllexport) DWORD __cdecl Skip_MainLoopScroll_Hook(REGISTERS* /*R*/) {
    EnsureConfig();
    if (g_cfg.enabled && g_cfg.smoothScroll && g_smoothScrollHandledThisTick && IsSinglePlayerSession()) {
        return RET_AFTER_SCROLL;
    }
    return 0;
}

extern "C" __declspec(dllexport) DWORD __cdecl ModalIdle_623120_Hook(REGISTERS* /*R*/) {
    EnsureConfig();
    if (!g_cfg.enabled || !g_cfg.fixModalIdleCPU || !IsSinglePlayerSession() || g_inHook) {
        return 0;
    }
    Game_ProcessMessages();
    Game_CallBack();
    // Wait up to 16ms or wake immediately (0ms latency) on any keyboard/mouse/window message
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 16, QS_ALLINPUT);
    g_statModalWaits++;
    MaybeLogStats(NowSec(), Read<int>(ADDR_GAME_SPEED));
    return RET_MODAL_IDLE_FALSE;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_DETACH) {
        if (g_timerPeriodSet) {
            timeEndPeriod(1);
            g_timerPeriodSet = false;
        }
        if (g_logFile) {
            std::fclose(g_logFile);
            g_logFile = nullptr;
        }
    }
    (void)hModule;
    return TRUE;
}
