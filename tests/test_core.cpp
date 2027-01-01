// VrHmcs — Offline unit tests and ac7_image.bin PE + prologue verification suite.
// Written for MSVC 14.0 (VS 2015) /std:c++14 /MT /W4 /WX.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "ac7_offsets.h"
#include "config.h"
#include "hobs_state.h"
#include "math_pose.h"
#include "pe_verify.h"
#include "shared_pose.h"
#include "whitelist.h"
#ifdef AC7_ENABLE_PORTABLE
#include "vrhmcs_resolver.h"
#include "portable/hde64_reloc.h"
#endif

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

static int g_Pass = 0;
static int g_Fail = 0;

static void Check(bool cond, const char* label) {
    if (cond) {
        ++g_Pass;
    } else {
        ++g_Fail;
        std::printf("  [FAIL] %s\n", label);
    }
}

static bool ReadWholeFile(const char* path, std::vector<std::uint8_t>& out) {
    HANDLE h = ::CreateFileA(
        path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER sz;
    sz.QuadPart = 0;
    if (!::GetFileSizeEx(h, &sz) || sz.QuadPart <= 0) {
        ::CloseHandle(h);
        return false;
    }
    out.resize(static_cast<std::size_t>(sz.QuadPart));
    std::size_t total = 0;
    while (total < out.size()) {
        const std::size_t remain = out.size() - total;
        const DWORD chunk = (remain > 0x1000000u) ? 0x1000000u : static_cast<DWORD>(remain);
        DWORD rd = 0;
        if (!::ReadFile(h, out.data() + total, chunk, &rd, nullptr) || rd == 0) {
            ::CloseHandle(h);
            return false;
        }
        total += rd;
    }
    ::CloseHandle(h);
    return true;
}

static void TestMath() {
    std::printf("[Test] Math / UE4 Rotator Basis...\n");
    pose::Vec3 fwd, right, up;
    pose::BasisFromRotator(pose::MakeRotator(0.0f, 90.0f, 0.0f), fwd, right, up);
    Check(pose::NearlyEqual(fwd.x, 0.0f) && pose::NearlyEqual(fwd.y, 1.0f) && pose::NearlyEqual(fwd.z, 0.0f),
        "Yaw +90 deg -> Forward=(0,1,0)");
    Check(pose::NearlyEqual(right.x, -1.0f) && pose::NearlyEqual(right.y, 0.0f) && pose::NearlyEqual(right.z, 0.0f),
        "Yaw +90 deg -> Right=(-1,0,0)");
    Check(pose::NearlyEqual(up.x, 0.0f) && pose::NearlyEqual(up.y, 0.0f) && pose::NearlyEqual(up.z, 1.0f),
        "Yaw +90 deg -> Up=(0,0,1)");

    pose::BasisFromRotator(pose::MakeRotator(30.0f, -110.0f, 25.0f), fwd, right, up);
    Check(pose::NearlyEqual(pose::Dot(fwd, right), 0.0f, 1e-4f), "Arbitrary basis fwd dot right == 0");
    Check(pose::NearlyEqual(pose::Dot(fwd, up), 0.0f, 1e-4f), "Arbitrary basis fwd dot up == 0");
    Check(pose::NearlyEqual(pose::Dot(right, up), 0.0f, 1e-4f), "Arbitrary basis right dot up == 0");

    const float ang = pose::AngleDegBetween(pose::MakeVec3(1.0f, 0.0f, 0.0f), pose::MakeVec3(-0.5f, 0.8660254f, 0.0f));
    Check(pose::NearlyEqual(ang, 120.0f, 0.05f), "AngleDegBetween 120 deg");
}

static void TestWhitelist() {
    std::printf("[Test] Whitelist Parser & Matcher...\n");

    const wl::WeaponQuery qMsl  = wl::MakeQuery(ac7::kWeaponID_Msl,  "MSL",  15.0f, 0, 1, false);
    const wl::WeaponQuery qSaam = wl::MakeQuery(ac7::kWeaponID_Saam, "SAAM",  6.5f, 3, 2, true);
    const wl::WeaponQuery qQaam = wl::MakeQuery(ac7::kWeaponID_Qaam, "QAAM", 20.0f, 0, 1, true);
    const wl::WeaponQuery q4Aam = wl::MakeQuery(ac7::kWeaponID_4Aam, "4AAM", 18.0f, 0, 1, true);
    const wl::WeaponQuery qLaam = wl::MakeQuery(ac7::kWeaponID_Laam, "LAAM", 12.0f, 0, 1, true);
    const wl::WeaponQuery q4Agm = wl::MakeQuery(ac7::kWeaponID_4Agm, "4AGM", 18.0f, 0, 1, true);
    const wl::WeaponQuery qLagm = wl::MakeQuery(ac7::kWeaponID_Lagm, "LAGM", 15.0f, 0, 1, true);
    const wl::WeaponQuery qAdmm = wl::MakeQuery(ac7::kWeaponID_Admm, "ADMM", 20.0f, 0, 1, true);
    const wl::WeaponQuery qTgtp = wl::MakeQuery(ac7::kWeaponID_Tgtp, "TGTP",  6.0f, 3, 2, true);
    const wl::WeaponQuery qGun  = wl::MakeQuery(ac7::kWeaponID_Mg,   "GUN",   0.0f, 0, 0, false);
    const wl::WeaponQuery qTls  = wl::MakeQuery(ac7::kWeaponID_Tls,  "TLS",   0.0f, 0, 0, true);
    const wl::WeaponQuery qUgb  = wl::MakeQuery(ac7::kWeaponID_Ugb,  "UGB",   0.0f, 1, 0, true);
    const wl::WeaponQuery qLswm = wl::MakeQuery(ac7::kWeaponID_Mpbm, "LSWM", 15.0f, 0, 1, true);
    const wl::WeaponQuery qHpm  = wl::MakeQuery(120u,                "HPM",  18.0f, 0, 1, true);
    const wl::WeaponQuery qMtls = wl::MakeQuery(ac7::kWeaponID_Tls,  "MTLS",  0.0f, 0, 0, true);

    // 1. Default SAAM, QAAM
    wl::Whitelist w;
    w.Parse("SAAM, QAAM");
    Check(w.Matches(qSaam), "Default matches SAAM");
    Check(w.Matches(qQaam), "Default matches QAAM");
    Check(!w.Matches(qMsl), "Default rejects MSL");
    Check(!w.Matches(q4Aam), "Default rejects 4AAM");
    Check(!w.Matches(qTgtp), "Default rejects TGTP");
    Check(!w.Matches(qGun), "Default rejects GUN");
    Check(!w.Matches(qHpm), "Default rejects custom HPM");

    // 2. Every single one of the 24 stock lock-on / semi-active names resolves & matches
    struct StockCase { const char* name; std::uint8_t wid; };
    const StockCase all24[] = {
        { "MSL", 1 }, { "4AAM", 2 }, { "4AGM", 3 }, { "6AAM", 4 },
        { "8AAM", 5 }, { "8AGM", 6 }, { "GPB", 8 }, { "HCAA", 10 },
        { "HPAA", 11 }, { "HVAA", 12 }, { "LAAM", 13 }, { "LACM", 14 },
        { "LAGM", 15 }, { "LASM", 16 }, { "QAAM", 18 }, { "SAAM", 20 },
        { "SASM", 21 }, { "SOD", 24 }, { "UAV", 26 }, { "XSDB", 28 },
        { "MPBM", 30 }, { "MSTM", 33 }, { "ADMM", 34 }, { "TGTP", 100 }
    };
    bool all24Ok = true;
    for (std::size_t i = 0; i < sizeof(all24) / sizeof(all24[0]); ++i) {
        wl::Whitelist single;
        single.Parse(all24[i].name);
        const wl::WeaponQuery q = wl::MakeQuery(all24[i].wid, all24[i].name, 15.0f, 0, 1, all24[i].wid != 1);
        if (!single.Matches(q)) {
            all24Ok = false;
        }
    }
    Check(all24Ok, "All 24 stock lock-on/semi-active weapon names resolve and match");

    // 3. Presets + exclusions + order-respecting overrides
    w.Parse("ALL_AAM");
    Check(w.Matches(qSaam) && w.Matches(qQaam) && w.Matches(q4Aam) && w.Matches(qAdmm), "ALL_AAM matches AAMs");
    Check(!w.Matches(q4Agm) && !w.Matches(qMsl) && !w.Matches(qTgtp), "ALL_AAM excludes AGM/MSL/TGTP");

    w.Parse("ALL_AGM");
    Check(w.Matches(q4Agm) && w.Matches(qLagm), "ALL_AGM matches AGMs");
    Check(!w.Matches(qQaam) && !w.Matches(qMsl) && !w.Matches(qUgb), "ALL_AGM excludes AAM/MSL/UGB");

    w.Parse("ALL_SPW");
    Check(w.Matches(qSaam) && w.Matches(q4Agm) && w.Matches(qHpm) && w.Matches(qLswm), "ALL_SPW matches stock & custom lock-on SPWs");
    Check(!w.Matches(qMsl) && !w.Matches(qTgtp) && !w.Matches(qGun) && !w.Matches(qTls) && !w.Matches(qMtls),
        "ALL_SPW excludes MSL, TGTP, GUN, TLS, custom direct-fire MTLS");

    w.Parse("ALL_LOCKON");
    Check(w.Matches(qMsl) && w.Matches(qQaam) && w.Matches(q4Agm) && w.Matches(qHpm), "ALL_LOCKON matches MSL + ALL_SPW");
    Check(!w.Matches(qTgtp) && !w.Matches(qTls) && !w.Matches(qUgb), "ALL_LOCKON excludes TGTP & unguided");

    // 4. Exclusions and left-to-right rule order
    w.Parse("ALL_SPW, -ALL_AGM, LAGM, -LAAM, -LSWM");
    Check(w.Matches(qQaam), "Order rule keeps QAAM");
    Check(!w.Matches(qLaam), "Order rule excludes -LAAM");
    Check(!w.Matches(q4Agm), "Order rule excludes -ALL_AGM (4AGM)");
    Check(w.Matches(qLagm), "Order rule re-includes LAGM after -ALL_AGM");
    Check(!w.Matches(qLswm), "Order rule excludes custom -LSWM even with MPBM wid=30");

    // 5. Custom name and numeric ID targeting
    w.Parse("lswm, 120");
    Check(w.Matches(qLswm), "Custom name 'lswm' matches LSWM case-insensitively");
    Check(!w.Matches(wl::MakeQuery(ac7::kWeaponID_Mpbm, "MPBM", 15.0f, 0, 1, true)),
        "Custom name 'lswm' does not falsely match stock MPBM");
    Check(w.Matches(qHpm), "Numeric ID '120' matches wid=120");
}

static void TestHobsState() {
    std::printf("[Test] HOBS Launch Assist State Machine...\n");

    // 1. Boost calculation & cosf() wrap-around guard
    Check(pose::NearlyEqual(hobs::ComputeBoostedMaxHomingAngle(45.0f, 1.0f, 120.0f), 120.0f, 0.01f),
        "Boost scale=1.0 -> 120 deg");
    Check(pose::NearlyEqual(hobs::ComputeBoostedMaxHomingAngle(130.0f, 1.0f, 120.0f), 130.0f, 0.01f),
        "Already wide origMaxHom=130 unchanged");
    const float boostedUpgraded = hobs::ComputeBoostedMaxHomingAngle(45.0f, 1.5f, 150.0f);
    Check(pose::NearlyEqual(boostedUpgraded * 1.5f, 150.0f, 0.05f) && (boostedUpgraded * 1.5f <= 179.0f),
        "Upgrade part HomingScale=1.5 keeps effective angle == 150 deg (<=179, no cos wrap)");
    const float boostedMax = hobs::ComputeBoostedMaxHomingAngle(45.0f, 2.0f, 179.0f);
    Check(boostedMax * 2.0f <= 179.01f, "Extreme scale=2.0 clamped <= 179 deg");

    // 2. Auto mode lifecycle on wide off-boresight shot
    hobs::HobsTracker tracker;
    const void* fakeMmc = reinterpret_cast<const void*>(static_cast<std::uintptr_t>(0x12345678u));

    // Pre-homing delay (elapsed <= 0.30s): no boost, no latch
    auto d = tracker.EvaluateTick(fakeMmc, 0.15f, 0.30f, 5.0f, 45.0f, 1.0f, hobs::HobsMode::Auto, 120.0f);
    Check(!d.applyBoost && !d.justLaunchedHobs && !d.justRestoredVanilla, "Pre-delay does not boost or latch");

    // First homing tick at 75 deg off-nose (> 45*0.85=38.25): boost + launch log
    d = tracker.EvaluateTick(fakeMmc, 0.35f, 0.30f, 75.0f, 45.0f, 1.0f, hobs::HobsMode::Auto, 120.0f);
    Check(d.applyBoost && pose::NearlyEqual(d.boostedMaxHomDeg, 120.0f) && d.justLaunchedHobs,
        "Off-boresight tick 1 boosts to 120 deg and flags justLaunchedHobs");

    // Turning in at 42 deg (still > 38.25 hysteresis): keeps boosting, does not double-log launch
    d = tracker.EvaluateTick(fakeMmc, 0.60f, 0.30f, 42.0f, 45.0f, 1.0f, hobs::HobsMode::Auto, 120.0f);
    Check(d.applyBoost && !d.justLaunchedHobs && !d.justRestoredVanilla,
        "42 deg stays boosted within hysteresis band without repeat launch log");

    // Enters vanilla cone at 35 deg (<= 38.25): latches & flags justRestoredVanilla
    d = tracker.EvaluateTick(fakeMmc, 0.90f, 0.30f, 35.0f, 45.0f, 1.0f, hobs::HobsMode::Auto, 120.0f);
    Check(!d.applyBoost && d.justRestoredVanilla,
        "Entering vanilla cone restores vanilla MaxHomingAngle and flags justRestoredVanilla");

    // Target later evades to 70 deg: stays latched vanilla (does NOT rescue late-flight notch)
    d = tracker.EvaluateTick(fakeMmc, 2.50f, 0.30f, 70.0f, 45.0f, 1.0f, hobs::HobsMode::Auto, 120.0f);
    Check(!d.applyBoost && !d.justLaunchedHobs && !d.justRestoredVanilla,
        "Late-flight evasion stays strict vanilla once cone entered");

    // Pointer reuse for new missile (elapsed resets 2.50 -> 0.35): resets latch and boosts again!
    d = tracker.EvaluateTick(fakeMmc, 0.35f, 0.30f, 80.0f, 45.0f, 1.0f, hobs::HobsMode::Auto, 120.0f);
    Check(d.applyBoost && d.justLaunchedHobs,
        "Reused UMissileMovementComponent pointer cleanly resets HOBS latch");

    // Normal forward on-boresight launch (10 deg on tick 1): never boosts!
    const void* fakeMmc2 = reinterpret_cast<const void*>(static_cast<std::uintptr_t>(0x23456789u));
    d = tracker.EvaluateTick(fakeMmc2, 0.35f, 0.30f, 10.0f, 45.0f, 1.0f, hobs::HobsMode::Auto, 120.0f);
    Check(!d.applyBoost && !d.justLaunchedHobs && !d.justRestoredVanilla,
        "Normal on-boresight launch never triggers HOBS assist");

    // Always mode keeps boosting even at 10 deg
    d = tracker.EvaluateTick(fakeMmc2, 0.50f, 0.30f, 10.0f, 45.0f, 1.0f, hobs::HobsMode::Always, 120.0f);
    Check(d.applyBoost && pose::NearlyEqual(d.boostedMaxHomDeg, 120.0f),
        "Always mode boosts regardless of angle");

    // Off mode never boosts
    d = tracker.EvaluateTick(fakeMmc2, 0.60f, 0.30f, 90.0f, 45.0f, 1.0f, hobs::HobsMode::Off, 120.0f);
    Check(!d.applyBoost, "Off mode never boosts");
}

static void TestConfig() {
    std::printf("[Test] INI Config Parser...\n");
    cfg::Config def;
    Check(def.enabled == true, "Default Enabled=1");
    Check(def.hobsLaunchAssist == hobs::HobsMode::Auto, "Default HobsLaunchAssist=auto");
    Check(pose::NearlyEqual(def.hobsMaxAngleDeg, 120.0f), "Default HobsMaxAngleDeg=120");
    Check(def.hudCircleMode == cfg::HudCircleMode::Hmd, "Default HudCircleMode=hmd");
    Check(def.drawLockonReticle == false, "Default DrawLockonReticle=0");
    Check(def.maxPoseAgeMs == 250u, "Default MaxPoseAgeMs=250");
    Check(def.whitelist.FormatSummary() == "SAAM, QAAM", "Default Whitelist summary == 'SAAM, QAAM'");

    const std::string ini =
        "\xEF\xBB\xBF[General]\r\n"
        "Enabled = 1 ; active\r\n"
        "Whitelist = ALL_SPW, -LAAM, LSWM # custom\r\n"
        "HobsLaunchAssist = always\r\n"
        "HobsMaxAngleDeg = 220\r\n"
        "HudCircleMode = nose\r\n"
        "DrawLockonReticle = 1\r\n"
        "MaxPoseAgeMs = 5\r\n"
        "VerboseLog = 0\r\n";

    const cfg::Config parsed = cfg::ParseIniText(ini);
    Check(parsed.enabled == true, "Parsed Enabled=1 with UTF-8 BOM");
    Check(parsed.hobsLaunchAssist == hobs::HobsMode::Always, "Parsed HobsLaunchAssist=always");
    Check(pose::NearlyEqual(parsed.hobsMaxAngleDeg, 179.0f), "Clamped HobsMaxAngleDeg <= 179");
    Check(parsed.hudCircleMode == cfg::HudCircleMode::Nose, "Parsed HudCircleMode=nose");
    Check(parsed.drawLockonReticle == true, "Parsed DrawLockonReticle=1");
    Check(parsed.maxPoseAgeMs == 20u, "Clamped MaxPoseAgeMs >= 20");
    Check(parsed.verboseLogging == false, "Parsed VerboseLog=0");
    Check(parsed.hasOutdatedIni == false, "Modern [General]+VerboseLog has no outdated warning");
    Check(parsed.whitelist.Matches(wl::MakeQuery(ac7::kWeaponID_Qaam, "QAAM", 20.0f, 0, 1, true)),
        "Parsed whitelist matches QAAM");
    Check(!parsed.whitelist.Matches(wl::MakeQuery(ac7::kWeaponID_Laam, "LAAM", 12.0f, 0, 1, true)),
        "Parsed whitelist excludes LAAM");

    const cfg::Config legacy = cfg::ParseIniText("[VrHmcs]\nEnabled = 0\nVerboseLogging = 0\n");
    Check(legacy.enabled == true && legacy.verboseLogging == true && legacy.hasOutdatedIni == true,
        "Legacy [VrHmcs]+VerboseLogging triggers outdated warning and leaves defaults");
}

static void TestSharedPose() {
    std::printf("[Test] Lock-free SharedPose Seqlock & Fallback...\n");
    vrshare::SharedPose slot;
    std::memset(&slot, 0, sizeof(slot));

    vrshare::SharedPose out;
    std::memset(&out, 0, sizeof(out));
    std::uint32_t age = 0;

    Check(!vrshare::ReadPoseSeqlock(&slot, 250, out, &age, vrshare::kMagic), "Uninitialized slot rejected");

    vrshare::WritePoseSeqlock(
        &slot, vrshare::Status_StereoAbs, 77, 1,
        10.0f, 20.0f, 30.0f, 15.0f, -45.0f, 3.0f, vrshare::kMagic);
    Check(vrshare::ReadPoseSeqlock(&slot, 250, out, &age, vrshare::kMagic), "Fresh primary HMCS pose accepted");
    Check(out.frame == 77 && out.viewIndex == 1 && pose::NearlyEqual(out.yaw, -45.0f), "Pose fields round-trip");

    // Odd sequence (mid-write) must fail safely
    slot.seq |= 1L;
    Check(!vrshare::ReadPoseSeqlock(&slot, 250, out, &age, vrshare::kMagic), "Odd seq rejected");
    slot.seq &= ~1L;

    // Stale tick rejected
    slot.tick = ::GetTickCount() - 600u;
    Check(!vrshare::ReadPoseSeqlock(&slot, 250, out, &age, vrshare::kMagic), "Stale pose rejected");

    // NaN rejected by writer
    vrshare::WritePoseSeqlock(
        &slot, vrshare::Status_StereoAbs, 78, 1,
        std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, vrshare::kMagic);
    Check(slot.frame == 77, "NaN write rejected without corrupting slot");

    // Primary shared-memory writer -> read-only OpenReader() round-trip
    vrshare::Mapping hmcsWriter;
    vrshare::Mapping hmcsReader;
    const bool createdPrimary = hmcsWriter.CreateWriter(vrshare::kMapName, vrshare::kMagic);
    Check(createdPrimary, "Created primary VrHmcs shared memory");
    if (createdPrimary) {
        vrshare::WritePoseSeqlock(
            hmcsWriter.view, vrshare::Status_StereoAbs, 99, 1,
            1.0f, 2.0f, 3.0f, 10.0f, 20.0f, 0.0f, vrshare::kMagic);
        const bool opened = hmcsReader.OpenReader();
        Check(opened, "OpenReader connects to Local\\VrHmcsPose_v1");
        if (opened) {
            Check(vrshare::ReadPoseSeqlock(hmcsReader.view, 250, out, &age, hmcsReader.expectedMagic)
                  && out.frame == 99,
                "Primary shared-memory pose read succeeds");
        }
        hmcsReader.Close();
        hmcsWriter.Close();
    }
}

static void TestBinaryImage(const char* imagePath) {
    std::printf("[Test] PE Verification & Hook Prologues against %s...\n", imagePath);

    // Non-AC7 host process (test_core.exe itself) MUST be rejected
    const auto* selfBase = reinterpret_cast<const std::uint8_t*>(::GetModuleHandleW(nullptr));
    const peverify::VerifyResult selfVr = peverify::VerifyAce7Image(selfBase, 0);
    Check(!selfVr.ok, "Non-AC7 test_core.exe cleanly rejected by VerifyAce7Image");

    std::vector<std::uint8_t> img;
    if (!ReadWholeFile(imagePath, img)) {
        Check(false, "Loaded ac7_image.bin");
        return;
    }

    const peverify::VerifyResult vr = peverify::VerifyAce7Image(img.data(), img.size());
    Check(vr.ok && vr.guidMatched, "ac7_image.bin matches Steam Nov 2022 PE + PDB GUID");

    // Negative tamper tests on a header copy
    std::vector<std::uint8_t> hdr(img.begin(), img.begin() + 0x1000);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(hdr.data());
    auto* nt  = reinterpret_cast<IMAGE_NT_HEADERS64*>(hdr.data() + dos->e_lfanew);
    nt->FileHeader.TimeDateStamp ^= 1u;
    Check(!peverify::VerifyAce7Image(hdr.data(), hdr.size()).ok, "Tampered TimeDateStamp rejected");
    nt->FileHeader.TimeDateStamp ^= 1u;
    nt->OptionalHeader.SizeOfImage ^= 0x1000u;
    Check(!peverify::VerifyAce7Image(hdr.data(), hdr.size()).ok, "Tampered SizeOfImage rejected");

    // Exact byte-for-byte prologue checks for ALL 5 hooks
    auto checkPrologue = [&](ac7::u32 rva, const ac7::u8* expected, std::size_t len, const char* name) {
        const bool inBounds = (static_cast<std::size_t>(rva) + len <= img.size());
        const bool match = inBounds && (std::memcmp(img.data() + rva, expected, len) == 0);
        Check(match, name);
    };

    checkPrologue(ac7::rva::GetLockReference,
        ac7::kPrologue_GetLockReference, sizeof(ac7::kPrologue_GetLockReference),
        "Prologue match: APlayerPlane::GetLockReference (0x0081BAE0, 16 B)");
    checkPrologue(ac7::rva::UpdateSemiActiveGuidance,
        ac7::kPrologue_UpdateSemiActiveGuidance, sizeof(ac7::kPrologue_UpdateSemiActiveGuidance),
        "Prologue match: AMissile::UpdateSemiActiveGuidance (0x00876710, 16 B)");
    checkPrologue(ac7::rva::DrawSelectionAssist,
        ac7::kPrologue_DrawSelectionAssist, sizeof(ac7::kPrologue_DrawSelectionAssist),
        "Prologue match: UTargetSelectionComponent::DrawSelectionAssist (0x004C4CB0, 17 B)");
    Check(img.size() > 0x004C4DC8u && img[0x004C4DC8u] == 0xC3u,
        "Verify DrawSelectionAssist early-out target 0x004C4DC8 is RET (0xC3)");
    checkPrologue(ac7::rva::DrawSemiActiveAssist,
        ac7::kPrologue_DrawSemiActiveAssist, sizeof(ac7::kPrologue_DrawSemiActiveAssist),
        "Prologue match: UTargetSelectionComponent::DrawSemiActiveAssist (0x004C4DD0, 15 B)");
    checkPrologue(ac7::rva::ComputeHoming,
        ac7::kPrologue_ComputeHoming, sizeof(ac7::kPrologue_ComputeHoming),
        "Prologue match: UMissileMovementComponent::ComputeHoming (0x008A3820, 16 B)");

#ifdef AC7_ENABLE_PORTABLE
    std::printf("[Test] Forced Portable Resolver Parity against %s...\n", imagePath);
    ac7p::PeImageInfo pe;
    Check(ac7p::ParsePeImage(img.data(), img.size(), pe), "Portable PE parsed");
    Check(ac7p::IsNov2022Build(pe, true), "Portable PE matches Nov 2022 fast-path");
    const vrhmcs::ResolvedHmcsTargets res = vrhmcs::ResolvePortableHmcsTargets(pe);
    Check(res.valid, "Portable HMCS resolver succeeded");
    Check(res.getLockReferenceRva == ac7::rva::GetLockReference,
        "Portable GetLockReference == 0x0081BAE0");
    Check(res.updateSemiActiveGuidanceRva == ac7::rva::UpdateSemiActiveGuidance,
        "Portable UpdateSemiActiveGuidance == 0x00876710");
    Check(res.drawSelectionAssistRva == ac7::rva::DrawSelectionAssist,
        "Portable DrawSelectionAssist == 0x004C4CB0");
    Check(res.drawSemiActiveAssistRva == ac7::rva::DrawSemiActiveAssist,
        "Portable DrawSemiActiveAssist == 0x004C4DD0");
    Check(res.computeHomingRva == ac7::rva::ComputeHoming,
        "Portable ComputeHoming == 0x008A3820");
    Check(res.missileHomingTypeOff == ac7::kMissile_HomingType,
        "Portable extracted kMissile_HomingType == 0x7B0");
    Check(res.missileMovementCompOff == ac7::kMissile_MovementComp,
        "Portable extracted kMissile_MovementComp == 0x3F0");
    Check(res.weaponOwnerOff == ac7::kWeapon_Owner,
        "Portable extracted kWeapon_Owner == 0x3B8");
    Check(res.tscWeaponActivatorOff == ac7::kTSC_WeaponActivator,
        "Portable extracted kTSC_WeaponActivator == 0x390");

    std::size_t steal = 0u;
    Check(ac7p::ComputeSafeStealLen(img.data() + res.getLockReferenceRva, 32u, 14u, 32u, steal) && steal >= 14u,
        "HDE64 stealLen OK: GetLockReference");
    Check(ac7p::ComputeSafeStealLen(img.data() + res.updateSemiActiveGuidanceRva, 32u, 14u, 32u, steal) && steal >= 14u,
        "HDE64 stealLen OK: UpdateSemiActiveGuidance");
    Check(ac7p::ComputeSafeStealLen(img.data() + res.drawSelectionAssistRva, 32u, 14u, 32u, steal) && steal == 17u,
        "HDE64 stealLen OK: DrawSelectionAssist (17 B w/ Jcc32 relocation)");
    Check(ac7p::ComputeSafeStealLen(img.data() + res.drawSemiActiveAssistRva, 32u, 14u, 32u, steal) && steal >= 14u,
        "HDE64 stealLen OK: DrawSemiActiveAssist");
    Check(ac7p::ComputeSafeStealLen(img.data() + res.computeHomingRva, 32u, 14u, 32u, steal) && steal >= 14u,
        "HDE64 stealLen OK: ComputeHoming");
#endif
}

} // namespace

int main(int argc, char** argv) {
    TestMath();
    TestWhitelist();
    TestHobsState();
    TestConfig();
    TestSharedPose();

    if (argc >= 2 && argv[1] && argv[1][0] != '\0') {
        TestBinaryImage(argv[1]);
    } else {
        std::printf("[Info] No ac7_image.bin path passed; skipping binary image tests.\n");
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_Pass, g_Fail);
    return (g_Fail == 0) ? 0 : 1;
}
