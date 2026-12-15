# VrHmcs — VR Helmet-Mounted Cueing System (HMCS) for Ace Combat 7

**VrHmcs** brings F-35 / JHMCS helmet-tracked off-boresight targeting and guidance to **Ace Combat 7: Skies Unknown** in VR (UEVR), controlled by a customizable weapon whitelist in `VrHmcs.ini`.

Look at any air or ground target in VR to lock on off-boresight with single-lock missiles (`QAAM`, `MSL`, `LAAM`, `LASM`, etc.), multi-lock salvo weapons (`4AAM`, `6AAM`, `8AAM`, `4AGM`, `8AGM`, `ADMM`), semi-active weapons (`SAAM`, `TGTP`), and custom add-on lock-on SPWs.

## Features
- **Whitelist-driven:** Choose individual weapons (`SAAM, QAAM`), group presets (`ALL_AAM`, `ALL_AGM`, `ALL_SPW`, `ALL_LOCKON`), exclusions (`ALL_SPW, -LAAM`), raw `EWeaponID`s, or custom add-on SPW short names (`LSWM`, `HPM`, etc.).
- **High Off-Boresight (HOBS) Launch Assist (`HobsLaunchAssist=auto`):** Prevents fire-and-forget missiles launched off-boresight from immediately dropping lock off the wing rail, then automatically restores AC7's strict vanilla missile seeker cone once the missile turns onto the target. Never affects AI missiles.
- **Full SAAM / TGTP Mid-Flight HMD Guidance:** Keeps semi-active guidance locked to your gaze even if you switch back to `MSL` mid-flight.
- **UEVR `UI_FollowView=true` 3D HUD Reticle:** Projects and orients the 3D SAAM/TGTP circle cleanly to your HMD view basis, plus an optional `DrawLockonReticle=1` HMCS seeker ring for non-SAAM whitelisted lock-on weapons (turns red on lock).
- **Live Hot-Reload:** Edit `VrHmcs.ini` mid-mission and run `vrhmcs_reload` in the UE4SS console (or `vrhmcs_status` to dump telemetry to `VrHmcs.log`).
- **Safe Desktop Fallback:** If UEVR is not injected, the game runs 100% vanilla.
- **Backwards-Compatible Pose Channel:** Reads `Local\VrHmcsPose_v1` from `VrHmcs_uevr.dll`, with automatic fallback to `Local\VrHmdSaamPose_v1`.

## Requirements
- **Ace Combat 7: Skies Unknown** (Steam November 2022 build)
- **UE4SS** (x64)
- **UEVR** (1.04 / 1.05 / nightly)

## Installation
1. Copy the `VrHmcs` folder into:
   `<ACE COMBAT 7>\ue4ss\Mods\VrHmcs\`
2. Copy `VrHmcs_uevr.dll` into your UEVR game profile plugins folder:
   `%APPDATA%\UnrealVRMod\Ace7Game-Win64-Shipping\plugins\VrHmcs_uevr.dll`
   *(Remove `VrHmdSaam` from `ue4ss\Mods\` if upgrading from `VrHmdSaam` so hooks do not overlap.)*
3. Edit `ue4ss\Mods\VrHmcs\VrHmcs.ini` to customize your weapon whitelist and options.

## Configuration (`VrHmcs.ini`)
| Key | Default | Description |
| :--- | :--- | :--- |
| `Enabled` | `1` | Master on/off switch (`1` or `0`). |
| `Whitelist` | `SAAM, QAAM` | Comma-separated weapon names, presets (`ALL_AAM`, `ALL_AGM`, `ALL_SPW`, `ALL_LOCKON`), `-` exclusions, numeric IDs, or custom add-on SPW names. |
| `HobsLaunchAssist` | `auto` | `auto` (boost off-boresight launch, restore vanilla cone once captured), `always` (full-flight wide cone), or `off` (strict vanilla `MaxHomingAngle`). |
| `HobsMaxAngleDeg` | `120` | Maximum effective seeker angle (degrees, `15..179`) used by HOBS launch assist. |
| `HudCircleMode` | `hmd` | `hmd` (orient 3D reticle to HMD basis for `UI_FollowView=true`) or `nose` (vanilla nose circle). |
| `DrawLockonReticle` | `0` | `0` (clean vanilla HUD) or `1` (draw a 3D HMCS seeker ring for non-SAAM whitelisted lock-on weapons). |
| `MaxPoseAgeMs` | `250` | Maximum HMD pose age (ms) before falling back to vanilla nose tracking. |
| `VerboseLogging` | `1` | Writes lock-on, SAAM guidance, HUD, and HOBS launch diagnostics to `VrHmcs.log`. |

## License
MIT License — see `LICENSE`.
