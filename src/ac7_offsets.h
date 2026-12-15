#pragma once

// VrHmcs — Verified Steam Ace7Game.exe RVAs, struct offsets, PE fingerprint,
// EWeaponID constants, and exact instruction-aligned prologues.
//
// Target build ONLY: Steam 2022-11-02
//   TimeDateStamp = 0x6362748E
//   SizeOfImage   = 0x0441A000
//   PDB GUID      = BFEE1AE9FC774087834E9CCE6D7D07CA-1 (Nimbus-Win64-Shipping.pdb)

#include <cstddef>
#include <cstdint>

namespace ac7 {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using i32 = std::int32_t;

// ---------------------------------------------------------------------------
// Target build PE fingerprint (compatibility gate only — no DRM/Steam checks)
// ---------------------------------------------------------------------------
static constexpr u16 kExpectedMachine       = 0x8664u;
static constexpr u32 kExpectedTimeDateStamp = 0x6362748Eu;
static constexpr u32 kExpectedSizeOfImage   = 0x0441A000u;
static constexpr u32 kExpectedPdbAge        = 1u;
static constexpr u8  kExpectedPdbGuid[16]   = {
    0xE9, 0x1A, 0xEE, 0xBF, 0x77, 0xFC, 0x87, 0x40,
    0x83, 0x4E, 0x9C, 0xCE, 0x6D, 0x7D, 0x07, 0xCA
};

// ---------------------------------------------------------------------------
// Game enums (verified from UHT FEnumeratorParam tables in ac7_image.bin)
// ---------------------------------------------------------------------------
static constexpr u8 kWeaponID_Mg       = 0u;
static constexpr u8 kWeaponID_Msl      = 1u;
static constexpr u8 kWeaponID_4Aam     = 2u;
static constexpr u8 kWeaponID_4Agm     = 3u;
static constexpr u8 kWeaponID_6Aam     = 4u;
static constexpr u8 kWeaponID_8Aam     = 5u;
static constexpr u8 kWeaponID_8Agm     = 6u;
static constexpr u8 kWeaponID_Eml      = 7u;
static constexpr u8 kWeaponID_Gpb      = 8u;
static constexpr u8 kWeaponID_Grkt     = 9u;
static constexpr u8 kWeaponID_Hcaa     = 10u;
static constexpr u8 kWeaponID_Hpaa     = 11u;
static constexpr u8 kWeaponID_Hvaa     = 12u;
static constexpr u8 kWeaponID_Laam     = 13u;
static constexpr u8 kWeaponID_Lacm     = 14u;
static constexpr u8 kWeaponID_Lagm     = 15u;
static constexpr u8 kWeaponID_Lasm     = 16u;
static constexpr u8 kWeaponID_Mgp      = 17u;
static constexpr u8 kWeaponID_Qaam     = 18u;
static constexpr u8 kWeaponID_Rkt      = 19u;
static constexpr u8 kWeaponID_Saam     = 20u;
static constexpr u8 kWeaponID_Sasm     = 21u;
static constexpr u8 kWeaponID_Plsl     = 22u;
static constexpr u8 kWeaponID_Sffs     = 23u;
static constexpr u8 kWeaponID_Sod      = 24u;
static constexpr u8 kWeaponID_Tls      = 25u;
static constexpr u8 kWeaponID_Uav      = 26u;
static constexpr u8 kWeaponID_Ugb      = 27u;
static constexpr u8 kWeaponID_Xsdb     = 28u;
static constexpr u8 kWeaponID_Faeb     = 29u;
static constexpr u8 kWeaponID_Mpbm     = 30u;
static constexpr u8 kWeaponID_Ecm      = 31u;
static constexpr u8 kWeaponID_Pgun     = 32u;
static constexpr u8 kWeaponID_Mstm     = 33u;
static constexpr u8 kWeaponID_Admm     = 34u;
static constexpr u8 kWeaponID_Tgtp     = 100u;
static constexpr u8 kWeaponID_DropTank = 104u;

static constexpr u8 kHomingType_SemiActive      = 2u; // EHomingType::SEMI_ACTIVE
static constexpr u8 kSelectionAssist_None       = 0u; // ESelectionAssistType::NONE
static constexpr u8 kSelectionAssist_SemiActive = 3u; // ESelectionAssistType::SEMI_ACTIVE

// AC7 world scale: 1 meter = 10 world units (g_MetersToWorldUnits = 10.0f @ 0x025994DC).
static constexpr float kWorldUnitsPerMeter = 10.0f;

// ---------------------------------------------------------------------------
// Verified function RVAs
// ---------------------------------------------------------------------------
namespace rva {
    // APlayerPlane::GetLockReference(plane, useCamera, outPosition, outRotation)
    // Shared by all 9 targeting/seeker/multi-lock/HUD/SAAM callers.
    static constexpr u32 GetLockReference = 0x0081BAE0u;

    // AMissile::UpdateSemiActiveGuidance(missile) — AMissile vtable +0x7C0.
    static constexpr u32 UpdateSemiActiveGuidance = 0x00876710u;

    // UTargetSelectionComponent::DrawSelectionAssist(self, hud)
    // Top-level 3D selection assist dispatcher (unguided/bomb/semi-active).
    static constexpr u32 DrawSelectionAssist = 0x004C4CB0u;

    // UTargetSelectionComponent::DrawSemiActiveAssist(self, hud, camFwd, camUp, camRight, camPos)
    // Draws the 3D reticle ring onto ANimbusHUD's SDynamicDrawCanvas.
    static constexpr u32 DrawSemiActiveAssist = 0x004C4DD0u;

    // UMissileMovementComponent::ComputeHoming(self, dt, missilePos, targetPos, missileRot, arg6)
    // Enforces MaxHomingAngle * HomingScale seeker cone and computes homing turn vector.
    static constexpr u32 ComputeHoming = 0x008A3820u;
}

// ---------------------------------------------------------------------------
// Verified struct offsets
// ---------------------------------------------------------------------------

// UObject / UActorComponent (UE 4.18)
static constexpr std::size_t kUObject_ClassPrivate            = 0x10; // UClass*
static constexpr std::size_t kUObject_OuterPrivate            = 0x20; // UObject*
static constexpr std::size_t kActorComp_OwnerPrivate          = 0xE0; // AActor*

// AActor / USceneComponent
static constexpr std::size_t kActor_RootComponent             = 0x160;
static constexpr std::size_t kSceneComp_ComponentToWorldRot   = 0x180; // FQuat (x,y,z,w)
static constexpr std::size_t kSceneComp_ComponentToWorldPos   = 0x190; // FVector (x,y,z)

// APlayerPlane
static constexpr std::size_t kPlane_PlayerWeaponActivator     = 0x11A8;
static constexpr std::size_t kPlane_TargetSelection           = 0x1310;

// UWeaponActivator / FWeaponSlotContainer (verified in 0x00881820, 0x00882750, 0x00883D90)
static constexpr std::size_t kActivator_SlotContainer         = 0x260;
static constexpr std::size_t kActivator_bUseSpecialWeapon     = 0x2A1; // 0=slot1 (MSL), 1=slot2 (SPW)
static constexpr std::size_t kActivator_WeaponNameStringsData = 0x430; // TArray<FString>::Data
static constexpr std::size_t kActivator_WeaponNameStringsNum  = 0x438; // TArray<FString>::ArrayNum
static constexpr std::size_t kFString_Stride                  = 0x10;  // { wchar_t* Data; i32 Num; i32 Max; }

static constexpr std::size_t kSlotContainer_SlotsData         = 0xF0;  // TArray<FEquippedWeaponSlot>::Data
static constexpr std::size_t kSlotContainer_SlotsNum          = 0xF8;  // TArray<FEquippedWeaponSlot>::ArrayNum
static constexpr std::size_t kEquippedSlot_Stride             = 0x88;
static constexpr std::size_t kEquippedSlot_WeaponClass        = 0x00;  // UClass*
static constexpr std::size_t kEquippedSlot_WeaponInstance     = 0x40;  // AWeaponBase*
static constexpr i32         kWeaponSlot_Main                 = 1;
static constexpr i32         kWeaponSlot_Spw                  = 2;

// AWeaponBase / AMissile (verified in 0x00876710 & ac7-decomp/include/game/WeaponBase.h)
static constexpr std::size_t kWeapon_WeaponID                 = 0x3B0; // u8 EWeaponID
static constexpr std::size_t kWeapon_Owner                    = 0x3B8; // AActor* (APlayerPlane*)
static constexpr std::size_t kMissile_MovementComp            = 0x3F0; // UMissileMovementComponent*
static constexpr std::size_t kMissile_Target                  = 0x418; // AGameObject*
static constexpr std::size_t kWeapon_bUseCameraLockOn         = 0x468; // u8
static constexpr std::size_t kWeapon_LockonAngle              = 0x478; // float (deg)
static constexpr std::size_t kWeapon_LockonRange              = 0x480; // float (world units)
static constexpr std::size_t kWeapon_SelectionAssistAngle     = 0x4B0; // float (deg)
static constexpr std::size_t kMissile_bIsMultiplayer          = 0x5BE; // u8
static constexpr std::size_t kMissile_HomingType              = 0x7B0; // u8 EHomingType
static constexpr std::size_t kMissile_MaxHomingAngle          = 0x7B4; // float (deg)
static constexpr std::size_t kMissile_MaxRotationAngle        = 0x7BC; // float (deg/s)

// UMissileMovementComponent (verified in 0x008A21B0, 0x008A3040, 0x008A3820)
static constexpr std::size_t kMMC_IgnitionInitialDelay        = 0x1F4; // float (sec)
static constexpr std::size_t kMMC_HomingDelay                 = 0x200; // float (sec)
static constexpr std::size_t kMMC_HomingScale                 = 0x204; // float
static constexpr std::size_t kMMC_MaxHomingAngle              = 0x208; // float (deg)
static constexpr std::size_t kMMC_MaxRotationAngle            = 0x20C; // float (deg/s)
static constexpr std::size_t kMMC_HomingTarget                = 0x228; // AGameObject*
static constexpr std::size_t kMMC_ElapsedTime                 = 0x240; // float (sec)
static constexpr std::size_t kMMC_bLostTarget                 = 0x2B1; // u8

// UTargetSelectionComponent (verified in 0x004C4CB0, 0x004C4DD0, 0x004CB650)
static constexpr std::size_t kTSC_SelectedTarget              = 0x248; // AGameObject*
static constexpr std::size_t kTSC_OwnerPlane                  = 0x378; // APlayerPlane*
static constexpr std::size_t kTSC_WeaponActivator             = 0x390; // UWeaponActivator*
static constexpr std::size_t kTSC_SelectionAssistType         = 0x59C; // u8 ESelectionAssistType
static constexpr std::size_t kTSC_SelectionAssistRange        = 0x5A0; // float (world units)
static constexpr std::size_t kTSC_SelectionAssistAngle        = 0x5A8; // float (deg)
static constexpr std::size_t kTSC_bSelectionAssistLocked      = 0x5AC; // u8

// ---------------------------------------------------------------------------
// Exact verified prologues (all >= 14 bytes for abs64 jump)
// ---------------------------------------------------------------------------

// APlayerPlane::GetLockReference @ 0x0081BAE0 (16 B, RIP-independent)
//   mov [rsp+8], rbx / push rdi / sub rsp, 0x40 / mov rdi, r9 / mov rbx, r8
static constexpr u8 kPrologue_GetLockReference[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x08,
    0x57,
    0x48, 0x83, 0xEC, 0x40,
    0x49, 0x8B, 0xF9,
    0x49, 0x8B, 0xD8
};

// AMissile::UpdateSemiActiveGuidance @ 0x00876710 (16 B, RIP-independent)
//   push rdi / sub rsp, 0x90 / cmp byte ptr [rcx+0x7B0], 2
static constexpr u8 kPrologue_UpdateSemiActiveGuidance[16] = {
    0x40, 0x57,
    0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00,
    0x80, 0xB9, 0xB0, 0x07, 0x00, 0x00, 0x02
};

// UTargetSelectionComponent::DrawSelectionAssist @ 0x004C4CB0 (17 B)
//   test rdx, rdx / je 0x004C4DC8 (ret) / push rbx / sub rsp, 0x80
static constexpr u8 kPrologue_DrawSelectionAssist[17] = {
    0x48, 0x85, 0xD2,
    0x0F, 0x84, 0x0F, 0x01, 0x00, 0x00,
    0x53,
    0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00
};

// 100% RIP-independent rewritten stub equivalent of kPrologue_DrawSelectionAssist:
//   test rdx, rdx / jne +1 / ret / push rbx / sub rsp, 0x80
static constexpr u8 kStub_DrawSelectionAssist[14] = {
    0x48, 0x85, 0xD2,
    0x75, 0x01,
    0xC3,
    0x53,
    0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00
};

// UTargetSelectionComponent::DrawSemiActiveAssist @ 0x004C4DD0 (15 B, RIP-independent)
//   mov [rsp+0x18], rbx / mov [rsp+0x20], rdi / push rbp / push r14 / push r15
static constexpr u8 kPrologue_DrawSemiActiveAssist[15] = {
    0x48, 0x89, 0x5C, 0x24, 0x18,
    0x48, 0x89, 0x7C, 0x24, 0x20,
    0x55,
    0x41, 0x56,
    0x41, 0x57
};

// UMissileMovementComponent::ComputeHoming @ 0x008A3820 (16 B, RIP-independent)
//   mov rax, rsp / mov [rax+0x18], rbx / mov [rax+0x20], rdi / movss [rax+0x10], xmm1
static constexpr u8 kPrologue_ComputeHoming[16] = {
    0x48, 0x8B, 0xC4,
    0x48, 0x89, 0x58, 0x18,
    0x48, 0x89, 0x78, 0x20,
    0xF3, 0x0F, 0x11, 0x48, 0x10
};

} // namespace ac7
