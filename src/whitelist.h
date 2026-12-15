#pragma once

// VrHmcs — Whitelist parser and matcher for stock & custom add-on AC7 weapons.
// Supports stock weapon names, group presets (ALL_AAM, ALL_AGM, ALL_SPW, ALL_LOCKON),
// '-' exclusions, raw numeric EWeaponIDs (0..253), and custom add-on WeaponStringIDs.
//
// Zero Windows dependencies; written for MSVC 14.0 (VS 2015) /std:c++14.

#include "ac7_offsets.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace wl {

struct WeaponQuery {
    std::uint8_t weaponId;       // AWeaponBase::WeaponID (+0x3B0)
    const char*  weaponName;     // ASCII HUD/string name (e.g. "SAAM", "QAAM", "LSWM"), may be nullptr/""
    float        lockonAngleDeg; // AWeaponBase::LockonAngle (+0x478)
    std::uint8_t assistType;     // UTargetSelectionComponent::SelectionAssistType (+0x59C)
    std::uint8_t homingType;     // AMissile::HomingType (+0x7B0), 0xFF if not a missile
    bool         isSpwSlot;      // true if SPW slot, false if main MSL slot
};

inline WeaponQuery MakeQuery(
    std::uint8_t weaponId,
    const char* weaponName,
    float lockonAngleDeg,
    std::uint8_t assistType,
    std::uint8_t homingType,
    bool isSpwSlot)
{
    WeaponQuery q;
    q.weaponId       = weaponId;
    q.weaponName     = weaponName ? weaponName : "";
    q.lockonAngleDeg = lockonAngleDeg;
    q.assistType     = assistType;
    q.homingType     = homingType;
    q.isSpwSlot      = isSpwSlot;
    return q;
}

inline std::string ToUpperTrimmed(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a])) != 0) {
        ++a;
    }
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) {
        --b;
    }
    std::string out = s.substr(a, b - a);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[i])));
    }
    return out;
}

inline bool EqualIgnoreCase(const char* a, const std::string& upperB) {
    if (!a || upperB.empty()) {
        return false;
    }
    std::size_t i = 0;
    for (; a[i] != '\0' && i < upperB.size(); ++i) {
        const char ca = static_cast<char>(std::toupper(static_cast<unsigned char>(a[i])));
        if (ca != upperB[i]) {
            return false;
        }
    }
    return (a[i] == '\0' && i == upperB.size());
}

inline bool IsKnownNonLockonWeaponID(std::uint8_t wid) {
    switch (wid) {
    case ac7::kWeaponID_Mg:
    case ac7::kWeaponID_Eml:
    case ac7::kWeaponID_Grkt:
    case ac7::kWeaponID_Mgp:
    case ac7::kWeaponID_Rkt:
    case ac7::kWeaponID_Plsl:
    case ac7::kWeaponID_Sffs:
    case ac7::kWeaponID_Tls:
    case ac7::kWeaponID_Ugb:
    case ac7::kWeaponID_Faeb:
    case ac7::kWeaponID_Ecm:
    case ac7::kWeaponID_Pgun:
    case ac7::kWeaponID_DropTank:
        return true;
    default:
        return false;
    }
}

inline bool IsStockAamID(std::uint8_t wid) {
    switch (wid) {
    case ac7::kWeaponID_4Aam:
    case ac7::kWeaponID_6Aam:
    case ac7::kWeaponID_8Aam:
    case ac7::kWeaponID_Hcaa:
    case ac7::kWeaponID_Hpaa:
    case ac7::kWeaponID_Hvaa:
    case ac7::kWeaponID_Laam:
    case ac7::kWeaponID_Qaam:
    case ac7::kWeaponID_Saam:
    case ac7::kWeaponID_Sasm:
    case ac7::kWeaponID_Uav:
    case ac7::kWeaponID_Mpbm:
    case ac7::kWeaponID_Admm:
        return true;
    default:
        return false;
    }
}

inline bool IsStockAgmID(std::uint8_t wid) {
    switch (wid) {
    case ac7::kWeaponID_4Agm:
    case ac7::kWeaponID_8Agm:
    case ac7::kWeaponID_Gpb:
    case ac7::kWeaponID_Lacm:
    case ac7::kWeaponID_Lagm:
    case ac7::kWeaponID_Lasm:
    case ac7::kWeaponID_Sod:
    case ac7::kWeaponID_Xsdb:
    case ac7::kWeaponID_Mstm:
        return true;
    default:
        return false;
    }
}

inline bool IsCustomLockonSpw(const WeaponQuery& q) {
    if (IsKnownNonLockonWeaponID(q.weaponId)) {
        return false;
    }
    if (q.weaponId == ac7::kWeaponID_Msl || q.weaponId == ac7::kWeaponID_Tgtp) {
        return false;
    }
    if (q.lockonAngleDeg > 0.1f
        || q.assistType == ac7::kSelectionAssist_SemiActive
        || q.homingType == ac7::kHomingType_SemiActive)
    {
        return true;
    }
    return false;
}

inline const char* StockWeaponName(std::uint8_t wid) {
    switch (wid) {
    case ac7::kWeaponID_Mg:       return "GUN";
    case ac7::kWeaponID_Msl:      return "MSL";
    case ac7::kWeaponID_4Aam:     return "4AAM";
    case ac7::kWeaponID_4Agm:     return "4AGM";
    case ac7::kWeaponID_6Aam:     return "6AAM";
    case ac7::kWeaponID_8Aam:     return "8AAM";
    case ac7::kWeaponID_8Agm:     return "8AGM";
    case ac7::kWeaponID_Eml:      return "EML";
    case ac7::kWeaponID_Gpb:      return "GPB";
    case ac7::kWeaponID_Grkt:     return "GRKT";
    case ac7::kWeaponID_Hcaa:     return "HCAA";
    case ac7::kWeaponID_Hpaa:     return "HPAA";
    case ac7::kWeaponID_Hvaa:     return "HVAA";
    case ac7::kWeaponID_Laam:     return "LAAM";
    case ac7::kWeaponID_Lacm:     return "LACM";
    case ac7::kWeaponID_Lagm:     return "LAGM";
    case ac7::kWeaponID_Lasm:     return "LASM";
    case ac7::kWeaponID_Mgp:      return "MGP";
    case ac7::kWeaponID_Qaam:     return "QAAM";
    case ac7::kWeaponID_Rkt:      return "RKT";
    case ac7::kWeaponID_Saam:     return "SAAM";
    case ac7::kWeaponID_Sasm:     return "SASM";
    case ac7::kWeaponID_Plsl:     return "PLSL";
    case ac7::kWeaponID_Sffs:     return "SFFS";
    case ac7::kWeaponID_Sod:      return "SOD";
    case ac7::kWeaponID_Tls:      return "TLS";
    case ac7::kWeaponID_Uav:      return "UAV";
    case ac7::kWeaponID_Ugb:      return "UGB";
    case ac7::kWeaponID_Xsdb:     return "XSDB";
    case ac7::kWeaponID_Faeb:     return "FAEB";
    case ac7::kWeaponID_Mpbm:     return "MPBM";
    case ac7::kWeaponID_Ecm:      return "IEWS";
    case ac7::kWeaponID_Pgun:     return "PGUN";
    case ac7::kWeaponID_Mstm:     return "MSTM";
    case ac7::kWeaponID_Admm:     return "ADMM";
    case ac7::kWeaponID_Tgtp:     return "TGTP";
    case ac7::kWeaponID_DropTank: return "DPTK";
    default:                      return "CUSTOM";
    }
}

inline bool TryResolveStockName(const std::string& upper, std::uint8_t& outWid) {
    struct Entry {
        const char*  name;
        std::uint8_t wid;
    };
    static const Entry kTable[] = {
        { "MSL",          ac7::kWeaponID_Msl  },
        { "STDM",         ac7::kWeaponID_Msl  },
        { "STANDARD",     ac7::kWeaponID_Msl  },
        { "MISSILE",      ac7::kWeaponID_Msl  },
        { "4AAM",         ac7::kWeaponID_4Aam },
        { "4AGM",         ac7::kWeaponID_4Agm },
        { "6AAM",         ac7::kWeaponID_6Aam },
        { "8AAM",         ac7::kWeaponID_8Aam },
        { "8AGM",         ac7::kWeaponID_8Agm },
        { "GPB",          ac7::kWeaponID_Gpb  },
        { "HCAA",         ac7::kWeaponID_Hcaa },
        { "HPAA",         ac7::kWeaponID_Hpaa },
        { "HVAA",         ac7::kWeaponID_Hvaa },
        { "LAAM",         ac7::kWeaponID_Laam },
        { "LACM",         ac7::kWeaponID_Lacm },
        { "LAGM",         ac7::kWeaponID_Lagm },
        { "LASM",         ac7::kWeaponID_Lasm },
        { "QAAM",         ac7::kWeaponID_Qaam },
        { "SAAM",         ac7::kWeaponID_Saam },
        { "SASM",         ac7::kWeaponID_Sasm },
        { "SOD",          ac7::kWeaponID_Sod  },
        { "UAV",          ac7::kWeaponID_Uav  },
        { "XSDB",         ac7::kWeaponID_Xsdb },
        { "SDBM",         ac7::kWeaponID_Xsdb },
        { "MPBM",         ac7::kWeaponID_Mpbm },
        { "MSTM",         ac7::kWeaponID_Mstm },
        { "ADMM",         ac7::kWeaponID_Admm },
        { "TGTP",         ac7::kWeaponID_Tgtp },
        { "TARGETINGPOD", ac7::kWeaponID_Tgtp },
    };
    for (std::size_t i = 0; i < sizeof(kTable) / sizeof(kTable[0]); ++i) {
        if (upper == kTable[i].name) {
            outWid = kTable[i].wid;
            return true;
        }
    }
    return false;
}

inline bool TryParseNumericWeaponID(const std::string& upper, std::uint8_t& outWid) {
    if (upper.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < upper.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(upper[i])) == 0) {
            return false;
        }
    }
    char* endPtr = nullptr;
    const unsigned long val = std::strtoul(upper.c_str(), &endPtr, 10);
    if (!endPtr || *endPtr != '\0' || val > 253ul) {
        return false;
    }
    outWid = static_cast<std::uint8_t>(val);
    return true;
}

enum class RuleKind : std::uint8_t {
    WeaponId        = 0,
    CustomName      = 1,
    PresetAllAam    = 2,
    PresetAllAgm    = 3,
    PresetAllSpw    = 4,
    PresetAllLockon = 5,
};

struct Rule {
    RuleKind     kind;
    bool         exclude;
    std::uint8_t weaponId;
    std::string  customName;
};

class Whitelist {
public:
    void Clear() {
        m_Rules.clear();
        m_RawText.clear();
    }

    void Parse(const std::string& csv) {
        m_Rules.clear();
        m_RawText = csv;

        std::size_t pos = 0;
        while (pos < csv.size()) {
            std::size_t end = csv.find_first_of(",;", pos);
            if (end == std::string::npos) {
                end = csv.size();
            }
            std::string tok = ToUpperTrimmed(csv.substr(pos, end - pos));
            pos = (end < csv.size()) ? (end + 1) : csv.size();

            if (tok.empty()) {
                continue;
            }

            bool exclude = false;
            if (tok[0] == '-' || tok[0] == '!') {
                exclude = true;
                tok = ToUpperTrimmed(tok.substr(1));
                if (tok.empty()) {
                    continue;
                }
            }

            Rule r;
            r.exclude  = exclude;
            r.weaponId = 0;

            std::uint8_t wid = 0;
            if (tok == "ALL_AAM" || tok == "AAM") {
                r.kind = RuleKind::PresetAllAam;
            } else if (tok == "ALL_AGM" || tok == "AGM") {
                r.kind = RuleKind::PresetAllAgm;
            } else if (tok == "ALL_SPW" || tok == "SPW") {
                r.kind = RuleKind::PresetAllSpw;
            } else if (tok == "ALL_LOCKON" || tok == "ALL" || tok == "ALL_WEAPONS") {
                r.kind = RuleKind::PresetAllLockon;
            } else if (TryResolveStockName(tok, wid)) {
                r.kind     = RuleKind::WeaponId;
                r.weaponId = wid;
            } else if (TryParseNumericWeaponID(tok, wid)) {
                r.kind     = RuleKind::WeaponId;
                r.weaponId = wid;
            } else {
                r.kind       = RuleKind::CustomName;
                r.customName = tok;
            }

            m_Rules.push_back(r);
        }
    }

    bool Matches(const WeaponQuery& q) const {
        bool matched = false;
        for (std::size_t i = 0; i < m_Rules.size(); ++i) {
            const Rule& r = m_Rules[i];
            bool hit = false;
            switch (r.kind) {
            case RuleKind::WeaponId:
                hit = (q.weaponId == r.weaponId);
                break;
            case RuleKind::CustomName:
                hit = EqualIgnoreCase(q.weaponName, r.customName);
                break;
            case RuleKind::PresetAllAam:
                hit = IsStockAamID(q.weaponId);
                break;
            case RuleKind::PresetAllAgm:
                hit = IsStockAgmID(q.weaponId);
                break;
            case RuleKind::PresetAllSpw:
                hit = IsStockAamID(q.weaponId)
                   || IsStockAgmID(q.weaponId)
                   || IsCustomLockonSpw(q);
                break;
            case RuleKind::PresetAllLockon:
                hit = (q.weaponId == ac7::kWeaponID_Msl)
                   || IsStockAamID(q.weaponId)
                   || IsStockAgmID(q.weaponId)
                   || IsCustomLockonSpw(q);
                break;
            }
            if (hit) {
                matched = !r.exclude;
            }
        }
        return matched;
    }

    std::size_t RuleCount() const { return m_Rules.size(); }

    std::string FormatSummary() const {
        if (m_Rules.empty()) {
            return "(empty)";
        }
        std::string out;
        for (std::size_t i = 0; i < m_Rules.size(); ++i) {
            if (i > 0) {
                out += ", ";
            }
            const Rule& r = m_Rules[i];
            if (r.exclude) {
                out += '-';
            }
            switch (r.kind) {
            case RuleKind::WeaponId: {
                const char* stock = StockWeaponName(r.weaponId);
                if (std::strcmp(stock, "CUSTOM") != 0) {
                    out += stock;
                } else {
                    char num[16];
                    std::snprintf(num, sizeof(num), "%u", static_cast<unsigned>(r.weaponId));
                    out += num;
                }
                break;
            }
            case RuleKind::CustomName:
                out += r.customName;
                break;
            case RuleKind::PresetAllAam:
                out += "ALL_AAM";
                break;
            case RuleKind::PresetAllAgm:
                out += "ALL_AGM";
                break;
            case RuleKind::PresetAllSpw:
                out += "ALL_SPW";
                break;
            case RuleKind::PresetAllLockon:
                out += "ALL_LOCKON";
                break;
            }
        }
        return out;
    }

private:
    std::vector<Rule> m_Rules;
    std::string       m_RawText;
};

} // namespace wl
