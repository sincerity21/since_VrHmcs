# VrHmcs (`since_VrHmcs`) — VR Helmet-Mounted Cueing System (HMCS) for Ace Combat 7

Self-contained Win64 C++ runtime mod (UE4SS v3 native DLL + thin Lua shim + UEVR stereo-pose plugin) for *Ace Combat 7: Skies Unknown* supporting **any Post-Top Gun build** (May 2022 `TimeDateStamp = 0x625D5729` onward, with instant fast-path on the November 2022 Steam build: `TimeDateStamp = 0x6362748E`, `SizeOfImage = 0x0441A000`, PDB GUID `BFEE1AE9FC774087834E9CCE6D7D07CA-1`).

**VrHmcs v1.0.0** brings an **F-35 / JHMCS-style Helmet-Mounted Cueing System** to Ace Combat 7 in VR (**UEVR**), controlled by a customizable weapon whitelist in `VrHmcs.ini`. Look at any air or ground target through your VR headset to lock on and fire off-boresight across single-lock missiles (`QAAM`, `MSL`, `LAAM`, `LASM`, etc.), multi-lock salvos (`4AAM`, `6AAM`, `8AAM`, `4AGM`, `8AGM`, `ADMM`), semi-active weapons (`SAAM`, `TGTP`), and custom add-on lock-on SPWs.

- **5 hooks total** (`0x0081BAE0`, `0x00876710`, `0x004C4CB0`, `0x004C4DD0`, `0x008A3820`), strict two-phase W^X trampoline pool, static CRT (`/MT`), imports **only `KERNEL32.dll`** in both `VrHmcs.dll` and `VrHmcs_uevr.dll`.
- **Zero overlap** with `TrueOrdnance`, `UniversalPSM`, `UnifiedTargetMnK`, `RuntimeAudioLoader`, or `SkipIntro`.
- **Safe flatscreen fallback:** If UEVR is not injected (or HMD poses go stale), AC7 runs 100% vanilla. Zero game-file or save-data mutations.

---

## Features

- **Look-to-Lock Off-Boresight Targeting (Whitelist-Driven):** Ships with `SAAM, QAAM` enabled by default and supports individual stock weapons, presets (`ALL_AAM`, `ALL_AGM`, `ALL_SPW`, `ALL_LOCKON`), `-` exclusions (e.g. `ALL_SPW, -LAAM`), raw numeric `EWeaponID`s, and custom add-on SPW short names (`LSWM`, `HPM`, etc.).
- **High Off-Boresight (HOBS) Launch Assist (`HobsLaunchAssist = auto`):** Because missiles spawn pointing along your jet's nose, temporarily widens `MaxHomingAngle` off the rail so wide off-boresight fire-and-forget launches do not immediately drop lock, then restores AC7's strict vanilla seeker cone once the missile turns onto its target. Never affects AI missiles.
- **Full SAAM / TGTP Mid-Flight HMD Guidance:** Keeps semi-active guidance tracking your headset gaze even if you switch back to `MSL` while the missile is in flight.
- **Vanilla Targeting Circle Alignment (`UI_FollowView=true`):** Uses UEVR's existing VR HUD perspective and aligns AC7's vanilla `SAAM`/`TGTP` targeting circle to your headset view (`HudCircleMode = hmd`) instead of the aircraft nose, with an optional toggle (`DrawLockonReticle = 1`, off by default) to reuse that same vanilla circle for other whitelisted lock-on weapons (turns red on lock).
- **Lock-Free Pose Channel & Live Reload:** `VrHmcs_uevr.dll` publishes post-stereo HMD world poses over an even/odd seqlock (`Local\VrHmcsPose_v1`, read-only `FILE_MAP_READ` on the game side), and `VrHmcs.ini` reloads live mid-mission via `vrhmcs_reload`.

---

## Requirements

- *Ace Combat 7: Skies Unknown* (any Post-Top Gun build from May 2022 `TimeDateStamp = 0x625D5729` onward, including the latest November 2022 build `0x6362748E` / `SizeOfImage = 0x0441A000`; verified via 64-bit PE header + hook-prologue / dynamic resolver checks, with zero DRM/Steam checks).
- [Unreal Engine 4 Scripting System (UE4SS)](https://www.nexusmods.com/acecombat7skiesunknown/mods/2474) by **kosnag, glgen & Rythus** (uploaded by **kosnagspb**)
- [UEVR](https://github.com/praydog/UEVR) by **praydog** and contributors (1.04 / 1.05 / nightly)
- [UEVR Compatibility Mod (VR patch)](https://www.nexusmods.com/acecombat7skiesunknown/mods/2387) by **kosnag** (uploaded by **kosnagspb**)

---

## Installation (UE4SS v3 + UEVR)

1. **UE4SS Mod:** Extract or copy `VrHmcs\` into your game's UE4SS `Mods` folder:
   ```text
   <SteamLibrary>\steamapps\common\ACE COMBAT 7\ue4ss\Mods\VrHmcs\
     enabled.txt
     VrHmcs.dll
     VrHmcs.ini
     Scripts\
       main.lua
   ```
   *(Keep your existing `dwmapi.dll` untouched.)*
2. **UEVR Plugin:** Copy `VrHmcs_uevr.dll` into your UEVR AC7 profile plugins folder:
   ```text
   %APPDATA%\UnrealVRMod\Ace7Game-Win64-Shipping\plugins\VrHmcs_uevr.dll
   ```
3. Launch the game and inspect `ue4ss\Mods\VrHmcs\VrHmcs.log`:
   - Expect `=== VrHmcs v1.0.0 active ===` and `[POSE] Connected to UEVR shared memory (Local\VrHmcsPose_v1)` once UEVR injects.

---

## Configuration (`VrHmcs.ini`)

```ini
[General]

; --- Targeting & Weapon Whitelist ---
Enabled           = 1           ; Master enable switch (1 = HMCS active in VR, 0 = vanilla)
Whitelist         = SAAM, QAAM  ; Stock names, presets (ALL_AAM/ALL_AGM/ALL_SPW/ALL_LOCKON), `-` exclusions, IDs, or add-on SPWs

; --- High Off-Boresight (HOBS) Launch Assist ---
HobsLaunchAssist  = auto        ; `auto` (boost launch, restore vanilla cone), `always` (full-flight), or `off` (vanilla)
HobsMaxAngleDeg   = 120         ; Max effective seeker angle in degrees during HOBS assist (15..179)

; --- Vanilla Targeting Circle Alignment & Pose Tracking ---
HudCircleMode     = hmd         ; `hmd` (align vanilla SAAM/TGTP circle to headset in UEVR's VR HUD; best with UI_FollowView=true) or `nose`
DrawLockonReticle = 0           ; 1 = reuse vanilla SAAM/TGTP circle for non-SAAM whitelisted weapons; 0 = vanilla HUD
MaxPoseAgeMs      = 250         ; Max UEVR HMD pose age (ms, 20..5000) before falling back to vanilla nose aiming

; --- Diagnostics ---
VerboseLog        = 1           ; Write lock-on, SAAM guidance, HUD, and HOBS launch traces to VrHmcs.log
```

### Console Commands (UE4SS Console)

| Command | Description |
| --- | --- |
| `vrhmcs_reload` | Reload `VrHmcs.ini` live mid-mission without restarting. |
| `vrhmcs_status` | Write active whitelist, settings, and pose/lock-on telemetry counters to `VrHmcs.log`. |

---

## How It Works

| Target | RVA | Prologue | Role |
| --- | --- | --- | --- |
| `APlayerPlane::GetLockReference` | `0x0081BAE0` | `16` B (RIP-independent) | Supplies the HMD world pose to AC7's shared targeting/seeker/multi-lock/HUD reference path when the active weapon matches the whitelist. |
| `AMissile::UpdateSemiActiveGuidance` | `0x00876710` | `16` B (RIP-independent) | Maintains HMD-tracked semi-active guidance for in-flight player `SAAM`/`TGTP` missiles even after switching weapons. |
| `UTargetSelectionComponent::DrawSelectionAssist` | `0x004C4CB0` | `17` B (rewritten `14` B RIP-independent stub) | Optionally reuses AC7's vanilla `SAAM`/`TGTP` targeting circle (`DrawLockonReticle = 1`) for whitelisted non-SAAM lock-on weapons. |
| `UTargetSelectionComponent::DrawSemiActiveAssist` | `0x004C4DD0` | `15` B (RIP-independent) | Aligns the vanilla `SAAM`/`TGTP` targeting circle's projection basis to the HMD view within UEVR's VR HUD (`UI_FollowView=true`). |
| `UMissileMovementComponent::ComputeHoming` | `0x008A3820` | `16` B (RIP-independent) | Applies scoped `MaxHomingAngle` HOBS launch assist to player off-boresight missiles and restores vanilla cone limits once captured. |

- `VrHmcs_uevr.dll` hooks UEVR's `OnPostCalculateStereoViewOffset` (preferring primary left eye `view_index == 1`, with AFR right-eye fallback) and publishes into `Local\VrHmcsPose_v1` via a lock-free even/odd seqlock.

---

## Building from Source

Requires MSVC 14.0 (VS 2015) x64 `cl.exe` and Windows 10 SDK (`10.0.22621.0`). Compiles both Post-Top Gun version-safe DLLs (`/DAC7_ENABLE_PORTABLE /O2 /MT /W4 /WX`, zero warnings, static CRT, imports **only `KERNEL32.dll`**; `VrHmcs_uevr.dll` is version-agnostic), stages `dist\VrHmcs\` and `dist\UEVR\plugins\`, and runs the offline test suite (`tests\test_core.cpp`):

```bat
build.bat
```

Developers can optionally pass a path to their own locally dumped November 2022 `Ace7Game.exe` memory image (`build.bat <path>`) to run offline PE identity, prologue, and forced portable-parity checks.

### Exports (`src/VrHmcs.def`)
- `luaopen_VrHmcs(void*)` / `lua_VrHmcs_Reload(void*)` / `lua_VrHmcs_Status(void*)` — ABI-neutral Lua entry points.
- `VrHmcs_Init()` / `VrHmcs_Shutdown()` / `VrHmcs_Reload()` / `VrHmcs_GetStatus()` — native C exports.

---

## AI Usage & Collaboration

Developed collaboratively by **Fawwaz Shahrom (`sincerity21` / `sincerity2103`)** with **Antigravity (Google DeepMind)** (reverse-engineering analysis, native C++ detour & UEVR plugin implementation, thin UE4SS Lua shim, offline test suite, and documentation), with all VR testing and in-headset verification performed by **vincent1370**.

## Credits & Acknowledgments
- **sincerity21 / sincerity2103 (Fawwaz Shahrom)** — Author / Maintainer.
- **vincent1370** — All VR testing and in-headset verification.
- **Antigravity (Google DeepMind)** — AI collaborator.
- **praydog & Contributors** — [UEVR](https://github.com/praydog/UEVR) Unreal Engine VR injector and plugin API.
- **kosnag, glgen & Rythus** (uploaded by **kosnagspb**) — [Unreal Engine 4 Scripting System (UE4SS)](https://www.nexusmods.com/acecombat7skiesunknown/mods/2474) for Ace Combat 7.
- **kosnag** (uploaded by **kosnagspb**) — [UEVR Compatibility Mod (VR patch)](https://www.nexusmods.com/acecombat7skiesunknown/mods/2387).
- **RE-UE4SS Contributors** — Upstream [RE-UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) scripting framework.

## Disclaimer & License

This is an unofficial, fan-made community mod containing **no game assets, executables, memory dumps, or decryption keys**. *Ace Combat 7: Skies Unknown* is a trademark of Bandai Namco Entertainment Inc. / Project Aces.

Licensed under the [MIT + No Capture License (MITNC-1.1)](LICENSE) (`LicenseRef-MITNC-1.1`, [the-shop/mitnc](https://github.com/the-shop/mitnc)).

*Third-party exception:* `include/uevr/API.h` (`Copyright (c) 2023 praydog`) remains licensed separately under its original MIT License.
