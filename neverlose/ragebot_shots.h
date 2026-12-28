#ifndef FEMBOYLOSE_RAGEBOT_SHOTS_H
#define FEMBOYLOSE_RAGEBOT_SHOTS_H

#include <Windows.h>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "ragebot_controls.h"
#include "ragebot_diagnostics.h"

// Changes the native target's transient settings, never its saved menu nodes.
namespace ragebot_shots
{
    using HookInstaller = bool (*)(uintptr_t, void*, void**, size_t);
    using BuildFn = void (__thiscall*)(void*);
    using AccuracyFn = float (__stdcall*)(void*, void*, bool);
    inline constexpr uintptr_t BuilderAddress = 0x4149DFE0;
    inline constexpr uintptr_t AccuracyAddress = 0x4139CBE0;
    // The point drop inside the target scan (0x414A5530), see rage-recon.md.
    inline constexpr uintptr_t BodyRejectAddress = 0x414A8487;
    inline constexpr uintptr_t BodyRejectResume = 0x414A848D;
    inline constexpr uintptr_t BodyRejectTarget = 0x414A8D96;

    namespace detail
    {
        inline bool ready = false;
        inline void* builder_trampoline = nullptr;
        inline void* body_reject_trampoline = nullptr;
        inline uintptr_t body_reject_resume = BodyRejectResume;
        inline std::atomic<unsigned> body_kept{ 0 };
        inline AccuracyFn accuracy = reinterpret_cast<AccuracyFn>(AccuracyAddress);
        // Native Ragebot uses this tolerance with the actual weapon mode.
        inline constexpr float AccuracyTolerance = 0.005f;

        inline constexpr uint8_t BuilderGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xEC,0x3C,0x89,0xCF,0x89,0x65,0xE4,0xC7,0x45 };
        inline constexpr uint8_t AccuracyGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xE4,0xF0,0x81,0xEC,0x90,0,0,0,0x89 };
        // cmp byte ptr [ecx+edi+0x10470], 0 ; mov edi, ebx ; jne 0x414A8D96
        inline constexpr uint8_t BodyRejectGuard[] = {
            0x80,0xBC,0x39,0x70,0x04,0x01,0x00,0x00,0x89,0xDF,0x0F,0x85,0x09,0x09,0x00,0x00 };
        inline bool Read(uintptr_t source, void* destination, size_t bytes)
        {
            SIZE_T count = 0;
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(source), destination, bytes, &count)
                && count == bytes;
        }
        template<size_t N> inline bool Matches(uintptr_t address, const uint8_t (&expected)[N])
        {
            uint8_t actual[N]{};
            if (!Read(address, actual, N))
            {
                ragebot_diagnostics::Log("shot guard unreadable at 0x%08lX error=%lu",
                    static_cast<unsigned long>(address), GetLastError());
                return false;
            }
            for (size_t i = 0; i < N; ++i)
                if (actual[i] != expected[i])
                {
                    ragebot_diagnostics::Log("shot guard mismatch at 0x%08lX byte=%lu expected=%02X actual=%02X",
                        static_cast<unsigned long>(address), static_cast<unsigned long>(i), expected[i], actual[i]);
                    return false;
                }
            return true;
        }
        inline bool BranchTarget(uintptr_t address, uintptr_t expected)
        {
            uint8_t bytes[6]{};
            int32_t displacement = 0;
            if (!Read(address, bytes, sizeof(bytes)) || bytes[0] != 0x0F || bytes[1] != 0x85)
            {
                ragebot_diagnostics::Log("body reject guard failed at 0x%08lX opcode=%02X%02X",
                    static_cast<unsigned long>(address), bytes[0], bytes[1]);
                return false;
            }
            std::memcpy(&displacement, bytes + 2, sizeof(displacement));
            const auto actual = address + 6 + displacement;
            if (actual == expected) return true;
            ragebot_diagnostics::Log("body reject target mismatch at 0x%08lX expected=0x%08lX actual=0x%08lX",
                static_cast<unsigned long>(address), static_cast<unsigned long>(expected),
                static_cast<unsigned long>(actual));
            return false;
        }
        inline bool GuardsMatch()
        {
            return Matches(BuilderAddress, BuilderGuard)
                && Matches(AccuracyAddress, AccuracyGuard)
                && Matches(0x414A847D, BodyRejectGuard)
                && BranchTarget(BodyRejectAddress, BodyRejectTarget);
        }

        inline bool AtMaximumAccuracy(float current, float floor)
        {
            return std::isfinite(current) && std::isfinite(floor) && current >= 0.0f && floor >= 0.0f
                && current <= floor + AccuracyTolerance;
        }
        inline bool MaximumAccuracy()
        {
            const auto cache = *reinterpret_cast<const uintptr_t*>(0x424B040C);
            auto* weapon = *reinterpret_cast<void**>(0x425051E0);
            auto* data = *reinterpret_cast<void**>(0x42505204);
            if (!cache || !weapon || !data || !accuracy) return false;
            const float current = *reinterpret_cast<const float*>(cache + 0xE8);
            // false matters: the cached theoretical sniper floor assumes scope.
            return AtMaximumAccuracy(current, accuracy(weapon, data, false));
        }
        inline void Apply(void* target, bool force, bool maximum_accuracy)
        {
            if (!target || !(force && maximum_accuracy)) return;
            auto* bytes = static_cast<uint8_t*>(target);
            // Native HC=0 clears percentage and both 128/32 sample thresholds.
            *reinterpret_cast<int*>(bytes + 0x60) = 0;
            *reinterpret_cast<int*>(bytes + 0x64) = 0;
            *reinterpret_cast<int*>(bytes + 0x68) = 0;
        }
        inline void ApplyCurrent(void* target)
        {
            if (!ready || !target) return;
            __try
            {
                const bool force = ragebot_controls::ForceShot();
                Apply(target, force, force && MaximumAccuracy());
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { }
        }
        // Replaces the six byte jne with a jump to the native fall through, so the
        // point survives and the scan keeps going exactly as it would have. The
        // displaced cmp/mov already ran; flags are not touched by a plain jmp.
        inline __declspec(naked) void KeepBodyPoint()
        {
            __asm
            {
                jmp dword ptr [body_reject_resume]
            }
        }
        inline void __fastcall Builder(void* target, void*)
        {
            reinterpret_cast<BuildFn>(builder_trampoline)(target);
            ApplyCurrent(target);
            // Always on, independent of Force Shot: the native scan drops a point
            // it cannot vouch for, and the shot for that target disappears. The
            // branch hooked below keeps the point; nothing else is touched here.
            __try
            {
                if (target && static_cast<uint8_t*>(target)[0x1A] == 1)
                {
                    const unsigned count = ++body_kept;
                    if (count == 1 || count % 64 == 0)
                        ragebot_diagnostics::Log("restricted target kept for the scan (%u)", count);
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { }
        }
    }

    inline bool Ready() { return detail::ready; }
    inline unsigned BodyPointsKept() { return detail::body_kept.load(); }
    inline bool Install(HookInstaller install)
    {
        if (detail::ready) return true;
        if (!install || !detail::GuardsMatch()) return false;
        HMODULE lifetime = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&detail::Builder), &lifetime))
        {
            ragebot_diagnostics::Log("shot callback module pin failed error=%lu", GetLastError());
            return false;
        }
        if (!detail::body_reject_trampoline && !install(BodyRejectAddress,
            reinterpret_cast<void*>(&detail::KeepBodyPoint), &detail::body_reject_trampoline, 1)) return false;
        if (!detail::builder_trampoline && !install(BuilderAddress,
            reinterpret_cast<void*>(&detail::Builder), &detail::builder_trampoline, 0)) return false;
        // A partial install stays inert: the builder still calls native and the
        // controls remain unavailable.
        detail::ready = true;
        ragebot_diagnostics::Log("shot builder hook ready");
        return true;
    }
}

#endif
