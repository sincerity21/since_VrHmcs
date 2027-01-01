#pragma once

// ac7-portable-core: Minimal UE 4.18.3 Reflection Runtime (GNames, GUObjectArray, GEngine,
// UClass / UStruct / UProperty::Offset_Internal / CDO VTable discovery).
// Pure C++14 (MSVC 14.0 /MT /W4 /WX), KERNEL32.dll-only.

#include "aob_scan.h"
#include "pe_sections.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ac7p {

// Constant UE 4.18.3 CoreUObject ABI offsets (invariant across all AC7 builds).
namespace ue418 {
    static constexpr std::size_t kUObject_VTable          = 0x00u;
    static constexpr std::size_t kUObject_Flags           = 0x08u;
    static constexpr std::size_t kUObject_InternalIndex   = 0x0Cu;
    static constexpr std::size_t kUObject_ClassPrivate    = 0x10u;
    static constexpr std::size_t kUObject_NamePrivate     = 0x18u;
    static constexpr std::size_t kUObject_OuterPrivate    = 0x20u;

    static constexpr std::size_t kUField_Next             = 0x28u;
    static constexpr std::size_t kUStruct_SuperStruct     = 0x30u;
    static constexpr std::size_t kUStruct_Children        = 0x38u;
    static constexpr std::size_t kUStruct_PropertiesSize  = 0x40u;
    static constexpr std::size_t kUClass_DefaultObject    = 0x110u; // UClass::ClassDefaultObject (verified in UE 4.18)

    static constexpr std::size_t kUProperty_OffsetInternal = 0x44u; // i32 UProperty::Offset_Internal (UE 4.18)

    static constexpr std::size_t kFUObjectArray_ObjectsOff = 0x10u; // FUObjectItem*
    static constexpr std::size_t kFUObjectArray_NumOff     = 0x1Cu; // i32 NumElements
    static constexpr std::size_t kFUObjectItem_Stride      = 0x18u; // 24 bytes per item

    static constexpr std::size_t kGNames_ChunkShift       = 14u;
    static constexpr std::size_t kGNames_ChunkMask        = 0x3FFFu;
    static constexpr std::size_t kGNames_MaxChunks        = 128u;
    static constexpr std::size_t kGNames_NumElementsOff   = 0x0400u;
    static constexpr std::size_t kGNames_NumChunksOff     = 0x0404u;
    static constexpr std::size_t kFNameEntry_StringOff    = 0x0010u;

    static constexpr std::uint32_t kRF_PendingKillOrDestroy =
        0x00001000u | 0x00002000u | 0x00008000u | 0x00010000u;
} // namespace ue418

struct Ue4CoreGlobals {
    std::uint32_t gNamesRva;        // TNameEntryArray** (pointer slot)
    std::uint32_t gUObjectArrayRva; // FUObjectArray*    (inline static struct)
    std::uint32_t gEngineRva;       // UEngine**         (pointer slot)
    bool          hasGNames;
    bool          hasGUObjectArray;
    bool          hasGEngine;
};

// Bootstraps universal UE 4.18.3 global RVAs via strict single-hit AoB patterns.
// Works both offline (against mapped PE images like ac7_image.bin) and live in Ace7Game.exe.
inline Ue4CoreGlobals DiscoverUe4CoreGlobals(const PeImageInfo& img) {
    Ue4CoreGlobals out;
    std::memset(&out, 0, sizeof(out));

    // 1. GNames inside FName::GetNames:
    //    48 83 EC 28 | 48 8B 05 [disp32] | 48 85 C0 | 75 ?? | B9 08 04 00 00
    {
        const ScanResult r = ScanTextUnique(
            img, "48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 85 C0 75 ?? B9 08 04 00 00");
        if (r.IsUnique() && DecodeRipRel32(img, r.firstRva + 4u, 3u, 7u, out.gNamesRva)) {
            out.hasGNames = true;
        }
    }

    // 2. GUObjectArray inside FWeakObjectPtr::Assign:
    //    40 53 48 83 EC 20 48 8B D9 48 85 D2 74 ?? 8B 52 0C 89 11 | 48 8D 0D [disp32] | E8
    {
        const ScanResult r = ScanTextUnique(
            img, "40 53 48 83 EC 20 48 8B D9 48 85 D2 74 ?? 8B 52 0C 89 11 48 8D 0D ?? ?? ?? ?? E8");
        if (r.IsUnique() && DecodeRipRel32(img, r.firstRva + 19u, 3u, 7u, out.gUObjectArrayRva)) {
            out.hasGUObjectArray = true;
        }
    }

    // 3. GEngine inside Options_ApplyKeyboardKeyAssign:
    //    48 8B 0D [disp32] | 0F B6 F2 | 48 8B 89 20 07 00 00 | E8 ?? ?? ?? ?? | 48 8B F8 | 48 85 C0
    {
        const ScanResult r = ScanTextUnique(
            img, "48 8B 0D ?? ?? ?? ?? 0F B6 F2 48 8B 89 20 07 00 00 E8 ?? ?? ?? ?? 48 8B F8 48 85 C0");
        if (r.IsUnique() && DecodeRipRel32(img, r.firstRva, 3u, 7u, out.gEngineRva)) {
            out.hasGEngine = true;
        }
    }

    return out;
}

class Ue4Reflector {
public:
    bool Bind(const std::uint8_t* gameBase, const Ue4CoreGlobals& globals) {
        m_GameBase = gameBase;
        m_Globals  = globals;
        return m_GameBase != nullptr && m_Globals.hasGNames && m_Globals.hasGUObjectArray;
    }

    bool ReadFNameAscii(std::int32_t comparisonIndex, char* outBuf, std::size_t outCap) const {
        if (!m_GameBase || !m_Globals.hasGNames || !outBuf || outCap < 2u || comparisonIndex < 0) {
            return false;
        }
        outBuf[0] = '\0';
        const auto* gnamesSlot = reinterpret_cast<const std::uint8_t* const*>(m_GameBase + m_Globals.gNamesRva);
        if (!IsCommittedReadable(gnamesSlot, sizeof(void*))) {
            return false;
        }
        const std::uint8_t* nameArray = *gnamesSlot;
        if (!IsCommittedReadable(nameArray, ue418::kGNames_NumChunksOff + 4u)) {
            return false;
        }
        std::int32_t numElements = 0;
        std::int32_t numChunks   = 0;
        std::memcpy(&numElements, nameArray + ue418::kGNames_NumElementsOff, sizeof(numElements));
        std::memcpy(&numChunks, nameArray + ue418::kGNames_NumChunksOff, sizeof(numChunks));
        if (comparisonIndex >= numElements || numChunks <= 0 ||
            static_cast<std::size_t>(numChunks) > ue418::kGNames_MaxChunks)
        {
            return false;
        }
        const std::size_t chunkIdx = static_cast<std::size_t>(comparisonIndex) >> ue418::kGNames_ChunkShift;
        const std::size_t within   = static_cast<std::size_t>(comparisonIndex) & ue418::kGNames_ChunkMask;
        if (chunkIdx >= static_cast<std::size_t>(numChunks)) {
            return false;
        }
        const auto* chunks = reinterpret_cast<const std::uint8_t* const* const*>(nameArray);
        const auto* chunk  = chunks[chunkIdx];
        if (!IsCommittedReadable(chunk, (within + 1u) * sizeof(void*))) {
            return false;
        }
        const std::uint8_t* entry = chunk[within];
        if (!IsCommittedReadable(entry, ue418::kFNameEntry_StringOff + 2u)) {
            return false;
        }
        const bool isWide = (entry[0] & 1u) != 0u;
        const std::uint8_t* strPtr = entry + ue418::kFNameEntry_StringOff;
        std::size_t n = 0;
        if (!isWide) {
            const auto* s = reinterpret_cast<const char*>(strPtr);
            while (n + 1u < outCap && IsCommittedReadable(s + n, 1u) && s[n] != '\0') {
                outBuf[n] = s[n];
                ++n;
            }
        } else {
            const auto* ws = reinterpret_cast<const wchar_t*>(strPtr);
            while (n + 1u < outCap && IsCommittedReadable(ws + n, sizeof(wchar_t)) && ws[n] != L'\0') {
                outBuf[n] = (ws[n] >= 32 && ws[n] < 127) ? static_cast<char>(ws[n]) : '?';
                ++n;
            }
        }
        outBuf[n] = '\0';
        return n > 0;
    }

    bool GetObjectName(const void* obj, char* outBuf, std::size_t outCap) const {
        if (!IsCommittedReadable(obj, ue418::kUObject_NamePrivate + 8u)) {
            return false;
        }
        std::int32_t cmpIdx = -1;
        std::memcpy(&cmpIdx, static_cast<const std::uint8_t*>(obj) + ue418::kUObject_NamePrivate, sizeof(cmpIdx));
        return ReadFNameAscii(cmpIdx, outBuf, outCap);
    }

    // Finds a live UObject by exact object name and optional exact class name (e.g., "Class", "ScriptStruct").
    void* FindObjectByName(const char* objName, const char* requiredClassName = nullptr) const {
        if (!m_GameBase || !m_Globals.hasGUObjectArray || !objName || objName[0] == '\0') {
            return nullptr;
        }
        const std::uint8_t* arrBase = m_GameBase + m_Globals.gUObjectArrayRva;
        if (!IsCommittedReadable(arrBase, ue418::kFUObjectArray_NumOff + 4u)) {
            return nullptr;
        }
        const std::uint8_t* items = nullptr;
        std::int32_t numElements  = 0;
        std::memcpy(&items, arrBase + ue418::kFUObjectArray_ObjectsOff, sizeof(items));
        std::memcpy(&numElements, arrBase + ue418::kFUObjectArray_NumOff, sizeof(numElements));
        if (!items || numElements <= 0 || numElements > 2000000) {
            return nullptr;
        }

        char nameBuf[192];
        char clsBuf[128];
        for (std::int32_t i = 0; i < numElements; ++i) {
            const std::uint8_t* item = items + static_cast<std::size_t>(i) * ue418::kFUObjectItem_Stride;
            if (!IsCommittedReadable(item, sizeof(void*))) {
                break;
            }
            void* obj = nullptr;
            std::memcpy(&obj, item, sizeof(obj));
            if (!obj || !IsCommittedReadable(obj, ue418::kUObject_OuterPrivate + 8u)) {
                continue;
            }
            std::uint32_t flags = 0;
            std::memcpy(&flags, static_cast<const std::uint8_t*>(obj) + ue418::kUObject_Flags, sizeof(flags));
            if ((flags & ue418::kRF_PendingKillOrDestroy) != 0u) {
                continue;
            }
            if (!GetObjectName(obj, nameBuf, sizeof(nameBuf)) || std::strcmp(nameBuf, objName) != 0) {
                continue;
            }
            if (requiredClassName && requiredClassName[0] != '\0') {
                void* cls = nullptr;
                std::memcpy(&cls, static_cast<const std::uint8_t*>(obj) + ue418::kUObject_ClassPrivate, sizeof(cls));
                if (!cls || !GetObjectName(cls, clsBuf, sizeof(clsBuf)) ||
                    std::strcmp(clsBuf, requiredClassName) != 0)
                {
                    continue;
                }
            }
            return obj;
        }
        return nullptr;
    }

    void* FindUClass(const char* className) const {
        return FindObjectByName(className, "Class");
    }

    void* GetClassDefaultObject(const void* uclass) const {
        if (!uclass || !IsCommittedReadable(uclass, ue418::kUClass_DefaultObject + sizeof(void*))) {
            return nullptr;
        }
        void* cdo = nullptr;
        std::memcpy(&cdo, static_cast<const std::uint8_t*>(uclass) + ue418::kUClass_DefaultObject, sizeof(cdo));
        if (!cdo || !IsCommittedReadable(cdo, ue418::kUObject_OuterPrivate + 8u)) {
            return nullptr;
        }
        return cdo;
    }

    // Walks UStruct::SuperStruct -> Children (UField::Next) to read UProperty::Offset_Internal (+0x44).
    bool FindPropertyOffset(const void* ustruct, const char* propName, std::size_t& outOffset) const {
        if (!ustruct || !propName || propName[0] == '\0') {
            return false;
        }
        const void* curStruct = ustruct;
        char nameBuf[192];
        for (int depth = 0; depth < 32 && curStruct; ++depth) {
            if (!IsCommittedReadable(curStruct, ue418::kUStruct_Children + sizeof(void*))) {
                return false;
            }
            const void* field = nullptr;
            std::memcpy(&field, static_cast<const std::uint8_t*>(curStruct) + ue418::kUStruct_Children, sizeof(field));
            for (int guard = 0; guard < 1024 && field; ++guard) {
                if (!IsCommittedReadable(field, ue418::kUProperty_OffsetInternal + 4u)) {
                    break;
                }
                if (GetObjectName(field, nameBuf, sizeof(nameBuf)) && std::strcmp(nameBuf, propName) == 0) {
                    std::int32_t off = -1;
                    std::memcpy(&off, static_cast<const std::uint8_t*>(field) + ue418::kUProperty_OffsetInternal, sizeof(off));
                    if (off >= 0 && off < 0x10000) {
                        outOffset = static_cast<std::size_t>(off);
                        return true;
                    }
                }
                const void* nextField = nullptr;
                std::memcpy(&nextField, static_cast<const std::uint8_t*>(field) + ue418::kUField_Next, sizeof(nextField));
                field = nextField;
            }
            const void* superStruct = nullptr;
            std::memcpy(&superStruct, static_cast<const std::uint8_t*>(curStruct) + ue418::kUStruct_SuperStruct, sizeof(superStruct));
            curStruct = superStruct;
        }
        return false;
    }

private:
    const std::uint8_t* m_GameBase = nullptr;
    Ue4CoreGlobals      m_Globals  = {};
};

} // namespace ac7p
