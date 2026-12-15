#pragma once

// VrHmcs — 64-bit PE build compatibility verification for Ace7Game.exe
// (Steam Nov 2022 build ONLY; verifies Machine, TimeDateStamp, SizeOfImage,
// and RSDS CodeView PDB GUID/Age — zero DRM or Steam API checks).

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "ac7_offsets.h"

namespace peverify {

struct VerifyResult {
    bool          ok;
    const char*   reason;
    std::uint16_t machine;
    std::uint32_t timeDateStamp;
    std::uint32_t sizeOfImage;
    bool          guidMatched;
};

struct CvInfoPdb70 {
    std::uint32_t cvSignature; // 'RSDS' = 0x53445352
    std::uint8_t  guid[16];
    std::uint32_t age;
};

// Verify a mapped PE image in memory (works for live HMODULE and offline mapped image buffers).
// `maxBytes` bounds reads; pass 0 to derive bound from OptionalHeader.SizeOfImage once validated.
inline VerifyResult VerifyAce7Image(const std::uint8_t* base, std::size_t maxBytes) {
    VerifyResult r;
    std::memset(&r, 0, sizeof(r));
    r.reason = "null_base";
    if (!base) {
        return r;
    }

    const std::size_t minDos = sizeof(IMAGE_DOS_HEADER);
    if (maxBytes != 0 && maxBytes < minDos) {
        r.reason = "truncated_dos";
        return r;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        r.reason = "bad_dos_magic";
        return r;
    }
    if (dos->e_lfanew < 0 || static_cast<std::size_t>(dos->e_lfanew) > 0x1000u) {
        r.reason = "bad_lfanew";
        return r;
    }

    const std::size_t ntOff = static_cast<std::size_t>(dos->e_lfanew);
    if (maxBytes != 0 && maxBytes < ntOff + sizeof(IMAGE_NT_HEADERS64)) {
        r.reason = "truncated_nt";
        return r;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + ntOff);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        r.reason = "bad_nt_sig";
        return r;
    }

    r.machine       = nt->FileHeader.Machine;
    r.timeDateStamp = nt->FileHeader.TimeDateStamp;
    if (nt->FileHeader.Machine != ac7::kExpectedMachine) {
        r.reason = "machine_mismatch";
        return r;
    }
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        r.reason = "not_pe32plus";
        return r;
    }

    r.sizeOfImage = nt->OptionalHeader.SizeOfImage;
    if (r.timeDateStamp != ac7::kExpectedTimeDateStamp) {
        r.reason = "timestamp_mismatch";
        return r;
    }
    if (r.sizeOfImage != ac7::kExpectedSizeOfImage) {
        r.reason = "size_mismatch";
        return r;
    }

    const std::size_t imageLimit = (maxBytes != 0 && maxBytes < r.sizeOfImage) ? maxBytes : r.sizeOfImage;
    if (nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_DEBUG) {
        r.reason = "no_debug_dir";
        return r;
    }

    const IMAGE_DATA_DIRECTORY& dbg = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    if (dbg.VirtualAddress == 0 || dbg.Size < sizeof(IMAGE_DEBUG_DIRECTORY)) {
        r.reason = "empty_debug_dir";
        return r;
    }
    if (static_cast<std::size_t>(dbg.VirtualAddress) + dbg.Size > imageLimit) {
        r.reason = "debug_dir_oob";
        return r;
    }

    const std::size_t count = dbg.Size / sizeof(IMAGE_DEBUG_DIRECTORY);
    const auto* entries = reinterpret_cast<const IMAGE_DEBUG_DIRECTORY*>(base + dbg.VirtualAddress);
    bool foundRsds = false;
    for (std::size_t i = 0; i < count; ++i) {
        if (entries[i].Type != IMAGE_DEBUG_TYPE_CODEVIEW) {
            continue;
        }
        const std::size_t rva = entries[i].AddressOfRawData;
        const std::size_t sz  = entries[i].SizeOfData;
        if (rva == 0 || sz < sizeof(CvInfoPdb70) || rva + sz > imageLimit) {
            continue;
        }
        const auto* cv = reinterpret_cast<const CvInfoPdb70*>(base + rva);
        if (cv->cvSignature != 0x53445352u) { // 'RSDS'
            continue;
        }
        foundRsds = true;
        if (cv->age == ac7::kExpectedPdbAge
            && std::memcmp(cv->guid, ac7::kExpectedPdbGuid, sizeof(ac7::kExpectedPdbGuid)) == 0)
        {
            r.guidMatched = true;
            r.ok = true;
            r.reason = "ok";
            return r;
        }
    }

    r.reason = foundRsds ? "pdb_guid_mismatch" : "no_rsds_entry";
    return r;
}

} // namespace peverify
