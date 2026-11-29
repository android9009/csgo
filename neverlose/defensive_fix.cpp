#include "defensive_fix.h"
#include "femboylose_config.h"
#include "fbl_util.h"
#include "fbl_settings.h"

#include <cstdint>
#include <cstring>

namespace
{
    constexpr uintptr_t kImageSize = 0x3501000;

    uintptr_t g_base = 0;

    struct site_patch
    {
        uintptr_t site;
        uint8_t   orig[8];
        uint8_t   size;
        bool      applied;
    };

    site_patch g_def_bt    = { 0, { 0 }, 6, false };
    site_patch g_def_early = { 0, { 0 }, 1, false };

    void revert(site_patch& patch, const char* name)
    {
        if (!patch.applied)
            return;

        if (fbl::write_bytes(patch.site, patch.orig, patch.size))
            fbl::logf("[def] %s reverted\n", name);

        patch.applied = false;
        patch.site    = 0;
    }
}

// Адрес возврата для пещеры (абсолютный, поэтому и extern "C").
extern "C" uintptr_t g_def_bt_resume;
uintptr_t g_def_bt_resume = 0;

#if defined(_MSC_VER) && defined(_M_IX86)
extern "C" void def_bt_cave();

extern "C" __declspec(naked) void def_bt_cave()
{
    __asm
    {
        mov byte ptr [esi + 1Ah], 1
        jmp dword ptr [g_def_bt_resume]
    }
}
#else
// Заглушка для сборки/тестов вне MSVC x86 — в реальном продукте не используется.
extern "C" void def_bt_cave()
{
}
#endif

namespace
{
    // 80 3D ?? ?? ?? ?? 00 | 0F 84 ?? ?? ?? ?? | 83 3D ?? ?? ?? ?? 00 |
    // 0F 8E ?? ?? ?? ?? | B3 01
    bool install_def_bt(uintptr_t cave)
    {
        static const uint8_t sig[] =
        {
            0x80, 0x3D, FBL_WILD, FBL_WILD, FBL_WILD, FBL_WILD, 0x00,
            0x0F, 0x84, FBL_WILD, FBL_WILD, FBL_WILD, FBL_WILD,
            0x83, 0x3D, FBL_WILD, FBL_WILD, FBL_WILD, FBL_WILD, 0x00,
            0x0F, 0x8E, FBL_WILD, FBL_WILD, FBL_WILD, FBL_WILD,
            0xB3, 0x01
        };

        const uintptr_t hit = fbl::scan_unique(g_base, kImageSize, sig, sizeof(sig));

        if (!hit)
        {
            fbl::logf("[def] defensive-bt: signature not found or ambiguous\n");
            return false;
        }

        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(hit);
        if (bytes[7] != 0x0F || bytes[8] != 0x84 || bytes[13] != 0x83 || bytes[14] != 0x3D)
        {
            fbl::logf("[def] defensive-bt: unexpected bytes at site\n");
            return false;
        }

        const uintptr_t jz     = hit + 7;    // 0F 84 rel32
        const uintptr_t resume = hit + 13;   // куда ветка вела изначально

        g_def_bt_resume = resume;

        uint8_t patch[6] = { 0 };

        if (!fbl::make_rel32(patch, 0xE9, jz, cave))
        {
            fbl::logf("[def] defensive-bt: cave out of rel32 range\n");
            return false;
        }

        patch[5] = 0x90;   // хвост бывшего je

        memcpy(g_def_bt.orig, reinterpret_cast<const void*>(jz), 6);
        g_def_bt.site = jz;

        if (!fbl::write_bytes(jz, patch, sizeof(patch)))
        {
            fbl::logf("[def] defensive-bt: write failed\n");
            return false;
        }

        g_def_bt.applied = true;
        fbl::logf("[def] defensive-bt applied at 0x%08X (cave 0x%08X, resume 0x%08X)\n",
                  static_cast<uint32_t>(jz),
                  static_cast<uint32_t>(cave),
                  static_cast<uint32_t>(resume));
        return true;
    }

    // 4F | 3B 3D ?? ?? ?? ?? | 0F 8F ?? ?? ?? ??
    bool install_def_early()
    {
        static const uint8_t sig[] =
        {
            0x4F,
            0x3B, 0x3D, FBL_WILD, FBL_WILD, FBL_WILD, FBL_WILD,
            0x0F, 0x8F, FBL_WILD, FBL_WILD, FBL_WILD, FBL_WILD,
            0x8B, 0x45
        };

        const uintptr_t hit = fbl::scan_unique(g_base, kImageSize, sig, sizeof(sig));

        if (!hit)
        {
            fbl::logf("[def] early-defensive: signature not found or ambiguous\n");
            return false;
        }

        const uint8_t nop = 0x90;

        memcpy(g_def_early.orig, reinterpret_cast<const void*>(hit), 1);
        g_def_early.site = hit;

        if (!fbl::write_bytes(hit, &nop, 1))
        {
            fbl::logf("[def] early-defensive: write failed\n");
            return false;
        }

        g_def_early.applied = true;
        fbl::logf("[def] early-defensive applied at 0x%08X\n",
                  static_cast<uint32_t>(hit));
        return true;
    }
}

bool defensive_fix_install(void* image_base)
{
    g_base = reinterpret_cast<uintptr_t>(image_base);

    if (!g_base)
        return false;

    const fbl::settings& cfg = fbl::get();

    bool applied = false;

    // Условие — "ещё не применено", а не "сайт не найден": если запись байтов
    // сорвалась, site уже не ноль, и раньше повтор install'а был невозможен
    // до перезапуска.
    if (cfg.def_bt && !g_def_bt.applied)
        applied = install_def_bt(reinterpret_cast<uintptr_t>(&def_bt_cave)) || applied;

    if (cfg.def_early && !g_def_early.applied)
        applied = install_def_early() || applied;

    return applied;
}

void defensive_fix_apply_settings()
{
    if (!g_base)
        return;

    const fbl::settings& cfg = fbl::get();

    if (cfg.def_bt && !g_def_bt.applied)
        install_def_bt(reinterpret_cast<uintptr_t>(&def_bt_cave));
    else if (!cfg.def_bt && g_def_bt.applied)
        revert(g_def_bt, "defensive-bt");

    if (cfg.def_early && !g_def_early.applied)
        install_def_early();
    else if (!cfg.def_early && g_def_early.applied)
        revert(g_def_early, "early-defensive");
}

void defensive_fix_uninstall()
{
    revert(g_def_bt, "defensive-bt");
    revert(g_def_early, "early-defensive");
}
