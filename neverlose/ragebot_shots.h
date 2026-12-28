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
    // What the scan does with a target it cannot vouch for, see rage-recon.md.
    inline constexpr uintptr_t TargetScanAddress = 0x414A5530;

    namespace detail
    {
        inline bool ready = false;
        inline void* builder_trampoline = nullptr;
        inline std::atomic<unsigned> hardened{ 0 };
        inline AccuracyFn accuracy = reinterpret_cast<AccuracyFn>(AccuracyAddress);
        // Native Ragebot uses this tolerance with the actual weapon mode.
        inline constexpr float AccuracyTolerance = 0.005f;

        inline constexpr uint8_t BuilderGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xEC,0x3C,0x89,0xCF,0x89,0x65,0xE4,0xC7,0x45 };
        inline constexpr uint8_t AccuracyGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xE4,0xF0,0x81,0xEC,0x90,0,0,0,0x89 };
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
            return Matches(BuilderAddress, BuilderGuard)
                && Matches(AccuracyAddress, AccuracyGuard);
        }

        // ---- safety floor -----------------------------------------------------
        // 0x4148ED22 arms +0x1A when the native side stops vouching for a point
        // (force-on-peek / body aim restriction, see rage-recon.md) and
        // 0x414A8443..0x414A8487 is the branch that then throws the point away.
        // That branch is deliberately left alone. What this does instead is the
        // safe half: never let a shot leave with a weaker hit chance than the
        // floor, so a guess is not turned into a bullet. The floor only ever
        // raises the native value, Force Shot's cleared value stays cleared, and
        // percent plus both sample thresholds are written together exactly like
        // the native builder does at 0x4149E284 (100 -> 128/32 samples). No saved
        // setting, hitbox, multipoint or scale value is read or written.
        inline constexpr int HitChancePercentOffset = 0x60;
        inline constexpr int Sample128Offset = 0x64;
        inline constexpr int Sample32Offset = 0x68;
        inline constexpr int SafetyFloorPercent = 85;

        inline int Samples128(int percent) { return (percent * 128 + 99) / 100; }
        inline int Samples32(int percent) { return (percent * 32 + 99) / 100; }

        inline void HardenShot(void* target)
        {
            if (!target) return;
            auto* bytes = static_cast<uint8_t*>(target);
            auto* percent = reinterpret_cast<int*>(bytes + HitChancePercentOffset);
            if (*percent <= 0 || *percent > 100) return;             // native cleared it, or garbage
            if (*percent >= SafetyFloorPercent) return;              // already at least this strict
            *percent = SafetyFloorPercent;
            *reinterpret_cast<int*>(bytes + Sample128Offset) = Samples128(SafetyFloorPercent);
            *reinterpret_cast<int*>(bytes + Sample32Offset) = Samples32(SafetyFloorPercent);
            const unsigned count = ++hardened;
            if (count == 1 || count % 64 == 0)
                ragebot_diagnostics::Log("hit chance floor %d%% applied (%u so far)",
                    SafetyFloorPercent, count);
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
        inline unsigned WeaponContext()
        {
            // Exactly the context the native target builder just consumed, so
            // Force Shot is read from the Hit Chance row of the held weapon.
            const auto root = *reinterpret_cast<const uintptr_t*>(0x424F639C);
            if (!root) return 16;
            const auto selection = *reinterpret_cast<const uintptr_t*>(root + 0x5D64);
            return selection ? *reinterpret_cast<const unsigned*>(selection + 0x2CC) : 16;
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
        inline void __fastcall Builder(void* target, void*)
        {
            reinterpret_cast<BuildFn>(builder_trampoline)(target);
            ApplyCurrent(target);
            // Always on, independent of Force Shot: never weaker than the floor.
            __try
            {
                HardenShot(target);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { }
        }
    }

    inline bool Ready() { return detail::ready; }
    inline unsigned HardenedShots() { return detail::hardened.load(); }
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
        // A partial install stays inert: the builder still calls native and the
        // controls remain unavailable.
        detail::ready = true;
        ragebot_diagnostics::Log("shot builder hook ready");
        return true;
    }
}

#endif
