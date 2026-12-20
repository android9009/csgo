#ifndef FEMBOYLOSE_RAGEBOT_BACKTRACK_H
#define FEMBOYLOSE_RAGEBOT_BACKTRACK_H

#include <Windows.h>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include "ragebot_controls.h"
#include "ragebot_diagnostics.h"

// Unverified x86 selector-patch draft. The signatures, record offsets, flag
// masks, and 8-unit/8-degree stability thresholds mirror Viera Utils; they have
// not been independently verified for this target. The ABI, ring direction,
// and branch targets are assumptions too, so this is not a proven working or
// safe patch until every target-specific detail is corroborated.
namespace ragebot_backtrack
{
    static_assert(sizeof(void*) == 4, "Backtrack Fix requires the native x86 image");

    namespace detail
    {
        inline constexpr uintptr_t ImageBase = 0x412A0000;
        inline constexpr size_t ImageSize = 0x3501000;
        inline constexpr size_t SelectorPatchSize = 39;
        inline constexpr uint8_t Wildcard = 0xCC;

        inline constexpr uint32_t RecordValidFlag = 0x001;
        inline constexpr uint32_t RecordRejectedFlags = 0x004 | 0x008 | 0x010 | 0x100 | 0x800;
        inline constexpr float StableOriginDelta = 8.0f;
        inline constexpr float StableYawDelta = 8.0f;

        inline constexpr uint8_t SelectorSignature[] = {
            0xF6,0x81,0xB0,0,0,0,0x08,0xF3,0x0F,0x10,0x0C,0x24,
            0x0F,0x85,Wildcard,Wildcard,Wildcard,Wildcard,0x8B,0x04,0x87,
            0x80,0xB8,0xA4,0,0,0,0
        };
        inline constexpr uint8_t RecordValidSignature[] = {
            0x83,0x79,0x10,0x02,0x73,0x03,0x31,0xC0,0xC3,0x56,0x8B,0x41,0x0C
        };
        inline constexpr uint8_t RecordExpiredSignature[] = {
            0x56,0xA1,Wildcard,Wildcard,Wildcard,Wildcard,0x89,0xC2,0xC1,0xEA,0x1F,
            0x01,0xC2,0xD1,0xFA
        };
        inline constexpr uint8_t SelectorReturnSignature[] = {
            0xFF,0x74,0x24,Wildcard,0xFF,0x74,0x24,Wildcard,0xE8,
            Wildcard,Wildcard,Wildcard,Wildcard,0x89,0xC6,0x8B,0x4C,0x24,0x0C,0x31,0xE1
        };
        using RecordPredicate = bool(__thiscall*)(void*);
        inline uintptr_t selector_site = 0;
        inline uintptr_t record_valid = 0;
        inline uintptr_t record_expired = 0;
        inline uintptr_t selector_return = 0;
        inline uintptr_t branch_527 = 0;
        inline uintptr_t branch_7e2 = 0;
        inline uint8_t original_selector[SelectorPatchSize]{};
        inline uint8_t* code_cave = nullptr;
        inline std::atomic<bool> installed{false};

        inline bool ReadMemory(uintptr_t address, void* destination, size_t length)
        {
            SIZE_T transferred = 0;
            return address && destination && length
                && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                    destination, length, &transferred)
                && transferred == length;
        }

        inline bool IsExecutableReadable(DWORD protection)
        {
            if (protection & PAGE_GUARD) return false;
            switch (protection & 0xFF)
            {
            case PAGE_EXECUTE_READ:
            case PAGE_EXECUTE_READWRITE:
            case PAGE_EXECUTE_WRITECOPY:
                return true;
            default:
                return false;
            }
        }

        inline uintptr_t FindUniqueSignature(const uint8_t* pattern, size_t length)
        {
            const uintptr_t image_end = ImageBase + ImageSize;
            uintptr_t cursor = ImageBase;
            uintptr_t result = 0;

            while (cursor < image_end)
            {
                MEMORY_BASIC_INFORMATION region{};
                if (!VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof(region)))
                {
                    cursor += 0x1000;
                    continue;
                }

                const uintptr_t region_base = reinterpret_cast<uintptr_t>(region.BaseAddress);
                const uintptr_t region_end = region_base + region.RegionSize;
                const uintptr_t begin = cursor > region_base ? cursor : region_base;
                const uintptr_t end = region_end < image_end ? region_end : image_end;
                if (region.State == MEM_COMMIT && IsExecutableReadable(region.Protect)
                    && end >= begin && end - begin >= length)
                {
                    const auto* bytes = reinterpret_cast<const uint8_t*>(begin);
                    const size_t span = static_cast<size_t>(end - begin);
                    for (size_t offset = 0; offset <= span - length; ++offset)
                    {
                        if (bytes[offset] != pattern[0]) continue;
                        bool match = true;
                        for (size_t index = 1; index < length; ++index)
                        {
                            if (pattern[index] != Wildcard && bytes[offset + index] != pattern[index])
                            {
                                match = false;
                                break;
                            }
                        }
                        if (!match) continue;
                        if (result) return 0; // ambiguous signatures fail closed
                        result = begin + offset;
                    }
                }
                if (region_end <= cursor) cursor += 0x1000;
                else cursor = region_end;
            }
            return result;
        }

        template<size_t N> inline uintptr_t FindUniqueSignature(const uint8_t (&pattern)[N])
        {
            return FindUniqueSignature(pattern, N);
        }

        inline bool InImage(uintptr_t address, size_t length = 1)
        {
            return address >= ImageBase && length <= ImageSize
                && address <= ImageBase + ImageSize - length;
        }

        inline bool ReadRecord(uintptr_t address, float origin[3], float& simulation_time,
            float& abs_yaw, int32_t& choked_ticks, int32_t& server_tick,
            int32_t& lagcomp_valid, uint32_t& record_flags)
        {
            uint8_t bytes[0xB4]{};
            if (!ReadMemory(address, bytes, sizeof(bytes))) return false;
            std::memcpy(origin, bytes + 0x00, sizeof(float) * 3);
            std::memcpy(&simulation_time, bytes + 0x24, sizeof(simulation_time));
            std::memcpy(&choked_ticks, bytes + 0x40, sizeof(choked_ticks));
            std::memcpy(&abs_yaw, bytes + 0x68, sizeof(abs_yaw));
            std::memcpy(&server_tick, bytes + 0x84, sizeof(server_tick));
            std::memcpy(&lagcomp_valid, bytes + 0xA4, sizeof(lagcomp_valid));
            std::memcpy(&record_flags, bytes + 0xB0, sizeof(record_flags));
            return true;
        }

        inline float NormalizeYaw(float yaw)
        {
            while (yaw > 180.0f) yaw -= 360.0f;
            while (yaw < -180.0f) yaw += 360.0f;
            return yaw;
        }

        inline bool NativeRecordUsable(uintptr_t record)
        {
            if (!record_valid || !record_expired) return false;
            __try
            {
                const auto valid = reinterpret_cast<RecordPredicate>(record_valid);
                const auto expired = reinterpret_cast<RecordPredicate>(record_expired);
                return valid(reinterpret_cast<void*>(record))
                    && !expired(reinterpret_cast<void*>(record));
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        inline bool SafeHistoricalRecord(uintptr_t record, float origin[3], float& simulation_time,
            float& abs_yaw, int32_t& choked_ticks, int32_t& server_tick, uint32_t& flags)
        {
            int32_t lagcomp_valid_value = 0;
            if (!ReadRecord(record, origin, simulation_time, abs_yaw, choked_ticks,
                server_tick, lagcomp_valid_value, flags)) return false;
            if ((flags & RecordValidFlag) == 0 || (flags & RecordRejectedFlags) != 0
                || lagcomp_valid_value == 0 || choked_ticks < 0 || choked_ticks > 64
                || server_tick <= 0 || !std::isfinite(simulation_time) || simulation_time <= 0.0f
                || !std::isfinite(abs_yaw)
                || !std::isfinite(origin[0]) || !std::isfinite(origin[1]) || !std::isfinite(origin[2]))
                return false;
            return true;
        }

        struct RingView
        {
            uint32_t reserved;
            uintptr_t records;
            int32_t capacity;
            int32_t head;
            int32_t count;
        };
        static_assert(sizeof(RingView) == 20);

        // Called from the selector cave. A null result is intended to resume
        // the displaced native path. The ring walk below assumes ring.head is
        // the current record and increasing offsets are older; this direction
        // and the ring metadata layout remain unverified for the target build.
        inline void* __cdecl ChooseRecord(void* ring_address, void* current_address)
        {
            if (!installed.load(std::memory_order_acquire) || !ragebot_controls::BacktrackFix())
                return nullptr;
            const bool custom_fallback = ragebot_controls::BacktrackCustomFallback();
            if (!ring_address || !current_address) return nullptr;

            RingView ring{};
            if (!ReadMemory(reinterpret_cast<uintptr_t>(ring_address), &ring, sizeof(ring))) return nullptr;
            if (!ring.records || ring.capacity < 2 || ring.capacity > 256
                || (ring.capacity & (ring.capacity - 1)) != 0
                || ring.count < 2 || ring.count > ring.capacity
                || ring.head < 0 || ring.head >= ring.capacity)
                return nullptr;

            const uintptr_t current = reinterpret_cast<uintptr_t>(current_address);
            uintptr_t ring_current = 0;
            const uint32_t mask = static_cast<uint32_t>(ring.capacity - 1);
            const uint32_t current_slot = static_cast<uint32_t>(ring.head) & mask;
            const uintptr_t current_slot_address = ring.records + current_slot * sizeof(uintptr_t);
            if (!ReadMemory(current_slot_address, &ring_current, sizeof(ring_current)) || ring_current != current)
                return nullptr;

            float head_origin[3]{};
            float head_simtime = 0.0f, head_yaw = 0.0f;
            int32_t head_choked = 0, head_tick = 0, head_lagcomp_valid = 0;
            uint32_t head_flags = 0;
            if (!ReadRecord(current, head_origin, head_simtime, head_yaw, head_choked,
                head_tick, head_lagcomp_valid, head_flags)) return nullptr;
            const bool head_fields_usable = std::isfinite(head_simtime) && head_simtime > 0.0f
                && std::isfinite(head_yaw)
                && std::isfinite(head_origin[0]) && std::isfinite(head_origin[1]) && std::isfinite(head_origin[2])
                && head_tick > 0 && head_choked >= 0 && head_choked <= 64;
            if (!head_fields_usable) return nullptr;

            const bool head_record_usable = head_lagcomp_valid != 0
                && (head_flags & RecordValidFlag) != 0 && (head_flags & RecordRejectedFlags) == 0
                && NativeRecordUsable(current);
            if (!head_record_usable && !custom_fallback) return nullptr;

            // The ordinary mode prefers records close to a usable head. Custom
            // Fallback additionally remembers any older candidate that passes
            // the expected native validity/expiry and chronology checks, even
            // when it lies outside the local origin/yaw stability window.
            // This deliberately broadens replacement of the native selection;
            // it still does not force an invalid or expired record.
            uintptr_t selected = 0;
            uintptr_t fallback_selected = 0;
            int32_t newer_tick = head_tick;
            float newer_simtime = head_simtime;
            for (int32_t offset = 1; offset < ring.count; ++offset)
            {
                const uint32_t slot = (static_cast<uint32_t>(ring.head) + static_cast<uint32_t>(offset)) & mask;
                const uintptr_t slot_address = ring.records + slot * sizeof(uintptr_t);
                uintptr_t candidate = 0;
                if (!ReadMemory(slot_address, &candidate, sizeof(candidate)) || !candidate || candidate == current)
                    break;

                float origin[3]{};
                float simulation_time = 0.0f, yaw = 0.0f;
                int32_t choked_ticks = 0, server_tick = 0;
                uint32_t flags = 0;
                if (!SafeHistoricalRecord(candidate, origin, simulation_time, yaw,
                    choked_ticks, server_tick, flags)
                    || (flags & RecordValidFlag) == 0 || (flags & RecordRejectedFlags) != 0)
                    break;

                const int64_t tick_delta = static_cast<int64_t>(head_tick) - server_tick;
                if (tick_delta <= 0 || server_tick >= newer_tick || simulation_time >= newer_simtime
                    || !NativeRecordUsable(candidate))
                    break;
                newer_tick = server_tick;
                newer_simtime = simulation_time;
                fallback_selected = candidate;

                if (!head_record_usable) continue;
                const float dx = origin[0] - head_origin[0];
                const float dy = origin[1] - head_origin[1];
                const float dz = origin[2] - head_origin[2];
                const float distance_squared = dx * dx + dy * dy + dz * dz;
                const float yaw_delta = std::fabs(NormalizeYaw(yaw - head_yaw));
                if (!std::isfinite(distance_squared) || !std::isfinite(yaw_delta))
                    break;
                if (distance_squared <= StableOriginDelta * StableOriginDelta
                    && yaw_delta <= StableYawDelta)
                    selected = candidate; // retain the oldest safe matching tick
            }

            // In full fallback mode this broader candidate takes precedence
            // over the stable-only choice, so the custom walk owns selection.
            if (custom_fallback && fallback_selected)
                return reinterpret_cast<void*>(fallback_selected);
            if (selected) return reinterpret_cast<void*>(selected);
            return nullptr;
        }

        struct CodeEmitter
        {
            uint8_t* code;
            size_t offset = 0;
            void Byte(uint8_t value) { code[offset++] = value; }
            void Bytes(std::initializer_list<uint8_t> values)
            {
                for (const auto value : values) Byte(value);
      tes(std::initializer_list<uint8_t> values)
            {
                for (const auto value : values) Byte(value);
            }
            void Dword(uint32_t value)
            {
                std::memcpy(code + offset, &value, sizeof(value));
                offset += sizeof(value);
            }
            void AbsoluteCall(uintptr_t target)
            {
                Byte(0xB8); Dword(static_cast<uint32_t>(target)); // mov eax,imm32
                Bytes({0xFF,0xD0});                              // call eax
            }
            size_t ConditionalJump(uint8_t condition)
            {
                Bytes({0x0F,condition});
                const size_t displacement = offset;
                Dword(0);
                return displacement;
            }
            size_t RelativeJump(uint8_t opcode)
            {
                Byte(opcode);
                const size_t displacement = offset;
                Dword(0);
                return displacement;
            }
            void FixRelative(size_t displacement, uintptr_t target)
            {
                const uintptr_t next = reinterpret_cast<uintptr_t>(code + displacement + sizeof(int32_t));
                const int32_t relative = static_cast<int32_t>(target - next);
                std::memcpy(code + displacement, &relative, sizeof(relative));
            }
        };

        inline bool BuildCodeCave(uint8_t* cave)
        {
            if (!cave) return false;
            CodeEmitter out{cave};
            // Save the selector's live state before entering C++; preserve the
            // caller's SIMD/FPU state as well as its GPRs and flags.
            out.Bytes({0x56,0x57,0x52,0x51});                       // push esi,edi,edx,ecx
            out.Bytes({0x9C,0x60,0x8B,0xEC});                       // pushfd; pushad; mov ebp,esp
            out.Bytes({0x81,0xEC,0x10,0x02,0x00,0x00});            // sub esp,528
            out.Bytes({0x83,0xE4,0xF0,0x0F,0xAE,0x04,0x24});       // align; fxsave [esp]
            out.Bytes({0xFF,0x75,0x24,0xFF,0x75,0x3C});            // push head; push ring
            out.AbsoluteCall(reinterpret_cast<uintptr_t>(&ChooseRecord));
            out.Bytes({0x83,0xC4,0x08,0x89,0x45,0x1C});            // add esp,8; save result as saved eax
            out.Bytes({0x0F,0xAE,0x0C,0x24,0x8B,0xE5,0x61,0x9D}); // fxrstor; restore stack/GPRs/flags
            out.Bytes({0x85,0xC0});                                // test eax,eax
            const size_t no_custom_jump = out.ConditionalJump(0x84);
            out.Bytes({0x8B,0xF0,0x83,0xC4,0x10});                 // esi=result; discard four saves
            const size_t result_jump = out.RelativeJump(0xE9);

            const size_t no_custom = out.offset;
            out.Bytes({0x59,0x5A,0x5F,0x5E});                      // restore original ecx,edx,edi,esi
            out.Bytes({0x8B,0x42,0x08,0x48,0x21,0xD8});            // mov eax,[edx+8]; dec; and eax,ebx
            out.Bytes({0xF3,0x0F,0x10,0x0C,0x24,0x8B,0x04,0x87}); // movss xmm1,[esp]; mov eax,[edi+eax*4]
            out.Bytes({0x80,0xB8,0xA4,0x00,0x00,0x00,0x00});     // cmp byte [eax+0xA4],0
            out.Bytes({0x8B,0x7C,0x24,0x08});                      // mov edi,[esp+8]
            const size_t native_branch = out.ConditionalJump(0x85);
            const size_t native_jump = out.RelativeJump(0xE9);

            out.FixRelative(no_custom_jump, reinterpret_cast<uintptr_t>(cave + no_custom));
            out.FixRelative(result_jump, selector_return);
            out.FixRelative(native_branch, branch_527);
            out.FixRelative(native_jump, branch_7e2);
            return out.offset <= 512;
        }

        inline bool WriteBytes(uintptr_t address, const void* bytes, size_t length)
        {
            DWORD old_protection = 0;
            if (!VirtualProtect(reinterpret_cast<void*>(address), length,
                PAGE_EXECUTE_READWRITE, &old_protection)) return false;
            std::memcpy(reinterpret_cast<void*>(address), bytes, length);
            const BOOL flushed = FlushInstructionCache(GetCurrentProcess(),
                reinterpret_cast<void*>(address), length);
            DWORD ignored = 0;
            const BOOL restored = VirtualProtect(reinterpret_cast<void*>(address), length,
                old_protection, &ignored);
            if (!flushed || !restored)
                ragebot_diagnostics::Log("Backtrack Fix wrote code but cache/protection restore reported flush=%d restore=%d",
                    flushed != FALSE, restored != FALSE);
            // The bytes are already written; report success so callers never
            // free a cave that the target may now be jumping to.
            return true;
        }

        inline bool InstallSelector()
        {
            selector_site = FindUniqueSignature(SelectorSignature);
            record_valid = FindUniqueSignature(RecordValidSignature);
            record_expired = FindUniqueSignature(RecordExpiredSignature);
            const uintptr_t return_signature = FindUniqueSignature(SelectorReturnSignature);
            if (!selector_site || !record_valid || !record_expired || !return_signature)
            {
                ragebot_diagnostics::Log("Backtrack Fix disabled: selector signatures were missing or ambiguous");
                return false;
            }

            selector_return = return_signature + 15;
            if (!InImage(selector_site, SelectorPatchSize) || !InImage(record_valid)
                || !InImage(record_expired) || !InImage(selector_return))
            {
                ragebot_diagnostics::Log("Backtrack Fix disabled: a resolved code address is outside the target image");
                return false;
            }

            uint8_t displaced[SelectorPatchSize]{};
            if (!ReadMemory(selector_site, displaced, sizeof(displaced))
                || displaced[32] != 0x75 || displaced[34] != 0xE9)
            {
                ragebot_diagnostics::Log("Backtrack Fix disabled: selector branch layout did not match the expected x86 build");
                return false;
            }
            int8_t branch_527_displacement = 0;
            int32_t branch_7e2_displacement = 0;
            std::memcpy(&branch_527_displacement, displaced + 33, sizeof(branch_527_displacement));
            std::memcpy(&branch_7e2_displacement, displaced + 35, sizeof(branch_7e2_displacement));
            branch_527 = static_cast<uintptr_t>(static_cast<intptr_t>(selector_site + 34) + branch_527_displacement);
            branch_7e2 = static_cast<uintptr_t>(static_cast<intptr_t>(selector_site + 39) + branch_7e2_displacement);
            if (!InImage(branch_527) || !InImage(branch_7e2))
            {
                ragebot_diagnostics::Log("Backtrack Fix disabled: original selector branches leave the target image");
                return false;
            }

            // A second/third-party patch at this site is never overwritten.
            if (displaced[0] == 0xE9)
            {
                ragebot_diagnostics::Log("Backtrack Fix disabled: selector site is already detoured");
                return false;
            }
            std::memcpy(original_selector, displaced, sizeof(original_selector));

            HMODULE lifetime = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&ChooseRecord), &lifetime))
            {
                ragebot_diagnostics::Log("Backtrack Fix callback module pin failed error=%lu", GetLastError());
                return false;
            }

            code_cave = static_cast<uint8_t*>(VirtualAlloc(nullptr, 512,
                MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
            if (!code_cave)
            {
                ragebot_diagnostics::Log("Backtrack Fix code-cave allocation failed error=%lu", GetLastError());
                return false;
            }
            if (!BuildCodeCave(code_cave))
            {
                VirtualFree(code_cave, 0, MEM_RELEASE);
                code_cave = nullptr;
                ragebot_diagnostics::Log("Backtrack Fix code-cave generation failed");
                return false;
            }
            FlushInstructionCache(GetCurrentProcess(), code_cave, 512);

            uint8_t current_selector[SelectorPatchSize]{};
            if (!ReadMemory(selector_site, current_selector, sizeof(current_selector))
                || std::memcmp(current_selector, original_selector, sizeof(original_selector)) != 0)
            {
                VirtualFree(code_cave, 0, MEM_RELEASE);
                code_cave = nullptr;
                ragebot_diagnostics::Log("Backtrack Fix disabled: selector bytes changed during setup");
                return false;
            }

            uint8_t patch[SelectorPatchSize];
            std::memset(patch, 0x90, sizeof(patch));
            patch[0] = 0xE9;
            const int32_t relative = static_cast<int32_t>(
                reinterpret_cast<uintptr_t>(code_cave) - (selector_site + 5));
            std::memcpy(patch + 1, &relative, sizeof(relative));
            if (!WriteBytes(selector_site, patch, sizeof(patch)))
            {
                VirtualFree(code_cave, 0, MEM_RELEASE);
                code_cave = nullptr;
                ragebot_diagnostics::Log("Backtrack Fix selector patch write/restore failed error=%lu", GetLastError());
                return false;
            }
            installed.store(true, std::memory_order_release);
            ragebot_diagnostics::Log("Backtrack Fix selector installed at 0x%08lX; unsafe records fall back to native",
                static_cast<unsigned long>(selector_site));
            return true;
        }
    }

    inline bool Install()
    {
        if (detail::installed.load(std::memory_order_acquire)) return true;
        return detail::InstallSelector();
    }

    inline void Shutdown()
    {
        if (!detail::installed.load(std::memory_order_acquire)) return;
        uint8_t current[5]{};
        if (detail::ReadMemory(detail::selector_site, current, sizeof(current)) && current[0] == 0xE9)
        {
            int32_t relative = 0;
            std::memcpy(&relative, current + 1, sizeof(relative));
            const uintptr_t destination = static_cast<uintptr_t>(
                static_cast<intptr_t>(detail::selector_site + 5) + relative);
            if (destination == reinterpret_cast<uintptr_t>(detail::code_cave)
                && !detail::WriteBytes(detail::selector_site, detail::original_selector,
                    sizeof(detail::original_selector)))
            {
                ragebot_diagnostics::Log("Backtrack Fix shutdown could not restore selector; keeping cave alive");
                return;
            }
        }
        detail::installed.store(false, std::memory_order_release);
        // Do not free the cave during process teardown: another engine thread
        // may already be executing it. The OS reclaims it with the process.
        ragebot_diagnostics::Log("Backtrack Fix selector restored; teardown cave retained for in-flight calls");
    }
}

#endif
::memory_order_release);
        // Do not free the cave during process teardown: another engine thread
        // may already be executing it. The OS reclaims it with the process.
        ragebot_diagnostics::Log("Backtrack Fix selector restored; teardown cave retained for in-flight calls");
    }
}

#endif
