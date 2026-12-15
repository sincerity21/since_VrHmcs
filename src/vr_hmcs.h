#pragma once

// VrHmcs — Public native controller interface (called from dllmain.cpp / Lua bridge).

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace vrhmcs {

static const char* const kModName    = "VrHmcs";
static const char* const kModVersion = "0.1.0";
static const char* const kModAuthor  = "sincerity2103";

void SetSelfModule(HMODULE module);
int  Initialize();
void Shutdown();
int  ReloadConfig();
int  FormatStatus(char* buffer, int bufferSize);
void LogStatus();

} // namespace vrhmcs
