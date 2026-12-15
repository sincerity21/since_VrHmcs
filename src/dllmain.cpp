// VrHmcs — DLL entry point and exported C / Lua loader entrypoints.
//
// Zero UE4SS / Lua DLL ABI coupling: Lua scripts invoke `package.loadlib` on
// `luaopen_VrHmcs`, `lua_VrHmcs_Reload`, and `lua_VrHmcs_Status`
// without dereferencing lua_State*, returning 0 stack values.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "vr_hmcs.h"

extern "C" {

int __cdecl VrHmcs_Init() {
    return vrhmcs::Initialize();
}

void __cdecl VrHmcs_Shutdown() {
    vrhmcs::Shutdown();
}

int __cdecl VrHmcs_Reload() {
    return vrhmcs::ReloadConfig();
}

int __cdecl VrHmcs_GetStatus(char* buffer, int bufferSize) {
    return vrhmcs::FormatStatus(buffer, bufferSize);
}

int __cdecl luaopen_VrHmcs(void* /*luaState*/) {
    vrhmcs::Initialize();
    return 0;
}

int __cdecl lua_VrHmcs_Reload(void* /*luaState*/) {
    vrhmcs::ReloadConfig();
    return 0;
}

int __cdecl lua_VrHmcs_Status(void* /*luaState*/) {
    vrhmcs::LogStatus();
    return 0;
}

} // extern "C"

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        vrhmcs::SetSelfModule(hinstDLL);
        ::DisableThreadLibraryCalls(hinstDLL);
    } else if (fdwReason == DLL_PROCESS_DETACH && lpvReserved == nullptr) {
        vrhmcs::Shutdown();
    }
    return TRUE;
}
