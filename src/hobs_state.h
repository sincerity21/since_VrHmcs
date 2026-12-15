#pragma once

// VrHmcs — High Off-Boresight (HOBS) launch homing assist state machine.
//
// In AC7, UMissileMovementComponent::ComputeHoming (0x008A3820) checks:
//   Dot(dirToTarget, missileFwd) < cos(HomingScale * MaxHomingAngle * DEG_TO_RAD)
// and permanently sets bLostTarget = 1 if exceeded. Since missiles spawn aligned
// with the aircraft nose, wide off-boresight HMCS launches would immediately drop
// lock unless MaxHomingAngle is temporarily widened during initial acquisition.
//
// Zero Windows dependencies; written for MSVC 14.0 (VS 2015) /std:c++14.

#include "math_pose.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hobs {

enum class HobsMode : std::uint8_t {
    Off    = 0, // Strict vanilla MaxHomingAngle (no assist)
    Auto   = 1, // Boost on off-boresight launch; auto-restore once missile turns inside vanilla cone
    Always = 2, // Keep effective MaxHomingAngle >= HobsMaxAngleDeg for entire flight
};

inline const char* HobsModeName(HobsMode mode) {
    switch (mode) {
    case HobsMode::Off:    return "off";
    case HobsMode::Always: return "always";
    case HobsMode::Auto:
    default:               return "auto";
    }
}

struct HobsDecision {
    bool  applyBoost;
    float boostedMaxHomDeg;
    bool  justLaunchedHobs;
    bool  justRestoredVanilla;
};

// Computes a temporary MaxHomingAngle value that guarantees
//   (HomingScale * boosted) >= targetEff
// while preventing (HomingScale * boosted) from wrapping past 179 deg (which would
// make cosf() increase again when aircraft homing upgrade parts push HomingScale > 1).
inline float ComputeBoostedMaxHomingAngle(
    float origMaxHomDeg,
    float homingScale,
    float hobsMaxDeg)
{
    if (!(homingScale > 0.01f) || !(origMaxHomDeg >= 0.0f)) {
        return origMaxHomDeg;
    }

    const float targetEff = pose::Clamp(hobsMaxDeg, 1.0f, 179.0f);
    const float origEff   = origMaxHomDeg * homingScale;
    if (origEff >= targetEff) {
        return origMaxHomDeg;
    }

    float needed = targetEff / homingScale;
    const float safeCap = 179.0f / homingScale;
    if (needed > safeCap) {
        needed = safeCap;
    }
    if (needed < origMaxHomDeg) {
        needed = origMaxHomDeg;
    }
    return needed;
}

class HobsTracker {
public:
    static constexpr std::size_t kCapacity = 128;

    HobsTracker() : m_UseSeq(0) {
        Reset();
    }

    void Reset() {
        std::memset(m_Entries, 0, sizeof(m_Entries));
        m_UseSeq = 0;
    }

    HobsDecision EvaluateTick(
        const void* mmcPtr,
        float elapsedSec,
        float delaySec,
        float angToTargetDeg,
        float origMaxHomDeg,
        float homingScale,
        HobsMode mode,
        float hobsMaxDeg)
    {
        HobsDecision d;
        d.applyBoost          = false;
        d.boostedMaxHomDeg    = origMaxHomDeg;
        d.justLaunchedHobs    = false;
        d.justRestoredVanilla = false;

        if (!mmcPtr || mode == HobsMode::Off) {
            return d;
        }

        Entry& e = FindOrAlloc(mmcPtr);

        // Detect UE object pool / pointer reuse for a newly spawned missile.
        if (e.hasElapsed && elapsedSec < (e.lastElapsed - 0.05f)) {
            e.enteredVanillaCone = false;
            e.loggedLaunch       = false;
            e.loggedRestore      = false;
        }
        e.lastElapsed = elapsedSec;
        e.hasElapsed  = true;

        // Pre-homing delay phase: ComputeHoming returns early without angle check.
        // Do not latch enteredVanillaCone during this phase.
        if (elapsedSec <= delaySec) {
            return d;
        }

        const float effectiveVanillaDeg = pose::Clamp(origMaxHomDeg * homingScale, 0.0f, 179.0f);
        // 15% hysteresis margin keeps the lead-predicted intercept point safely inside
        // AC7's vanilla seeker cone before releasing launch assist.
        const float restoreThresholdDeg = effectiveVanillaDeg * 0.85f;

        if (mode == HobsMode::Auto) {
            if (!e.enteredVanillaCone) {
                if (angToTargetDeg <= restoreThresholdDeg) {
                    e.enteredVanillaCone = true;
                    if (e.loggedLaunch && !e.loggedRestore) {
                        e.loggedRestore       = true;
                        d.justRestoredVanilla = true;
                    }
                    return d;
                }

                const float boosted = ComputeBoostedMaxHomingAngle(
                    origMaxHomDeg, homingScale, hobsMaxDeg);
                if (boosted > origMaxHomDeg + 0.01f) {
                    d.applyBoost       = true;
                    d.boostedMaxHomDeg = boosted;
                    if (!e.loggedLaunch) {
                        e.loggedLaunch     = true;
                        d.justLaunchedHobs = true;
                    }
                }
            }
            return d;
        }

        // HobsMode::Always
        const float boosted = ComputeBoostedMaxHomingAngle(
            origMaxHomDeg, homingScale, hobsMaxDeg);
        if (boosted > origMaxHomDeg + 0.01f) {
            d.applyBoost       = true;
            d.boostedMaxHomDeg = boosted;
            if (!e.loggedLaunch) {
                e.loggedLaunch     = true;
                d.justLaunchedHobs = true;
            }
        }
        return d;
    }

private:
    struct Entry {
        const void*   mmc;
        float         lastElapsed;
        std::uint32_t lastUseSeq;
        bool          used;
        bool          hasElapsed;
        bool          enteredVanillaCone;
        bool          loggedLaunch;
        bool          loggedRestore;
    };

    Entry& FindOrAlloc(const void* mmcPtr) {
        ++m_UseSeq;
        std::size_t freeIdx   = kCapacity;
        std::size_t oldestIdx = 0;
        std::uint32_t oldestSeq = 0xFFFFFFFFu;

        for (std::size_t i = 0; i < kCapacity; ++i) {
            if (m_Entries[i].used && m_Entries[i].mmc == mmcPtr) {
                m_Entries[i].lastUseSeq = m_UseSeq;
                return m_Entries[i];
            }
            if (!m_Entries[i].used && freeIdx == kCapacity) {
                freeIdx = i;
            }
            if (m_Entries[i].used && m_Entries[i].lastUseSeq < oldestSeq) {
                oldestSeq = m_Entries[i].lastUseSeq;
                oldestIdx = i;
            }
        }

        const std::size_t slot = (freeIdx < kCapacity) ? freeIdx : oldestIdx;
        std::memset(&m_Entries[slot], 0, sizeof(Entry));
        m_Entries[slot].mmc        = mmcPtr;
        m_Entries[slot].used       = true;
        m_Entries[slot].lastUseSeq = m_UseSeq;
        return m_Entries[slot];
    }

    Entry         m_Entries[kCapacity];
    std::uint32_t m_UseSeq;
};

} // namespace hobs
