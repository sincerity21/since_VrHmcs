#pragma once

// VrHmcs — Minimal INI parser & runtime configuration.
// Zero external dependencies (CreateFileW / ReadFile only -> KERNEL32.dll).
// Written for MSVC 14.0 (VS 2015) /std:c++14.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "hobs_state.h"
#include "whitelist.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace cfg {

enum class HudCircleMode : std::uint8_t {
    Hmd  = 0, // Project & orient 3D circle to HMD basis (recommended for UI_FollowView=true)
    Nose = 1, // Keep vanilla aircraft-nose/flat-camera circle while HMD guides lock + missile
};

struct Config {
    bool           enabled           = true;
    wl::Whitelist  whitelist;
    hobs::HobsMode hobsLaunchAssist  = hobs::HobsMode::Auto;
    float          hobsMaxAngleDeg   = 120.0f;
    HudCircleMode  hudCircleMode     = HudCircleMode::Hmd;
    bool           drawLockonReticle = false;
    std::uint32_t  maxPoseAgeMs      = 250u;
    bool           verboseLogging    = true;
    bool           hasOutdatedIni    = false;
    std::string    outdatedDetail;

    Config() {
        whitelist.Parse("SAAM, QAAM");
    }
};

inline void RecordOutdated(Config& c, const char* note) {
    c.hasOutdatedIni = true;
    if (c.outdatedDetail.find(note) != std::string::npos) {
        return;
    }
    if (!c.outdatedDetail.empty()) {
        c.outdatedDetail += ", ";
    }
    c.outdatedDetail += note;
}

inline const char* HudCircleModeName(HudCircleMode mode) {
    return (mode == HudCircleMode::Nose) ? "nose" : "hmd";
}

inline std::string TrimAscii(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a])) != 0) {
        ++a;
    }
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) {
        --b;
    }
    return s.substr(a, b - a);
}

inline std::string ToLowerAscii(const std::string& s) {
    std::string out = s;
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    }
    return out;
}

inline bool ParseBoolValue(const std::string& raw, bool fallback) {
    const std::string v = ToLowerAscii(TrimAscii(raw));
    if (v == "1" || v == "true" || v == "yes" || v == "on") {
        return true;
    }
    if (v == "0" || v == "false" || v == "no" || v == "off") {
        return false;
    }
    return fallback;
}

inline Config ParseIniText(const std::string& text) {
    Config c;
    std::string section;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = text.substr(pos, end - pos);
        pos = (end < text.size()) ? (end + 1) : text.size();

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        // Strip UTF-8 BOM on first line if present.
        if (line.size() >= 3
            && static_cast<unsigned char>(line[0]) == 0xEF
            && static_cast<unsigned char>(line[1]) == 0xBB
            && static_cast<unsigned char>(line[2]) == 0xBF)
        {
            line.erase(0, 3);
        }

        // Strip inline comments starting with ';' or '#'.
        const std::size_t semi = line.find(';');
        const std::size_t hash = line.find('#');
        std::size_t cut = std::string::npos;
        if (semi != std::string::npos && hash != std::string::npos) {
            cut = (semi < hash) ? semi : hash;
        } else if (semi != std::string::npos) {
            cut = semi;
        } else if (hash != std::string::npos) {
            cut = hash;
        }
        if (cut != std::string::npos) {
            line.erase(cut);
        }

        line = TrimAscii(line);
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            section = ToLowerAscii(TrimAscii(line.substr(1, line.size() - 2)));
            if (section == "vrhmcs") {
                RecordOutdated(c, "[VrHmcs] (renamed to [General])");
            }
            continue;
        }

        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }

        const std::string key = ToLowerAscii(TrimAscii(line.substr(0, eq)));
        const std::string val = TrimAscii(line.substr(eq + 1));

        if (!section.empty() && section != "general") {
            if (section == "vrhmcs" && key == "verboselogging") {
                RecordOutdated(c, "VerboseLogging (renamed to VerboseLog)");
            }
            continue;
        }

        if (key == "enabled") {
            c.enabled = ParseBoolValue(val, c.enabled);
        } else if (key == "whitelist") {
            c.whitelist.Parse(val);
        } else if (key == "hobslaunchassist") {
            const std::string lv = ToLowerAscii(val);
            if (lv == "off" || lv == "0" || lv == "false" || lv == "none" || lv == "vanilla") {
                c.hobsLaunchAssist = hobs::HobsMode::Off;
            } else if (lv == "always" || lv == "full" || lv == "on") {
                c.hobsLaunchAssist = hobs::HobsMode::Always;
            } else if (lv == "auto" || lv == "1" || lv == "launch") {
                c.hobsLaunchAssist = hobs::HobsMode::Auto;
            }
        } else if (key == "hobsmaxangledeg") {
            char* endPtr = nullptr;
            const double parsed = std::strtod(val.c_str(), &endPtr);
            if (endPtr && endPtr != val.c_str()) {
                c.hobsMaxAngleDeg = pose::Clamp(static_cast<float>(parsed), 15.0f, 179.0f);
            }
        } else if (key == "hudcirclemode") {
            const std::string lv = ToLowerAscii(val);
            if (lv == "nose" || lv == "vanilla" || lv == "aircraft") {
                c.hudCircleMode = HudCircleMode::Nose;
            } else if (lv == "hmd" || lv == "head" || lv == "vr") {
                c.hudCircleMode = HudCircleMode::Hmd;
            }
        } else if (key == "drawlockonreticle") {
            c.drawLockonReticle = ParseBoolValue(val, c.drawLockonReticle);
        } else if (key == "maxposeagems") {
            char* endPtr = nullptr;
            const unsigned long parsed = std::strtoul(val.c_str(), &endPtr, 10);
            if (endPtr && endPtr != val.c_str()) {
                if (parsed < 20ul) {
                    c.maxPoseAgeMs = 20u;
                } else if (parsed > 5000ul) {
                    c.maxPoseAgeMs = 5000u;
                } else {
                    c.maxPoseAgeMs = static_cast<std::uint32_t>(parsed);
                }
            }
        } else if (key == "verboselog") {
            c.verboseLogging = ParseBoolValue(val, c.verboseLogging);
        } else if (key == "verboselogging") {
            RecordOutdated(c, "VerboseLogging (renamed to VerboseLog)");
        }
    }
    return c;
}

inline bool LoadIniFile(const std::wstring& path, Config& outConfig) {
    HANDLE h = ::CreateFileW(
        path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER sz;
    sz.QuadPart = 0;
    if (!::GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 65536) {
        ::CloseHandle(h);
        return false;
    }

    std::string buf(static_cast<std::size_t>(sz.QuadPart), '\0');
    DWORD bytesRead = 0;
    BOOL ok = TRUE;
    if (!buf.empty()) {
        ok = ::ReadFile(h, &buf[0], static_cast<DWORD>(buf.size()), &bytesRead, nullptr);
        if (ok) {
            buf.resize(bytesRead);
        }
    }
    ::CloseHandle(h);
    if (!ok) {
        return false;
    }

    outConfig = ParseIniText(buf);
    return true;
}

} // namespace cfg
