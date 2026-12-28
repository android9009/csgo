#include "nl_patches.h"

#include <Windows.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include "FindPattern.h"
#include "nl_stub_bytes.h"

// The cheat maps its image as one region at a fixed base; the rest of this
// project already relies on that (see the 0x412A0000 / 0x41BDF608 checks in
// setup_hooks.cpp and the RVAs in nl_imgui.h). Every site is still resolved
// through a pattern and validated against the expected bytes before it is
// touched, so a shifted build fails cleanly instead of corrupting anything.
namespace
{
    constexpr uintptr_t kImageBase = 0x412A0000;
    constexpr size_t    kImageSize = 0x3501000;
    constexpr uint8_t   kWild      = 0xCC;

    // ------------------------------------------------------------- signatures
    // defensive gate: 80 3D ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 83 3D ?? ?? ?? ?? 00
    //                 0F 8E ?? ?? ?? ?? B3 01
    constexpr uint8_t kSigGate[] = {
        0x80, 0x3D, kWild, kWild, kWild, kWild, 0x00,
        0x0F, 0x84, kWild, kWild, kWild, kWild,
        0x83, 0x3D, kWild, kWild, kWild, kWild, 0x00,
        0x0F, 0x8E, kWild, kWild, kWild, kWild, 0xB3, 0x01
    };
    // dec edi / cmp edi,[threshold] / jg
    constexpr uint8_t kSigDepth[] = {
        0x4F, 0x3B, 0x3D, kWild, kWild, kWild, kWild,
        0x0F, 0x8F, kWild, kWild, kWild, kWild, 0x8B, 0x45
    };
    // mov byte [esi+0x1A],1 / jmp
    constexpr uint8_t kSigArm[] = { 0xC6, 0x46, 0x1A, 0x01, 0xE9, kWild, kWild, kWild, kWild };
    // mov eax,[esi+0xC] / mov byte [eax+0x1A],0 / ...
    constexpr uint8_t kSigClear[] = {
        0x8B, 0x46, 0x0C, 0xC6, 0x40, 0x1A, 0x00,
        0x8B, 0x46, 0x40, 0x8B, 0x40, 0x04,
        0x80, 0xBE, 0x86, 0x00, 0x00, 0x00, 0x00
    };
    // the record ring table global
    constexpr uint8_t kSigRing[] = {
        0x89, 0x86, 0xB0, 0x00, 0x00, 0x00, 0xA1, kWild, kWild, kWild, kWild,
        0x89, 0x86, 0xAC, 0x00, 0x00, 0x00
    };
    // record selection entry, 39 bytes get replaced
    constexpr uint8_t kSigSelect[] = {
        0xF6, 0x81, 0xB0, 0x00, 0x00, 0x00, 0x08,
        0xF3, 0x0F, 0x10, 0x0C, 0x24,
        0x0F, 0x85, kWild, kWild, kWild, kWild,
        0x8B, 0x04, 0x87,
        0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00
    };
    // entity index capture, 5 bytes ("cmp eax,41h / jb") get replaced
    constexpr uint8_t kSigEix[] = {
        0x8D, 0x59, 0x08, 0x8B, 0x41, 0x08, 0x89, 0xD9, 0xFF, 0x50, 0x28,
        0x83, 0xF8, 0x41
    };
    // fallback selection, 6 bytes get replaced
    constexpr uint8_t kSigFallback[] = {
        0x8B, 0x0D, kWild, kWild, kWild, kWild,
        0x8D, 0x87, 0xA4, 0x00, 0x00, 0x00,
        0xF3, 0x0F, 0x10, 0x87, 0x94, 0x00, 0x00, 0x00
    };
    // record_valid(record*)
    constexpr uint8_t kSigValid[] = {
        0x83, 0x79, 0x10, 0x02, 0x73, 0x03, 0x31, 0xC0, 0xC3, 0x56, 0x8B, 0x41, 0x0C
    };
    // record_expired(record*)
    constexpr uint8_t kSigExpired[] = {
        0x56, 0xA1, kWild, kWild, kWild, kWild, 0x89, 0xC2, 0xC1, 0xEA, 0x1F, 0x01, 0xC2, 0xD1, 0xFA
    };
    // viera "preserve valid records": A9 08 08 00 00 / jne +0F / inc eax
    constexpr uint8_t kSigPreserve[] = {
        0xA9, 0x08, 0x08, 0x00, 0x00, 0x75, 0x0F, 0x43
    };
    // viera "skip break distance check": both lagrecord_within_break_distance
    // call sites inside the record scan
    constexpr uint8_t kSigBreakDistA[] = {
        0x49, 0x21, 0xD9, 0x8B, 0x0C, 0x88,
        0xE8, kWild, kWild, kWild, kWild,
        0x84, 0xC0, 0x0F, 0x84
    };
    constexpr uint8_t kSigBreakDistB[] = {
        0x48, 0x21, 0xD8, 0x8B, 0x0C, 0x81,
        0xE8, kWild, kWild, kWild, kWild,
        0x84, 0xC0, 0x74
    };

    // return site of the call whose result is the chosen record
    constexpr uint8_t kSigRet[] = {
        0xFF, 0x74, 0x24, kWild, 0xFF, 0x74, 0x24, kWild, 0xE8, kWild, kWild, kWild, kWild,
        0x89, 0xC6, 0x8B, 0x4C, 0x24, 0x0C, 0x31, 0xE1
    };

    // ------------------------------------------------------------- state
    struct saved_patch
    {
        uintptr_t address;
        std::vector<uint8_t> bytes;
    };

    std::vector<saved_patch> g_saved;
    void* g_defensive_cave = nullptr;
    void* g_record_cave = nullptr;
    bool g_applied = false;

    void log_line(const char* text)
    {
        OutputDebugStringA("[nl patches] ");
        OutputDebugStringA(text);
        OutputDebugStringA("\n");
    }

    void log_address(const char* label, uintptr_t value)
    {
        char buffer[96];
        wsprintfA(buffer, "[nl patches] %s=0x%08lX", label,
                  static_cast<unsigned long>(value));
        OutputDebugStringA(buffer);
        OutputDebugStringA("\n");
    }

    // ------------------------------------------------------------- memory
    uint32_t read_u32(uintptr_t address)
    {
        uint32_t value = 0;
        std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
        return value;
    }

    int32_t read_i32(uintptr_t address)
    {
        int32_t value = 0;
        std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
        return value;
    }

    int8_t read_i8(uintptr_t address)
    {
        int8_t value = 0;
        std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
        return value;
    }

    uintptr_t find(const uint8_t* pattern, size_t size)
    {
        return reinterpret_cast<uintptr_t>(FindPattern(
            reinterpret_cast<void*>(kImageBase), kImageSize,
            const_cast<PBYTE>(pattern), size, kWild, 0));
    }

    bool equals_at(uintptr_t address, const uint8_t* expected, size_t size)
    {
        uint8_t current = 0;
        for (size_t i = 0; i < size; ++i)
        {
            std::memcpy(&current, reinterpret_cast<const void*>(address + i), 1);
            if (current != expected[i])
                return false;
        }
        return true;
    }

    bool write_protected(uintptr_t address, const void* data, size_t size)
    {
        DWORD old_protect = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(address), size,
                            PAGE_EXECUTE_READWRITE, &old_protect))
            return false;

        std::memcpy(reinterpret_cast<void*>(address), data, size);

        DWORD ignored = 0;
        VirtualProtect(reinterpret_cast<void*>(address), size, old_protect, &ignored);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), size);
        return true;
    }

    bool remember(uintptr_t address, size_t size)
    {
        saved_patch patch{ address, {} };
        patch.bytes.resize(size);
        std::memcpy(patch.bytes.data(), reinterpret_cast<const void*>(address), size);
        g_saved.push_back(std::move(patch));
        return true;
    }

    bool patch_bytes(uintptr_t address, const uint8_t* bytes, size_t size)
    {
        remember(address, size);
        return write_protected(address, bytes, size);
    }

    // E9 rel32 followed by NOPs: the jump always covers whole instructions
    bool patch_jump(uintptr_t site, size_t size, uintptr_t target)
    {
        std::vector<uint8_t> bytes(size, 0x90);
        if (size < 5)
            return false;

        bytes[0] = 0xE9;
        const auto displacement = static_cast<uint32_t>(target - (site + 5));
        bytes[1] = static_cast<uint8_t>(displacement & 0xFF);
        bytes[2] = static_cast<uint8_t>((displacement >> 8) & 0xFF);
        bytes[3] = static_cast<uint8_t>((displacement >> 16) & 0xFF);
        bytes[4] = static_cast<uint8_t>((displacement >> 24) & 0xFF);

        return patch_bytes(site, bytes.data(), bytes.size());
    }

    // ------------------------------------------------------------- defensive
    struct defensive_sites_t
    {
        uintptr_t gate = 0;
        uintptr_t gate_je = 0;
        uintptr_t gate_disp = 0;
        uintptr_t gate_after = 0;
        uintptr_t depth = 0;
        uintptr_t depth_end = 0;
        uintptr_t arm = 0;
        uintptr_t clear = 0;
        uintptr_t clear_after = 0;
        // address of the backtrack depth threshold global, *not* its value:
        // stub A loads it with `mov eax, [imm32]` and subtracts the early ticks
        // at runtime, so the game keeps owning the variable.
        uint32_t threshold_global = 0;
    };

    bool resolve_defensive(defensive_sites_t& s)
    {
        const uintptr_t gate = find(kSigGate, sizeof(kSigGate));
        const uintptr_t depth = find(kSigDepth, sizeof(kSigDepth));
        const uintptr_t arm = find(kSigArm, sizeof(kSigArm));
        const uintptr_t clear = find(kSigClear, sizeof(kSigClear));

        if (!gate || !depth || !arm || !clear)
        {
            log_line("defensive timing: pattern missing, skipped");
            return false;
        }

        static constexpr uint8_t kExpectGateJe[] = { 0x0F, 0x84 };
        static constexpr uint8_t kExpectDepth[] = { 0x4F, 0x3B, 0x3D };
        static constexpr uint8_t kExpectArm[] = { 0xC6, 0x46, 0x1A, 0x01, 0xE9 };
        static constexpr uint8_t kExpectClear[] = { 0x8B, 0x46, 0x0C, 0xC6, 0x40, 0x1A, 0x00 };

        if (!equals_at(gate + 7, kExpectGateJe, sizeof(kExpectGateJe)) ||
            !equals_at(depth, kExpectDepth, sizeof(kExpectDepth)) ||
            !equals_at(arm, kExpectArm, sizeof(kExpectArm)) ||
            !equals_at(clear, kExpectClear, sizeof(kExpectClear)))
        {
            log_line("defensive timing: unexpected bytes at a site, skipped");
            return false;
        }

        s.gate = gate;
        s.gate_je = gate + 7;
        s.gate_disp = gate + 9;
        s.gate_after = gate + 13;
        s.depth = depth;
        s.depth_end = depth + 13;
        s.arm = arm;
        s.clear = clear;
        s.clear_after = clear + 7;

        // dec edi (1 byte) / cmp edi,[disp32] (2 bytes) / jg rel32 (6 bytes):
        // the absolute operand therefore sits three bytes into the block.
        s.threshold_global = read_u32(depth + 3);
        if (s.threshold_global < 0x40000000 || s.threshold_global >= 0x50000000)
        {
            log_line("defensive timing: threshold global looks wrong, skipped");
            return false;
        }
        return true;
    }

    bool apply_defensive_timing()
    {
        defensive_sites_t sites;
        if (!resolve_defensive(sites))
            return false;

        auto* cave = static_cast<uint8_t*>(VirtualAlloc(
            nullptr, nl_stubs::kDefCaveSize, MEM_COMMIT | MEM_RESERVE,
            PAGE_EXECUTE_READWRITE));
        if (!cave)
        {
            log_line("defensive timing: VirtualAlloc failed");
            return false;
        }

        const uintptr_t cave_base = reinterpret_cast<uintptr_t>(cave);
        nl_stubs::defensive_sites_t stub_sites{};
        stub_sites.epilogue = sites.depth_end;
        stub_sites.arm = sites.arm;
        stub_sites.after_clear = sites.clear_after;
        stub_sites.after_gate = sites.gate_after;
        nl_stubs::build_defensive(cave, sites.threshold_global, stub_sites);
        FlushInstructionCache(GetCurrentProcess(), cave, nl_stubs::kDefCaveSize);

        const bool ok =
            patch_jump(sites.depth, 13,
                       nl_stubs::defensive_entry(cave_base, 0)) &&
            patch_jump(sites.arm, 9,
                       nl_stubs::defensive_entry(cave_base, 1)) &&
            patch_jump(sites.clear, 7,
                       nl_stubs::defensive_entry(cave_base, 2));

        if (!ok)
        {
            log_line("defensive timing: patch write failed");
            VirtualFree(cave, 0, MEM_RELEASE);
            return false;
        }

        // "defensive on backtrack": point the taken branch of the gate at the
        // forced arm stub instead of the native target
        {
            const auto displacement = static_cast<uint32_t>(
                nl_stubs::defensive_entry(cave_base, 3) - sites.gate_after);
            const uint8_t bytes[4] = {
                static_cast<uint8_t>(displacement & 0xFF),
                static_cast<uint8_t>((displacement >> 8) & 0xFF),
                static_cast<uint8_t>((displacement >> 16) & 0xFF),
                static_cast<uint8_t>((displacement >> 24) & 0xFF)
            };
            patch_bytes(sites.gate_disp, bytes, sizeof(bytes));
        }

        g_defensive_cave = cave;
        log_address("defensive timing installed, threshold global", sites.threshold_global);
        return true;
    }

    // ------------------------------------------------------------- viera patches
    // Closing the hole in the record scan that drops records the server still
    // woulg have vouched for, plus the break-distance call that adds a delay
    // before a backtrack record can be used.
    bool apply_viera_extras()
    {
        bool any = false;

        const uintptr_t preserve = find(kSigPreserve, sizeof(kSigPreserve));
        if (preserve)
        {
            // jne +0F keeps the "valid" record; jne +0 shortens the branch so
            // the record is kept instead of being skipped.
            static constexpr uint8_t kExpect[] = { 0x0F, 0x43 };
            if (equals_at(preserve + 6, kExpect, sizeof(kExpect)))
            {
                const uint8_t zero = 0x00;
                if (patch_bytes(preserve + 6, &zero, 1))
                {
                    log_address("preserve valid records installed, site", preserve);
                    any = true;
                }
            }
            else
            {
                log_line("preserve valid records: unexpected bytes, skipped");
            }
        }
        else
        {
            log_line("preserve valid records: pattern missing, skipped");
        }

        // call lagrecord_within_break_distance -> mov al,0 / nop*3, i.e. the
        // distance check never breaks a record selection
        static constexpr uint8_t kBreakDistPatch[] = { 0xB0, 0x00, 0x90, 0x90, 0x90 };
        const uintptr_t break_dist[2] = {
            find(kSigBreakDistA, sizeof(kSigBreakDistA)),
            find(kSigBreakDistB, sizeof(kSigBreakDistB))
        };
        const char* const names[2] = { "break distance A", "break distance B" };
        for (int i = 0; i < 2; ++i)
        {
            const uintptr_t site = break_dist[i];
            if (!site)
            {
                log_line("break distance: one pattern missing, that site skipped");
                continue;
            }
            const uint8_t* current = reinterpret_cast<const uint8_t*>(site + 6);
            if (current[0] != 0xE8)
            {
                log_line("break distance: unexpected bytes, site skipped");
                continue;
            }
            if (patch_bytes(site + 6, kBreakDistPatch, sizeof(kBreakDistPatch)))
            {
                log_address(names[i], site);
                any = true;
            }
        }

        return any;
    }

    // ------------------------------------------------------------- record selection
    // The stub keys off two arrays that live inside the same allocation:
    // `is_firing[65]` and `thirdperson_recoil[65]`. They stay zero here, which
    // means:
    //   * the "target is firing" branch never triggers, so the deep backtrack
    //     path runs for every player - that is the aggressive behaviour we
    //     want for a patch-only build,
    //   * the recoil stub is not installed at all (it would write zero), so the
    //     animfix half of the Lua port stays out until the per-command fill is
    //     done natively.
    // Filling them needs a CreateMove hook plus the weapon / entity offsets,
    // which is a separate piece of work.
    bool apply_record_selection()
    {
        const uintptr_t select_site = find(kSigSelect, sizeof(kSigSelect));
        const uintptr_t eix = find(kSigEix, sizeof(kSigEix));
        const uintptr_t fallback = find(kSigFallback, sizeof(kSigFallback));
        const uintptr_t valid = find(kSigValid, sizeof(kSigValid));
        const uintptr_t expired = find(kSigExpired, sizeof(kSigExpired));
        const uintptr_t ret = find(kSigRet, sizeof(kSigRet));

        if (!select_site || !eix || !valid || !expired || !ret)
        {
            log_line("record selection: pattern missing, skipped");
            return false;
        }

        // the first 29 bytes of the selection site are fixed, the tail is the
        // conditional branch the stub replays itself
        static constexpr uint8_t kExpectSelect[] = {
            0xF6, 0x81, 0xB0, 0x00, 0x00, 0x00, 0x08,
            0xF3, 0x0F, 0x10, 0x0C, 0x24,
            0x0F, 0x85,
            0x8B, 0x04, 0x87,
            0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00,
            0x8B, 0x7C, 0x24, 0x08, 0x75
        };
        static constexpr uint8_t kExpectEix[] = { 0x83, 0xF8, 0x41, 0x72 };
        static constexpr uint8_t kExpectFallback[] = { 0x8B, 0x0D };

        if (!equals_at(select_site, kExpectSelect, sizeof(kExpectSelect)) ||
            !equals_at(eix + 11, kExpectEix, sizeof(kExpectEix)))
        {
            log_line("record selection: unexpected bytes at a site, skipped");
            return false;
        }

        const uintptr_t eix_site = eix + 11;
        const uintptr_t addr_527 = select_site + 34 + static_cast<uintptr_t>(
            static_cast<intptr_t>(read_i8(select_site + 33)));
        const uintptr_t addr_7e2 = select_site + 39 + static_cast<uintptr_t>(
            static_cast<intptr_t>(read_i32(select_site + 35)));

        nl_stubs::record_sites_t sites{};
        sites.cmd_ctx = read_u32(addr_7e2 + 8);
        sites.valid = valid;
        sites.expired = expired;
        sites.ret_addr = ret + 15;
        sites.addr_527 = addr_527;
        sites.addr_7e2 = addr_7e2;
        sites.eix_after = eix_site + 5;
        sites.eix_short = eix_site + 5 + 0x26;
        sites.fallback_global = fallback ? read_u32(fallback + 2) : 0;
        sites.fallback_site = fallback;
        sites.recoil_site = 0;

        auto* cave = static_cast<uint8_t*>(VirtualAlloc(
            nullptr, nl_stubs::kRecordCaveSize, MEM_COMMIT | MEM_RESERVE,
            PAGE_EXECUTE_READWRITE));
        if (!cave)
        {
            log_line("record selection: VirtualAlloc failed");
            return false;
        }

        // the cave is one allocation: stub at 0x000, entity index dword at
        // 0x26E, capture stub at 0x272, fallback at 0x290, the two arrays at
        // 0x3B0 / 0x4B8
        std::memset(cave, 0, nl_stubs::kRecordCaveSize);
        nl_stubs::build_select(cave, sites);
        nl_stubs::build_eix(cave, sites);
        if (fallback)
        {
            nl_stubs::build_fallback(cave, sites);
        }
        FlushInstructionCache(GetCurrentProcess(), cave, nl_stubs::kRecordCaveSize);

        const uintptr_t cave_base = reinterpret_cast<uintptr_t>(cave);
        bool ok = patch_jump(eix_site, 5, cave_base + nl_stubs::kEixOff) &&
                  patch_jump(select_site, 39, cave_base + nl_stubs::kSelectOff);

        if (ok && fallback && equals_at(fallback, kExpectFallback, sizeof(kExpectFallback)))
        {
            ok = patch_jump(fallback, 6, cave_base + nl_stubs::kFallbackOff);
        }

        if (!ok)
        {
            log_line("record selection: patch write failed");
            VirtualFree(cave, 0, MEM_RELEASE);
            return false;
        }

        g_record_cave = cave;
        log_address("record selection installed, site", select_site);
        log_line(fallback
            ? "record selection: fallback path patched too"
            : "record selection: no fallback site in this build");
        return true;
    }
} // namespace

void apply_nl_patches()
{
    if (g_applied)
        return;
    g_applied = true;

    const bool defensive = apply_defensive_timing();
    const bool selection = apply_record_selection();
    const bool extras = apply_viera_extras();

    if (!defensive && !selection && !extras)
        log_line("nothing was patched");
}

void revert_nl_patches()
{
    if (!g_applied)
        return;
    g_applied = false;

    for (auto it = g_saved.rbegin(); it != g_saved.rend(); ++it)
    {
        if (!it->bytes.empty())
            write_protected(it->address, it->bytes.data(), it->bytes.size());
    }
    g_saved.clear();

    if (g_defensive_cave)
    {
        VirtualFree(g_defensive_cave, 0, MEM_RELEASE);
        g_defensive_cave = nullptr;
    }
    if (g_record_cave)
    {
        VirtualFree(g_record_cave, 0, MEM_RELEASE);
        g_record_cave = nullptr;
    }

    log_line("reverted");
}
