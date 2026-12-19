#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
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

struct CoordStruct {
    int X;
    int Y;
    int Z;
};
#pragma pack(pop)

// ============================================================================
// Verified gamemd.exe (YR 1.001 UC, CRC 0x1B499086) addresses & offsets
// ============================================================================
static constexpr DWORD ADDR_SESSION_TYPE    = 0x00A8B238; // int (0=Campaign, 5=Skirmish)
static constexpr DWORD ADDR_SESSION_PTR     = 0x00A8B230; // SessionClass* (+0x62C = paused/menu)
static constexpr DWORD ADDR_GAME_ACTIVE     = 0x00A8E9A0; // byte
static constexpr DWORD ADDR_GAME_FOCUSED    = 0x00A8ED80; // byte
static constexpr DWORD ADDR_SUPPRESS_FLAG   = 0x00A8EDA0; // int
static constexpr DWORD ADDR_GAME_SPEED      = 0x00A8EB60; // int (0=uncapped .. 6=slowest)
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
static constexpr DWORD ADDR_KEY_FAST_UP     = 0x00A8EC08;
static constexpr DWORD ADDR_KEY_FAST_DN     = 0x00A8EC0C;
static constexpr DWORD ADDR_KEY_JUMP1       = 0x00A8EC00;
static constexpr DWORD ADDR_KEY_JUMP2       = 0x00A8EC04;
static constexpr DWORD ADDR_KEYBOARD_PTR    = 0x0087F770;
static constexpr DWORD ADDR_TACTICAL_W      = 0x0087F8DC;
static constexpr DWORD ADDR_TACTICAL_H      = 0x0087F8E0;
static constexpr DWORD ADDR_PRIMARY_SURF    = 0x00887300;
static constexpr DWORD ADDR_HIDDEN_SURF     = 0x0088731C;

// DynamicVectorClass<T*> globals (+0x04 Items, +0x10 Count) - verified via CTOR/DTOR
static constexpr DWORD ADDR_ARR_UNIT        = 0x008B4108; // UnitClass::Array
static constexpr DWORD ADDR_ARR_INFANTRY    = 0x00A83DE8; // InfantryClass::Array
static constexpr DWORD ADDR_ARR_AIRCRAFT    = 0x00A8E390; // AircraftClass::Array
static constexpr DWORD ADDR_ARR_BUILDING    = 0x00A8EB40; // BuildingClass::Array (turret facing only)
static constexpr DWORD ADDR_ARR_BULLET      = 0x00A8ED40; // BulletClass::Array
static constexpr DWORD ADDR_ARR_PARTICLE    = 0x00A83DC8; // ParticleClass::Array
static constexpr DWORD ADDR_ARR_ANIM        = 0x00A8E9A8; // AnimClass::Array (unattached only)
static constexpr DWORD ADDR_ARR_VOXEL_ANIM  = 0x00887388; // VoxelAnimClass::Array (verified dtor 0x7499F0)

// Verified object field offsets
static constexpr DWORD OFS_UNIQUE_ID        = 0x10;  // AbstractClass::UniqueID (verified 0x410220 / 0x735691)
static constexpr DWORD OFS_ABSTRACT_FLAGS   = 0x14;  // bit 2 (0x04) = IsOnMap/Active (verified 0x6D8F55)
static constexpr DWORD OFS_IN_LIMBO         = 0x81;  // ObjectClass::InLimbo (verified 0x5F4D45)
static constexpr DWORD OFS_LOCATION         = 0x9C;  // ObjectClass::Location CoordStruct (verified 0x5F65A0 / 0x6D8F6A)
static constexpr DWORD OFS_ANIM_OWNER       = 0xCC;  // AnimClass::OwnerObject (verified 0x424B59)
static constexpr DWORD OFS_BARREL_FACING    = 0x370; // TechnoClass::BarrelFacing (verified 0x73B7EE UnitClass::DrawVXL)
static constexpr DWORD OFS_PRIMARY_FACING   = 0x388; // TechnoClass::PrimaryFacing (verified 0x6F3BCA / 0x73BA8F / 0x43E089)
static constexpr DWORD OFS_SECONDARY_FACING = 0x3A0; // TechnoClass::SecondaryFacing / Turret (verified 0x73B75A / 0x73BA6C / 0x41440C)
static constexpr DWORD SIZE_FACING_CLASS    = 0x18;  // FacingClass byte size (Desired+0, Current+4, TimerStart+8, TimerLeft+10, ROT+14)

// FPS stats globals (updated identically to 0x55E33B..0x55E3FD)
static constexpr DWORD ADDR_FPS_CURR        = 0x00ABCD40;
static constexpr DWORD ADDR_FPS_LAST        = 0x00ABCD44;
static constexpr DWORD ADDR_FPS_SUM         = 0x00ABCD48;
static constexpr DWORD ADDR_FPS_PERIODS     = 0x00ABCD4C;
static constexpr DWORD ADDR_FPS_TIMER_START = 0x00ABCD88;
static constexpr DWORD ADDR_FPS_TIMER_DELAY = 0x00ABCD90;
static constexpr DWORD ADDR_FPS_TIMER_INIT  = 0x00ABCD94;

// Hook return addresses
static constexpr DWORD RET_AFTER_WAIT_MAIN  = 0x0055DE9F;
static constexpr DWORD RET_AFTER_WAIT_PAUSE = 0x0055D859;
static constexpr DWORD RET_AFTER_SCROLL     = 0x0055DD9B;
static constexpr DWORD RET_MODAL_IDLE_FALSE = 0x0062315F;

// Game function pointers
using FnVoid           = void(__cdecl*)();
using FnProcessInput   = void(__fastcall*)(DWORD* pKey);
using FnGScreenInput   = void(__thiscall*)(void* self, DWORD* pKey, int* pMouseX, int* pMouseY);
using FnGScreenRender  = void(__thiscall*)(void* self);
using FnKeyboardDown   = char(__thiscall*)(void* kbd, DWORD key);
using FnTacticalVFunc  = void(__thiscall*)(void* self);
using FnTacticalScroll = void(__thiscall*)(void* self, int dir, int pixels);
using FnFacingCurrent  = DWORD*(__thiscall*)(void* self, DWORD* outDir);

static const FnVoid           Game_CallBack         = reinterpret_cast<FnVoid>(0x0048D080);
static const FnVoid           Game_ProcessMessages  = reinterpret_cast<FnVoid>(0x005D4D50);
static const FnProcessInput   Game_ProcessInput     = reinterpret_cast<FnProcessInput>(0x0055DEE0);
static const FnGScreenInput   Game_GScreenInput     = reinterpret_cast<FnGScreenInput>(0x004F4320);
static const FnGScreenRender  Game_GScreenRender    = reinterpret_cast<FnGScreenRender>(0x004F4480);
static const FnKeyboardDown   Game_KeyboardDown     = reinterpret_cast<FnKeyboardDown>(0x0054F5C0);
static const FnTacticalScroll Game_TacticalScroll   = reinterpret_cast<FnTacticalScroll>(0x006D8530);
static const FnFacingCurrent  Game_FacingGetCurrent = reinterpret_cast<FnFacingCurrent>(0x004C93D0);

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
// Configuration & Global State
// ============================================================================
struct Config {
    bool enabled = true;
    int targetRenderFPS = 120;
    bool smoothScroll = true;
    double scrollSpeedScale = 1.0;
    bool interpolateEntities = true;
    bool interpolateFacing = true;
    bool fixModalIdleCPU = true;
    bool exactFramePacing = true;
    bool debugLog = false;
};

static Config g_cfg;
static bool g_cfgLoaded = false;
static bool g_inHook = false;
static bool g_smoothScrollHandledThisTick = false;

static LARGE_INTEGER g_qpcFreq = {};
static double g_nextSimSec = 0.0;
static double g_simTickSec = 0.0;
static double g_lastScrollSec = 0.0;
static double g_nextRenderSec = 0.0;
static double g_scrollAccumPx[4] = { 0.0, 0.0, 0.0, 0.0 };
static int g_lastGameSpeed = -1;

// Telemetry counters
static double g_logLastSec = 0.0;
static DWORD g_statSimFrames = 0;
static DWORD g_statExtraRenders = 0;
static DWORD g_statScrollSteps = 0;
static DWORD g_statModalWaits = 0;
static double g_statRenderMsSum = 0.0;
static double g_statRenderMsMax = 0.0;
static DWORD g_statSnapKind[8] = {};
static DWORD g_statMovKind[8]  = {};
static DWORD g_statOnScreenMov = 0;
static int   g_statMaxDLept    = 0;
static DWORD g_statInterpPosCount = 0;
static DWORD g_statInterpFacCount = 0;
static DWORD g_statSnapCount = 0;
static DWORD g_statInterpFrames = 0;
static FILE* g_logFile = nullptr;
static bool g_timerPeriodSet = false;

// ============================================================================
// Zero-allocation Render-Time Entity Snapshot Interpolation Engine
// ============================================================================
enum EntityKind : uint8_t {
    KIND_UNIT = 0,       // Location + BarrelFacing + PrimaryFacing + SecondaryFacing
    KIND_INFANTRY = 1,   // Location + PrimaryFacing
    KIND_AIRCRAFT = 2,   // Location + PrimaryFacing + SecondaryFacing
    KIND_BUILDING = 3,   // PrimaryFacing only (defensive turrets)
    KIND_BULLET = 4,     // Location only
    KIND_PARTICLE = 5,   // Location only
    KIND_ANIM = 6,       // Location only (unattached only)
    KIND_VOXEL_ANIM = 7, // Location only (tumbling voxel debris)
};

struct SnapEntry {
    DWORD ptr;
    DWORD vtable;
    DWORD uniqueId;
    CoordStruct loc;
    uint16_t barrelDir;
    uint16_t primaryDir;
    uint16_t secondaryDir;
    uint8_t kind;
    uint8_t hasBarrel;
    uint8_t hasPrimary;
    uint8_t hasSecondary;
    uint8_t valid;
};

struct HashSlot {
    DWORD ptr;
    uint32_t gen;
    uint32_t idx;
};

struct SavedPos {
    DWORD ptr;
    CoordStruct orig;
};

struct SavedFacing {
    DWORD addr;
    uint8_t orig[SIZE_FACING_CLASS];
};

static constexpr uint32_t MAX_ENTITIES   = 8192;
static constexpr uint32_t HASH_SIZE      = 16384; // power of 2, load factor <= 0.5
static constexpr uint32_t HASH_MASK      = HASH_SIZE - 1;

static SnapEntry   g_snapA[MAX_ENTITIES];
static SnapEntry   g_snapB[MAX_ENTITIES];
static SnapEntry*  g_snapPrev = g_snapA;
static SnapEntry*  g_snapCurr = g_snapB;
static uint32_t    g_prevCount = 0;
static uint32_t    g_currCount = 0;
static HashSlot    g_prevHash[HASH_SIZE];
static uint32_t    g_prevGen = 0;
static bool        g_snapValid = false;
static int         g_lastSnapFrame = -1;

static SavedPos    g_savedPos[MAX_ENTITIES];
static uint32_t    g_savedPosCount = 0;
static SavedFacing g_savedFac[MAX_ENTITIES];
static uint32_t    g_savedFacCount = 0;

static inline uint32_t HashPtr(DWORD p) {
    p ^= p >> 16;
    p *= 0x7FEB352Du;
    p ^= p >> 15;
    p *= 0x846CA68Bu;
    p ^= p >> 16;
    return p & HASH_MASK;
}

static inline uint16_t ReadFacingRaw(DWORD objPtr, DWORD ofs) {
    DWORD outDir = 0;
    Game_FacingGetCurrent(reinterpret_cast<void*>(objPtr + ofs), &outDir);
    return static_cast<uint16_t>(outDir & 0xFFFFu);
}

static inline bool IsEntityDrawable(DWORD ptr, EntityKind kind) {
    if (ptr < 0x00010000u) return false;
    // Verified empirically on live gamemd.exe arrays:
    //   +0x74 = IsOnMap/IsAlive (1 for active Unit/Inf/Air/Bld/Anim/Bullet/Particle; 0 for garrisoned/limbo)
    //   +0x81 = InLimbo (0 when on map)
    //   NOTE: do NOT require +0x14 bit 2 (0x04) - Building (0x03) and Anim (0x02) do not set bit 2!
    if (Read<BYTE>(ptr + 0x74) == 0) return false;
    if (Read<BYTE>(ptr + OFS_IN_LIMBO) != 0) return false;
    if (kind == KIND_ANIM) {
        // Skip attached anims (they follow their owner's position)
        if (Read<DWORD>(ptr + OFS_ANIM_OWNER) != 0) return false;
    }
    return true;
}

static void CaptureVector(DWORD vecAddr, EntityKind kind) {
    int count = Read<int>(vecAddr + 0x10);
    DWORD itemsAddr = Read<DWORD>(vecAddr + 0x04);
    if (count <= 0 || count > 16384 || itemsAddr < 0x00010000u) return;

    DWORD* items = reinterpret_cast<DWORD*>(itemsAddr);
    for (int i = 0; i < count && g_currCount < MAX_ENTITIES; ++i) {
        DWORD ptr = items[i];
        if (!IsEntityDrawable(ptr, kind)) continue;

        SnapEntry& e = g_snapCurr[g_currCount++];
        e.ptr = ptr;
        e.vtable = Read<DWORD>(ptr);
        e.uniqueId = Read<DWORD>(ptr + OFS_UNIQUE_ID);
        e.kind = static_cast<uint8_t>(kind);
        e.loc.X = Read<int>(ptr + OFS_LOCATION);
        e.loc.Y = Read<int>(ptr + OFS_LOCATION + 4);
        e.loc.Z = Read<int>(ptr + OFS_LOCATION + 8);
        e.barrelDir = 0;
        e.primaryDir = 0;
        e.secondaryDir = 0;
        e.hasBarrel = 0;
        e.hasPrimary = 0;
        e.hasSecondary = 0;
        e.valid = 1;

        if (g_cfg.interpolateFacing) {
            if (kind == KIND_UNIT) {
                e.barrelDir = ReadFacingRaw(ptr, OFS_BARREL_FACING);
                e.hasBarrel = 1;
            }
            if (kind == KIND_UNIT || kind == KIND_AIRCRAFT || kind == KIND_INFANTRY || kind == KIND_BUILDING) {
                e.primaryDir = ReadFacingRaw(ptr, OFS_PRIMARY_FACING);
                e.hasPrimary = 1;
            }
            if (kind == KIND_UNIT || kind == KIND_AIRCRAFT) {
                e.secondaryDir = ReadFacingRaw(ptr, OFS_SECONDARY_FACING);
                e.hasSecondary = 1;
            }
        }
        g_statSnapKind[kind]++;
    }
}

static void ResetSnapshots() {
    g_prevCount = 0;
    g_currCount = 0;
    g_snapValid = false;
    g_lastSnapFrame = -1;
}

static void CaptureEntitySnapshot() {
    if (!g_cfg.interpolateEntities || !IsSinglePlayerSession() || !IsGameplayInputSafe()) {
        ResetSnapshots();
        return;
    }

    int curFrame = Read<int>(0x00A8ED84);
    if (curFrame == g_lastSnapFrame && g_snapValid) {
        return; // already captured this tick
    }

    // Swap buffers: old curr -> new prev
    SnapEntry* tmp = g_snapPrev;
    g_snapPrev = g_snapCurr;
    g_snapCurr = tmp;
    g_prevCount = g_currCount;
    g_currCount = 0;

    // Rebuild O(1) open-addressing hash map for prev using generation bump
    g_prevGen++;
    if (g_prevGen == 0) {
        std::memset(g_prevHash, 0, sizeof(g_prevHash));
        g_prevGen = 1;
    }
    for (uint32_t i = 0; i < g_prevCount; ++i) {
        DWORD p = g_snapPrev[i].ptr;
        uint32_t slot = HashPtr(p);
        while (g_prevHash[slot].gen == g_prevGen) {
            slot = (slot + 1u) & HASH_MASK;
        }
        g_prevHash[slot].ptr = p;
        g_prevHash[slot].gen = g_prevGen;
        g_prevHash[slot].idx = i;
    }

    std::memset(g_statSnapKind, 0, sizeof(g_statSnapKind));
    CaptureVector(ADDR_ARR_UNIT,     KIND_UNIT);
    CaptureVector(ADDR_ARR_INFANTRY, KIND_INFANTRY);
    CaptureVector(ADDR_ARR_AIRCRAFT, KIND_AIRCRAFT);
    CaptureVector(ADDR_ARR_BUILDING, KIND_BUILDING);
    CaptureVector(ADDR_ARR_BULLET,   KIND_BULLET);
    CaptureVector(ADDR_ARR_PARTICLE,   KIND_PARTICLE);
    CaptureVector(ADDR_ARR_ANIM,       KIND_ANIM);
    CaptureVector(ADDR_ARR_VOXEL_ANIM, KIND_VOXEL_ANIM);

    g_statSnapCount = g_currCount;
    g_snapValid = (g_prevCount > 0 && curFrame == g_lastSnapFrame + 1);
    g_lastSnapFrame = curFrame;
}

static inline const SnapEntry* FindPrev(DWORD ptr) {
    uint32_t slot = HashPtr(ptr);
    while (g_prevHash[slot].gen == g_prevGen) {
        if (g_prevHash[slot].ptr == ptr) {
            return &g_snapPrev[g_prevHash[slot].idx];
        }
        slot = (slot + 1u) & HASH_MASK;
    }
    return nullptr;
}

static inline int64_t MaxLerpDistSq(EntityKind kind) {
    // 1 cell = 256 leptons. Skip interpolation on teleports/Chronosphere/spawns.
    switch (kind) {
    case KIND_BULLET:   return 2048LL * 2048LL; // up to 8 cells/tick for fast missiles/shells
    case KIND_AIRCRAFT: return 1024LL * 1024LL; // up to 4 cells/tick
    case KIND_PARTICLE: return 1024LL * 1024LL;
    case KIND_ANIM:       return 1024LL * 1024LL;
    case KIND_VOXEL_ANIM: return 1024LL * 1024LL;
    default:              return 768LL * 768LL;   // up to 3 cells/tick for ground/infantry
    }
}

static inline void TryApplyFacing(DWORD ptr, DWORD ofs, uint16_t prevRaw, uint16_t currRaw, double alpha) {
    int16_t delta = static_cast<int16_t>(currRaw - prevRaw);
    if (delta == 0) return;
    int absDelta = delta < 0 ? -delta : delta;
    if (absDelta > 0x6000) return; // skip >135 deg instant snaps

    if (g_savedFacCount >= MAX_ENTITIES) return;
    DWORD addr = ptr + ofs;
    SavedFacing& sf = g_savedFac[g_savedFacCount++];
    sf.addr = addr;
    std::memcpy(sf.orig, reinterpret_cast<const void*>(addr), SIZE_FACING_CLASS);

    uint16_t interpRaw = static_cast<uint16_t>(static_cast<int>(prevRaw) + static_cast<int>(std::lround(delta * alpha)));
    DWORD raw32 = static_cast<DWORD>(interpRaw);
    // Force FacingClass::GetCurrent (0x4C93D0) to return interpRaw directly via ROT <= 0 path
    Write<DWORD>(addr + 0x00, raw32);      // Desired
    Write<DWORD>(addr + 0x04, raw32);      // Current
    Write<DWORD>(addr + 0x08, 0xFFFFFFFFu);// Timer.StartTime = -1
    Write<DWORD>(addr + 0x10, 0);          // Timer.TimeLeft = 0
    Write<int16_t>(addr + 0x14, 0);        // ROT = 0
    g_statInterpFacCount++;
}

static void ApplyInterpolatedState(double alpha) {
    g_savedPosCount = 0;
    g_savedFacCount = 0;

    if (!g_cfg.interpolateEntities || !g_snapValid) return;
    if (alpha <= 0.005 || alpha >= 0.995) return;

    DWORD curMoved = 0;
    for (uint32_t i = 0; i < g_currCount; ++i) {
        const SnapEntry& c = g_snapCurr[i];
        const SnapEntry* p = FindPrev(c.ptr);
        if (!p) continue;
        if (p->vtable != c.vtable || p->uniqueId != c.uniqueId || p->kind != c.kind) continue;

        // Re-validate object is still alive, unmodified by ProcessInput, and on-map
        if (!IsEntityDrawable(c.ptr, static_cast<EntityKind>(c.kind))) continue;
        if (Read<DWORD>(c.ptr) != c.vtable || Read<DWORD>(c.ptr + OFS_UNIQUE_ID) != c.uniqueId) continue;

        // Position interpolation (skip buildings; only their turrets rotate)
        if (c.kind != KIND_BUILDING) {
            int dx = c.loc.X - p->loc.X;
            int dy = c.loc.Y - p->loc.Y;
            int dz = c.loc.Z - p->loc.Z;
            if ((dx | dy | dz) != 0) {
                int64_t distSq = static_cast<int64_t>(dx) * dx + static_cast<int64_t>(dy) * dy + static_cast<int64_t>(dz) * dz;
                if (distSq <= MaxLerpDistSq(static_cast<EntityKind>(c.kind))) {
                    int liveX = Read<int>(c.ptr + OFS_LOCATION);
                    int liveY = Read<int>(c.ptr + OFS_LOCATION + 4);
                    int liveZ = Read<int>(c.ptr + OFS_LOCATION + 8);
                    if (liveX == c.loc.X && liveY == c.loc.Y && liveZ == c.loc.Z && g_savedPosCount < MAX_ENTITIES) {
                        SavedPos& sp = g_savedPos[g_savedPosCount++];
                        sp.ptr = c.ptr;
                        sp.orig = c.loc;

                        Write<int>(c.ptr + OFS_LOCATION,     p->loc.X + static_cast<int>(std::lround(dx * alpha)));
                        Write<int>(c.ptr + OFS_LOCATION + 4, p->loc.Y + static_cast<int>(std::lround(dy * alpha)));
                        Write<int>(c.ptr + OFS_LOCATION + 8, p->loc.Z + static_cast<int>(std::lround(dz * alpha)));
                        curMoved++;
                        if (g_logFile) {
                            g_statMovKind[c.kind]++;
                            int ad = (abs(dx) > abs(dy) ? abs(dx) : abs(dy));
                            if (abs(dz) > ad) ad = abs(dz);
                            if (ad > g_statMaxDLept) g_statMaxDLept = ad;
                            DWORD tacAddr = Read<DWORD>(ADDR_TACTICAL_PTR);
                            if (tacAddr) {
                                // Verified TacticalClass::CoordsToClient (0x6D2140): subtracts [tac+0xB0], [tac+0xB4]
                                int isoX = ((c.loc.X - c.loc.Y) * 30) >> 8;
                                int isoY = ((c.loc.X + c.loc.Y) * 15) >> 8;
                                isoY -= (c.loc.Z * 104) >> 7;
                                int sx = isoX - Read<int>(tacAddr + 0xB0);
                                int sy = isoY - Read<int>(tacAddr + 0xB4);
                                if (sx >= -128 && sx <= 1850 && sy >= -128 && sy <= 1200) {
                                    g_statOnScreenMov++;
                                }
                            }
                        }
                    }
                }
            }
        }

        // Facing interpolation (barrel + hull + turret)
        if (g_cfg.interpolateFacing) {
            if (c.hasBarrel && p->hasBarrel) {
                TryApplyFacing(c.ptr, OFS_BARREL_FACING, p->barrelDir, c.barrelDir, alpha);
            }
            if (c.hasPrimary && p->hasPrimary) {
                TryApplyFacing(c.ptr, OFS_PRIMARY_FACING, p->primaryDir, c.primaryDir, alpha);
            }
            if (c.hasSecondary && p->hasSecondary) {
                TryApplyFacing(c.ptr, OFS_SECONDARY_FACING, p->secondaryDir, c.secondaryDir, alpha);
            }
        }
    }

    if (curMoved > 0) {
        g_statInterpPosCount += curMoved;
        g_statInterpFrames++;
    }
}

static void RestoreOriginalState() {
    for (int i = static_cast<int>(g_savedFacCount) - 1; i >= 0; --i) {
        std::memcpy(reinterpret_cast<void*>(g_savedFac[i].addr), g_savedFac[i].orig, SIZE_FACING_CLASS);
    }
    for (int i = static_cast<int>(g_savedPosCount) - 1; i >= 0; --i) {
        DWORD ptr = g_savedPos[i].ptr;
        Write<int>(ptr + OFS_LOCATION,     g_savedPos[i].orig.X);
        Write<int>(ptr + OFS_LOCATION + 4, g_savedPos[i].orig.Y);
        Write<int>(ptr + OFS_LOCATION + 8, g_savedPos[i].orig.Z);
    }
    g_savedFacCount = 0;
    g_savedPosCount = 0;
}

// ============================================================================
// Timing, Config, Logging
// ============================================================================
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

    g_cfg.enabled             = GetPrivateProfileIntA("MOSmoothLoop", "Enabled", 1, iniPath) != 0;
    g_cfg.targetRenderFPS     = GetPrivateProfileIntA("MOSmoothLoop", "TargetRenderFPS", 120, iniPath);
    g_cfg.smoothScroll        = GetPrivateProfileIntA("MOSmoothLoop", "SmoothScroll", 1, iniPath) != 0;
    g_cfg.interpolateEntities = GetPrivateProfileIntA("MOSmoothLoop", "InterpolateEntities", 1, iniPath) != 0;
    g_cfg.interpolateFacing   = GetPrivateProfileIntA("MOSmoothLoop", "InterpolateFacing", 1, iniPath) != 0;
    g_cfg.fixModalIdleCPU     = GetPrivateProfileIntA("MOSmoothLoop", "FixModalIdleCPU", 1, iniPath) != 0;
    g_cfg.exactFramePacing    = GetPrivateProfileIntA("MOSmoothLoop", "ExactFramePacing", 1, iniPath) != 0;
    g_cfg.debugLog            = GetPrivateProfileIntA("MOSmoothLoop", "DebugLog", 0, iniPath) != 0;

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
                "MOSmoothLoop 2.0 init: enabled=%d fps=%d scroll=%d interpEnt=%d interpFac=%d modal=%d qpc=%d\n",
                g_cfg.enabled, g_cfg.targetRenderFPS, g_cfg.smoothScroll,
                g_cfg.interpolateEntities, g_cfg.interpolateFacing,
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
        double avgMoved = g_statInterpFrames ? (static_cast<double>(g_statInterpPosCount) / g_statInterpFrames) : 0.0;
        double avgFac = g_statExtraRenders ? (static_cast<double>(g_statInterpFacCount) / g_statExtraRenders) : 0.0;
        std::fprintf(g_logFile,
            "[t=%.1fs] spd=%d sim=%.1f/s xr=%.1f/s scr=%.1f/s | snap=%lu[U%lu,I%lu,A%lu,B%lu,Bl%lu,P%lu,An%lu,V%lu] movAvg=%.1f onScrAvg=%.1f maxDL=%d [U%lu,I%lu,A%lu,Bl%lu,P%lu,An%lu,V%lu] facAvg=%.1f | rAvg=%.2fms\n",
            now, gameSpeed, g_statSimFrames / dt, g_statExtraRenders / dt, g_statScrollSteps / dt,
            static_cast<unsigned long>(g_statSnapCount),
            static_cast<unsigned long>(g_statSnapKind[0]), static_cast<unsigned long>(g_statSnapKind[1]),
            static_cast<unsigned long>(g_statSnapKind[2]), static_cast<unsigned long>(g_statSnapKind[3]),
            static_cast<unsigned long>(g_statSnapKind[4]), static_cast<unsigned long>(g_statSnapKind[5]),
            static_cast<unsigned long>(g_statSnapKind[6]), static_cast<unsigned long>(g_statSnapKind[7]),
            avgMoved,
            g_statInterpFrames ? (static_cast<double>(g_statOnScreenMov) / g_statInterpFrames) : 0.0,
            g_statMaxDLept,
            static_cast<unsigned long>(g_statMovKind[0]), static_cast<unsigned long>(g_statMovKind[1]),
            static_cast<unsigned long>(g_statMovKind[2]), static_cast<unsigned long>(g_statMovKind[4]),
            static_cast<unsigned long>(g_statMovKind[5]), static_cast<unsigned long>(g_statMovKind[6]),
            static_cast<unsigned long>(g_statMovKind[7]),
            avgFac, avgRenderMs);
        std::fflush(g_logFile);
        g_logLastSec = now;
        g_statSimFrames = 0;
        g_statExtraRenders = 0;
        g_statScrollSteps = 0;
        g_statModalWaits = 0;
        g_statRenderMsSum = 0.0;
        g_statRenderMsMax = 0.0;
        g_statInterpPosCount = 0;
        g_statInterpFacCount = 0;
        g_statInterpFrames = 0;
        g_statOnScreenMov = 0;
        g_statMaxDLept = 0;
        std::memset(g_statMovKind, 0, sizeof(g_statMovKind));
    }
}

static void UpdateVanillaFpsStats() {
    BYTE init = Read<BYTE>(ADDR_FPS_TIMER_INIT);
    if ((init & 1) == 0) {
        Write<BYTE>(ADDR_FPS_TIMER_INIT, init | 1);
        Write<DWORD>(ADDR_FPS_TIMER_START, timeGetTime() >> 4);
        Write<DWORD>(ADDR_FPS_TIMER_DELAY, 0);
    }
    DWORD start = Read<DWORD>(ADDR_FPS_TIMER_START);
    DWORD delay = Read<DWORD>(ADDR_FPS_TIMER_DELAY);
    DWORD rem = delay;
    if (start != 0xFFFFFFFFu) {
        DWORD elapsed = (timeGetTime() >> 4) - start;
        rem = (static_cast<int>(elapsed) >= static_cast<int>(delay)) ? 0 : (delay - elapsed);
    }
    if (rem == 0) {
        DWORD curr = Read<DWORD>(ADDR_FPS_CURR);
        DWORD sum = Read<DWORD>(ADDR_FPS_SUM) + curr;
        DWORD periods = Read<DWORD>(ADDR_FPS_PERIODS) + 1;
        Write<DWORD>(ADDR_FPS_LAST, curr);
        Write<DWORD>(ADDR_FPS_CURR, 0);
        if (sum > 0x7FFFFFFFu) {
            Write<DWORD>(ADDR_FPS_SUM, 0);
            Write<DWORD>(ADDR_FPS_PERIODS, 0);
        } else {
            Write<DWORD>(ADDR_FPS_SUM, sum);
            Write<DWORD>(ADDR_FPS_PERIODS, periods);
        }
        Write<DWORD>(ADDR_FPS_TIMER_START, timeGetTime() >> 4);
        Write<DWORD>(ADDR_FPS_TIMER_DELAY, 60);
    }
}

static bool ApplySmoothScroll(double dt) {
    if (!g_cfg.smoothScroll || !IsGameplayInputSafe()) return false;
    void* tac = reinterpret_cast<void*>(Read<DWORD>(ADDR_TACTICAL_PTR));
    if (!tac) return false;

    DWORD flags = Read<DWORD>(ADDR_SCROLL_FLAGS);
    bool bLeft  = (flags & 0x0100u) != 0;
    bool bRight = (flags & 0x1000u) != 0;
    bool bUp    = (flags & 0x0001u) != 0;
    bool bDown  = (flags & 0x0010u) != 0;

    if (!bLeft && !bRight && !bUp && !bDown) {
        g_scrollAccumPx[0] = g_scrollAccumPx[1] = g_scrollAccumPx[2] = g_scrollAccumPx[3] = 0.0;
        return false;
    }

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
        // Never call FlagToRedraw(gscreen, 1) here; preserve TacticalClass incremental shift cache.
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
                if (wr == WAIT_OBJECT_0) break;
            } else {
                Sleep(ms);
            }
        } else {
            SwitchToThread();
        }
    }
}

static void RunExtraRenderPass(double scrollDt, double alpha) {
    // 1. Input, messages, smooth scroll & Tactical update run strictly on exact sim coords
    Game_ProcessMessages();
    if (!IsGameplayInputSafe()) return;

    DWORD key = 0;
    int mx = 0, my = 0;
    Game_GScreenInput(reinterpret_cast<void*>(ADDR_GSCREEN), &key, &mx, &my);
    Game_ProcessInput(&key);
    if (!IsGameplayInputSafe()) return;

    ApplySmoothScroll(scrollDt);

    void* tac = reinterpret_cast<void*>(Read<DWORD>(ADDR_TACTICAL_PTR));
    if (tac) {
        void** vtbl = *reinterpret_cast<void***>(tac);
        FnTacticalVFunc fn5C = reinterpret_cast<FnTacticalVFunc>(vtbl[0x5C / 4]);
        if (fn5C) fn5C(tac);
    }

    // 2. Temporarily write lerped visual state -> Render -> IMMEDIATELY restore exact sim state
    double t0 = NowSec();
    ApplyInterpolatedState(alpha);
    Game_GScreenRender(reinterpret_cast<void*>(ADDR_GSCREEN));
    RestoreOriginalState();
    double ms = (NowSec() - t0) * 1000.0;

    g_statExtraRenders++;
    g_statRenderMsSum += ms;
    if (ms > g_statRenderMsMax) g_statRenderMsMax = ms;
}

static void RunSinglePlayerWaitAndRender(bool isPauseLoop) {
    EnsureConfig();
    double now = NowSec();
    int delayTicks = Read<int>(ADDR_FRAME_DELAY);
    if (delayTicks < 0) delayTicks = 0;
    if (delayTicks > 12) delayTicks = 12;
    int gameSpeed = Read<int>(ADDR_GAME_SPEED);

    g_statSimFrames++;

    double simPeriodSec = static_cast<double>(delayTicks) * 0.016;
    if (!g_cfg.exactFramePacing) {
        g_nextSimSec = now + simPeriodSec;
    } else if (g_nextSimSec == 0.0 || gameSpeed != g_lastGameSpeed || (now - g_nextSimSec) > 0.25 || (g_nextSimSec - now) > 0.5) {
        g_nextSimSec = now + simPeriodSec;
        g_lastGameSpeed = gameSpeed;
    } else {
        g_nextSimSec += simPeriodSec;
    }

    if (g_simTickSec == 0.0 || (now - g_simTickSec) > 0.25) {
        g_simTickSec = now;
    }
    if (g_lastScrollSec == 0.0 || (now - g_lastScrollSec) > 0.25) {
        g_lastScrollSec = now;
    }

    const double renderPeriodSec = 1.0 / static_cast<double>(g_cfg.targetRenderFPS);
    if (g_nextRenderSec == 0.0 || (now - g_nextRenderSec) > (renderPeriodSec * 2.0) || (g_nextRenderSec - now) > 0.25) {
        g_nextRenderSec = now + renderPeriodSec;
    } else if (g_nextRenderSec < now) {
        g_nextRenderSec += renderPeriodSec;
    }
    g_smoothScrollHandledThisTick = (!isPauseLoop && g_cfg.smoothScroll && IsGameplayInputSafe());

    if (delayTicks > 0) {
        for (;;) {
            now = NowSec();
            double simRem = g_nextSimSec - now;
            if (simRem <= 0.0) break;

            Game_CallBack();

            if (!isPauseLoop && IsGameplayInputSafe()) {
                if (delayTicks >= 2 && now >= g_nextRenderSec && simRem > 0.0025) {
                    double sdt = now - g_lastScrollSec;
                    g_lastScrollSec = now;
                    // Monotonic alpha in [0, 1] from prev tick (N-1) toward curr tick (N)
                    double alpha = (simPeriodSec > 0.0) ? ((now - g_simTickSec) / simPeriodSec) : 1.0;
                    if (alpha < 0.0) alpha = 0.0;
                    if (alpha > 1.0) alpha = 1.0;
                    RunExtraRenderPass(sdt, alpha);
                    g_nextRenderSec += renderPeriodSec;
                    if (g_nextRenderSec < now) {
                        g_nextRenderSec = now + renderPeriodSec;
                    }
                    continue;
                }
                double nextWake = (g_nextRenderSec < g_nextSimSec) ? g_nextRenderSec : g_nextSimSec;
                WaitUntil(nextWake, true);
            } else {
                ResetSnapshots();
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
                "MOSmoothLoop 2.0: Single-player decouple + snapshot entity/turret/bullet interpolation ready.");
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
        ResetSnapshots();
        return 0;
    }
    g_inHook = true;
    RunSinglePlayerWaitAndRender(false);
    g_inHook = false;
    return RET_AFTER_WAIT_MAIN;
}

extern "C" __declspec(dllexport) DWORD __cdecl Wait_PauseLoop_Hook(REGISTERS* /*R*/) {
    EnsureConfig();
    if (!g_cfg.enabled || !IsSinglePlayerSession() || g_inHook) {
        ResetSnapshots();
        return 0;
    }
    g_inHook = true;
    RunSinglePlayerWaitAndRender(true);
    g_inHook = false;
    return RET_AFTER_WAIT_PAUSE;
}

extern "C" __declspec(dllexport) DWORD __cdecl Skip_MainLoopScroll_Hook(REGISTERS* /*R*/) {
    EnsureConfig();
    if (!g_cfg.enabled || !IsSinglePlayerSession()) {
        ResetSnapshots();
        return 0;
    }
    // Executes 1 instruction after LogicClass::Update (0x55DC9E): capture exact tick N snapshot!
    CaptureEntitySnapshot();
    g_simTickSec = NowSec();

    if (g_cfg.smoothScroll && g_smoothScrollHandledThisTick) {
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
