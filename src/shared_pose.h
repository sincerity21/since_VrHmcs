#pragma once

// VrHmcs — Lock-free seqlock shared memory between VrHmcs_uevr.dll (UEVR plugin)
// and VrHmcs.dll (UE4SS native AC7 hook).
//
// Also accepts Local\VrHmdSaamPose_v1 as an automatic read-only fallback so users
// who already installed VrHmdSaam_uevr.dll work out of the box.
//
// Reader uses FILE_MAP_READ only (zero write/RMW instructions on the mapped page).
// Written for MSVC 14.0 (VS 2015) /std:c++14.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace vrshare {

static const wchar_t* const kMapName         = L"Local\\VrHmcsPose_v1";
static const std::uint32_t  kMagic           = 0x53434D48u; // 'HMCS'
static const wchar_t* const kFallbackMapName = L"Local\\VrHmdSaamPose_v1";
static const std::uint32_t  kFallbackMagic   = 0x53485256u; // 'VRHS'
static const std::uint32_t  kVersion         = 1u;

enum PoseStatus : std::uint32_t {
    Status_None      = 0u,
    Status_StereoAbs = 1u, // Post-stereo absolute UE world pose (position in cm/units, rotation in deg)
};

// Naturally 4-byte aligned, no pack(1), fixed-width layout identical across VrHmcs & VrHmdSaam.
struct SharedPose {
    std::uint32_t magic;
    std::uint32_t version;
    volatile LONG seq;         // Even = stable, Odd = writer active
    std::uint32_t tick;        // GetTickCount() at publish
    std::int32_t  frame;       // Engine tick counter from UEVR
    std::int32_t  viewIndex;   // Stereo view_index (expected: 1 = primary left eye)
    std::uint32_t status;      // PoseStatus
    std::uint32_t stereoCount; // Monotonic count of stereo publishes
    float         x;           // Stereo world position X
    float         y;           // Stereo world position Y
    float         z;           // Stereo world position Z
    float         pitch;       // Stereo world rotation Pitch (UE degrees)
    float         yaw;         // Stereo world rotation Yaw (UE degrees)
    float         roll;        // Stereo world rotation Roll (UE degrees)
};

inline bool IsFinite6(float x, float y, float z, float pitch, float yaw, float roll) {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z)
        && std::isfinite(pitch) && std::isfinite(yaw) && std::isfinite(roll);
}

inline void WritePoseSeqlock(
    SharedPose* slot,
    std::uint32_t status,
    std::int32_t frame,
    std::int32_t viewIndex,
    float x, float y, float z,
    float pitch, float yaw, float roll,
    std::uint32_t magic = kMagic)
{
    if (!slot || !IsFinite6(x, y, z, pitch, yaw, roll)) {
        return;
    }

    // Begin write: advance seq to odd.
    LONG cur = slot->seq;
    if ((cur & 1L) != 0L) {
        ::InterlockedIncrement(&slot->seq);
    }
    ::InterlockedIncrement(&slot->seq);
    MemoryBarrier();

    slot->magic     = magic;
    slot->version   = kVersion;
    slot->tick      = ::GetTickCount();
    slot->frame     = frame;
    slot->viewIndex = viewIndex;
    slot->status    = status;
    if (status == Status_StereoAbs) {
        slot->stereoCount = slot->stereoCount + 1u;
    }
    slot->x     = x;
    slot->y     = y;
    slot->z     = z;
    slot->pitch = pitch;
    slot->yaw   = yaw;
    slot->roll  = roll;

    // End write: advance seq to even.
    MemoryBarrier();
    ::InterlockedIncrement(&slot->seq);
}

// Lock-free reader safe on FILE_MAP_READ mappings (performs zero writes to `slot`).
inline bool ReadPoseSeqlock(
    const SharedPose* slot,
    std::uint32_t maxAgeMs,
    SharedPose& out,
    std::uint32_t* outAgeMs = nullptr,
    std::uint32_t expectedMagic = kMagic)
{
    if (!slot) {
        return false;
    }

    SharedPose snap;
    std::memset(&snap, 0, sizeof(snap));
    bool consistent = false;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const LONG s1 = slot->seq;
        MemoryBarrier();
        if (s1 <= 0L || (s1 & 1L) != 0L) {
            ::YieldProcessor();
            continue;
        }

        snap.magic       = slot->magic;
        snap.version     = slot->version;
        snap.seq         = s1;
        snap.tick        = slot->tick;
        snap.frame       = slot->frame;
        snap.viewIndex   = slot->viewIndex;
        snap.status      = slot->status;
        snap.stereoCount = slot->stereoCount;
        snap.x           = slot->x;
        snap.y           = slot->y;
        snap.z           = slot->z;
        snap.pitch       = slot->pitch;
        snap.yaw         = slot->yaw;
        snap.roll        = slot->roll;

        MemoryBarrier();
        const LONG s2 = slot->seq;
        if (s1 == s2) {
            consistent = true;
            break;
        }
        ::YieldProcessor();
    }

    if (!consistent) {
        return false;
    }
    if (snap.magic != expectedMagic || snap.version != kVersion || snap.status == Status_None) {
        return false;
    }
    if (!IsFinite6(snap.x, snap.y, snap.z, snap.pitch, snap.yaw, snap.roll)) {
        return false;
    }

    const std::uint32_t now = ::GetTickCount();
    const std::uint32_t age = now - snap.tick;
    if (outAgeMs) {
        *outAgeMs = age;
    }
    if (age > maxAgeMs) {
        return false;
    }

    out = snap;
    return true;
}

struct Mapping {
    HANDLE        map;
    SharedPose*   view;
    std::uint32_t expectedMagic;
    bool          usingFallback;

    Mapping()
        : map(nullptr), view(nullptr), expectedMagic(kMagic), usingFallback(false) {}

    bool CreateWriter(const wchar_t* name = kMapName, std::uint32_t magic = kMagic) {
        Close();
        map = ::CreateFileMappingW(
            INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
            0, static_cast<DWORD>(sizeof(SharedPose)), name);
        if (!map) {
            return false;
        }
        view = reinterpret_cast<SharedPose*>(
            ::MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedPose)));
        if (!view) {
            ::CloseHandle(map);
            map = nullptr;
            return false;
        }
        std::memset(view, 0, sizeof(SharedPose));
        view->magic   = magic;
        view->version = kVersion;
        expectedMagic = magic;
        usingFallback = false;
        MemoryBarrier();
        return true;
    }

    bool OpenReaderNamed(const wchar_t* name, std::uint32_t magic, bool fallbackFlag) {
        Close();
        map = ::OpenFileMappingW(FILE_MAP_READ, FALSE, name);
        if (!map) {
            return false;
        }
        view = reinterpret_cast<SharedPose*>(
            ::MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(SharedPose)));
        if (!view) {
            ::CloseHandle(map);
            map = nullptr;
            return false;
        }
        expectedMagic = magic;
        usingFallback = fallbackFlag;
        return true;
    }

    bool OpenReaderWithFallback() {
        if (OpenReaderNamed(kMapName, kMagic, false)) {
            return true;
        }
        return OpenReaderNamed(kFallbackMapName, kFallbackMagic, true);
    }

    const char* ChannelName() const {
        return usingFallback ? "Local\\VrHmdSaamPose_v1 (fallback)" : "Local\\VrHmcsPose_v1";
    }

    void Close() {
        if (view) {
            ::UnmapViewOfFile(view);
            view = nullptr;
        }
        if (map) {
            ::CloseHandle(map);
            map = nullptr;
        }
        expectedMagic = kMagic;
        usingFallback = false;
    }
};

} // namespace vrshare
