#pragma once

// VrHmcs — Minimal strict W^X x64 14-byte indirect-jump detour helper.
// Two-phase install: Prepare() while PAGE_READWRITE -> LockReadExec() -> Commit().
// Never allocates or switches any page to PAGE_EXECUTE_READWRITE for trampolines.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hook {

static constexpr std::size_t kAbsJumpSize    = 14; // ff 25 00 00 00 00 <abs64>
static constexpr std::size_t kMaxStolenBytes = 32;
static constexpr std::size_t kSlotSize       = 64;

inline void WriteAbsJump(std::uint8_t* dst, const void* target) {
    dst[0] = 0xFF;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    const std::uint64_t addr = reinterpret_cast<std::uint64_t>(target);
    std::memcpy(dst + 6, &addr, sizeof(addr));
}

inline bool IsCommittedReadable(const void* address, std::size_t length) {
    if (!address || length == 0) {
        return false;
    }
    const auto* cursor = static_cast<const std::uint8_t*>(address);
    const auto* end    = cursor + length;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info;
        std::memset(&info, 0, sizeof(info));
        if (::VirtualQuery(cursor, &info, sizeof(info)) == 0 || info.State != MEM_COMMIT) {
            return false;
        }
        if ((info.Protect & PAGE_GUARD) != 0 || (info.Protect & 0xFFu) == PAGE_NOACCESS) {
            return false;
        }
        const auto* regionEnd = static_cast<const std::uint8_t*>(info.BaseAddress) + info.RegionSize;
        if (regionEnd <= cursor) {
            return false;
        }
        cursor = regionEnd;
    }
    return true;
}

class TrampolinePool {
public:
    bool Init(std::size_t maxHooks) {
        if (m_Base) {
            return true;
        }
        m_Capacity = maxHooks * kSlotSize;
        if (m_Capacity < 4096) {
            m_Capacity = 4096;
        }
        m_Base = static_cast<std::uint8_t*>(
            ::VirtualAlloc(nullptr, m_Capacity, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        m_Used = 0;
        return m_Base != nullptr;
    }

    std::uint8_t* AllocSlot() {
        if (!m_Base || m_Used + kSlotSize > m_Capacity) {
            return nullptr;
        }
        std::uint8_t* slot = m_Base + m_Used;
        std::memset(slot, 0xCC, kSlotSize);
        m_Used += kSlotSize;
        return slot;
    }

    bool LockReadExec() {
        if (!m_Base) {
            return false;
        }
        DWORD oldProt = 0;
        if (!::VirtualProtect(m_Base, m_Capacity, PAGE_EXECUTE_READ, &oldProt)) {
            return false;
        }
        ::FlushInstructionCache(::GetCurrentProcess(), m_Base, m_Capacity);
        return true;
    }

    void Destroy() {
        if (m_Base) {
            ::VirtualFree(m_Base, 0, MEM_RELEASE);
            m_Base     = nullptr;
            m_Capacity = 0;
            m_Used     = 0;
        }
    }

private:
    std::uint8_t* m_Base     = nullptr;
    std::size_t   m_Capacity = 0;
    std::size_t   m_Used     = 0;
};

class Detour {
public:
    bool Prepare(
        TrampolinePool& pool,
        std::uint8_t* target,
        void* detourFn,
        const std::uint8_t* expectedBytes,
        std::size_t stolenLen)
    {
        return PrepareWithCustomStub(
            pool, target, detourFn, expectedBytes, stolenLen, nullptr, 0);
    }

    // Verifies `expectedBytes[0..stolenLen)` at `target`, then populates the trampoline
    // with `customStub[0..customStubLen)` (if provided) or the verbatim stolen bytes,
    // followed by an absolute 64-bit jump to `target + stolenLen`.
    bool PrepareWithCustomStub(
        TrampolinePool& pool,
        std::uint8_t* target,
        void* detourFn,
        const std::uint8_t* expectedBytes,
        std::size_t stolenLen,
        const std::uint8_t* customStub,
        std::size_t customStubLen)
    {
        if (m_Installed || m_Prepared || !target || !detourFn
            || stolenLen < kAbsJumpSize || stolenLen > kMaxStolenBytes)
        {
            return false;
        }
        if (customStub && (customStubLen == 0 || customStubLen + kAbsJumpSize > kSlotSize)) {
            return false;
        }
        if (!IsCommittedReadable(target, stolenLen)) {
            return false;
        }
        if (expectedBytes && std::memcmp(target, expectedBytes, stolenLen) != 0) {
            return false;
        }
        std::uint8_t* stub = pool.AllocSlot();
        if (!stub) {
            return false;
        }
        if (customStub) {
            std::memcpy(stub, customStub, customStubLen);
            WriteAbsJump(stub + customStubLen, target + stolenLen);
        } else {
            std::memcpy(stub, target, stolenLen);
            WriteAbsJump(stub + stolenLen, target + stolenLen);
        }

        m_Target     = target;
        m_DetourFn   = detourFn;
        m_Trampoline = stub;
        m_StolenLen  = stolenLen;
        m_Prepared   = true;
        return true;
    }

    bool Commit() {
        if (!m_Prepared || m_Installed) {
            return false;
        }
        m_Prepared = false;
        if (!PatchTarget(m_Target, m_DetourFn, m_StolenLen)) {
            m_Target     = nullptr;
            m_DetourFn   = nullptr;
            m_Trampoline = nullptr;
            m_StolenLen  = 0;
            return false;
        }
        return true;
    }

    void DiscardPrepared() {
        if (m_Prepared && !m_Installed) {
            m_Prepared   = false;
            m_Target     = nullptr;
            m_DetourFn   = nullptr;
            m_Trampoline = nullptr;
            m_StolenLen  = 0;
        }
    }

    void Uninstall() {
        if (!m_Installed || !m_Target) {
            return;
        }
        DWORD oldProt = 0;
        if (::VirtualProtect(m_Target, m_StolenLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
            std::memcpy(m_Target, m_OriginalBytes, m_StolenLen);
            DWORD dummy = 0;
            ::VirtualProtect(m_Target, m_StolenLen, oldProt, &dummy);
            ::FlushInstructionCache(::GetCurrentProcess(), m_Target, m_StolenLen);
        }
        m_Installed  = false;
        m_Prepared   = false;
        m_Target     = nullptr;
        m_DetourFn   = nullptr;
        m_Trampoline = nullptr;
        m_StolenLen  = 0;
    }

    bool IsInstalled() const { return m_Installed; }

    template <typename Fn>
    Fn Original() const {
        return reinterpret_cast<Fn>(m_Trampoline);
    }

private:
    bool PatchTarget(std::uint8_t* target, void* detourFn, std::size_t patchLen) {
        std::memcpy(m_OriginalBytes, target, patchLen);
        DWORD oldProt = 0;
        if (!::VirtualProtect(target, patchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
            return false;
        }
        WriteAbsJump(target, detourFn);
        for (std::size_t i = kAbsJumpSize; i < patchLen; ++i) {
            target[i] = 0x90;
        }
        DWORD dummy = 0;
        ::VirtualProtect(target, patchLen, oldProt, &dummy);
        ::FlushInstructionCache(::GetCurrentProcess(), target, patchLen);

        m_Target    = target;
        m_StolenLen = patchLen;
        m_Installed = true;
        return true;
    }

    std::uint8_t* m_Target                         = nullptr;
    void*         m_DetourFn                       = nullptr;
    std::uint8_t* m_Trampoline                     = nullptr;
    std::uint8_t  m_OriginalBytes[kMaxStolenBytes] = {};
    std::size_t   m_StolenLen                      = 0;
    bool          m_Prepared                       = false;
    bool          m_Installed                      = false;
};

} // namespace hook
