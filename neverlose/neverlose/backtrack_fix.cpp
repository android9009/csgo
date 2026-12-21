#include "backtrack_fix.h"
#include "ragebot_diagnostics.h"
#include <Windows.h>
#include <cstdint>
#include <cstring>

// Native port of the record-selection part of "viera utils" (Lua). Its
// signature scans and code caves become fixed nl.bin addresses here, as in
// the other native patches in this project. Every site is checked against its
// signature before the first byte is written, so a different build does
// nothing instead of corrupting code.
namespace backtrack_fix
{
    namespace
    {
        // Each site is in nl.bin (image base 0x412A0000).
        constexpr uintptr_t RecordSelectSite = 0x4148F4E1;   // 39 bytes = 8 whole instructions
        constexpr size_t RecordSelectSpan = 39;
        constexpr uintptr_t FallbackSite = 0x4148F57C;       // mov ecx,[g_pdc], 6 bytes
        constexpr size_t FallbackSpan = 6;
        constexpr uintptr_t FnValid = 0x413FE710;
        constexpr uintptr_t FnExpired = 0x413F6D50;
        constexpr uintptr_t ReturnBase = 0x4148F2A0;         // return point is ReturnBase + 15
        constexpr uintptr_t BreakDistanceCall1 = 0x4148F43B; // signature start; E8 call at +6
        constexpr uintptr_t BreakDistanceCall2 = 0x4148F7A5; // signature start; E8 call at +6
        constexpr uintptr_t PreserveValidJump = 0x4148F52E;  // signature start; jne displacement at +6

        constexpr size_t RecordSelectCaveOffset = 0x000;
        constexpr size_t FallbackCaveOffset = 0x290;
        constexpr size_t CaveSize = 0x1000;

        // -1 matches any byte.
        constexpr int RecordSelectGuard[] = {
            0xF6,0x81,0xB0,0,0,0,0x08, 0xF3,0x0F,0x10,0x0C,0x24, 0x0F,0x85,-1,-1,-1,-1,
            0x8B,0x04,0x87, 0x80,0xB8,0xA4,0,0,0,0 };
        constexpr int FallbackGuard[] = {
            0x8B,0x0D,-1,-1,-1,-1, 0x8D,0x87,0xA4,0,0,0, 0xF3,0x0F,0x10,0x87,0x94,0,0,0 };
        constexpr int FnValidGuard[] = {
            0x83,0x79,0x10,0x02,0x73,0x03,0x31,0xC0,0xC3,0x56,0x8B,0x41,0x0C };
        constexpr int FnExpiredGuard[] = {
            0x56,0xA1,-1,-1,-1,-1,0x89,0xC2,0xC1,0xEA,0x1F,0x01,0xC2,0xD1,0xFA };
        constexpr int ReturnGuard[] = {
            0xFF,0x74,0x24,-1,0xFF,0x74,0x24,-1,0xE8,-1,-1,-1,-1,0x89,0xC6,0x8B,0x4C,0x24,0x0C,0x31,0xE1 };
        constexpr int BreakDistanceGuard1[] = {
            0x49,0x21,0xD9,0x8B,0x0C,0x88,0xE8,-1,-1,-1,-1,0x84,0xC0,0x0F,0x84 };
        constexpr int BreakDistanceGuard2[] = {
            0x48,0x21,0xD8,0x8B,0x0C,0x81,0xE8,-1,-1,-1,-1,0x84,0xC0,0x74 };
        constexpr int PreserveValidGuard[] = {
            0xA9,0x08,0x08,0x00,0x00,0x75,0x0F,0x43 };

        // Machine code from the viera caves. Placeholder fields are filled at install.
        constexpr uint8_t RecordSelectCode[] = {
            0x56, 0x57, 0x52, 0x51, 0x8B, 0x74, 0x24, 0x18, 0x8B, 0x46, 0x0C, 0x03, 0x46, 0x10, 0x48, 0x8B,
            0x72, 0x08, 0x4E, 0x21, 0xF0, 0x8B, 0x34, 0x87, 0xA1, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x80, 0x6C,
            0x01, 0x00, 0x00, 0x3B, 0x81, 0x84, 0x00, 0x00, 0x00, 0x0F, 0x84, 0x03, 0x01, 0x00, 0x00, 0xA1,
            0x00, 0x00, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x04, 0x85, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x57, 0xC9,
            0x0F, 0x2E, 0xC1, 0x0F, 0x87, 0xA4, 0x00, 0x00, 0x00, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
            0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
            0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x8B, 0x0C, 0x24, 0xF3, 0x0F, 0x10, 0x01, 0xF3, 0x0F,
            0x5C, 0x06, 0xF3, 0x0F, 0x59, 0xC0, 0xF3, 0x0F, 0x10, 0x49, 0x04, 0xF3, 0x0F, 0x5C, 0x4E, 0x04,
            0xF3, 0x0F, 0x59, 0xC9, 0xF3, 0x0F, 0x58, 0xC1, 0xF3, 0x0F, 0x10, 0x49, 0x08, 0xF3, 0x0F, 0x5C,
            0x4E, 0x08, 0xF3, 0x0F, 0x59, 0xC9, 0xF3, 0x0F, 0x58, 0xC1, 0xF3, 0x0F, 0x51, 0xC0, 0x0F, 0x2E,
            0x05, 0x00, 0x00, 0x00, 0x00, 0x73, 0x46, 0xF3, 0x0F, 0x10, 0x41, 0x68, 0xF3, 0x0F, 0x5C, 0x46,
            0x68, 0x0F, 0x2E, 0x05, 0x00, 0x00, 0x00, 0x00, 0x76, 0x08, 0xF3, 0x0F, 0x5C, 0x05, 0x00, 0x00,
            0x00, 0x00, 0xF3, 0x0F, 0x10, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x2E, 0xC8, 0x76, 0x08, 0xF3,
            0x0F, 0x58, 0x05, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x57, 0xC9, 0xF3, 0x0F, 0x5C, 0xC8, 0xF3, 0x0F,
            0x5F, 0xC1, 0x0F, 0x2E, 0x05, 0x00, 0x00, 0x00, 0x00, 0x77, 0x02, 0xEB, 0x03, 0x8B, 0x34, 0x24,
            0x8B, 0x4C, 0x24, 0x18, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xD0, 0x84, 0xC0, 0x74, 0x0F, 0x8B,
            0xCE, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xD0, 0x84, 0xC0, 0x75, 0x02, 0xEB, 0x1C, 0x8B, 0x54,
            0x24, 0x04, 0x8B, 0x7C, 0x24, 0x08, 0x8B, 0x44, 0x24, 0x18, 0x8B, 0x48, 0x0C, 0x03, 0x48, 0x10,
            0x49, 0x8B, 0x42, 0x08, 0x48, 0x21, 0xC1, 0x8B, 0x34, 0x8F, 0x83, 0xC4, 0x10, 0xE9, 0x00, 0x00,
            0x00, 0x00, 0x59, 0x5A, 0x5F, 0x5E, 0x8B, 0x42, 0x08, 0x48, 0x21, 0xD8, 0xF3, 0x0F, 0x10, 0x0C,
            0x24, 0x8B, 0x04, 0x87, 0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x7C, 0x24, 0x08, 0x0F,
            0x85, 0x00, 0x00, 0x00, 0x00, 0xE9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x41, 0x00, 0x00,
            0x34, 0x43, 0x00, 0x00, 0x34, 0xC3, 0x00, 0x00, 0xB4, 0x43,
        };
        constexpr uint8_t FallbackCode[] = {
            0x51, 0x52, 0x8B, 0xC3, 0x8B, 0x55, 0x08, 0x4A, 0x21, 0xD0, 0x8B, 0x55, 0x04, 0x8B, 0x14, 0x82,
            0x52, 0xA1, 0x00, 0x00, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x04, 0x85, 0x00, 0x00, 0x00, 0x00, 0x0F,
            0x57, 0xC9, 0x0F, 0x2E, 0xC1, 0x0F, 0x87, 0x9E, 0x00, 0x00, 0x00, 0x90, 0x90, 0x90, 0x90, 0x90,
            0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x8B,
            0x0C, 0x24, 0xF3, 0x0F, 0x10, 0x01, 0xF3, 0x0F, 0x5C, 0x07, 0xF3, 0x0F, 0x59, 0xC0, 0xF3, 0x0F,
            0x10, 0x49, 0x04, 0xF3, 0x0F, 0x5C, 0x4F, 0x04, 0xF3, 0x0F, 0x59, 0xC9, 0xF3, 0x0F, 0x58, 0xC1,
            0xF3, 0x0F, 0x10, 0x49, 0x08, 0xF3, 0x0F, 0x5C, 0x4F, 0x08, 0xF3, 0x0F, 0x59, 0xC9, 0xF3, 0x0F,
            0x58, 0xC1, 0xF3, 0x0F, 0x51, 0xC0, 0x0F, 0x2E, 0x05, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x83, 0x46,
            0x00, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x41, 0x68, 0xF3, 0x0F, 0x5C, 0x47, 0x68, 0x0F, 0x2E, 0x05,
            0x00, 0x00, 0x00, 0x00, 0x76, 0x08, 0xF3, 0x0F, 0x5C, 0x05, 0x00, 0x00, 0x00, 0x00, 0xF3, 0x0F,
            0x10, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x2E, 0xC8, 0x76, 0x08, 0xF3, 0x0F, 0x58, 0x05, 0x00,
            0x00, 0x00, 0x00, 0x0F, 0x57, 0xC9, 0xF3, 0x0F, 0x5C, 0xC8, 0xF3, 0x0F, 0x5F, 0xC1, 0x0F, 0x2E,
            0x05, 0x00, 0x00, 0x00, 0x00, 0x77, 0x02, 0xEB, 0x2F, 0x8B, 0xCD, 0xB8, 0x00, 0x00, 0x00, 0x00,
            0xFF, 0xD0, 0x84, 0xC0, 0x74, 0x17, 0x8B, 0xCF, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xD0, 0x84,
            0xC0, 0x75, 0x0A, 0x8B, 0xF7, 0x83, 0xC4, 0x0C, 0xE9, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x34, 0x24,
            0x83, 0xC4, 0x0C, 0xE9, 0x00, 0x00, 0x00, 0x00, 0x83, 0xC4, 0x0C, 0x8B, 0x0D, 0x00, 0x00, 0x00,
            0x00, 0xE9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x41, 0x00, 0x00, 0x34, 0x43, 0x00, 0x00,
            0x34, 0xC3, 0x00, 0x00, 0xB4, 0x43,
        };
        static_assert(sizeof(RecordSelectCode) == 0x16A);
        static_assert(sizeof(FallbackCode) == 0x116);

        uint8_t* cave_memory = nullptr;
        uint8_t record_select_original[RecordSelectSpan]{};
        uint8_t fallback_original[FallbackSpan]{};
        uint8_t break_distance1_original[5]{};
        uint8_t break_distance2_original[5]{};
        uint8_t preserve_valid_original = 0;
        bool applied = false;
        bool failed = false;

        bool Read(uintptr_t source, void* destination, size_t bytes)
        {
            SIZE_T count = 0;
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(source), destination, bytes, &count)
                && count == bytes;
        }

        template<size_t N> bool Matches(uintptr_t address, const int (&pattern)[N])
        {
            uint8_t actual[N]{};
            if (!Read(address, actual, N)) return false;
            for (size_t i = 0; i < N; ++i)
                if (pattern[i] != -1 && actual[i] != static_cast<uint8_t>(pattern[i])) return false;
            return true;
        }

        bool GuardsMatch()
        {
            return Matches(RecordSelectSite, RecordSelectGuard)
                && Matches(FallbackSite, FallbackGuard)
                && Matches(FnValid, FnValidGuard)
                && Matches(FnExpired, FnExpiredGuard)
                && Matches(ReturnBase, ReturnGuard)
                && Matches(BreakDistanceCall1, BreakDistanceGuard1)
                && Matches(BreakDistanceCall2, BreakDistanceGuard2)
                && Matches(PreserveValidJump, PreserveValidGuard);
        }

        void Put32(uint8_t* buffer, size_t offset, uintptr_t value)
        {
            const uint32_t word = static_cast<uint32_t>(value);
            std::memcpy(buffer + offset, &word, sizeof(word));
        }

        uint32_t Get32(const uint8_t* buffer, size_t offset)
        {
            uint32_t word = 0;
            std::memcpy(&word, buffer + offset, sizeof(word));
            return word;
        }

        bool WriteCode(uintptr_t address, const uint8_t* bytes, size_t count)
        {
            DWORD old = 0;
            if (!VirtualProtect(reinterpret_cast<void*>(address), count, PAGE_EXECUTE_READWRITE, &old)) return false;
            std::memcpy(reinterpret_cast<void*>(address), bytes, count);
            DWORD ignored = 0;
            VirtualProtect(reinterpret_cast<void*>(address), count, old, &ignored);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), count);
            return true;
        }

        // Writing the saved originals back is idempotent, so this is also the
        // rollback for a partially applied install.
        void Uninstall()
        {
            WriteCode(FallbackSite, fallback_original, FallbackSpan);
            WriteCode(RecordSelectSite, record_select_original, RecordSelectSpan);
            WriteCode(BreakDistanceCall1 + 6, break_distance1_original, 5);
            WriteCode(BreakDistanceCall2 + 6, break_distance2_original, 5);
            WriteCode(PreserveValidJump + 6, &preserve_valid_original, 1);
            applied = false;
        }

        bool Install()
        {
            if (!GuardsMatch()) return false;

            // Displacements and the global address are read from nl.bin, as
            // the Lua script does at runtime.
            uint8_t record_code[RecordSelectSpan]{};
            if (!Read(RecordSelectSite, record_code, sizeof(record_code))) return false;
            const uintptr_t continue_527 = RecordSelectSite + 34 + static_cast<int8_t>(record_code[33]);
            const uintptr_t continue_7E2 = RecordSelectSite + 39 + static_cast<int32_t>(Get32(record_code, 35));
            uint32_t command_context = 0;
            if (!Read(continue_7E2 + 8, &command_context, sizeof(command_context))) return false;

            uint8_t fallback_code[FallbackSpan]{};
            if (!Read(FallbackSite, fallback_code, sizeof(fallback_code))) return false;
            const uint32_t previous_pointer = Get32(fallback_code, 2);

            uint8_t break1[5]{}, break2[5]{};
            if (!Read(BreakDistanceCall1 + 6, break1, 5) || !Read(BreakDistanceCall2 + 6, break2, 5)) return false;
            uint8_t preserve = 0;
            if (!Read(PreserveValidJump + 6, &preserve, 1)) return false;

            if (!cave_memory)
            {
                cave_memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, CaveSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                if (!cave_memory) return false;
            }
            std::memset(cave_memory, 0, CaveSize);

            const uintptr_t cave = reinterpret_cast<uintptr_t>(cave_memory) + RecordSelectCaveOffset;
            const uintptr_t cave2 = reinterpret_cast<uintptr_t>(cave_memory) + FallbackCaveOffset;
            // Zeroed firing-shot arrays: the firing-shot branch stays dormant.
            const uintptr_t entity_index = cave + 0x26E;
            const uintptr_t is_firing = cave + 0x3B0;
            const uintptr_t d_8f = cave + 0x15A;
            const uintptr_t d_180 = cave + 0x15E;
            const uintptr_t d_n180 = cave + 0x162;
            const uintptr_t d_360 = cave + 0x166;
            const uintptr_t return_point = ReturnBase + 15;

            uint8_t* code = cave_memory + RecordSelectCaveOffset;
            std::memcpy(code, RecordSelectCode, sizeof(RecordSelectCode));
            Put32(code, 0x19, command_context);
            Put32(code, 0x30, entity_index);
            Put32(code, 0x39, is_firing);
            Put32(code, 0xA1, d_8f);
            Put32(code, 0xB4, d_180);
            Put32(code, 0xBE, d_360);
            Put32(code, 0xC6, d_n180);
            Put32(code, 0xD3, d_360);
            Put32(code, 0xE5, d_8f);
            Put32(code, 0xF5, FnValid);
            Put32(code, 0x102, FnExpired);
            Put32(code, 0x12E, return_point - (cave + 0x132));
            Put32(code, 0x151, continue_527 - (cave + 0x155));
            Put32(code, 0x156, continue_7E2 - (cave + 0x15A));

            uint8_t* fallback = cave_memory + FallbackCaveOffset;
            std::memcpy(fallback, FallbackCode, sizeof(FallbackCode));
            Put32(fallback, 0x12, entity_index);
            Put32(fallback, 0x1B, is_firing);
            Put32(fallback, 0x79, cave2 + 0x106);
            Put32(fallback, 0x90, cave2 + 0x10A);
            Put32(fallback, 0x9A, cave2 + 0x112);
            Put32(fallback, 0xA2, cave2 + 0x10E);
            Put32(fallback, 0xAF, cave2 + 0x112);
            Put32(fallback, 0xC1, cave2 + 0x106);
            Put32(fallback, 0xCC, FnValid);
            Put32(fallback, 0xD9, FnExpired);
            Put32(fallback, 0xE9, return_point - (cave2 + 0xED));
            Put32(fallback, 0xF4, return_point - (cave2 + 0xF8));
            Put32(fallback, 0xFD, previous_pointer);
            Put32(fallback, 0x102, (FallbackSite + 6) - (cave2 + 0x106));

            // Save every original before the first write so rollback is safe.
            std::memcpy(record_select_original, reinterpret_cast<const void*>(RecordSelectSite), RecordSelectSpan);
            std::memcpy(fallback_original, reinterpret_cast<const void*>(FallbackSite), FallbackSpan);
            std::memcpy(break_distance1_original, break1, 5);
            std::memcpy(break_distance2_original, break2, 5);
            preserve_valid_original = preserve;

            uint8_t jump[RecordSelectSpan];
            std::memset(jump, 0x90, sizeof(jump));
            jump[0] = 0xE9;
            Put32(jump, 1, cave - (RecordSelectSite + 5));
            if (!WriteCode(RecordSelectSite, jump, RecordSelectSpan)) { Uninstall(); return false; }

            uint8_t fallback_jump[FallbackSpan];
            std::memset(fallback_jump, 0x90, sizeof(fallback_jump));
            fallback_jump[0] = 0xE9;
            Put32(fallback_jump, 1, cave2 - (FallbackSite + 5));
            if (!WriteCode(FallbackSite, fallback_jump, FallbackSpan)) { Uninstall(); return false; }

            const uint8_t no_break[5] = {0xB0, 0x00, 0x90, 0x90, 0x90};
            if (!WriteCode(BreakDistanceCall1 + 6, no_break, 5)) { Uninstall(); return false; }
            if (!WriteCode(BreakDistanceCall2 + 6, no_break, 5)) { Uninstall(); return false; }

            const uint8_t keep_valid = 0x00;
            if (!WriteCode(PreserveValidJump + 6, &keep_valid, 1)) { Uninstall(); return false; }

            applied = true;
            return true;
        }
    }

    void Sync(bool enabled)
    {
        if (enabled)
        {
            if (applied || failed) return;
            if (Install())
            {
                ragebot_diagnostics::Log("backtrack fix applied");
            }
            else
            {
                failed = true;
                ragebot_diagnostics::Log("backtrack fix not applied: nl.bin signatures differ");
            }
            return;
        }
        failed = false;
        if (applied)
        {
            Uninstall();
            ragebot_diagnostics::Log("backtrack fix removed");
        }
    }
}
