#ifndef FEMBOYLOSE_RAGEBOT_MISSES_H
#define FEMBOYLOSE_RAGEBOT_MISSES_H

#include <Windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "ragebot_controls.h"
#include "ragebot_diagnostics.h"

namespace ragebot_misses
{
    using HookInstaller = bool (*)(uintptr_t, void*, void**, size_t);
    namespace detail
    {
        inline constexpr uintptr_t CaptureAddress = 0x414BA8C9;
        inline constexpr uintptr_t TraceCallAddress = 0x414C225C;
        inline constexpr uintptr_t CorrectionAddress = 0x414C2655;
        inline constexpr uintptr_t LabelAddress = 0x414C3462;
        inline constexpr size_t RecordSize = 0xF0C0;
        inline constexpr size_t OriginalMatrices = 0xC0;
        inline constexpr size_t CorrectedMatrices = 0x78C0;
        inline constexpr size_t MatrixBytes = 0x7800;
        using TraceFn = void* (__cdecl*)(void*, void*, void*, void*, void*, int, int, bool);
        inline TraceFn trace = reinterpret_cast<TraceFn>(0x414BE620);
        inline uintptr_t capture_resume = CaptureAddress + 9;
        inline uintptr_t trace_resume = TraceCallAddress + 5;
        inline uintptr_t correction_resume = CorrectionAddress + 7;
        inline uintptr_t label_resume = LabelAddress + 7;
        inline void* capture_trampoline = nullptr;
        inline void* trace_trampoline = nullptr;
        inline void* correction_trampoline = nullptr;
        inline void* label_trampoline = nullptr;
        inline bool ready = false;

        inline constexpr uint8_t CaptureGuard[] = {
            0x8B,0x45,0xE8,0x64,0xA3,0,0,0,0,0x83,0xC4,0x2C,0x5E,0x5F,0x5B,0x5D,0xC2,0x1C,0 };
        inline constexpr uint8_t TraceCallGuard[] = {0xE8,0xBF,0xC3,0xFF,0xFF,0x83,0xC4,0x20};
        inline constexpr uint8_t CorrectionGuard[] = {
            0x80,0xBB,0x95,0,0,0,0,0x0F,0x85,0x1C,0xFC,0xFF,0xFF };
        inline constexpr uint8_t LabelGuard[] = {
            0x80,0xB8,0x95,0,0,0,0,0x0F,0x84,0x3B,0x01,0,0 };
        inline constexpr uint8_t TraceGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xE4,0xF0,0x81,0xEC,0xD0,0,0,0 };
        inline constexpr uint8_t TraceResultGuard[] = {
            0x39,0x74,0x24,0x5C,0x0F,0x94,0xC0,0x8B,0x75,0x08,0x0F,0x94,0x46,0x18,
            0x32,0x45,0x24,0x34,0x01,0x88,0x46,0x19 };
        inline constexpr uint8_t MatrixLayoutGuard[] = {
            0x84,0xC0,0x74,0x0C,0x84,0xE4,0x74,0x14,0x81,0xC6,0xC0,0x60,0,0,0xEB,0x24,
            0x84,0xE4,0x74,0x15,0x81,0xC6,0xC0,0xD8,0,0,0xEB,0x18,
            0xF6,0xC1,0x20,0x75,0x29,0x81,0xC6,0xC0,0,0,0,0xEB,0x0B,
            0xF6,0xC1,0x20,0x75,0x30,0x81,0xC6,0xC0,0x78,0,0 };
        // The actual impact trace's selected-record/start/end argument setup.
        inline constexpr uint8_t TraceArgumentsGuard[] = {
            0x8B,0x4E,0x3C,0x8D,0x81,0xD0,0,0,0,0x6A,0,
            0xFF,0xB1,0xC8,0,0,0,0xFF,0xB1,0xC4,0,0,0,
            0xFF,0xB6,0x18,0x01,0,0,0x51,0xFF,0xB6,0xCC,0,0,0,
            0x50,0x8D,0x46,0x50,0x50 };
        template<size_t N> inline bool Matches(uintptr_t address, const uint8_t (&expected)[N])
        {
            uint8_t actual[N]{};
            SIZE_T count = 0;
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), actual, N, &count)
                && count == N && std::memcmp(actual, expected, N) == 0;
        }
        inline bool GuardsMatch()
        {
            return Matches(CaptureAddress, CaptureGuard) && Matches(TraceCallAddress, TraceCallGuard)
                && Matches(CorrectionAddress, CorrectionGuard) && Matches(LabelAddress, LabelGuard)
                && Matches(0x414BE620, TraceGuard) && Matches(0x414C2233, TraceArgumentsGuard)
                && Matches(0x414BE7F3, TraceResultGuard) && Matches(0x413F8A0E, MatrixLayoutGuard);
        }

        // Native vectors relocate records. Match immutable shot identity rather
        // than the allocation address; capture normal shots too to replace reuse.
        struct ShotKey
        {
            uint32_t words[9]{}; // origin/aim point, target, original command and creation tick
        };
        inline ShotKey Key(const void* shot)
        {
            ShotKey key{};
            std::memcpy(key.words, shot, 0x20);
            std::memcpy(key.words + 8, static_cast<const uint8_t*>(shot) + 0x24, sizeof(uint32_t));
            return key;
        }
        inline bool Same(const ShotKey& first, const ShotKey& second)
        {
            return std::memcmp(&first, &second, sizeof(first)) == 0;
        }
        struct CapturedShot { ShotKey key{}; bool direct = false; bool occupied = false; };
        inline CapturedShot shots[512]{};
        inline size_t next_shot = 0;
        inline SRWLOCK shots_lock = SRWLOCK_INIT;
        inline void Remember(const void* shot, bool direct)
        {
            const auto key = Key(shot);
            AcquireSRWLockExclusive(&shots_lock);
            // Recapturing an identity updates it, including a normal shot after
            // reconnect/command-number reuse, without leaving a stale entry.
            CapturedShot* slot = nullptr;
            for (auto& saved : shots)
                if (saved.occupied && Same(saved.key, key)) { slot = &saved; break; }
            if (!slot) slot = &shots[next_shot++ % 512];
            *slot = {key, direct, true};
            ReleaseSRWLockExclusive(&shots_lock);
        }
        inline bool WasDirect(const ShotKey& key)
        {
            bool direct = false;
            AcquireSRWLockShared(&shots_lock);
            for (const auto& saved : shots)
                if (saved.occupied && Same(saved.key, key)) { direct = saved.direct; break; }
            ReleaseSRWLockShared(&shots_lock);
            return direct;
        }
        inline void __cdecl Capture(const void* shot)
        {
            // Direct Shot is gone, so no shot is eligible for the correction
            // pass; identities are still recorded for the native labels.
            if (ready && shot) Remember(shot, false);
        }
        struct Evidence { const void* frame = nullptr; ShotKey key{}; bool original_missed = false; };
        inline thread_local Evidence evidence{};

        inline void __cdecl Prepare(const uint8_t* frame)
        {
            evidence = {};
            if (!ready || !frame) return;
            uint8_t* allocation = nullptr;
            __try
            {
                const auto* shot = *reinterpret_cast<const uint8_t* const*>(frame + 0x3C);
                if (!shot || !shot[0x95] || frame[0x10C] || frame[0xD0]) return;
                const auto key = Key(shot);
                if (!WasDirect(key)) return;
                // Keep native SIMD alignment even on a 32-bit heap. Every
                // corrected matrix group receives its original shot-time copy.
                allocation = static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), 0, RecordSize + 15));
                if (!allocation) return;
                auto* record = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(allocation) + 15) & ~uintptr_t(15));
                std::memcpy(record, shot + 0xD0, RecordSize);
                std::memcpy(record + CorrectedMatrices, record + OriginalMatrices, MatrixBytes);
                alignas(16) uint8_t result[0x20]{};
                trace(result, record, *reinterpret_cast<void* const*>(frame + 0xCC),
                    const_cast<uint8_t*>(shot), *reinterpret_cast<void* const*>(frame + 0x118),
                    *reinterpret_cast<const int*>(shot + 0xC4), *reinterpret_cast<const int*>(shot + 0xC8), false);
                evidence = {frame, key, result[0x18] == 0};
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { evidence = {}; }
            if (allocation) HeapFree(GetProcessHeap(), 0, allocation);
            // The displaced real trace runs immediately afterward, restoring
            // the native corrected pose and producing the untouched real result.
        }
        inline bool __cdecl SuppressCorrection(const uint8_t* frame)
        {
            if (!ready || !frame || evidence.frame != frame || !evidence.original_missed) return false;
            const auto* shot = *reinterpret_cast<const uint8_t* const*>(frame + 0x3C);
            // Both the actual/native ray and the original-pose ray must miss.
            // Keep auxiliary/obstruction handling and ray-hit correction intact.
            return shot && !frame[0x68] && !frame[0x10C] && !frame[0xD0]
                && Same(evidence.key, Key(shot));
        }
        // Reproduce the displaced native SEH-chain restore; this is not a new
        // exception handler and never publishes one from this module.
#pragma warning(push)
#pragma warning(disable: 4733)
        inline __declspec(naked) void CaptureTail()
        {
            __asm
            {
                pushfd
                pushad
                mov ebp, esp
                sub esp, 528
                and esp, -16
                fxsave [esp]
                push edi
                call Capture
                add esp, 4
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                mov eax, [ebp - 018h]
                mov fs:[0], eax
                jmp dword ptr [capture_resume]
            }
        }
#pragma warning(pop)
        inline __declspec(naked) void TraceCall()
        {
            __asm
            {
                pushfd
                pushad
                mov ebp, esp
                sub esp, 528
                and esp, -16
                fxsave [esp]
                push esi
                call Prepare
                add esp, 4
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                call dword ptr [trace]
                jmp dword ptr [trace_resume]
            }
        }
        inline __declspec(naked) void CorrectionFlag()
        {
            __asm
            {
                pushfd
                pushad
                mov ebp, esp
                sub esp, 528
                and esp, -16
                fxsave [esp]
                push esi
                call SuppressCorrection
                add esp, 4
                test al, al
                jz unchanged
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                cmp esp, esp
                jmp dword ptr [correction_resume]
            unchanged:
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                cmp byte ptr [ebx + 095h], 0
                jmp dword ptr [correction_resume]
            }
        }
        inline __declspec(naked) void LabelFlag()
        {
            __asm
            {
                pushfd
                pushad
                mov ebp, esp
                sub esp, 528
                and esp, -16
                fxsave [esp]
                push esi
                call SuppressCorrection
                add esp, 4
                test al, al
                jz unchanged
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                cmp esp, esp
                jmp dword ptr [label_resume]
            unchanged:
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                cmp byte ptr [eax + 095h], 0
                jmp dword ptr [label_resume]
            }
        }
    }
    inline bool Install(HookInstaller install)
    {
        if (detail::ready) return true;
        if (!install || !detail::GuardsMatch()) return false;
        HMODULE lifetime = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&detail::CaptureTail), &lifetime)) return false;
        if (!detail::capture_trampoline && !install(detail::CaptureAddress,
            reinterpret_cast<void*>(&detail::CaptureTail), &detail::capture_trampoline, 4)) return false;
        if (!detail::trace_trampoline && !install(detail::TraceCallAddress,
            reinterpret_cast<void*>(&detail::TraceCall), &detail::trace_trampoline, 0)) return false;
        if (!detail::correction_trampoline && !install(detail::CorrectionAddress,
            reinterpret_cast<void*>(&detail::CorrectionFlag), &detail::correction_trampoline, 2)) return false;
        if (!detail::label_trampoline && !install(detail::LabelAddress,
            reinterpret_cast<void*>(&detail::LabelFlag), &detail::label_trampoline, 2)) return false;
        detail::ready = true;
        ragebot_diagnostics::Log("miss classification hooks ready (no shot is eligible yet)");
        return true;
    }
}

#endif
