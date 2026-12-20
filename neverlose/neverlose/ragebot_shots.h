#ifndef FEMBOYLOSE_RAGEBOT_SHOTS_H
#define FEMBOYLOSE_RAGEBOT_SHOTS_H

#include <Windows.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "ragebot_controls.h"
#include "ragebot_backtrack.h"
#include "ragebot_diagnostics.h"

// Changes the native target's transient settings, never its saved menu nodes.
namespace ragebot_shots
{
    using HookInstaller = bool (*)(uintptr_t, void*, void**, size_t);
    using BuildFn = void (__thiscall*)(void*);
    using AccuracyFn = float (__stdcall*)(void*, void*, bool);
    inline constexpr uintptr_t BuilderAddress = 0x4149DFE0;
    inline constexpr uintptr_t ScaleLoadAddress = 0x4149EDC4;
    inline constexpr uintptr_t AccuracyAddress = 0x4139CBE0;
    inline constexpr uintptr_t DelayBranchAddress = 0x414A7232;
    inline constexpr uintptr_t PeekAddress = 0x4148EC00;
    inline constexpr uintptr_t BodyModeAddress = 0x414A8361;

    namespace detail
    {
        inline bool ready = false;
        inline void* builder_trampoline = nullptr;
        inline void* scale_trampoline = nullptr;
        inline void* delay_trampoline = nullptr;
        inline void* peek_trampoline = nullptr;
        inline void* body_mode_trampoline = nullptr;
        inline uintptr_t scale_resume = ScaleLoadAddress + 7;
        inline uintptr_t delay_resume = DelayBranchAddress + 6;
        inline uintptr_t delay_skip = 0x414A7E49;
        inline uintptr_t body_mode_resume = BodyModeAddress + 7;
        inline AccuracyFn accuracy = reinterpret_cast<AccuracyFn>(AccuracyAddress);
        // Native Ragebot uses this tolerance with the actual weapon mode.
        inline constexpr float AccuracyTolerance = 0.005f;
        inline constexpr unsigned AllHitboxes = 0x3F;

        inline constexpr uint8_t BuilderGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xEC,0x3C,0x89,0xCF,0x89,0x65,0xE4,0xC7,0x45 };
        inline constexpr uint8_t AccuracyGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xE4,0xF0,0x81,0xEC,0x90,0,0,0,0x89 };
        inline constexpr uint8_t ScaleEntryGuard[] = {0x56,0x83,0xEC,0x48,0x8B,0x44,0x24,0x50};
        inline constexpr uint8_t ScaleLoadGuard[] = {
            0x8B,0x84,0x88,0xBC,0,0,0,0x85,0xC0,0x0F,0x8E,0x15,0x01,0,0 };
        inline constexpr uint8_t BuilderCallGuard[] = {0xE8,0xD0,0x82,0xFF,0xFF};
        inline constexpr uint8_t DelayGateGuard[] = {
            0x80,0xBC,0x08,0xDE,0x66,0,0,0x01,0xB8,0xBD,0,0,0,
            0x83,0xD8,0,0x80,0xBC,0x10,0x20,0x66,0,0,0,0x0F,0x84,0x11,0x0C,0,0 };
        inline constexpr uint8_t PeekGuard[] = {
            0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xEC,0x24,0x89,0xCE,0x89,0x65,0xE4,
            0xC7,0x45,0xF0,0xFF,0xFF,0xFF };
        inline constexpr uint8_t PeekCallGuard[] = {0xE8,0x09,0x7A,0xFE,0xFF};
        inline constexpr uint8_t BodyModeGuard[] = {
            0x83,0xFB,0x02,0x0F,0x94,0x86,0x86,0,0,0,0x83,0xFB,0x01,
            0x0F,0x94,0x86,0x87,0,0,0,0xC7,0x46,0x70,0,0,0,0 };
        inline constexpr uintptr_t ScaleCallers[] = {0x41491139,0x41495392,0x414AC7D2};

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
        inline bool NativeCall(uintptr_t return_address, uintptr_t target)
        {
            uint8_t bytes[5]{};
            int32_t displacement = 0;
            if (!Read(return_address - 5, bytes, sizeof(bytes)) || bytes[0] != 0xE8)
            {
                ragebot_diagnostics::Log("shot call guard failed at 0x%08lX opcode=%02X",
                    static_cast<unsigned long>(return_address - 5), bytes[0]);
                return false;
            }
            std::memcpy(&displacement, bytes + 1, sizeof(displacement));
            const auto actual = return_address + displacement;
            if (actual == target) return true;
            ragebot_diagnostics::Log("shot call target mismatch at 0x%08lX expected=0x%08lX actual=0x%08lX",
                static_cast<unsigned long>(return_address - 5), static_cast<unsigned long>(target),
                static_cast<unsigned long>(actual));
            return false;
        }
        inline bool GuardsMatch()
        {
            if (!Matches(BuilderAddress, BuilderGuard) || !Matches(AccuracyAddress, AccuracyGuard)
                || !Matches(0x4149ED20, ScaleEntryGuard) || !Matches(ScaleLoadAddress, ScaleLoadGuard)
                || !Matches(0x414A5D0B, BuilderCallGuard) || !Matches(0x414A721A, DelayGateGuard)
                || !Matches(PeekAddress, PeekGuard) || !Matches(0x414A71F2, PeekCallGuard)
                || !Matches(0x414A834D, BodyModeGuard)) return false;
            for (const auto caller : ScaleCallers)
                if (!NativeCall(caller, 0x4149ED20)) return false;
            return true;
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
        inline void Apply(void* target, bool direct, bool force, bool maximum_accuracy, bool ignore_min_damage)
        {
            if (!target || (!direct && !(force && maximum_accuracy))) return;
            auto* bytes = static_cast<uint8_t*>(target);
            if (direct)
            {
                // Keep the native builder's effective weapon damage setting,
                // including its active overrides, unless explicitly bypassed.
                if (ignore_min_damage) *reinterpret_cast<int*>(bytes + 0x54) = 1;
                *reinterpret_cast<unsigned*>(bytes + 0x58) = AllHitboxes;
                *reinterpret_cast<unsigned*>(bytes + 0x5C) = AllHitboxes;
                bytes[0x1A] = 0; // force-on-peek / body aim safety restriction
                bytes[0xCB] = 0; // force-safe derived flag
                *reinterpret_cast<unsigned*>(bytes + 0xCC) = 0; // ensure-hitbox-safety mask
            }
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
                const bool direct = ragebot_controls::DirectShot();
                const unsigned context = direct ? 16 : WeaponContext();
                const bool force = context < 16 && ragebot_controls::ForceShot(context);
                Apply(target, direct, force, force && MaximumAccuracy(),
                    direct && ragebot_controls::DirectShotIgnoreMinDamage());
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { }
        }
        inline void __fastcall Builder(void* target, void*)
        {
            reinterpret_cast<BuildFn>(builder_trampoline)(target);
            ApplyCurrent(target);
        }
        inline bool __cdecl DirectScale(uintptr_t return_address)
        {
            if (!ready) return false;
            bool native_caller = false;
            for (const auto caller : ScaleCallers) native_caller |= caller == return_address;
            return native_caller && ragebot_controls::DirectShot();
        }
        inline bool __cdecl DirectEnabled()
        {
            return ready && ragebot_controls::DirectShot();
        }
        inline void __fastcall Peek(void* target, void*)
        {
            // This writer runs after the settings builder and can re-arm 1A.
            reinterpret_cast<BuildFn>(peek_trampoline)(target);
            if (target && DirectEnabled()) static_cast<uint8_t*>(target)[0x1A] = 0;
        }
        // One complete seven-byte MOV is displaced. Keep the native floating
        // point geometry and caller limit; substitute only its slider input.
        inline __declspec(naked) void ScaleLoad()
        {
            __asm
            {
                mov eax, [eax + ecx * 4 + 0BCh]
                pushfd
                pushad
                mov ebp, esp
                sub esp, 528
                and esp, -16
                fxsave [esp]
                // At the guarded MOV, the native caller's return is ESP+4C.
                push dword ptr [ebp + 070h]
                call DirectScale
                add esp, 4
                test al, al
                jz unchanged
                mov dword ptr [ebp + 28], 100
            unchanged:
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                jmp dword ptr [scale_resume]
            }
        }
        // The taken native JZ is exactly the stock Delay Shot disabled path.
        inline __declspec(naked) void DelayBranch()
        {
            __asm
            {
                jz disabled
                pushfd
                pushad
                mov ebp, esp
                sub esp, 528
                and esp, -16
                fxsave [esp]
                call DirectEnabled
                test al, al
                jnz direct
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                jmp dword ptr [delay_resume]
            direct:
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
            disabled:
                jmp dword ptr [delay_skip]
            }
        }
        inline __declspec(naked) void BodyMode()
        {
            __asm
            {
                mov dword ptr [esi + 070h], 0
                pushfd
                pushad
                mov ebp, esp
                sub esp, 528
                and esp, -16
                fxsave [esp]
                call DirectEnabled
                test al, al
                jz unchanged
                // Only the two native force/prefer selection flags.
                mov word ptr [esi + 086h], 0
            unchanged:
                fxrstor [esp]
                mov esp, ebp
                popad
                popfd
                jmp dword ptr [body_mode_resume]
            }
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
        if (!detail::scale_trampoline && !install(ScaleLoadAddress,
            reinterpret_cast<void*>(&detail::ScaleLoad), &detail::scale_trampoline, 2)) return false;
        if (!detail::delay_trampoline && !install(DelayBranchAddress,
            reinterpret_cast<void*>(&detail::DelayBranch), &detail::delay_trampoline, 1)) return false;
        if (!detail::peek_trampoline && !install(PeekAddress,
            reinterpret_cast<void*>(&detail::Peek), &detail::peek_trampoline, 0)) return false;
        if (!detail::body_mode_trampoline && !install(BodyModeAddress,
            reinterpret_cast<void*>(&detail::BodyMode), &detail::body_mode_trampoline, 2)) return false;
        // Partial installs are inert: Builder still calls native, ScaleLoad
        // still executes the displaced load, and controls remain unavailable.
        detail::ready = true;
        ragebot_diagnostics::Log("all five shot hooks ready");
        return true;
    }
}

#endif
