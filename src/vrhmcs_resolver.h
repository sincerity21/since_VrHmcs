#pragma once

// VrHmcs portable post-Top Gun resolver (compiled only when AC7_ENABLE_PORTABLE is defined).
// Pure C++14 (MSVC 14.0 /MT /W4 /WX), KERNEL32.dll-only.

#include "portable/aob_scan.h"
#include "portable/pdata_unwind.h"
#include "portable/pe_sections.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vrhmcs {

struct ResolvedHmcsTargets {
    std::uint32_t getLockReferenceRva;
    std::uint32_t updateSemiActiveGuidanceRva;
    std::uint32_t drawSelectionAssistRva;
    std::uint32_t drawSemiActiveAssistRva;
    std::uint32_t computeHomingRva;

    std::size_t   missileHomingTypeOff;
    std::size_t   missileMovementCompOff;
    std::size_t   weaponOwnerOff;
    std::size_t   tscWeaponActivatorOff;

    bool          valid;
    const char*   failReason;
};

inline ResolvedHmcsTargets ResolvePortableHmcsTargets(const ac7p::PeImageInfo& pe) {
    ResolvedHmcsTargets out;
    std::memset(&out, 0, sizeof(out));
    out.failReason = "unknown";

    if (!ac7p::LooksLikeAce7Image(pe)) {
        out.failReason = "host does not resemble Ace7Game.exe shipping image";
        return out;
    }

    // 1. APlayerPlane::GetLockReference
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "48 89 5C 24 08 57 48 83 EC 40 49 8B F9 49 8B D8 84 D2 0F 85 ?? ?? ?? ?? "
            "48 8B 81 60 01 00 00 48 85 C0 74 ?? 0F 28 88 90 01 00 00");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.getLockReferenceRva)) {
            out.failReason = "GetLockReference AoB/.pdata resolution failed";
            return out;
        }
    }

    // 2. AMissile::UpdateSemiActiveGuidance
    //    0x00: 40 57 48 81 EC 90 00 00 00 (9)
    //    0x09: 80 B9 [HomingType +0x7B0] 02 (7) -> disp32 @ +11
    //    0x10: 48 8B F9 (3)
    //    0x13: 0F 85 ?? ?? ?? ?? (6)
    //    0x19: 48 83 B9 [MovementComp +0x3F0] 00 (8) -> disp32 @ +28
    //    0x21: 0F 84 ?? ?? ?? ?? (6)
    //    0x27: 48 89 9C 24 A0 00 00 00 (8)
    //    0x2F: 48 8B 99 [WeaponOwner +0x3B8] (7) -> disp32 @ +50
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "40 57 48 81 EC 90 00 00 00 80 B9 ?? ?? ?? ?? 02 48 8B F9 0F 85 ?? ?? ?? ?? "
            "48 83 B9 ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 48 89 9C 24 A0 00 00 00 48 8B 99 ?? ?? ?? ??");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.updateSemiActiveGuidanceRva)) {
            out.failReason = "UpdateSemiActiveGuidance AoB/.pdata resolution failed";
            return out;
        }
        std::uint32_t homOff = 0u, movOff = 0u, ownOff = 0u;
        if (!ac7p::ReadU32At(pe, hit.firstRva + 11u, homOff) ||
            !ac7p::ReadU32At(pe, hit.firstRva + 28u, movOff) ||
            !ac7p::ReadU32At(pe, hit.firstRva + 50u, ownOff))
        {
            out.failReason = "failed extracting AMissile field offsets";
            return out;
        }
        out.missileHomingTypeOff   = static_cast<std::size_t>(homOff);
        out.missileMovementCompOff = static_cast<std::size_t>(movOff);
        out.weaponOwnerOff         = static_cast<std::size_t>(ownOff);
    }

    // Cross-verify UpdateSemiActiveGuidance directly calls GetLockReference.
    {
        ac7p::DirectCallSite calls[8];
        if (ac7p::FindDirectCallsInFunction(pe, out.updateSemiActiveGuidanceRva, out.getLockReferenceRva, calls, 8) == 0u) {
            out.failReason = "UpdateSemiActiveGuidance -> GetLockReference call-graph cross-check failed";
            return out;
        }
    }

    // 3. UTargetSelectionComponent::DrawSelectionAssist
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "48 85 D2 0F 84 ?? ?? ?? ?? 53 48 81 EC 80 00 00 00 48 8B D9 "
            "48 8B 8A ?? ?? ?? ?? 48 85 C9 0F 84 ?? ?? ?? ?? 4C 8D 44 24 30 48 8D 54 24 40 E8");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.drawSelectionAssistRva)) {
            out.failReason = "DrawSelectionAssist AoB/.pdata resolution failed";
            return out;
        }
    }

    // 4. UTargetSelectionComponent::DrawSemiActiveAssist
    //    0x00: 48 89 5C 24 18 48 89 7C 24 20 55 41 56 41 57 (15)
    //    0x0F: 48 8D 6C 24 C0 (5)
    //    0x14: 48 81 EC 40 01 00 00 (7)
    //    0x1B: 48 83 B9 [WeaponActivator +0x390] 00 (8) -> disp32 @ +30
    //    0x23: 4D 8B F9 49 8B D8 4C 8B F2 48 8B F9 0F 84 (14)
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "48 89 5C 24 18 48 89 7C 24 20 55 41 56 41 57 48 8D 6C 24 ?? "
            "48 81 EC ?? ?? ?? ?? 48 83 B9 ?? ?? ?? ?? 00 4D 8B F9 49 8B D8 4C 8B F2 48 8B F9 0F 84");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.drawSemiActiveAssistRva)) {
            out.failReason = "DrawSemiActiveAssist AoB/.pdata resolution failed";
            return out;
        }
        std::uint32_t actOff = 0u;
        if (!ac7p::ReadU32At(pe, hit.firstRva + 30u, actOff)) {
            out.failReason = "failed extracting TSC_WeaponActivator offset";
            return out;
        }
        out.tscWeaponActivatorOff = static_cast<std::size_t>(actOff);
    }

    // Cross-verify DrawSelectionAssist directly calls DrawSemiActiveAssist.
    {
        ac7p::DirectCallSite calls[8];
        if (ac7p::FindDirectCallsInFunction(pe, out.drawSelectionAssistRva, out.drawSemiActiveAssistRva, calls, 8) == 0u) {
            out.failReason = "DrawSelectionAssist -> DrawSemiActiveAssist call-graph cross-check failed";
            return out;
        }
    }

    // 5. UMissileMovementComponent::ComputeHoming
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "48 8B C4 48 89 58 18 48 89 78 20 F3 0F 11 48 10 55 48 8D 68 D8 "
            "48 81 EC 20 01 00 00 0F 29 70 E8 48 8B D9 0F 29 78 D8 44 0F 29 40 C8");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.computeHomingRva)) {
            out.failReason = "ComputeHoming AoB/.pdata resolution failed";
            return out;
        }
    }

    out.valid      = true;
    out.failReason = "ok";
    return out;
}

} // namespace vrhmcs
