#include "backtrack_fix.h"

#include <Windows.h>
#include <cstdint>
#include <cstring>

namespace
{
    struct patch_site
    {
        uintptr_t address;
        uint8_t   original[8];
        uint8_t   patched[8];
        size_t    size;
    };

    // Layout: address, expected bytes, replacement bytes, length.
    patch_site g_sites[] =
    {
        // 414B430F: subss xmm1, xmm0        -> nop nop nop nop
        { 0x414B430F,
          { 0xF3, 0x0F, 0x5C, 0xC8, 0x00, 0x00, 0x00, 0x00 },
          { 0x90, 0x90, 0x90, 0x90, 0x00, 0x00, 0x00, 0x00 },
          4 },

        // 414B43B3: subss xmm2, [eax+20]    -> nop nop nop nop nop
        { 0x414B43B3,
          { 0xF3, 0x0F, 0x5C, 0x50, 0x20, 0x00, 0x00, 0x00 },
          { 0x90, 0x90, 0x90, 0x90, 0x90, 0x00, 0x00, 0x00 },
          5 },
    };

    bool g_applied = false;

    enum class site_state
    {
        original,
        patched,
        unknown,
    };

    site_state state_of(const patch_site& site)
    {
        const auto* p = reinterpret_cast<const uint8_t*>(site.address);

        if (memcmp(p, site.original, site.size) == 0)
            return site_state::original;

        if (memcmp(p, site.patched, site.size) == 0)
            return site_state::patched;

        return site_state::unknown;
    }

    bool write_site(const patch_site& site, const uint8_t* bytes)
    {
        DWORD old_protect = 0;
        auto* target = reinterpret_cast<void*>(site.address);

        if (!VirtualProtect(target, site.size, PAGE_EXECUTE_READWRITE, &old_protect))
            return false;

        memcpy(target, bytes, site.size);

        DWORD ignored = 0;
        VirtualProtect(target, site.size, old_protect, &ignored);
        FlushInstructionCache(GetCurrentProcess(), target, site.size);
        return true;
    }
}

bool backtrack_window_fix_applied()
{
    return g_applied;
}

bool apply_backtrack_window_fix()
{
    // Validate every site first: a single mismatch means a different build,
    // and in that case we touch nothing at all.
    for (const auto& site : g_sites)
    {
        if (state_of(site) == site_state::unknown)
        {
            g_applied = false;
            return false;
        }
    }

    for (const auto& site : g_sites)
    {
        if (state_of(site) == site_state::patched)
            continue;

        if (!write_site(site, site.patched))
        {
            g_applied = false;
            return false;
        }
    }

    g_applied = true;
    return true;
}

void restore_backtrack_window_fix()
{
    for (const auto& site : g_sites)
    {
        if (state_of(site) == site_state::patched)
            write_site(site, site.original);
    }

    g_applied = false;
}
