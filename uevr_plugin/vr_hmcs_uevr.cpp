// VrHmcs_uevr — Minimal UEVR C plugin publishing the post-stereo HMD world pose
// into Local\VrHmcsPose_v1 using a lock-free even/odd seqlock.
//
// Written for MSVC 14.0 (VS 2015) /std:c++14 /MT /W4 /WX, KERNEL32.dll-only imports.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>

#include "uevr/API.h"
#include "shared_pose.h"

namespace {

static vrshare::Mapping            g_Map;
static const UEVR_PluginFunctions* g_PluginFns       = nullptr;
static volatile LONG               g_Frame           = 0;
static volatile LONG               g_LastView1Frame  = -1;
static volatile LONG               g_LastStereoTick  = 0;
static volatile LONG               g_SeenStereo      = 0;
static volatile LONG               g_LoggedFirst     = 0;
static volatile LONG               g_LoggedViewMask  = 0;
static volatile LONG               g_LoggedDouble    = 0;

static void LogInfo(const char* fmt, ...) {
    if (!g_PluginFns || !g_PluginFns->log_info) {
        return;
    }
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_PluginFns->log_info("%s", buf);
}

static void OnPreEngineTick(UEVR_UGameEngineHandle /*engine*/, float /*deltaSeconds*/) {
    ::InterlockedIncrement(&g_Frame);
}

static void OnPostCalculateStereoViewOffset(
    UEVR_StereoRenderingDeviceHandle /*device*/,
    int viewIndex,
    float worldToMeters,
    UEVR_Vector3f* position,
    UEVR_Rotatorf* rotation,
    bool isDouble)
{
    if (!g_Map.view || !position || !rotation) {
        return;
    }
    if (isDouble) {
        if (::InterlockedCompareExchange(&g_LoggedDouble, 1, 0) == 0) {
            LogInfo("[VrHmcs] Ignoring unexpected is_double=true stereo view callback.");
        }
        return;
    }

    const LONG  frame = g_Frame;
    const DWORD now   = ::GetTickCount();

    // View selection policy:
    //   view_index == 1 (eSSP_LEFT_EYE):  Always publish (primary stereo eye).
    //   view_index == 2 (eSSP_RIGHT_EYE): Publish only if view_index 1 did not already
    //                                     publish this frame (supports AFR cleanly).
    //   view_index == 0 (eSSP_FULL):      Fallback only if no stereo eye seen for >100 ms.
    //   Any other view_index:             Ignore (scene capture / cubemap / auxiliary).
    bool accept = false;
    if (viewIndex == 1) {
        accept = true;
        ::InterlockedExchange(&g_LastView1Frame, frame);
        ::InterlockedExchange(&g_LastStereoTick, static_cast<LONG>(now));
        ::InterlockedExchange(&g_SeenStereo, 1);
    } else if (viewIndex == 2) {
        if (g_LastView1Frame != frame) {
            accept = true;
        }
        ::InterlockedExchange(&g_LastStereoTick, static_cast<LONG>(now));
        ::InterlockedExchange(&g_SeenStereo, 1);
    } else if (viewIndex == 0) {
        const LONG seen = g_SeenStereo;
        const DWORD lastStereo = static_cast<DWORD>(g_LastStereoTick);
        if (seen == 0 || (now - lastStereo) > 100u) {
            accept = true;
        }
    }

    if (!accept) {
        return;
    }

    vrshare::WritePoseSeqlock(
        g_Map.view,
        vrshare::Status_StereoAbs,
        static_cast<std::int32_t>(frame),
        static_cast<std::int32_t>(viewIndex),
        position->x, position->y, position->z,
        rotation->pitch, rotation->yaw, rotation->roll,
        vrshare::kMagic);

    if (::InterlockedCompareExchange(&g_LoggedFirst, 1, 0) == 0) {
        LogInfo(
            "[VrHmcs] First stereo pose published: view=%d w2m=%.2f rot=(%.1f, %.1f, %.1f) pos=(%.1f, %.1f, %.1f)",
            viewIndex,
            static_cast<double>(worldToMeters),
            static_cast<double>(rotation->pitch),
            static_cast<double>(rotation->yaw),
            static_cast<double>(rotation->roll),
            static_cast<double>(position->x),
            static_cast<double>(position->y),
            static_cast<double>(position->z));
    }

    if (viewIndex >= 0 && viewIndex < 8) {
        const LONG bit = (1L << viewIndex);
        if ((g_LoggedViewMask & bit) == 0) {
            const LONG prev = ::InterlockedOr(&g_LoggedViewMask, bit);
            if ((prev & bit) == 0) {
                LogInfo("[VrHmcs] Accepted view_index=%d (w2m=%.2f).", viewIndex, static_cast<double>(worldToMeters));
            }
        }
    }
}

} // namespace

extern "C" {

// Require UEVR API 2.0.0 minimum so this loads on both UEVR 1.04/1.05 and nightlies.
__declspec(dllexport) void uevr_plugin_required_version(UEVR_PluginVersion* version) {
    if (!version) {
        return;
    }
    version->major = UEVR_PLUGIN_VERSION_MAJOR;
    version->minor = 0;
    version->patch = 0;
}

__declspec(dllexport) bool uevr_plugin_initialize(const UEVR_PluginInitializeParam* param) {
    if (!param || !param->sdk || !param->sdk->callbacks) {
        return false;
    }
    g_PluginFns = param->functions;

    if (!g_Map.CreateWriter(vrshare::kMapName, vrshare::kMagic)) {
        LogInfo("[VrHmcs] ERROR: Failed to create Local\\VrHmcsPose_v1 shared memory.");
        return false;
    }

    const UEVR_SDKCallbacks* cb = param->sdk->callbacks;
    if (!cb->on_pre_engine_tick || !cb->on_post_calculate_stereo_view_offset) {
        LogInfo("[VrHmcs] ERROR: Required UEVR SDK callbacks are missing.");
        g_Map.Close();
        return false;
    }

    cb->on_pre_engine_tick(&OnPreEngineTick);
    cb->on_post_calculate_stereo_view_offset(&OnPostCalculateStereoViewOffset);

    LogInfo("[VrHmcs] UEVR plugin v0.1.0 initialized (publishing Local\\VrHmcsPose_v1).");
    return true;
}

} // extern "C"

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        ::DisableThreadLibraryCalls(hinstDLL);
    } else if (fdwReason == DLL_PROCESS_DETACH && lpvReserved == nullptr) {
        g_Map.Close();
    }
    return TRUE;
}
