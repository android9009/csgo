#include "native_bt.h"
#include "native_bt_detail.h"
#include "fbl_settings.h"
#include "fbl_util.h"

#include <Windows.h>
#include <cstring>

namespace
{
    // База, с которой снимался дамп. Всё остальное считаем как
    // base + (va - kIdaBase).
    constexpr uintptr_t kIdaBase = 0x41000000;

    // Сколько сайтов должны выглядеть настоящими функциями, чтобы поверить
    // привязке. Часть символов в дампе начинается не с пролога (например
    // player_records_update), поэтому порог, а не «все двенадцать».
    constexpr int kVerifyThreshold = 8;
    constexpr int kVerifyTotal     = 12;

    struct symbol
    {
        const char* name;
        uint32_t    va;
        uint32_t    size;
    };

    const symbol kSymbols[] =
    {
        { "lagrecord_check_lagcomp_window", 0x41400BF0, 484  },
        { "player_records_cleanup",         0x414441C0, 919  },
        { "should_extrapolate",             0x413F6DB0, 33   },
        { "backtrack_valid_while_fakeduck", 0x414961E0, 555  },
        { "player_records_update",          0x4144B12E, 5750 },
        { "lagrecord_is_expired",           0x413F6D50, 65   },
        { "select_lagrecord",               0x4148F180, 1700 },
        { "validate_backtrack_window",      0x4148FF1D, 613  },
        { "backtrack_valid_check",          0x414AB5D0, 297  },
        { "backtrack_scan",                 0x41495850, 1071 },
        { "ragebot_backtrack_apply",        0x414C0920, 236  },
        { "adjust_extrap_ticks",            0x413341E0, 250  },
    };

    static_assert(sizeof(kSymbols) / sizeof(kSymbols[0]) == kVerifyTotal, "symbol count");

    struct imm_patch
    {
        uintptr_t fn        = 0;
        uint32_t  fn_size   = 0;
        uintptr_t site      = 0;
        int       len       = 0;
        uint8_t   saved[4]  = { 0 };   // что было до нас
        uint8_t   written[4] = { 0 };  // что написали мы
        bool      applied   = false;
        bool      located   = false;
    };

    struct ret_patch
    {
        uintptr_t fn         = 0;
        uint32_t  fn_size    = 0;
        uint8_t   payload[8] = { 0 };
        int       payload_len = 0;
        uint8_t   saved[8]   = { 0 };
        bool      applied    = false;
        bool      refused    = false;
    };

    uintptr_t g_base     = 0;
    bool      g_ok       = false;
    int       g_verified = 0;

    imm_patch g_window;      // константа окна лагкомпа
    ret_patch g_extrap;      // should_extrapolate -> 0
    ret_patch g_fakeduck;    // backtrack_valid_while_fakeduck -> 1

    using fbl::logf;

    uintptr_t addr_of(uint32_t va)
    {
        return g_base ? g_base + (va - kIdaBase) : 0;
    }

    void hexdump(uintptr_t address, int count, char* out, size_t out_size)
    {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(address);
        size_t used = 0;

        out[0] = 0;

        for (int i = 0; i < count && used + 4 < out_size; ++i)
        {
            const int n = _snprintf_s(out + used, out_size - used, _TRUNCATE, "%02X ", p[i]);
            if (n <= 0)
                break;
            used += static_cast<size_t>(n);
        }
    }

    bool verify_binding()
    {
        int ok = 0;

        for (const symbol& sym : kSymbols)
        {
            const uintptr_t address = addr_of(sym.va);

            if (!address || !fbl::readable(reinterpret_cast<const void*>(address), 8))
            {
                logf("[bt] %-32s not readable @0x%08X\n", sym.name,
                     static_cast<uint32_t>(address));
                continue;
            }

            const auto* code = reinterpret_cast<const uint8_t*>(address);

            if (!fbl::bt::detail::looks_like_function(code, sym.size))
            {
                logf("[bt] %-32s tail is not a function end @0x%08X\n", sym.name,
                     static_cast<uint32_t>(address));
                continue;
            }

            ++ok;
        }

        g_verified = ok;
        g_ok       = (ok >= kVerifyThreshold);

        logf("[bt] binding: %d/%d sites verified (threshold %d) -> %s\n",
             ok, kVerifyTotal, kVerifyThreshold, g_ok ? "ok" : "refused");
        return g_ok;
    }

    // ------------------------------------------------------------------
    //  Окно лагкомпа: единственная константа 8 внутри функции.
    // ------------------------------------------------------------------

    bool locate_window()
    {
        if (g_window.located)
            return true;

        if (!g_window.fn || !g_window.fn_size)
            return false;

        fbl::bt::detail::imm_match matches[8] = { { 0, 0 } };
        const auto* code = reinterpret_cast<const uint8_t*>(g_window.fn);
        const int found = fbl::bt::detail::find_immediates(code, g_window.fn_size, 8,
                                                           matches, 8);

        if (found != 1)
        {
            char dump[128] = { 0 };
            hexdump(g_window.fn, 24, dump, sizeof(dump));
            logf("[bt] window immediate ambiguous/degenerate (%d matches for 8): %s\n",
                 found, dump);
            return false;
        }

        g_window.site    = g_window.fn + matches[0].offset;
        g_window.len     = matches[0].len;
        g_window.located = true;

        logf("[bt] window immediate at +0x%X (len %d)\n", matches[0].offset, matches[0].len);
        return true;
    }

    bool write_checked(uintptr_t site, const uint8_t* expected, const uint8_t* bytes, int len)
    {
        if (!fbl::readable(reinterpret_cast<const void*>(site), static_cast<size_t>(len)))
            return false;

        if (expected && memcmp(reinterpret_cast<const void*>(site), expected, len) != 0)
        {
            logf("[bt] site 0x%08X changed by someone else, left alone\n",
                 static_cast<uint32_t>(site));
            return false;
        }

        return fbl::write_bytes(site, bytes, static_cast<size_t>(len));
    }

    void apply_window(int ticks)
    {
        if (!locate_window())
            return;

        uint8_t bytes[4] = { 0 };
        fbl::bt::detail::encode_imm(static_cast<uint32_t>(ticks), g_window.len, bytes);

        if (!g_window.applied)
        {
            if (!fbl::readable(reinterpret_cast<const void*>(g_window.site),
                               static_cast<size_t>(g_window.len)))
                return;

            memcpy(g_window.saved, reinterpret_cast<const void*>(g_window.site),
                   static_cast<size_t>(g_window.len));

            // Страховка: пишем только если в слоте действительно лежит 8.
            uint8_t current[4] = { 0 };
            memcpy(current, g_window.saved, static_cast<size_t>(g_window.len));
            uint8_t eight[4] = { 0 };
            fbl::bt::detail::encode_imm(8, g_window.len, eight);

            if (memcmp(current, eight, static_cast<size_t>(g_window.len)) != 0)
            {
                logf("[bt] window slot is not 8 anymore, refusing\n");
                return;
            }

            if (!write_checked(g_window.site, current, bytes, g_window.len))
                return;

            memcpy(g_window.written, bytes, static_cast<size_t>(g_window.len));
            g_window.applied = true;
            logf("[bt] native window 8 -> %d\n", ticks);
            return;
        }

        // Уже стоит: двигаем значение, если пользователь поменял окно.
        uint8_t current[4] = { 0 };
        if (!fbl::readable(reinterpret_cast<const void*>(g_window.site),
                           static_cast<size_t>(g_window.len)))
            return;

        memcpy(current, reinterpret_cast<const void*>(g_window.site),
               static_cast<size_t>(g_window.len));

        if (memcmp(current, bytes, static_cast<size_t>(g_window.len)) == 0)
            return;

        // Слот держим только пока в нём наше значение: если кто-то (другой
        // патч/обновление NL) переписал его, он теперь не наш.
        if (memcmp(current, g_window.written, static_cast<size_t>(g_window.len)) != 0)
        {
            logf("[bt] window slot changed by someone else, left alone\n");
            return;
        }

        if (!write_checked(g_window.site, current, bytes, g_window.len))
            return;

        memcpy(g_window.written, bytes, static_cast<size_t>(g_window.len));
        logf("[bt] native window -> %d\n", ticks);
    }

    void revert_window()
    {
        if (!g_window.applied)
            return;

        // Compare-and-restore: если в слоте уже не наше значение, откатывать
        // нечего — мы туда не писали (или нас переписали).
        uint8_t current[4] = { 0 };
        if (fbl::readable(reinterpret_cast<const void*>(g_window.site),
                          static_cast<size_t>(g_window.len)))
        {
            memcpy(current, reinterpret_cast<const void*>(g_window.site),
                   static_cast<size_t>(g_window.len));

            if (memcmp(current, g_window.written, static_cast<size_t>(g_window.len)) != 0)
            {
                g_window.applied = false;
                logf("[bt] window slot changed by someone else, nothing to revert\n");
                return;
            }
        }

        if (fbl::write_bytes(g_window.site, g_window.saved, static_cast<size_t>(g_window.len)))
            logf("[bt] native window reverted\n");

        g_window.applied = false;
    }

    // ------------------------------------------------------------------
    //  Ранний возврат: mov eax, imm32 + собственный ret функции.
    // ------------------------------------------------------------------

    void apply_return(ret_patch& patch, const char* name, bool enabled, uint32_t value)
    {
        if (!enabled)
        {
            if (patch.applied)
            {
                if (fbl::write_bytes(patch.fn, patch.saved, static_cast<size_t>(patch.payload_len)))
                    logf("[bt] %s reverted\n", name);

                patch.applied = false;
            }

            return;
        }

        if (patch.applied || patch.refused)
            return;

        if (!patch.fn || !patch.fn_size)
        {
            patch.refused = true;
            return;
        }

        if (!fbl::readable(reinterpret_cast<const void*>(patch.fn), 16))
        {
            patch.refused = true;
            return;
        }

        uint8_t ret[3] = { 0 };
        const auto* code = reinterpret_cast<const uint8_t*>(patch.fn);
        const int ret_len = fbl::bt::detail::detect_ret(code, patch.fn_size, ret);

        if (!ret_len)
        {
            char dump[160] = { 0 };
            hexdump(patch.fn, 24, dump, sizeof(dump));
            logf("[bt] %s: no epilogue ret (tail call?), refusing: %s\n", name, dump);
            patch.refused = true;
            return;
        }

        // mov eax, imm32 + ret
        patch.payload_len = 0;
        patch.payload[patch.payload_len++] = 0xB8;
        fbl::bt::detail::encode_imm(value, 4, patch.payload + 1);
        patch.payload_len += 4;

        for (int i = 0; i < ret_len; ++i)
            patch.payload[patch.payload_len++] = ret[i];

        memcpy(patch.saved, code, static_cast<size_t>(patch.payload_len));

        if (!fbl::write_bytes(patch.fn, patch.payload, static_cast<size_t>(patch.payload_len)))
        {
            logf("[bt] %s: write failed\n", name);
            patch.refused = true;
            return;
        }

        patch.applied = true;
        logf("[bt] %s -> %u at 0x%08X (%d bytes)\n", name, value,
             static_cast<uint32_t>(patch.fn), patch.payload_len);
    }

    void revert_return(ret_patch& patch, const char* name)
    {
        if (!patch.applied)
            return;

        if (fbl::write_bytes(patch.fn, patch.saved, static_cast<size_t>(patch.payload_len)))
            logf("[bt] %s reverted\n", name);

        patch.applied = false;
    }
}

bool native_bt_install(uintptr_t image_base)
{
    if (!image_base)
        return false;

    g_base = image_base;

    g_window.fn      = addr_of(0x41400BF0);
    g_window.fn_size = 484;

    g_extrap.fn      = addr_of(0x413F6DB0);
    g_extrap.fn_size = 33;

    g_fakeduck.fn      = addr_of(0x414961E0);
    g_fakeduck.fn_size = 555;

    logf("[bt] install base=0x%08X window=0x%08X extrap=0x%08X fakeduck=0x%08X\n",
         static_cast<uint32_t>(g_base),
         static_cast<uint32_t>(g_window.fn),
         static_cast<uint32_t>(g_extrap.fn),
         static_cast<uint32_t>(g_fakeduck.fn));

    if (!verify_binding())
        return false;

    native_bt_apply_settings();
    return true;
}

bool native_bt_ready()
{
    return g_ok;
}

int native_bt_verified()
{
    return g_verified;
}

void native_bt_apply_settings()
{
    if (!g_ok)
        return;

    const fbl::settings& cfg = fbl::get();

    if (cfg.bt_native_window)
    {
        int ticks = cfg.lag_max_ticks;

        if (ticks < fbl::kMaxTicksMin) ticks = fbl::kMaxTicksMin;
        if (ticks > fbl::kMaxTicksMax) ticks = fbl::kMaxTicksMax;

        apply_window(ticks);
    }
    else
    {
        revert_window();
    }

    apply_return(g_extrap,   "no-extrapolation", cfg.bt_no_extrap, 0);
    apply_return(g_fakeduck, "fakeduck-valid",   cfg.bt_fakeduck, 1);
}

void native_bt_revert()
{
    revert_window();
    revert_return(g_extrap,   "no-extrapolation");
    revert_return(g_fakeduck, "fakeduck-valid");
}
