// VrHmcs — Core native hook implementation for Ace Combat 7 (Steam Nov 2022 build).
//
// Whitelist-driven VR HMD/HMCS targeting & off-boresight missile guidance for all
// lock-on and semi-active weapons (24 stock + custom add-on SPWs).
//
// Hooks (all verified against ac7_image.bin):
//   1. APlayerPlane::GetLockReference                  (0x0081BAE0)
//   2. AMissile::UpdateSemiActiveGuidance              (0x00876710)
//   3. UTargetSelectionComponent::DrawSelectionAssist  (0x004C4CB0)
//   4. UTargetSelectionComponent::DrawSemiActiveAssist (0x004C4DD0)
//   5. UMissileMovementComponent::ComputeHoming        (0x008A3820)
//
// Written for MSVC 14.0 (VS 2015) /std:c++14 /MT /W4 /WX, KERNEL32.dll-only imports.

#include "vr_hmcs.h"

#include "ac7_offsets.h"
#include "config.h"
#include "hobs_state.h"
#include "math_pose.h"
#include "pe_verify.h"
#include "shared_pose.h"
#ifdef AC7_ENABLE_PORTABLE
#include "vrhmcs_resolver.h"
#include "portable/trampoline_v2.h"
#endif
#include "trampoline.h"
#include "whitelist.h"

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace vrhmcs {

namespace {

// ---------------------------------------------------------------------------
// Hooked game function signatures
// ---------------------------------------------------------------------------
using GetLockReferenceFn = void (*)(
    void* plane, bool useCamera, pose::Vec3* outPosition, pose::Rotator* outRotation);

using UpdateSemiActiveGuidanceFn = void (*)(void* missile);

using DrawSelectionAssistFn = void (*)(void* self, void* hud);

// Verified from DrawSelectionAssist (0x004C4CF2 / 0x004C4D08):
//   rcx = self, rdx = hud, r8 = camFwd, r9 = camUp, [rsp+0x20] = camRight, [rsp+0x28] = camPos
using DrawSemiActiveAssistFn = void (*)(
    void* self, void* hud,
    const pose::Vec3* camFwd, const pose::Vec3* camUp,
    const pose::Vec3* camRight, const pose::Vec3* camPos);

// Verified from caller (0x008A424D..0x008A427A) and body (0x008A3820..0x008A3B06):
//   rcx = mmc, xmm1 = dt, r8 = missilePos (&mmc[0x104]), r9 = targetPos (&mmc[0x1E4]),
//   [rsp+0x20] = missileRot (&mmc[0x1D8]), [rsp+0x28] = arg6
using ComputeHomingFn = ac7::u8 (*)(
    void* self,
    float deltaTime,
    const pose::Vec3* missilePos,
    const pose::Vec3* targetPos,
    const pose::Rotator* missileRot,
    const pose::Vec3* arg6);

// ---------------------------------------------------------------------------
// Thread-local call context (pure POD, zero-initialized)
// ---------------------------------------------------------------------------
struct TlsState {
    int           inMissileGuidance;
    int           suppressHmdForHud;
    int           inHudDraw;
    int           inSyntheticReticle;
    bool          lastApplied;
    bool          lastHadPose;
    bool          lastUseCamera;
    std::uint32_t lastPoseAgeMs;
    std::int32_t  lastViewIndex;
    pose::Vec3    lastNosePos;
    pose::Rotator lastNoseRot;
    pose::Vec3    lastCamPos;
    pose::Rotator lastCamRot;
    pose::Vec3    lastHmdPos;
    pose::Rotator lastHmdRot;
};

static __declspec(thread) TlsState g_Tls;

// Fast-path POD view of active config (zero heap allocations per hook call).
struct ConfigFast {
    bool               enabled;
    bool               matched;
    hobs::HobsMode     hobsMode;
    float              hobsMaxAngleDeg;
    cfg::HudCircleMode hudCircleMode;
    bool               drawLockonReticle;
    std::uint32_t      maxPoseAgeMs;
    bool               verboseLogging;
};

// ---------------------------------------------------------------------------
// Module state
// ---------------------------------------------------------------------------
static HMODULE          g_SelfModule   = nullptr;
static volatile LONG    g_State        = 0; // 0=uninit, 1=init-in-progress, 2=active, -1=refused/failed
static INIT_ONCE        g_LocksOnce    = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_LogLock;
static CRITICAL_SECTION g_MapLock;
static CRITICAL_SECTION g_CfgLock;
static CRITICAL_SECTION g_HobsLock;

static HANDLE           g_LogFile      = INVALID_HANDLE_VALUE;
static std::wstring     g_ModuleDir;
static std::wstring     g_IniPath;
static std::wstring     g_LogPath;

static cfg::Config      g_Config;
static volatile LONG    g_FastEnabled  = 1;
static volatile LONG    g_FastHobsMode = static_cast<LONG>(hobs::HobsMode::Auto);
static void* volatile   g_LastPlayerPlane = nullptr;

static vrshare::Mapping g_PoseMap;
static DWORD            g_LastMapRetryTick = 0;
static bool             g_LoggedMapConnect = false;
static bool             g_LoggedFirstPose  = false;
static bool             g_LoggedNoMap      = false;

static hobs::HobsTracker g_HobsTracker;

#ifdef AC7_ENABLE_PORTABLE
static ac7p::NearTrampolinePool g_Pool;
static ac7p::PortableDetour     g_HookGetLockRef;
static ac7p::PortableDetour     g_HookUpdateSemiActive;
static ac7p::PortableDetour     g_HookDrawSelection;
static ac7p::PortableDetour     g_HookDrawSemiActive;
static ac7p::PortableDetour     g_HookComputeHoming;
static bool                     g_UsingPortableFallback = false;
#else
static hook::TrampolinePool g_Pool;
static hook::Detour         g_HookGetLockRef;
static hook::Detour         g_HookUpdateSemiActive;
static hook::Detour         g_HookDrawSelection;
static hook::Detour         g_HookDrawSemiActive;
static hook::Detour         g_HookComputeHoming;
#endif

// Telemetry counters & log throttles
static volatile LONG g_StatLockRefApplied   = 0;
static volatile LONG g_StatMissileApplied   = 0;
static volatile LONG g_StatHudApplied       = 0;
static volatile LONG g_StatSyntheticHud     = 0;
static volatile LONG g_StatHobsLaunches     = 0;
static volatile LONG g_StatHobsTicks        = 0;
static volatile LONG g_StatStaleFallbacks   = 0;
static DWORD         g_LastFlightLogTick    = 0;
static DWORD         g_LastLockLogTick      = 0;
static DWORD         g_LastHudLogTick       = 0;

static BOOL CALLBACK InitLocksCallback(PINIT_ONCE, PVOID, PVOID*) {
    ::InitializeCriticalSection(&g_LogLock);
    ::InitializeCriticalSection(&g_MapLock);
    ::InitializeCriticalSection(&g_CfgLock);
    ::InitializeCriticalSection(&g_HobsLock);
    return TRUE;
}

static void EnsureLocks() {
    ::InitOnceExecuteOnce(&g_LocksOnce, InitLocksCallback, nullptr, nullptr);
}

// ---------------------------------------------------------------------------
// File logging (KERNEL32.dll only, immediate WriteFile)
// ---------------------------------------------------------------------------
static void OpenLogFileLocked() {
    if (g_LogFile != INVALID_HANDLE_VALUE || g_LogPath.empty()) {
        return;
    }
    g_LogFile = ::CreateFileW(
        g_LogPath.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
}

static void LogLine(const char* fmt, ...) {
    EnsureLocks();
    SYSTEMTIME st;
    ::GetLocalTime(&st);

    char msg[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    char line[1120];
    const int len = std::snprintf(
        line, sizeof(line),
        "[%02u:%02u:%02u.%03u] %s\r\n",
        static_cast<unsigned>(st.wHour),
        static_cast<unsigned>(st.wMinute),
        static_cast<unsigned>(st.wSecond),
        static_cast<unsigned>(st.wMilliseconds),
        msg);
    if (len <= 0) {
        return;
    }

    const DWORD toWrite = static_cast<DWORD>(
        (len < static_cast<int>(sizeof(line))) ? len : (static_cast<int>(sizeof(line)) - 1));

    ::EnterCriticalSection(&g_LogLock);
    if (g_LogFile != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        ::WriteFile(g_LogFile, line, toWrite, &written, nullptr);
    }
    ::LeaveCriticalSection(&g_LogLock);
}

static void CloseLogFile() {
    EnsureLocks();
    ::EnterCriticalSection(&g_LogLock);
    if (g_LogFile != INVALID_HANDLE_VALUE) {
        ::CloseHandle(g_LogFile);
        g_LogFile = INVALID_HANDLE_VALUE;
    }
    ::LeaveCriticalSection(&g_LogLock);
}

static void ResolvePaths() {
    wchar_t buf[MAX_PATH * 2];
    std::memset(buf, 0, sizeof(buf));
    const DWORD n = ::GetModuleFileNameW(
        g_SelfModule, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]) - 1));
    if (n == 0) {
        g_ModuleDir = L".";
    } else {
        std::wstring full(buf, n);
        const std::size_t slash = full.find_last_of(L"\\/");
        g_ModuleDir = (slash != std::wstring::npos) ? full.substr(0, slash) : L".";
    }
    g_IniPath = g_ModuleDir + L"\\VrHmcs.ini";
    g_LogPath = g_ModuleDir + L"\\VrHmcs.log";
}

static ConfigFast QueryConfigFast(const wl::WeaponQuery* query) {
    EnsureLocks();
    ConfigFast cf;
    std::memset(&cf, 0, sizeof(cf));
    ::EnterCriticalSection(&g_CfgLock);
    cf.enabled           = g_Config.enabled;
    cf.hobsMode          = g_Config.hobsLaunchAssist;
    cf.hobsMaxAngleDeg   = g_Config.hobsMaxAngleDeg;
    cf.hudCircleMode     = g_Config.hudCircleMode;
    cf.drawLockonReticle = g_Config.drawLockonReticle;
    cf.maxPoseAgeMs      = g_Config.maxPoseAgeMs;
    cf.verboseLogging    = g_Config.verboseLogging;
    cf.matched           = (query != nullptr) ? g_Config.whitelist.Matches(*query) : false;
    ::LeaveCriticalSection(&g_CfgLock);
    return cf;
}

// ---------------------------------------------------------------------------
// Defensive UE memory reads (never crashes on null/unmapped pointers)
// ---------------------------------------------------------------------------
static bool IsCanonicalUserPtr(const void* p) {
    const std::uintptr_t v = reinterpret_cast<std::uintptr_t>(p);
    return (v >= 0x10000u) && (v <= 0x00007FFFFFFFFFFFu);
}

template <typename T>
static bool SafeRead(const void* addr, T& out) {
    if (!IsCanonicalUserPtr(addr)) {
        return false;
    }
    const std::uintptr_t a = reinterpret_cast<std::uintptr_t>(addr);
    if (a + sizeof(T) < a) {
        return false;
    }
    if (!hook::IsCommittedReadable(addr, sizeof(T))) {
        return false;
    }
    std::memcpy(&out, addr, sizeof(T));
    return true;
}

static bool ReadActorPosition(const void* actor, pose::Vec3& outPos) {
    if (!actor) {
        return false;
    }
    const void* rootComp = nullptr;
    if (!SafeRead(static_cast<const ac7::u8*>(actor) + ac7::kActor_RootComponent, rootComp)
        || !rootComp)
    {
        return false;
    }
    return SafeRead(
        static_cast<const ac7::u8*>(rootComp) + ac7::kSceneComp_ComponentToWorldPos,
        outPos);
}

static void ReadFStringAscii(const void* fstringAddr, char* outBuf, std::size_t outSize) {
    if (!outBuf || outSize == 0) {
        return;
    }
    outBuf[0] = '\0';
    if (!fstringAddr) {
        return;
    }

    const auto* fBase = static_cast<const ac7::u8*>(fstringAddr);
    const wchar_t* data = nullptr;
    ac7::i32 num = 0;
    if (!SafeRead(fBase, data) || !SafeRead(fBase + 8, num)) {
        return;
    }
    if (!data || num <= 1 || num > 64) {
        return;
    }

    std::size_t maxChars = static_cast<std::size_t>(num - 1);
    if (maxChars >= outSize) {
        maxChars = outSize - 1;
    }
    if (!IsCanonicalUserPtr(data) || !hook::IsCommittedReadable(data, maxChars * sizeof(wchar_t))) {
        return;
    }

    std::size_t outLen = 0;
    for (std::size_t i = 0; i < maxChars; ++i) {
        const wchar_t ch = data[i];
        if (ch == L'\0') {
            break;
        }
        if (ch >= 0x20 && ch <= 0x7E) {
            outBuf[outLen++] = static_cast<char>(ch);
        }
    }
    outBuf[outLen] = '\0';
}

static void CopyWeaponNameFromActivator(
    const void* activator, ac7::i32 slotIdx, char* outBuf, std::size_t outSize)
{
    if (!outBuf || outSize == 0) {
        return;
    }
    outBuf[0] = '\0';
    if (!activator || slotIdx < 0 || slotIdx > 16) {
        return;
    }

    const auto* aBase = static_cast<const ac7::u8*>(activator);
    const ac7::u8* namesData = nullptr;
    ac7::i32 namesNum = 0;
    if (!SafeRead(aBase + ac7::kActivator_WeaponNameStringsData, namesData) || !namesData) {
        return;
    }
    if (!SafeRead(aBase + ac7::kActivator_WeaponNameStringsNum, namesNum)) {
        return;
    }
    if (slotIdx >= namesNum || namesNum > 32) {
        return;
    }
    ReadFStringAscii(
        namesData + static_cast<std::size_t>(slotIdx) * ac7::kFString_Stride,
        outBuf,
        outSize);
}

// ---------------------------------------------------------------------------
// Weapon inspection (works with stock weapons, DualSP, and custom add-on SPWs)
// ---------------------------------------------------------------------------
struct WeaponInfo {
    bool    valid;
    bool    isSpw;
    ac7::u8 weaponId;
    ac7::u8 assistType;
    ac7::u8 homingType;
    float   lockonAngle;
    float   lockonRange;
    float   assistAngle;
    char    name[32];
};

static wl::WeaponQuery ToWhitelistQuery(const WeaponInfo& info) {
    return wl::MakeQuery(
        info.weaponId,
        info.name,
        info.lockonAngle,
        info.assistType,
        info.homingType,
        info.isSpw);
}

static void EnsureFallbackWeaponName(WeaponInfo& info) {
    if (info.name[0] == '\0') {
        const char* stock = wl::StockWeaponName(info.weaponId);
        std::snprintf(info.name, sizeof(info.name), "%s", stock ? stock : "CUSTOM");
    }
}

static WeaponInfo QueryActiveWeapon(const void* plane) {
    WeaponInfo info;
    std::memset(&info, 0, sizeof(info));
    info.homingType = 0xFFu;
    if (!plane) {
        return info;
    }

    const auto* pBase = static_cast<const ac7::u8*>(plane);
    const void* activator = nullptr;
    if (!SafeRead(pBase + ac7::kPlane_PlayerWeaponActivator, activator) || !activator) {
        return info;
    }

    const auto* aBase = static_cast<const ac7::u8*>(activator);
    const void* container = nullptr;
    ac7::u8 bUseSpw = 0;
    if (!SafeRead(aBase + ac7::kActivator_SlotContainer, container) || !container) {
        return info;
    }
    if (!SafeRead(aBase + ac7::kActivator_bUseSpecialWeapon, bUseSpw)) {
        return info;
    }
    info.isSpw = (bUseSpw != 0);

    const auto* cBase = static_cast<const ac7::u8*>(container);
    const ac7::u8* slotsData = nullptr;
    ac7::i32 slotsNum = 0;
    if (!SafeRead(cBase + ac7::kSlotContainer_SlotsData, slotsData) || !slotsData) {
        return info;
    }
    if (!SafeRead(cBase + ac7::kSlotContainer_SlotsNum, slotsNum)) {
        return info;
    }

    const ac7::i32 slotIdx = info.isSpw ? ac7::kWeaponSlot_Spw : ac7::kWeaponSlot_Main;
    if (slotIdx < 0 || slotIdx >= slotsNum || slotsNum > 32) {
        return info;
    }

    const ac7::u8* slotPtr = slotsData + static_cast<std::size_t>(slotIdx) * ac7::kEquippedSlot_Stride;
    const void* weapon = nullptr;
    if (!SafeRead(slotPtr + ac7::kEquippedSlot_WeaponInstance, weapon) || !weapon) {
        return info;
    }

    const auto* wBase = static_cast<const ac7::u8*>(weapon);
    ac7::u8 wid = 0;
    if (!SafeRead(wBase + ac7::kWeapon_WeaponID, wid)) {
        return info;
    }
    info.weaponId = wid;
    info.valid    = true;

    SafeRead(wBase + ac7::kWeapon_LockonAngle, info.lockonAngle);
    SafeRead(wBase + ac7::kWeapon_LockonRange, info.lockonRange);
    SafeRead(wBase + ac7::kWeapon_SelectionAssistAngle, info.assistAngle);

    const void* tsc = nullptr;
    if (SafeRead(pBase + ac7::kPlane_TargetSelection, tsc) && tsc) {
        SafeRead(static_cast<const ac7::u8*>(tsc) + ac7::kTSC_SelectionAssistType, info.assistType);
    }

    CopyWeaponNameFromActivator(activator, slotIdx, info.name, sizeof(info.name));
    EnsureFallbackWeaponName(info);
    return info;
}

static WeaponInfo QueryMissileWeapon(const void* missile, const void* ownerPlane) {
    WeaponInfo info;
    std::memset(&info, 0, sizeof(info));
    info.homingType = 0xFFu;
    if (!missile) {
        return info;
    }

    const auto* mBase = static_cast<const ac7::u8*>(missile);
    ac7::u8 wid = 0;
    if (!SafeRead(mBase + ac7::kWeapon_WeaponID, wid)) {
        return info;
    }
    info.weaponId = wid;
    info.valid    = true;
    info.isSpw    = (wid != ac7::kWeaponID_Msl);

    SafeRead(mBase + ac7::kWeapon_LockonAngle, info.lockonAngle);
    SafeRead(mBase + ac7::kWeapon_LockonRange, info.lockonRange);
    SafeRead(mBase + ac7::kWeapon_SelectionAssistAngle, info.assistAngle);
    SafeRead(mBase + ac7::kMissile_HomingType, info.homingType);

    if (info.homingType == ac7::kHomingType_SemiActive) {
        info.assistType = ac7::kSelectionAssist_SemiActive;
    }

    // Resolve exact equipped slot name (distinguishes custom add-on SPWs even if
    // the player switched back to MSL or runs DualSP).
    if (ownerPlane) {
        const void* missileClass = nullptr;
        SafeRead(mBase + ac7::kUObject_ClassPrivate, missileClass);

        const void* activator = nullptr;
        if (SafeRead(static_cast<const ac7::u8*>(ownerPlane) + ac7::kPlane_PlayerWeaponActivator, activator)
            && activator)
        {
            const void* container = nullptr;
            if (SafeRead(static_cast<const ac7::u8*>(activator) + ac7::kActivator_SlotContainer, container)
                && container)
            {
                const ac7::u8* slotsData = nullptr;
                ac7::i32 slotsNum = 0;
                if (SafeRead(static_cast<const ac7::u8*>(container) + ac7::kSlotContainer_SlotsData, slotsData)
                    && slotsData
                    && SafeRead(static_cast<const ac7::u8*>(container) + ac7::kSlotContainer_SlotsNum, slotsNum)
                    && slotsNum > 0 && slotsNum <= 32)
                {
                    ac7::i32 matchedSlot = -1;
                    // Pass 1: exact UClass match on slot 2 then slot 1.
                    const ac7::i32 checkOrder[2] = { ac7::kWeaponSlot_Spw, ac7::kWeaponSlot_Main };
                    for (int k = 0; k < 2 && matchedSlot < 0; ++k) {
                        const ac7::i32 s = checkOrder[k];
                        if (s >= slotsNum) {
                            continue;
                        }
                        const ac7::u8* slotPtr = slotsData + static_cast<std::size_t>(s) * ac7::kEquippedSlot_Stride;
                        const void* slotCls = nullptr;
                        if (missileClass
                            && SafeRead(slotPtr + ac7::kEquippedSlot_WeaponClass, slotCls)
                            && slotCls == missileClass)
                        {
                            matchedSlot = s;
                        }
                    }
                    // Pass 2: fallback WeaponID match on slot weapon instance.
                    for (int k = 0; k < 2 && matchedSlot < 0; ++k) {
                        const ac7::i32 s = checkOrder[k];
                        if (s >= slotsNum) {
                            continue;
                        }
                        const ac7::u8* slotPtr = slotsData + static_cast<std::size_t>(s) * ac7::kEquippedSlot_Stride;
                        const void* slotInst = nullptr;
                        ac7::u8 instWid = 0;
                        if (SafeRead(slotPtr + ac7::kEquippedSlot_WeaponInstance, slotInst)
                            && slotInst
                            && SafeRead(static_cast<const ac7::u8*>(slotInst) + ac7::kWeapon_WeaponID, instWid)
                            && instWid == wid)
                        {
                            matchedSlot = s;
                        }
                    }
                    if (matchedSlot >= 0) {
                        info.isSpw = (matchedSlot == ac7::kWeaponSlot_Spw);
                        CopyWeaponNameFromActivator(activator, matchedSlot, info.name, sizeof(info.name));
                    }
                }
            }
        }
    }

    EnsureFallbackWeaponName(info);
    return info;
}

// ---------------------------------------------------------------------------
// Shared-memory HMD pose reader with lazy reconnect
// ---------------------------------------------------------------------------
static bool TryReadHmdPose(std::uint32_t maxAgeMs, vrshare::SharedPose& outPose, std::uint32_t& outAgeMs) {
    EnsureLocks();
    bool logConnected = false;
    bool logFirstPose = false;
    bool logWaiting   = false;
    bool ok           = false;
    const char* channelName = "";

    ::EnterCriticalSection(&g_MapLock);
    if (!g_PoseMap.view) {
        const DWORD now = ::GetTickCount();
        if (g_LastMapRetryTick == 0 || (now - g_LastMapRetryTick) >= 500u) {
            g_LastMapRetryTick = now;
            if (g_PoseMap.OpenReader()) {
                if (!g_LoggedMapConnect) {
                    g_LoggedMapConnect = true;
                    logConnected = true;
                    channelName  = g_PoseMap.ChannelName();
                }
            } else if (!g_LoggedNoMap) {
                g_LoggedNoMap = true;
                logWaiting = true;
            }
        }
    }

    if (g_PoseMap.view) {
        ok = vrshare::ReadPoseSeqlock(
            g_PoseMap.view, maxAgeMs, outPose, &outAgeMs, g_PoseMap.expectedMagic);
        if (ok && !g_LoggedFirstPose) {
            g_LoggedFirstPose = true;
            logFirstPose = true;
        }
    }
    ::LeaveCriticalSection(&g_MapLock);

    if (logConnected) {
        LogLine("[POSE] Connected to UEVR shared memory (%s).", channelName);
    } else if (logWaiting) {
        LogLine("[POSE] UEVR shared memory not open yet; waiting for UEVR injection (fallback=vanilla).");
    }
    if (logFirstPose) {
        LogLine(
            "[POSE] First fresh HMD pose received: view=%d frame=%d stereoCount=%u rot=(%.1f, %.1f, %.1f) pos=(%.1f, %.1f, %.1f)",
            static_cast<int>(outPose.viewIndex),
            static_cast<int>(outPose.frame),
            static_cast<unsigned>(outPose.stereoCount),
            static_cast<double>(outPose.pitch),
            static_cast<double>(outPose.yaw),
            static_cast<double>(outPose.roll),
            static_cast<double>(outPose.x),
            static_cast<double>(outPose.y),
            static_cast<double>(outPose.z));
    }
    return ok;
}

// ---------------------------------------------------------------------------
// Detour 1: APlayerPlane::GetLockReference (0x0081BAE0)
// ---------------------------------------------------------------------------
static void Detour_GetLockReference(
    void* plane,
    bool useCamera,
    pose::Vec3* outPosition,
    pose::Rotator* outRotation)
{
    auto orig = g_HookGetLockRef.Original<GetLockReferenceFn>();
    if (!orig) {
        return;
    }
    if (!plane || (!outPosition && !outRotation)) {
        orig(plane, useCamera, outPosition, outRotation);
        return;
    }

    ::InterlockedExchangePointer(&g_LastPlayerPlane, plane);

    if (g_FastEnabled == 0 || g_Tls.suppressHmdForHud > 0) {
        orig(plane, useCamera, outPosition, outRotation);
        return;
    }

    const bool inMissile = (g_Tls.inMissileGuidance > 0);
    const bool inHud     = (g_Tls.inHudDraw > 0);

    WeaponInfo winfo;
    std::memset(&winfo, 0, sizeof(winfo));
    ConfigFast cf;
    std::memset(&cf, 0, sizeof(cf));

    if (!inMissile && !inHud) {
        winfo = QueryActiveWeapon(plane);
        if (!winfo.valid) {
            orig(plane, useCamera, outPosition, outRotation);
            return;
        }
        const wl::WeaponQuery q = ToWhitelistQuery(winfo);
        cf = QueryConfigFast(&q);
        if (!cf.enabled || !cf.matched) {
            orig(plane, useCamera, outPosition, outRotation);
            return;
        }
    } else {
        cf = QueryConfigFast(nullptr);
        if (!cf.enabled) {
            orig(plane, useCamera, outPosition, outRotation);
            return;
        }
    }

    vrshare::SharedPose hmd;
    std::memset(&hmd, 0, sizeof(hmd));
    std::uint32_t ageMs = 0;
    const bool hasPose = TryReadHmdPose(cf.maxPoseAgeMs, hmd, ageMs);

    if (!hasPose) {
        ::InterlockedIncrement(&g_StatStaleFallbacks);
        if (inMissile) {
            g_Tls.lastApplied   = false;
            g_Tls.lastHadPose   = false;
            g_Tls.lastUseCamera = useCamera;
            g_Tls.lastPoseAgeMs = ageMs;
        }
        orig(plane, useCamera, outPosition, outRotation);
        return;
    }

    // Query nose first, then seed camera with nose before querying useCamera=true
    // (GetLockReference(plane, true, ...) returns without writing if PlayerCameraManager is null).
    pose::Vec3    nosePos = pose::MakeVec3(0.0f, 0.0f, 0.0f);
    pose::Rotator noseRot = pose::MakeRotator(0.0f, 0.0f, 0.0f);
    orig(plane, false, &nosePos, &noseRot);

    pose::Vec3    camPos = nosePos;
    pose::Rotator camRot = noseRot;
    orig(plane, true, &camPos, &camRot);

    const pose::Rotator hmdRot = pose::MakeRotator(hmd.pitch, hmd.yaw, hmd.roll);
    const pose::Vec3    hmdPos = pose::MakeVec3(hmd.x, hmd.y, hmd.z);

    if (outPosition) {
        *outPosition = camPos;
    }
    if (outRotation) {
        *outRotation = hmdRot;
    }

    ::InterlockedIncrement(&g_StatLockRefApplied);
    if (inMissile) {
        ::InterlockedIncrement(&g_StatMissileApplied);
        g_Tls.lastApplied   = true;
        g_Tls.lastHadPose   = true;
        g_Tls.lastUseCamera = useCamera;
        g_Tls.lastPoseAgeMs = ageMs;
        g_Tls.lastViewIndex = hmd.viewIndex;
        g_Tls.lastNosePos   = nosePos;
        g_Tls.lastNoseRot   = noseRot;
        g_Tls.lastCamPos    = camPos;
        g_Tls.lastCamRot    = camRot;
        g_Tls.lastHmdPos    = hmdPos;
        g_Tls.lastHmdRot    = hmdRot;
    } else if (!inHud && cf.verboseLogging) {
        const DWORD now = ::GetTickCount();
        if (g_LastLockLogTick == 0 || (now - g_LastLockLogTick) >= 1000u) {
            g_LastLockLogTick = now;

            const pose::Vec3 noseFwd = pose::ForwardFromRotator(noseRot);
            const pose::Vec3 hmdFwd  = pose::ForwardFromRotator(hmdRot);
            const float offNoseDeg   = pose::AngleDegBetween(noseFwd, hmdFwd);
            const float posDeltaM    = pose::Length(pose::Sub(hmdPos, camPos)) / ac7::kWorldUnitsPerMeter;

            int   hasTgt  = 0;
            int   bLocked = 0;
            const void* tsc = nullptr;
            if (SafeRead(static_cast<const ac7::u8*>(plane) + ac7::kPlane_TargetSelection, tsc) && tsc) {
                const auto* tBase = static_cast<const ac7::u8*>(tsc);
                const void* selTgt = nullptr;
                ac7::u8 lockedByte = 0;
                if (SafeRead(tBase + ac7::kTSC_SelectedTarget, selTgt) && selTgt) {
                    hasTgt = 1;
                }
                if (SafeRead(tBase + ac7::kTSC_bSelectionAssistLocked, lockedByte)) {
                    bLocked = (lockedByte != 0) ? 1 : 0;
                }
            }

            const float coneDeg = (winfo.assistType == ac7::kSelectionAssist_SemiActive)
                ? winfo.assistAngle
                : winfo.lockonAngle;
            const float rangeM = winfo.lockonRange / ac7::kWorldUnitsPerMeter;

            LogLine(
                "[HMCS-LOCK] wpn=%s(wid=%u,spw=%d) useCam=%d view=%d age=%ums | nose=(%.1f,%.1f,%.1f) hmd=(%.1f,%.1f,%.1f) offNose=%.1fdeg | tgt=%d saLocked=%d cone=%.1f range=%.0fm | hmdPosDelta=%.1fm",
                winfo.name,
                static_cast<unsigned>(winfo.weaponId),
                winfo.isSpw ? 1 : 0,
                useCamera ? 1 : 0,
                static_cast<int>(hmd.viewIndex),
                static_cast<unsigned>(ageMs),
                static_cast<double>(noseRot.pitch),
                static_cast<double>(noseRot.yaw),
                static_cast<double>(noseRot.roll),
                static_cast<double>(hmdRot.pitch),
                static_cast<double>(hmdRot.yaw),
                static_cast<double>(hmdRot.roll),
                static_cast<double>(offNoseDeg),
                hasTgt,
                bLocked,
                static_cast<double>(coneDeg),
                static_cast<double>(rangeM),
                static_cast<double>(posDeltaM));
        }
    }
}

// ---------------------------------------------------------------------------
// Detour 2: AMissile::UpdateSemiActiveGuidance (0x00876710)
// ---------------------------------------------------------------------------
static void Detour_UpdateSemiActiveGuidance(void* missile) {
    auto orig = g_HookUpdateSemiActive.Original<UpdateSemiActiveGuidanceFn>();
    if (!orig) {
        return;
    }
    if (!missile || g_FastEnabled == 0) {
        orig(missile);
        return;
    }

    const auto* mBase = static_cast<const ac7::u8*>(missile);
    ac7::u8 homingType = 0;
    if (!SafeRead(mBase + ac7::kMissile_HomingType, homingType)
        || homingType != ac7::kHomingType_SemiActive)
    {
        orig(missile);
        return;
    }

    const void* owner = nullptr;
    const void* tsc   = nullptr;
    if (!SafeRead(mBase + ac7::kWeapon_Owner, owner) || !owner) {
        orig(missile);
        return;
    }
    if (!SafeRead(static_cast<const ac7::u8*>(owner) + ac7::kPlane_TargetSelection, tsc) || !tsc) {
        orig(missile);
        return;
    }

    const WeaponInfo minfo = QueryMissileWeapon(missile, owner);
    const wl::WeaponQuery q = ToWhitelistQuery(minfo);
    const ConfigFast cf = QueryConfigFast(&q);
    if (!cf.enabled || !cf.matched) {
        orig(missile);
        return;
    }

    ++g_Tls.inMissileGuidance;
    g_Tls.lastApplied   = false;
    g_Tls.lastHadPose   = false;
    g_Tls.lastUseCamera = false;
    g_Tls.lastPoseAgeMs = 0;
    g_Tls.lastViewIndex = -1;

    orig(missile);

    --g_Tls.inMissileGuidance;

    if (!cf.verboseLogging) {
        return;
    }

    // Filter out unlaunched pylon dummy SAAM instances (no target and zero rotation).
    const void* target = nullptr;
    SafeRead(mBase + ac7::kMissile_Target, target);

    float   mmcHom    = -1.0f;
    float   mmcRot    = -1.0f;
    ac7::u8 mmcLost   = 0;
    int     hasMmcTgt = 0;
    const void* mmc   = nullptr;
    if (SafeRead(mBase + ac7::kMissile_MovementComp, mmc) && mmc) {
        const auto* mcBase = static_cast<const ac7::u8*>(mmc);
        SafeRead(mcBase + ac7::kMMC_MaxHomingAngle, mmcHom);
        SafeRead(mcBase + ac7::kMMC_MaxRotationAngle, mmcRot);
        SafeRead(mcBase + ac7::kMMC_bLostTarget, mmcLost);
        const void* homTgt = nullptr;
        if (SafeRead(mcBase + ac7::kMMC_HomingTarget, homTgt) && homTgt) {
            hasMmcTgt = 1;
        }
    }

    if (!target && mmcRot <= 0.0f) {
        return;
    }

    const DWORD now = ::GetTickCount();
    if (g_LastFlightLogTick != 0 && (now - g_LastFlightLogTick) < 250u) {
        return;
    }
    g_LastFlightLogTick = now;

    ac7::u8 bUseCam = 0;
    ac7::u8 bMp     = 0;
    float   coneDeg = 0.0f;
    float   rangeM  = 0.0f;
    SafeRead(mBase + ac7::kWeapon_bUseCameraLockOn, bUseCam);
    SafeRead(mBase + ac7::kMissile_bIsMultiplayer, bMp);
    SafeRead(mBase + ac7::kWeapon_SelectionAssistAngle, coneDeg);

    float rawRange = 0.0f;
    if (SafeRead(static_cast<const ac7::u8*>(tsc) + ac7::kTSC_SelectionAssistRange, rawRange)) {
        rangeM = rawRange / ac7::kWorldUnitsPerMeter;
    }

    pose::Vec3 targetPos = pose::MakeVec3(0.0f, 0.0f, 0.0f);
    pose::Vec3 mslPos    = pose::MakeVec3(0.0f, 0.0f, 0.0f);
    const bool hasTgtPos = ReadActorPosition(target, targetPos);
    const bool hasMslPos = ReadActorPosition(missile, mslPos);

    float angHmdDeg    = -1.0f;
    float angNoseDeg   = -1.0f;
    float offNoseDeg   = -1.0f;
    float distM        = -1.0f;
    float mslDistM     = -1.0f;
    float hmdPosDeltaM = -1.0f;

    if (g_Tls.lastApplied) {
        const pose::Vec3 hmdFwd  = pose::ForwardFromRotator(g_Tls.lastHmdRot);
        const pose::Vec3 noseFwd = pose::ForwardFromRotator(g_Tls.lastNoseRot);
        offNoseDeg   = pose::AngleDegBetween(noseFwd, hmdFwd);
        hmdPosDeltaM = pose::Length(pose::Sub(g_Tls.lastHmdPos, g_Tls.lastCamPos)) / ac7::kWorldUnitsPerMeter;

        if (hasTgtPos) {
            const pose::Vec3 fromCam  = pose::Sub(targetPos, g_Tls.lastCamPos);
            const pose::Vec3 fromNose = pose::Sub(targetPos, g_Tls.lastNosePos);
            angHmdDeg  = pose::AngleDegBetween(hmdFwd, fromCam);
            angNoseDeg = pose::AngleDegBetween(noseFwd, fromNose);
            distM      = pose::Length(fromCam) / ac7::kWorldUnitsPerMeter;
        }
    }
    if (hasTgtPos && hasMslPos) {
        mslDistM = pose::Length(pose::Sub(targetPos, mslPos)) / ac7::kWorldUnitsPerMeter;
    }

    LogLine(
        "[HMCS-FLIGHT] wpn=%s(wid=%u) applied=%d pose=%d view=%d age=%ums useCam=%u mp=%u | angHmd=%.1f angNose=%.1f cone=%.1f offNose=%.1f | dist=%.0fm range=%.0fm mslDist=%.0fm | mmcRot=%.1f mmcHom=%.1f lost=%u tgt=%d mmcTgt=%d | hmdPosDelta=%.1fm",
        minfo.name,
        static_cast<unsigned>(minfo.weaponId),
        g_Tls.lastApplied ? 1 : 0,
        g_Tls.lastHadPose ? 1 : 0,
        static_cast<int>(g_Tls.lastViewIndex),
        static_cast<unsigned>(g_Tls.lastPoseAgeMs),
        static_cast<unsigned>(bUseCam),
        static_cast<unsigned>(bMp),
        static_cast<double>(angHmdDeg),
        static_cast<double>(angNoseDeg),
        static_cast<double>(coneDeg),
        static_cast<double>(offNoseDeg),
        static_cast<double>(distM),
        static_cast<double>(rangeM),
        static_cast<double>(mslDistM),
        static_cast<double>(mmcRot),
        static_cast<double>(mmcHom),
        static_cast<unsigned>(mmcLost),
        target ? 1 : 0,
        hasMmcTgt,
        static_cast<double>(hmdPosDeltaM));
}

// ---------------------------------------------------------------------------
// Detour 3: UTargetSelectionComponent::DrawSelectionAssist (0x004C4CB0)
// Enables optional 3D HMCS seeker ring (DrawLockonReticle=1) for non-SAAM
// whitelisted lock-on weapons by reusing AC7's native DrawSemiActiveAssist.
// ---------------------------------------------------------------------------
static void Detour_DrawSelectionAssist(void* self, void* hud) {
    auto orig = g_HookDrawSelection.Original<DrawSelectionAssistFn>();
    if (!orig) {
        return;
    }
    if (!self || !hud || g_FastEnabled == 0) {
        orig(self, hud);
        return;
    }

    auto* tBase = static_cast<ac7::u8*>(self);
    void* plane = nullptr;
    if (SafeRead(tBase + ac7::kTSC_OwnerPlane, plane) && plane) {
        ::InterlockedExchangePointer(&g_LastPlayerPlane, plane);
    }

    ac7::u8 assistType = 0;
    if (!SafeRead(tBase + ac7::kTSC_SelectionAssistType, assistType)
        || assistType != ac7::kSelectionAssist_None)
    {
        // Native SAAM/TGTP (3) or unguided bomb/rocket (1, 2): leave untouched.
        orig(self, hud);
        return;
    }

    const WeaponInfo winfo = QueryActiveWeapon(plane);
    if (!winfo.valid || !(winfo.lockonAngle > 0.1f)) {
        orig(self, hud);
        return;
    }

    const wl::WeaponQuery q = ToWhitelistQuery(winfo);
    const ConfigFast cf = QueryConfigFast(&q);
    if (!cf.enabled || !cf.drawLockonReticle || !cf.matched) {
        orig(self, hud);
        return;
    }

    // Only draw the optional HMCS seeker ring when VR HMD pose is live.
    vrshare::SharedPose hmd;
    std::memset(&hmd, 0, sizeof(hmd));
    std::uint32_t ageMs = 0;
    if (!TryReadHmdPose(cf.maxPoseAgeMs, hmd, ageMs)) {
        orig(self, hud);
        return;
    }

    // Save the 4 fields read by DrawSelectionAssist / DrawSemiActiveAssist.
    float   savedRange  = 0.0f;
    float   savedAngle  = 0.0f;
    ac7::u8 savedLocked = 0;
    if (!SafeRead(tBase + ac7::kTSC_SelectionAssistRange, savedRange)
        || !SafeRead(tBase + ac7::kTSC_SelectionAssistAngle, savedAngle)
        || !SafeRead(tBase + ac7::kTSC_bSelectionAssistLocked, savedLocked))
    {
        orig(self, hud);
        return;
    }

    // Clamp angle to [1..35] deg so tan(angle) inside DrawSemiActiveAssist stays bounded.
    const float displayRange = (winfo.lockonRange > 100.0f) ? winfo.lockonRange : 20000.0f;
    const float displayAngle = pose::Clamp(winfo.lockonAngle, 1.0f, 35.0f);
    const ac7::u8 tmpType    = ac7::kSelectionAssist_SemiActive;
    const ac7::u8 tmpLocked  = 1u; // Lets DrawSemiActiveAssist call IsTargetLocked(tsc, SelectedTarget)

    std::memcpy(tBase + ac7::kTSC_SelectionAssistType, &tmpType, sizeof(tmpType));
    std::memcpy(tBase + ac7::kTSC_SelectionAssistRange, &displayRange, sizeof(displayRange));
    std::memcpy(tBase + ac7::kTSC_SelectionAssistAngle, &displayAngle, sizeof(displayAngle));
    std::memcpy(tBase + ac7::kTSC_bSelectionAssistLocked, &tmpLocked, sizeof(tmpLocked));

    ++g_Tls.inSyntheticReticle;
    orig(self, hud);
    --g_Tls.inSyntheticReticle;

    // Immediately restore original UTargetSelectionComponent fields.
    std::memcpy(tBase + ac7::kTSC_SelectionAssistType, &assistType, sizeof(assistType));
    std::memcpy(tBase + ac7::kTSC_SelectionAssistRange, &savedRange, sizeof(savedRange));
    std::memcpy(tBase + ac7::kTSC_SelectionAssistAngle, &savedAngle, sizeof(savedAngle));
    std::memcpy(tBase + ac7::kTSC_bSelectionAssistLocked, &savedLocked, sizeof(savedLocked));
}

// ---------------------------------------------------------------------------
// Detour 4: UTargetSelectionComponent::DrawSemiActiveAssist (0x004C4DD0)
// ---------------------------------------------------------------------------
static void Detour_DrawSemiActiveAssist(
    void* self,
    void* hud,
    const pose::Vec3* camFwd,
    const pose::Vec3* camUp,
    const pose::Vec3* camRight,
    const pose::Vec3* camPos)
{
    auto orig = g_HookDrawSemiActive.Original<DrawSemiActiveAssistFn>();
    if (!orig) {
        return;
    }
    if (!self || !camFwd || !camUp || !camRight || !camPos) {
        orig(self, hud, camFwd, camUp, camRight, camPos);
        return;
    }

    const void* plane = nullptr;
    SafeRead(static_cast<const ac7::u8*>(self) + ac7::kTSC_OwnerPlane, plane);

    const WeaponInfo winfo = QueryActiveWeapon(plane);
    const wl::WeaponQuery q = ToWhitelistQuery(winfo);
    const ConfigFast cf = QueryConfigFast(&q);

    const bool synthetic = (g_Tls.inSyntheticReticle > 0);
    if (!cf.enabled || (!synthetic && !cf.matched) || cf.hudCircleMode == cfg::HudCircleMode::Nose) {
        ++g_Tls.suppressHmdForHud;
        orig(self, hud, camFwd, camUp, camRight, camPos);
        --g_Tls.suppressHmdForHud;
        return;
    }

    vrshare::SharedPose hmd;
    std::memset(&hmd, 0, sizeof(hmd));
    std::uint32_t ageMs = 0;
    if (!TryReadHmdPose(cf.maxPoseAgeMs, hmd, ageMs)) {
        orig(self, hud, camFwd, camUp, camRight, camPos);
        return;
    }

    pose::Vec3 hmdFwd;
    pose::Vec3 hmdRight;
    pose::Vec3 hmdUp;
    pose::BasisFromRotator(pose::MakeRotator(hmd.pitch, hmd.yaw, hmd.roll), hmdFwd, hmdRight, hmdUp);

    ::InterlockedIncrement(&g_StatHudApplied);
    if (synthetic) {
        ::InterlockedIncrement(&g_StatSyntheticHud);
    }

    if (cf.verboseLogging) {
        const DWORD now = ::GetTickCount();
        if (g_LastHudLogTick == 0 || (now - g_LastHudLogTick) >= 2000u) {
            g_LastHudLogTick = now;
            const float inCamVsHmdDeg = pose::AngleDegBetween(*camFwd, hmdFwd);
            LogLine(
                "[HMCS-HUD] mode=hmd synthetic=%d wpn=%s(wid=%u) view=%d age=%ums inCamVsHmd=%.1fdeg hmdRot=(%.1f,%.1f,%.1f)",
                synthetic ? 1 : 0,
                winfo.name,
                static_cast<unsigned>(winfo.weaponId),
                static_cast<int>(hmd.viewIndex),
                static_cast<unsigned>(ageMs),
                static_cast<double>(inCamVsHmdDeg),
                static_cast<double>(hmd.pitch),
                static_cast<double>(hmd.yaw),
                static_cast<double>(hmd.roll));
        }
    }

    // Verified parameter order: (self, hud, camFwd, camUp, camRight, camPos)
    ++g_Tls.inHudDraw;
    orig(self, hud, &hmdFwd, &hmdUp, &hmdRight, camPos);
    --g_Tls.inHudDraw;
}

// ---------------------------------------------------------------------------
// Detour 5: UMissileMovementComponent::ComputeHoming (0x008A3820)
// Prevents wide off-boresight fire-and-forget launches from immediately
// failing AC7's MaxHomingAngle cone check off the wing rail.
// ---------------------------------------------------------------------------
static ac7::u8 Detour_ComputeHoming(
    void* self,
    float deltaTime,
    const pose::Vec3* missilePos,
    const pose::Vec3* targetPos,
    const pose::Rotator* missileRot,
    const pose::Vec3* arg6)
{
    auto orig = g_HookComputeHoming.Original<ComputeHomingFn>();
    if (!orig) {
        return 0;
    }

    if (!self || !missilePos || !targetPos || !missileRot
        || g_FastEnabled == 0
        || g_FastHobsMode == static_cast<LONG>(hobs::HobsMode::Off))
    {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }

    // Resolve owning AMissile* via UActorComponent::OwnerPrivate (+0xE0),
    // falling back to UObject::OuterPrivate (+0x20).
    auto* mcBase = static_cast<ac7::u8*>(self);
    const void* missile = nullptr;
    if (!SafeRead(mcBase + ac7::kActorComp_OwnerPrivate, missile) || !missile) {
        SafeRead(mcBase + ac7::kUObject_OuterPrivate, missile);
    }
    if (!missile) {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }

    // Skip semi-active missiles (SAAM / TGTP): their MaxHomingAngle is driven by UpdateSemiActiveGuidance.
    const auto* mBase = static_cast<const ac7::u8*>(missile);
    ac7::u8 homingType = 0;
    if (SafeRead(mBase + ac7::kMissile_HomingType, homingType)
        && homingType == ac7::kHomingType_SemiActive)
    {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }

    // Strictly guard to the local player's aircraft (never affects AI enemy/ally missiles).
    const void* owner = nullptr;
    if (!SafeRead(mBase + ac7::kWeapon_Owner, owner) || !owner) {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }
    const void* playerPlane = g_LastPlayerPlane;
    if (!playerPlane || owner != playerPlane) {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }
    const void* tsc = nullptr;
    if (!SafeRead(static_cast<const ac7::u8*>(owner) + ac7::kPlane_TargetSelection, tsc) || !tsc) {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }

    const WeaponInfo minfo = QueryMissileWeapon(missile, owner);
    const wl::WeaponQuery q = ToWhitelistQuery(minfo);
    const ConfigFast cf = QueryConfigFast(&q);
    if (!cf.enabled || !cf.matched || cf.hobsMode == hobs::HobsMode::Off) {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }

    float elapsed     = 0.0f;
    float ignDelay    = 0.0f;
    float homDelay    = 0.0f;
    float homingScale = 1.0f;
    float origMaxHom  = 0.0f;
    if (!SafeRead(mcBase + ac7::kMMC_ElapsedTime, elapsed)
        || !SafeRead(mcBase + ac7::kMMC_IgnitionInitialDelay, ignDelay)
        || !SafeRead(mcBase + ac7::kMMC_HomingDelay, homDelay)
        || !SafeRead(mcBase + ac7::kMMC_HomingScale, homingScale)
        || !SafeRead(mcBase + ac7::kMMC_MaxHomingAngle, origMaxHom))
    {
        return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
    }

    const pose::Vec3 toTarget   = pose::Sub(*targetPos, *missilePos);
    const pose::Vec3 missileFwd = pose::ForwardFromRotator(*missileRot);
    const float angDeg          = pose::AngleDegBetween(missileFwd, toTarget);

    EnsureLocks();
    ::EnterCriticalSection(&g_HobsLock);
    const hobs::HobsDecision dec = g_HobsTracker.EvaluateTick(
        self,
        elapsed,
        ignDelay + homDelay,
        angDeg,
        origMaxHom,
        homingScale,
        cf.hobsMode,
        cf.hobsMaxAngleDeg);
    ::LeaveCriticalSection(&g_HobsLock);

    if (dec.applyBoost) {
        std::memcpy(mcBase + ac7::kMMC_MaxHomingAngle, &dec.boostedMaxHomDeg, sizeof(float));
        const ac7::u8 ret = orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
        std::memcpy(mcBase + ac7::kMMC_MaxHomingAngle, &origMaxHom, sizeof(float));

        ::InterlockedIncrement(&g_StatHobsTicks);
        if (dec.justLaunchedHobs) {
            ::InterlockedIncrement(&g_StatHobsLaunches);
            if (cf.verboseLogging) {
                LogLine(
                    "[HMCS-HOBS] LAUNCH wpn=%s(wid=%u) mode=%s | ang=%.1fdeg origMaxHom=%.1fdeg -> tempMaxHom=%.1fdeg (scale=%.2f, t=%.2fs)",
                    minfo.name,
                    static_cast<unsigned>(minfo.weaponId),
                    hobs::HobsModeName(cf.hobsMode),
                    static_cast<double>(angDeg),
                    static_cast<double>(origMaxHom),
                    static_cast<double>(dec.boostedMaxHomDeg),
                    static_cast<double>(homingScale),
                    static_cast<double>(elapsed));
            }
        }
        return ret;
    }

    if (dec.justRestoredVanilla && cf.verboseLogging) {
        LogLine(
            "[HMCS-HOBS] RESTORE wpn=%s(wid=%u) entered vanilla cone | ang=%.1fdeg <= %.1fdeg (scale=%.2f, t=%.2fs)",
            minfo.name,
            static_cast<unsigned>(minfo.weaponId),
            static_cast<double>(angDeg),
            static_cast<double>(origMaxHom * homingScale),
            static_cast<double>(homingScale),
            static_cast<double>(elapsed));
    }

    return orig(self, deltaTime, missilePos, targetPos, missileRot, arg6);
}

} // namespace

// ---------------------------------------------------------------------------
// Public lifecycle API
// ---------------------------------------------------------------------------
void SetSelfModule(HMODULE module) {
    g_SelfModule = module;
}

int ReloadConfig() {
    EnsureLocks();
    if (g_IniPath.empty()) {
        ResolvePaths();
    }

    cfg::Config loaded;
    const bool found = cfg::LoadIniFile(g_IniPath, loaded);
    const std::string wlSummary = loaded.whitelist.FormatSummary();

    ::EnterCriticalSection(&g_CfgLock);
    g_Config = loaded;
    ::LeaveCriticalSection(&g_CfgLock);

    ::InterlockedExchange(&g_FastEnabled, loaded.enabled ? 1 : 0);
    ::InterlockedExchange(&g_FastHobsMode, static_cast<LONG>(loaded.hobsLaunchAssist));

    LogLine(
        "%s VrHmcs.ini: Enabled=%d Whitelist=[%s] HobsLaunchAssist=%s(max=%.0fdeg) HudCircleMode=%s DrawLockonReticle=%d MaxPoseAgeMs=%u VerboseLog=%d",
        found ? "Loaded" : "Using defaults (no file)",
        loaded.enabled ? 1 : 0,
        wlSummary.c_str(),
        hobs::HobsModeName(loaded.hobsLaunchAssist),
        static_cast<double>(loaded.hobsMaxAngleDeg),
        cfg::HudCircleModeName(loaded.hudCircleMode),
        loaded.drawLockonReticle ? 1 : 0,
        static_cast<unsigned>(loaded.maxPoseAgeMs),
        loaded.verboseLogging ? 1 : 0);
    if (loaded.hasOutdatedIni) {
        LogLine("WARN: Outdated VrHmcs.ini detected (%s) — please replace VrHmcs.ini with v%s (use [General] and VerboseLog).",
            loaded.outdatedDetail.c_str(), kModVersion);
    }
    return found ? 1 : 0;
}

int Initialize() {
    EnsureLocks();

    const LONG prev = ::InterlockedCompareExchange(&g_State, 1, 0);
    if (prev == 2) {
        return 1; // Already active
    }
    if (prev != 0) {
        return 0; // In progress or already refused
    }

    ResolvePaths();

    ::EnterCriticalSection(&g_LogLock);
    OpenLogFileLocked();
    ::LeaveCriticalSection(&g_LogLock);

#ifdef AC7_ENABLE_PORTABLE
    LogLine("=== %s v%s (Portable) by %s initializing ===", kModName, kModVersion, kModAuthor);
#else
    LogLine("=== %s v%s by %s initializing ===", kModName, kModVersion, kModAuthor);
#endif

    ReloadConfig();

    // 1. Verify host executable (Nov 2022 fast-path, or portable post-Top Gun resolver when enabled).
    HMODULE exeMod = ::GetModuleHandleW(nullptr);
    auto* base = reinterpret_cast<std::uint8_t*>(exeMod);
    const peverify::VerifyResult vr = peverify::VerifyAce7Image(base, 0);

#ifdef AC7_ENABLE_PORTABLE
    ac7::u32 rvaGetLockRef      = ac7::rva::GetLockReference;
    ac7::u32 rvaUpdateSemiAct   = ac7::rva::UpdateSemiActiveGuidance;
    ac7::u32 rvaDrawSelection   = ac7::rva::DrawSelectionAssist;
    ac7::u32 rvaDrawSemiActive  = ac7::rva::DrawSemiActiveAssist;
    ac7::u32 rvaComputeHoming   = ac7::rva::ComputeHoming;

    const bool isFastPath = vr.ok;
    if (isFastPath) {
        g_UsingPortableFallback = false;
        LogLine(
            "Verified Ace7Game.exe @ %p Nov 2022 fast-path (TimeDateStamp=0x%08X, SizeOfImage=0x%08X, PDB GUID matched).",
            static_cast<void*>(base),
            static_cast<unsigned>(vr.timeDateStamp),
            static_cast<unsigned>(vr.sizeOfImage));
    } else {
        ac7p::PeImageInfo pe;
        if (!ac7p::ParsePeImage(base, 0, pe)) {
            LogLine("Refusing to install hooks: host executable is not a readable 64-bit PE.");
            ::InterlockedExchange(&g_State, -1);
            return 0;
        }
        const ResolvedHmcsTargets res = ResolvePortableHmcsTargets(pe);
        if (!res.valid) {
            LogLine(
                "Refusing to install hooks: portable resolver failed on host build "
                "(TDS=0x%08X, Size=0x%08X, reason=%s).",
                static_cast<unsigned>(pe.timeDateStamp),
                static_cast<unsigned>(pe.sizeOfImage),
                res.failReason ? res.failReason : "unknown");
            ::InterlockedExchange(&g_State, -1);
            return 0;
        }
        if (res.missileHomingTypeOff != ac7::kMissile_HomingType ||
            res.missileMovementCompOff != ac7::kMissile_MovementComp ||
            res.weaponOwnerOff != ac7::kWeapon_Owner ||
            res.tscWeaponActivatorOff != ac7::kTSC_WeaponActivator)
        {
            LogLine(
                "Refusing to install hooks: unexpected struct offset shift "
                "(HomingType=+0x%X MovementComp=+0x%X Owner=+0x%X TscActivator=+0x%X).",
                static_cast<unsigned>(res.missileHomingTypeOff),
                static_cast<unsigned>(res.missileMovementCompOff),
                static_cast<unsigned>(res.weaponOwnerOff),
                static_cast<unsigned>(res.tscWeaponActivatorOff));
            ::InterlockedExchange(&g_State, -1);
            return 0;
        }
        g_UsingPortableFallback = true;
        rvaGetLockRef     = res.getLockReferenceRva;
        rvaUpdateSemiAct  = res.updateSemiActiveGuidanceRva;
        rvaDrawSelection  = res.drawSelectionAssistRva;
        rvaDrawSemiActive = res.drawSemiActiveAssistRva;
        rvaComputeHoming  = res.computeHomingRva;
        LogLine(
            "Portable resolver matched Ace7Game.exe @ %p (TDS=0x%08X, Size=0x%08X): "
            "GetLockRef=0x%08X SemiAct=0x%08X DrawSel=0x%08X DrawSemi=0x%08X Homing=0x%08X.",
            static_cast<void*>(base),
            static_cast<unsigned>(pe.timeDateStamp),
            static_cast<unsigned>(pe.sizeOfImage),
            static_cast<unsigned>(rvaGetLockRef),
            static_cast<unsigned>(rvaUpdateSemiAct),
            static_cast<unsigned>(rvaDrawSelection),
            static_cast<unsigned>(rvaDrawSemiActive),
            static_cast<unsigned>(rvaComputeHoming));
    }

    // 2. Two-phase strict W^X near-trampoline hook installation (Prepare RW -> Lock RX -> Commit).
    if (!g_Pool.InitNear(base, 6)) {
        LogLine("ERROR: Failed to allocate near trampoline pool.");
        ::InterlockedExchange(&g_State, -1);
        return 0;
    }

    const bool p1 = isFastPath
        ? g_HookGetLockRef.PrepareVerified(
            g_Pool, base + rvaGetLockRef, reinterpret_cast<void*>(&Detour_GetLockReference),
            ac7::kPrologue_GetLockReference, sizeof(ac7::kPrologue_GetLockReference))
        : g_HookGetLockRef.PrepareDynamic(
            g_Pool, base + rvaGetLockRef, reinterpret_cast<void*>(&Detour_GetLockReference));

    const bool p2 = isFastPath
        ? g_HookUpdateSemiActive.PrepareVerified(
            g_Pool, base + rvaUpdateSemiAct, reinterpret_cast<void*>(&Detour_UpdateSemiActiveGuidance),
            ac7::kPrologue_UpdateSemiActiveGuidance, sizeof(ac7::kPrologue_UpdateSemiActiveGuidance))
        : g_HookUpdateSemiActive.PrepareDynamic(
            g_Pool, base + rvaUpdateSemiAct, reinterpret_cast<void*>(&Detour_UpdateSemiActiveGuidance));

    const bool p3 = isFastPath
        ? g_HookDrawSelection.PrepareVerified(
            g_Pool, base + rvaDrawSelection, reinterpret_cast<void*>(&Detour_DrawSelectionAssist),
            ac7::kPrologue_DrawSelectionAssist, sizeof(ac7::kPrologue_DrawSelectionAssist))
        : g_HookDrawSelection.PrepareDynamic(
            g_Pool, base + rvaDrawSelection, reinterpret_cast<void*>(&Detour_DrawSelectionAssist));

    const bool p4 = isFastPath
        ? g_HookDrawSemiActive.PrepareVerified(
            g_Pool, base + rvaDrawSemiActive, reinterpret_cast<void*>(&Detour_DrawSemiActiveAssist),
            ac7::kPrologue_DrawSemiActiveAssist, sizeof(ac7::kPrologue_DrawSemiActiveAssist))
        : g_HookDrawSemiActive.PrepareDynamic(
            g_Pool, base + rvaDrawSemiActive, reinterpret_cast<void*>(&Detour_DrawSemiActiveAssist));

    const bool p5 = isFastPath
        ? g_HookComputeHoming.PrepareVerified(
            g_Pool, base + rvaComputeHoming, reinterpret_cast<void*>(&Detour_ComputeHoming),
            ac7::kPrologue_ComputeHoming, sizeof(ac7::kPrologue_ComputeHoming))
        : g_HookComputeHoming.PrepareDynamic(
            g_Pool, base + rvaComputeHoming, reinterpret_cast<void*>(&Detour_ComputeHoming));
#else
    if (!vr.ok) {
        LogLine(
            "Refusing to install hooks: host executable is not Steam Nov 2022 Ace7Game.exe "
            "(reason=%s, machine=0x%04X, TimeDateStamp=0x%08X, SizeOfImage=0x%08X).",
            vr.reason ? vr.reason : "unknown",
            static_cast<unsigned>(vr.machine),
            static_cast<unsigned>(vr.timeDateStamp),
            static_cast<unsigned>(vr.sizeOfImage));
        ::InterlockedExchange(&g_State, -1);
        return 0;
    }

    LogLine(
        "Verified Ace7Game.exe @ %p (TimeDateStamp=0x%08X, SizeOfImage=0x%08X, PDB GUID matched).",
        static_cast<void*>(base),
        static_cast<unsigned>(vr.timeDateStamp),
        static_cast<unsigned>(vr.sizeOfImage));

    // 2. Two-phase strict W^X hook installation (Prepare RW -> Lock RX -> Commit).
    if (!g_Pool.Init(6)) {
        LogLine("ERROR: Failed to allocate trampoline pool.");
        ::InterlockedExchange(&g_State, -1);
        return 0;
    }

    const bool p1 = g_HookGetLockRef.Prepare(
        g_Pool,
        base + ac7::rva::GetLockReference,
        reinterpret_cast<void*>(&Detour_GetLockReference),
        ac7::kPrologue_GetLockReference,
        sizeof(ac7::kPrologue_GetLockReference));

    const bool p2 = g_HookUpdateSemiActive.Prepare(
        g_Pool,
        base + ac7::rva::UpdateSemiActiveGuidance,
        reinterpret_cast<void*>(&Detour_UpdateSemiActiveGuidance),
        ac7::kPrologue_UpdateSemiActiveGuidance,
        sizeof(ac7::kPrologue_UpdateSemiActiveGuidance));

    const bool p3 = g_HookDrawSelection.PrepareWithCustomStub(
        g_Pool,
        base + ac7::rva::DrawSelectionAssist,
        reinterpret_cast<void*>(&Detour_DrawSelectionAssist),
        ac7::kPrologue_DrawSelectionAssist,
        sizeof(ac7::kPrologue_DrawSelectionAssist),
        ac7::kStub_DrawSelectionAssist,
        sizeof(ac7::kStub_DrawSelectionAssist));

    const bool p4 = g_HookDrawSemiActive.Prepare(
        g_Pool,
        base + ac7::rva::DrawSemiActiveAssist,
        reinterpret_cast<void*>(&Detour_DrawSemiActiveAssist),
        ac7::kPrologue_DrawSemiActiveAssist,
        sizeof(ac7::kPrologue_DrawSemiActiveAssist));

    const bool p5 = g_HookComputeHoming.Prepare(
        g_Pool,
        base + ac7::rva::ComputeHoming,
        reinterpret_cast<void*>(&Detour_ComputeHoming),
        ac7::kPrologue_ComputeHoming,
        sizeof(ac7::kPrologue_ComputeHoming));
#endif

    if (!p1 || !p2 || !p3 || !p4 || !p5) {
        LogLine(
            "Refusing to install hooks: prologue verification failed "
            "(GetLockReference=%d, UpdateSemiActiveGuidance=%d, DrawSelectionAssist=%d, "
            "DrawSemiActiveAssist=%d, ComputeHoming=%d).",
            p1 ? 1 : 0, p2 ? 1 : 0, p3 ? 1 : 0, p4 ? 1 : 0, p5 ? 1 : 0);
        g_HookGetLockRef.DiscardPrepared();
        g_HookUpdateSemiActive.DiscardPrepared();
        g_HookDrawSelection.DiscardPrepared();
        g_HookDrawSemiActive.DiscardPrepared();
        g_HookComputeHoming.DiscardPrepared();
        g_Pool.Destroy();
        ::InterlockedExchange(&g_State, -1);
        return 0;
    }

    if (!g_Pool.LockReadExec()) {
        LogLine("ERROR: Failed to lock trampoline pool PAGE_EXECUTE_READ.");
        g_HookGetLockRef.DiscardPrepared();
        g_HookUpdateSemiActive.DiscardPrepared();
        g_HookDrawSelection.DiscardPrepared();
        g_HookDrawSemiActive.DiscardPrepared();
        g_HookComputeHoming.DiscardPrepared();
        g_Pool.Destroy();
        ::InterlockedExchange(&g_State, -1);
        return 0;
    }

    const bool c1 = g_HookGetLockRef.Commit();
    const bool c2 = c1 && g_HookUpdateSemiActive.Commit();
    const bool c3 = c2 && g_HookDrawSelection.Commit();
    const bool c4 = c3 && g_HookDrawSemiActive.Commit();
    const bool c5 = c4 && g_HookComputeHoming.Commit();
    if (!c5) {
        LogLine("ERROR: Failed to commit one or more detours; rolling back.");
        g_HookComputeHoming.Uninstall();
        g_HookDrawSemiActive.Uninstall();
        g_HookDrawSelection.Uninstall();
        g_HookUpdateSemiActive.Uninstall();
        g_HookGetLockRef.Uninstall();
        g_Pool.Destroy();
        ::InterlockedExchange(&g_State, -1);
        return 0;
    }

#ifdef AC7_ENABLE_PORTABLE
    LogLine(
        "Installed 5 hooks (mode=%s): GetLockReference (0x%08X), UpdateSemiActiveGuidance (0x%08X), "
        "DrawSelectionAssist (0x%08X), DrawSemiActiveAssist (0x%08X), ComputeHoming (0x%08X).",
        g_UsingPortableFallback ? "portable" : "fast-path",
        static_cast<unsigned>(rvaGetLockRef),
        static_cast<unsigned>(rvaUpdateSemiAct),
        static_cast<unsigned>(rvaDrawSelection),
        static_cast<unsigned>(rvaDrawSemiActive),
        static_cast<unsigned>(rvaComputeHoming));
#else
    LogLine(
        "Installed 5 hooks: GetLockReference (0x%08X), UpdateSemiActiveGuidance (0x%08X), "
        "DrawSelectionAssist (0x%08X), DrawSemiActiveAssist (0x%08X), ComputeHoming (0x%08X).",
        static_cast<unsigned>(ac7::rva::GetLockReference),
        static_cast<unsigned>(ac7::rva::UpdateSemiActiveGuidance),
        static_cast<unsigned>(ac7::rva::DrawSelectionAssist),
        static_cast<unsigned>(ac7::rva::DrawSemiActiveAssist),
        static_cast<unsigned>(ac7::rva::ComputeHoming));
#endif

    // 3. Attempt eager connection to UEVR shared memory (also retries lazily on demand).
    const char* channelName = nullptr;
    ::EnterCriticalSection(&g_MapLock);
    if (g_PoseMap.OpenReader()) {
        g_LoggedMapConnect = true;
        channelName        = g_PoseMap.ChannelName();
    }
    ::LeaveCriticalSection(&g_MapLock);

    if (g_LoggedMapConnect && channelName) {
        LogLine("[POSE] Connected to UEVR shared memory (%s) at init.", channelName);
    } else {
        LogLine("[POSE] UEVR plugin not active yet; will auto-connect as soon as UEVR injects.");
    }

    ::InterlockedExchange(&g_State, 2);
    LogLine("=== %s v%s active ===", kModName, kModVersion);
    return 1;
}

void Shutdown() {
    EnsureLocks();
    const LONG st = ::InterlockedExchange(&g_State, 0);

    const bool hadHooks = g_HookGetLockRef.IsInstalled()
        || g_HookUpdateSemiActive.IsInstalled()
        || g_HookDrawSelection.IsInstalled()
        || g_HookDrawSemiActive.IsInstalled()
        || g_HookComputeHoming.IsInstalled();

    if (hadHooks) {
        g_HookComputeHoming.Uninstall();
        g_HookDrawSemiActive.Uninstall();
        g_HookDrawSelection.Uninstall();
        g_HookUpdateSemiActive.Uninstall();
        g_HookGetLockRef.Uninstall();
        ::Sleep(10);
        g_Pool.Destroy();
    }

    ::EnterCriticalSection(&g_HobsLock);
    g_HobsTracker.Reset();
    ::LeaveCriticalSection(&g_HobsLock);
    ::InterlockedExchangePointer(&g_LastPlayerPlane, nullptr);

    ::EnterCriticalSection(&g_MapLock);
    g_PoseMap.Close();
    g_LoggedMapConnect = false;
    g_LoggedFirstPose  = false;
    g_LoggedNoMap      = false;
    g_LastMapRetryTick = 0;
    ::LeaveCriticalSection(&g_MapLock);

    if (st == 2 || st == -1) {
        LogLine(
            "=== %s shutdown (lockRef=%ld semiActive=%ld hud=%ld synthHud=%ld hobsLaunches=%ld hobsTicks=%ld staleFallbacks=%ld) ===",
            kModName,
            static_cast<long>(g_StatLockRefApplied),
            static_cast<long>(g_StatMissileApplied),
            static_cast<long>(g_StatHudApplied),
            static_cast<long>(g_StatSyntheticHud),
            static_cast<long>(g_StatHobsLaunches),
            static_cast<long>(g_StatHobsTicks),
            static_cast<long>(g_StatStaleFallbacks));
    }
    CloseLogFile();
}

int FormatStatus(char* buffer, int bufferSize) {
    if (!buffer || bufferSize <= 0) {
        return 0;
    }

    EnsureLocks();
    std::string wlSummary;
    ::EnterCriticalSection(&g_CfgLock);
    wlSummary = g_Config.whitelist.FormatSummary();
    ::LeaveCriticalSection(&g_CfgLock);

    const ConfigFast cf = QueryConfigFast(nullptr);
    const LONG st = g_State;

    vrshare::SharedPose hmd;
    std::memset(&hmd, 0, sizeof(hmd));
    std::uint32_t ageMs = 0;
    const bool poseFresh = (st == 2) && TryReadHmdPose(cf.maxPoseAgeMs, hmd, ageMs);

    const int n = std::snprintf(
        buffer,
        static_cast<std::size_t>(bufferSize),
        "VrHmcs v%s state=%s enabled=%d wl=[%s] hobs=%s(%.0f) hud=%s reticle=%d pose=%s(view=%d,age=%ums) "
        "lockRef=%ld semiActive=%ld hudDraws=%ld synthHud=%ld hobsLaunches=%ld stale=%ld",
        kModVersion,
        (st == 2) ? "active" : ((st == -1) ? "refused" : "inactive"),
        cf.enabled ? 1 : 0,
        wlSummary.c_str(),
        hobs::HobsModeName(cf.hobsMode),
        static_cast<double>(cf.hobsMaxAngleDeg),
        cfg::HudCircleModeName(cf.hudCircleMode),
        cf.drawLockonReticle ? 1 : 0,
        poseFresh ? "fresh" : "none",
        poseFresh ? static_cast<int>(hmd.viewIndex) : -1,
        poseFresh ? static_cast<unsigned>(ageMs) : 0u,
        static_cast<long>(g_StatLockRefApplied),
        static_cast<long>(g_StatMissileApplied),
        static_cast<long>(g_StatHudApplied),
        static_cast<long>(g_StatSyntheticHud),
        static_cast<long>(g_StatHobsLaunches),
        static_cast<long>(g_StatStaleFallbacks));
    return (n > 0) ? n : 0;
}

void LogStatus() {
    char buf[512];
    std::memset(buf, 0, sizeof(buf));
    if (FormatStatus(buf, static_cast<int>(sizeof(buf))) > 0) {
        LogLine("[STATUS] %s", buf);
    }
}

} // namespace vrhmcs
