#ifndef FEMBOYLOSE_RAGEBOT_SHOTS_H
#define FEMBOYLOSE_RAGEBOT_SHOTS_H

#include <Windows.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "backtrack_fix.h"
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

    namespace detail
    {
        inline bool ready = false;
        inline void* builder_trampoline = nullptr;
        inline AccuracyFn accuracy = reinterpret_cast<AccuracyFn>(AccuracyAddress);
        // Native Ragebot uses this tolerance with the actual weapon mode.
        inline constexpr float AccuracyTolerance = 0.005f;

        inline constexpr uint8_t BuilderGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xEC,0x3C,0x89,0xCF,0x89,0x65,0xE4,0xC7,0x45 };
        inline constexpr uint8_t AccuracyGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xE4,0xF0,0x81,0xEC,0x90,0,0,0,0x89 };
        inline constexpr uint8_t BuilderCallGuard[] = {0xE8,0xD0,0x82,0xFF,0xFF};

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
        inline bool GuardsMatch()
        {
            return Matches(BuilderAddress, BuilderGuard) && Matches(AccuracyAddress, AccuracyGuard)
                && Matches(0x414A5D0B, BuilderCallGuard);
        }

        inline bool AtMaximumAccuracy(float current, float floor)
        {
            return std::isfinite(current) && std::isfinite(floor) && current >= 0.0f && floor >= 0.0f
                && current <= floor + AccuracyTolerance;
        }
        inline unsigned WeaponContext()
        {
            // This is exactly the context the target builder just consumed.
            const auto root = *reinterpret_cast<const uintptr_t*>(0x424F639C);
            if (!root) return 16;
            const auto selection = *reinterpret_cast<const uintptr_t*>(root + 0x5D64);
            return selection ? *reinterpret_cast<const unsigned*>(selection + 0x2CC) : 16;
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
                const unsigned context = WeaponContext();
                const bool force = context < 16 && ragebot_controls::ForceShot(context);
                Apply(target, force, force && MaximumAccuracy());
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { }
        }
        inline void SyncBacktrack()
        {
            __try
            {
                backtrack_fix::Sync(ragebot_controls::BacktrackFix());
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { }
        }
        inline void __fastcall Builder(void* target, void*)
        {
            reinterpret_cast<BuildFn>(builder_trampoline)(target);
            ApplyCurrent(target);
            SyncBacktrack();
        }
    }

    inline bool Ready() { return detail::ready; }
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
        if (!detail::builder_trampoline && !install(BuilderAddress,
            reinterpret_cast<void*>(&detail::Builder), &detail::builder_trampoline, 0)) return false;
        detail::ready = true;
        ragebot_diagnostics::Log("shot builder hook ready");
        return true;
    }
}

#endif
