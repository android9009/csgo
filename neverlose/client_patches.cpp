#include <Windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include "internal_fixes.h"

namespace
{
    constexpr uint32_t RVA_TWOOPTIONS = 0x68F120;
    constexpr uint32_t RVA_NEWCLIENT  = 0x648DE0;
    constexpr uint32_t RVA_COOLDOWN   = 0x58AF60;
    constexpr uint32_t RVA_VACBANNED  = 0x640370;
    constexpr uint32_t RVA_SETBOOL    = 0x585970;

    // materialsystem.dll RVAs for CompositeTextureGenerationThread::Run UAF fix
    constexpr uint32_t MAT_RVA_UNLINK_CALL  = 0x40B28; // E8 83 04 00 00 -> call 0x40FB0
    constexpr uint32_t MAT_RVA_UNLINK_FN    = 0x40FB0;
    constexpr uint32_t MAT_RVA_PROC_SITE    = 0x40B59; // 80 7B 54 00 75 74 -> cmp [ebx+54h],0; jne 0x40BD3
    constexpr uint32_t MAT_RVA_GENERATE_FN  = 0x3F170;
    constexpr uint32_t MAT_RVA_CONTINUE     = 0x40BC3;
    constexpr uint32_t MAT_RVA_EXIT         = 0x40BD3;
    constexpr uint32_t MAT_RVA_CTEX_VTABLE  = 0x9F8DC;
    constexpr uint32_t MAT_RVA_CREF_VTABLE  = 0x9F92C;

    static uintptr_t g_mat_base       = 0;
    static uintptr_t g_mat_unlink_fn  = 0;
    static uintptr_t g_mat_gen_fn     = 0;
    static uintptr_t g_mat_continue   = 0;
    static uintptr_t g_mat_exit       = 0;
    static bool      g_mat_patched    = false;

    static bool is_valid_composite_tex(void* tex)
    {
        if (!tex || !g_mat_base)
            return false;
        const auto* dwords = static_cast<const uint32_t*>(tex);
        return dwords[0] == (g_mat_base + MAT_RVA_CTEX_VTABLE) &&
               dwords[1] == (g_mat_base + MAT_RVA_CREF_VTABLE);
    }

    static std::atomic<void*> g_pinned_tex{ nullptr };

    // Called inside CompositeTextureGenerationThread while holding m_Lock ([ebx+0x48]).
    // Atomically pins the popped CCompositeTexture* with +1 refcount if it is still alive
    // (refcount > 0 and vtables intact). Returns nullptr if it was already freed/dying.
    static void* __cdecl try_pin_composite_tex(void* tex)
    {
        g_pinned_tex.store(nullptr, std::memory_order_release);
        __try
        {
            if (!is_valid_composite_tex(tex))
                return nullptr;

            auto* ref_ptr = reinterpret_cast<volatile LONG*>(static_cast<uint8_t*>(tex) + 8);
            for (;;)
            {
                LONG cur = *ref_ptr;
                if (cur <= 0)
                    return nullptr;
                if (InterlockedCompareExchange(ref_ptr, cur + 1, cur) == cur)
                {
                    g_pinned_tex.store(tex, std::memory_order_release);
                    return tex;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return nullptr;
        }
    }

    static void release_composite_tex(void* tex)
    {
        if (!tex)
            return;
        __try
        {
            auto* ref_ptr = reinterpret_cast<volatile LONG*>(static_cast<uint8_t*>(tex) + 8);
            if (InterlockedDecrement(ref_ptr) == 0)
            {
                void* ref_obj = static_cast<uint8_t*>(tex) + 4;
                auto** vt = *reinterpret_cast<void***>(ref_obj);
                if (vt && vt[1])
                {
                    using OnFinalReleaseFn = bool(__thiscall*)(void*);
                    if (reinterpret_cast<OnFinalReleaseFn>(vt[1])(ref_obj) && vt[0])
                    {
                        using DestroyFn = void(__thiscall*)(void*, int);
                        reinterpret_cast<DestroyFn>(vt[0])(ref_obj, 1);
                    }
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    static bool composite_is_ready(void* tex)
    {
        auto** vt = *reinterpret_cast<void***>(tex);
        using IsReadyFn = bool(__thiscall*)(void*);
        return reinterpret_cast<IsReadyFn>(vt[1])(tex);
    }

    // Safely executes CompositeTextureGenerationThread's Loop 1 + Loop 2 on a pinned
    // CCompositeTexture*, always releasing our worker reference on exit.
    // Returns 1 if m_bShutdown is set (exit thread), 0 to continue polling.
    static int __cdecl process_composite_safe(void* gen, void* tex, void* fn_sleep)
    {
        using SleepFn = void(__cdecl*)(unsigned int);
        using GenerateFn = void(__thiscall*)(void*);

        auto* shutdown_flag = static_cast<volatile uint8_t*>(gen) + 0x54;
        auto* sleep_fn = reinterpret_cast<SleepFn>(fn_sleep);
        auto* gen_fn = reinterpret_cast<GenerateFn>(g_mat_gen_fn);

        int should_exit = 0;

        __try
        {
            if (*shutdown_flag != 0)
            {
                should_exit = 1;
            }
            else
            {
                // Loop 1: generate composite texture until IsReady() or shutdown
                while (!composite_is_ready(tex))
                {
                    gen_fn(tex);
                    sleep_fn(1);
                    if (*shutdown_flag != 0)
                    {
                        should_exit = 1;
                        break;
                    }
                }

                // Loop 2: wait while waiting flag ([tex+0x271]) and IsReady() remain set
                if (!should_exit)
                {
                    auto* wait_flag = static_cast<volatile uint8_t*>(tex) + 0x271;
                    while (*shutdown_flag == 0 && *wait_flag != 0 && composite_is_ready(tex))
                    {
                        sleep_fn(1);
                    }
                    if (*shutdown_flag != 0)
                        should_exit = 1;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            should_exit = (*shutdown_flag != 0) ? 1 : 0;
        }

        void* pinned = g_pinned_tex.exchange(nullptr, std::memory_order_acq_rel);
        if (pinned == tex)
            release_composite_tex(tex);
        return should_exit;
    }

    // Replaces `0x40B28: call 0x40FB0` (__thiscall Unlink(uint16_t idx), ret 4)
    // while CompositeTextureGenerationThread holds the spinlock.
    // Preserves EBX/EDI, updates ESI to the pinned CCompositeTexture* (or nullptr).
    __declspec(naked) static void hk_mat_unlink_and_pin()
    {
        __asm
        {
            push dword ptr [esp + 4]
            call dword ptr [g_mat_unlink_fn]
            push eax
            push ecx
            push edx
            push esi
            call try_pin_composite_tex
            add esp, 4
            mov esi, eax
            pop edx
            pop ecx
            pop eax
            ret 4
        }
    }

    // Replaces `0x40B59: cmp byte ptr [ebx+54h], 0; jne 0x40BD3`
    // ESI is guaranteed non-null and pinned by try_pin_composite_tex.
    __declspec(naked) static void hk_mat_process_composite()
    {
        __asm
        {
            push edi
            push esi
            push ebx
            call process_composite_safe
            add esp, 12
            test eax, eax
            jnz do_exit
            jmp dword ptr [g_mat_continue]
        do_exit:
            jmp dword ptr [g_mat_exit]
        }
    }

    static int g_cntInsec = 0;
    static int __cdecl decide_insecure() { return (++g_cntInsec == 1) ? 1 : 0; }

    static uintptr_t scan(uintptr_t base, uint32_t size, const uint8_t* pat, int len) {
        for (uintptr_t a = base; a + len <= base + size; ++a) {
            int j = 0; for (; j < len; ++j) if (*(uint8_t*)(a + j) != pat[j]) break;
            if (j == len) return a;
        }
        return 0;
    }
}

bool apply_fake_latency_limit()
{
    // This exact x86 image: Miscellaneous/Main/Other +0x6C8, label 0x38E3DF70.
    // Never change the shared 0..100 tuple; unrelated sliders also use it.
    constexpr uintptr_t constructor_site = 0x412EDAFB;
    constexpr uintptr_t bounds_site = 0x4159569B;
    constexpr uint8_t constructor_prefix[] = {
        0xC7,0x03,0x70,0xDF,0xE3,0x38,0x89,0x7B,0x04
    };
    constexpr uint8_t constructor_original[] = {
        0x0F,0x28,0x05,0xB0,0xA8,0x05,0x42,0x0F,0x11,0x43,0x08
    };
    // XORPS XMM0,XMM0; MOVUPS [EBX+8],XMM0; MOV byte [EBX+10h],200.
    // Arguments stay (default=0, minimum=0, maximum=200, flags=0). The native
    // constructor reloads XMM0 from those arguments at 0x413176E6.
    constexpr uint8_t constructor_extended[] = {
        0x0F,0x57,0xC0,0x0F,0x11,0x43,0x08,0xC6,0x43,0x10,0xC8
    };
    constexpr uint8_t constructor_suffix[] = {
        0xC7,0x46,0x78,0x06,0x00,0x00,0x00,0x8B,0x4E,0x18,
        0xE8,0x4B,0x9B,0x02,0x00
    };
    constexpr uint8_t bounds_prefix[] = {
        0xF3,0x0F,0x5F,0x05,0x5C,0x27,0x0A,0x42,
        0xF3,0x0F,0x5D,0x05,0x58,0x27,0x07,0x42
    };
    constexpr uint8_t bounds_original[] = {
        0xF3,0x0F,0x59,0x05,0x18,0xA5,0x05,0x42
    };
    // Native code first clamps milliseconds to [200,750]. MINSS with its
    // existing 200.0f constant makes the recurring slider maximum exactly 200,
    // instead of halving the usual 200ms server budget back down to 100.
    constexpr uint8_t bounds_extended[] = {
        0xF3,0x0F,0x5D,0x05,0x5C,0x27,0x0A,0x42
    };
    constexpr uint8_t bounds_suffix[] = {
        0xF3,0x0F,0x2C,0xC8,0x39,0x88,0x14,0x9D,0x02,0x00,0x74,0x32
    };
    constexpr int32_t original_range[] = {0,0,100,0};
    constexpr float native_limits[] = {200.0f,750.0f,0.5f};
    __try
    {
        auto* constructor = reinterpret_cast<uint8_t*>(constructor_site);
        auto* bounds = reinterpret_cast<uint8_t*>(bounds_site);
        if (std::memcmp(constructor - sizeof(constructor_prefix), constructor_prefix, sizeof(constructor_prefix))
            || std::memcmp(constructor + sizeof(constructor_original), constructor_suffix, sizeof(constructor_suffix))
            || std::memcmp(bounds - sizeof(bounds_prefix), bounds_prefix, sizeof(bounds_prefix))
            || std::memcmp(bounds + sizeof(bounds_original), bounds_suffix, sizeof(bounds_suffix))
            || std::memcmp(reinterpret_cast<const void*>(0x4205A8B0), original_range, sizeof(original_range))
            || std::memcmp(reinterpret_cast<const void*>(0x420A275C), &native_limits[0], sizeof(float))
            || std::memcmp(reinterpret_cast<const void*>(0x42072758), &native_limits[1], sizeof(float))
            || std::memcmp(reinterpret_cast<const void*>(0x4205A518), &native_limits[2], sizeof(float)))
            return false;
        const bool constructor_done = !std::memcmp(constructor, constructor_extended, sizeof(constructor_extended));
        const bool bounds_done = !std::memcmp(bounds, bounds_extended, sizeof(bounds_extended));
        if ((!constructor_done && std::memcmp(constructor, constructor_original, sizeof(constructor_original)))
            || (!bounds_done && std::memcmp(bounds, bounds_original, sizeof(bounds_original))))
            return false;
        if (constructor_done && bounds_done) return true;

        // Acquire both writable ranges before changing either instruction. All
        // replacement operands still point into the native image, so no DLL
        // callback, allocation or additional lifetime dependency is introduced.
        DWORD constructor_protection = 0, bounds_protection = 0, ignored = 0;
        if (!VirtualProtect(constructor, sizeof(constructor_extended), PAGE_EXECUTE_READWRITE, &constructor_protection))
            return false;
        if (!VirtualProtect(bounds, sizeof(bounds_extended), PAGE_EXECUTE_READWRITE, &bounds_protection))
        {
            VirtualProtect(constructor, sizeof(constructor_extended), constructor_protection, &ignored);
            return false;
        }
        std::memcpy(constructor, constructor_extended, sizeof(constructor_extended));
        std::memcpy(bounds, bounds_extended, sizeof(bounds_extended));
        const BOOL restored_bounds = VirtualProtect(bounds, sizeof(bounds_extended), bounds_protection, &ignored);
        const BOOL restored_constructor = VirtualProtect(constructor, sizeof(constructor_extended), constructor_protection, &ignored);
        const BOOL flushed_constructor = FlushInstructionCache(GetCurrentProcess(), constructor, sizeof(constructor_extended));
        const BOOL flushed_bounds = FlushInstructionCache(GetCurrentProcess(), bounds, sizeof(bounds_extended));
        return restored_bounds && restored_constructor && flushed_constructor && flushed_bounds;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

void apply_client_patches(void* cl) {
    uintptr_t base = (uintptr_t)cl;

    uint8_t* p = (uint8_t*)(base + RVA_TWOOPTIONS);
    if (p[0] == 0x55 && p[1] == 0x8B && p[2] == 0xEC) {
        DWORD op; VirtualProtect(p, 1, PAGE_EXECUTE_READWRITE, &op);
        p[0] = 0xC3;
        VirtualProtect(p, 1, op, &op);
        FlushInstructionCache(GetCurrentProcess(), p, 1);
    }

    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt  = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    uint32_t size = nt->OptionalHeader.SizeOfImage;

    static const uint8_t sig[] = {
        0x8D, 0x4E, 0x05, 0x83, 0xC0, 0x05,
        0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00,
        0x6A, 0x01, 0x51, 0x50, 0xE9
    };
    uintptr_t m = scan(base, size, sig, sizeof(sig));
    if (m) {
        uintptr_t jmpSite  = m + 0x16;
        int32_t   rel      = *(int32_t*)(jmpSite + 1);
        uintptr_t showTail = jmpSite + 5 + rel;
        static const uint8_t epi[] = { 0x5F, 0x5E, 0x5B, 0x8B, 0xE5, 0x5D };
        uintptr_t epilogue = 0;
        for (uintptr_t a = showTail; a < showTail + 0x40; ++a) {
            if (memcmp((void*)a, epi, 6) == 0) { epilogue = a; break; }
        }
        if (epilogue) {
            uint8_t* st = (uint8_t*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (st) {
                int o = 0;
                st[o++] = 0xE8; *(int32_t*)(st + o) = (int32_t)((uintptr_t)&decide_insecure - ((uintptr_t)st + o + 4)); o += 4;
                st[o++] = 0x85; st[o++] = 0xC0;
                st[o++] = 0x74; st[o++] = 0x08;
                st[o++] = 0x83; st[o++] = 0xC4; st[o++] = 0x24;
                st[o++] = 0xE9; *(int32_t*)(st + o) = (int32_t)(epilogue - ((uintptr_t)st + o + 4)); o += 4;
                st[o++] = 0xE9; *(int32_t*)(st + o) = (int32_t)(showTail - ((uintptr_t)st + o + 4)); o += 4;

                FlushInstructionCache(GetCurrentProcess(), st, 32);
                DWORD op; VirtualProtect((void*)jmpSite, 5, PAGE_EXECUTE_READWRITE, &op);
                *(int32_t*)(jmpSite + 1) = (int32_t)((uintptr_t)st - (jmpSite + 5));
                VirtualProtect((void*)jmpSite, 5, op, &op);
                FlushInstructionCache(GetCurrentProcess(), (void*)jmpSite, 5);
            }
        }
    }

    uintptr_t setBool = base + RVA_SETBOOL;
    uint8_t* st = (uint8_t*)VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (st) {
        int o = 0;
        st[o++] = 0x6A; st[o++] = 0x00;
        st[o++] = 0xFF; st[o++] = 0x74; st[o++] = 0x24; st[o++] = 0x08;
        st[o++] = 0xE8; *(int32_t*)(st + o) = (int32_t)(setBool - ((uintptr_t)st + o + 4)); o += 4;
        st[o++] = 0xC3;
        FlushInstructionCache(GetCurrentProcess(), st, 16);

        const uint32_t rva[3] = { RVA_NEWCLIENT, RVA_COOLDOWN, RVA_VACBANNED };
        int patched = 0;
        for (int i = 0; i < 3; ++i) {
            uint8_t* patch_site = (uint8_t*)(base + rva[i]);
            if (patch_site[0] == 0x55 && patch_site[1] == 0x8B && patch_site[2] == 0xEC) {
                DWORD op; VirtualProtect(patch_site, 5, PAGE_EXECUTE_READWRITE, &op);
                patch_site[0] = 0xE9; *(int32_t*)(patch_site + 1) = (int32_t)((uintptr_t)st - ((uintptr_t)patch_site + 5));
                VirtualProtect(patch_site, 5, op, &op);
                FlushInstructionCache(GetCurrentProcess(), patch_site, 5);
                ++patched;
            }
        }
        if (patched == 0) {
            VirtualFree(st, 0, MEM_RELEASE);
        }
    }
}

void apply_materialsystem_patches(void* mat)
{
    if (!mat || g_mat_patched)
        return;

    const uintptr_t base = reinterpret_cast<uintptr_t>(mat);
    auto* unlink_site = reinterpret_cast<uint8_t*>(base + MAT_RVA_UNLINK_CALL);
    auto* proc_site   = reinterpret_cast<uint8_t*>(base + MAT_RVA_PROC_SITE);

    // Verify exact expected bytes before patching so we never corrupt an unexpected build.
    const uint8_t expected_unlink[5] = { 0xE8, 0x83, 0x04, 0x00, 0x00 };
    const uint8_t expected_proc[6]   = { 0x80, 0x7B, 0x54, 0x00, 0x75, 0x74 };
    if (memcmp(unlink_site, expected_unlink, sizeof(expected_unlink)) != 0 ||
        memcmp(proc_site, expected_proc, sizeof(expected_proc)) != 0)
    {
        return;
    }

    g_mat_base      = base;
    g_mat_unlink_fn = base + MAT_RVA_UNLINK_FN;
    g_mat_gen_fn    = base + MAT_RVA_GENERATE_FN;
    g_mat_continue  = base + MAT_RVA_CONTINUE;
    g_mat_exit      = base + MAT_RVA_EXIT;

    // These patches are applied at DLL init, before the render/generation threads
    // exist, so plain direct writes are safe here.
    // Install proc_site patch first, then unlink_site patch, so if the background
    // thread is already mid-loop it never pins a texture without the matching release.
    {
        DWORD op = 0;
        if (VirtualProtect(proc_site, 6, PAGE_EXECUTE_READWRITE, &op))
        {
            uint8_t patch[6];
            patch[0] = 0xE9;
            *reinterpret_cast<int32_t*>(patch + 1) =
                static_cast<int32_t>(
                    reinterpret_cast<uintptr_t>(&hk_mat_process_composite) -
                    (reinterpret_cast<uintptr_t>(proc_site) + 5));
            patch[5] = 0x90;
            memcpy(proc_site, patch, sizeof(patch));
            VirtualProtect(proc_site, 6, op, &op);
            FlushInstructionCache(GetCurrentProcess(), proc_site, 6);
        }
    }

    {
        DWORD op = 0;
        if (VirtualProtect(unlink_site, 5, PAGE_EXECUTE_READWRITE, &op))
        {
            uint8_t patch[5];
            patch[0] = 0xE8;
            *reinterpret_cast<int32_t*>(patch + 1) =
                static_cast<int32_t>(
                    reinterpret_cast<uintptr_t>(&hk_mat_unlink_and_pin) -
                    (reinterpret_cast<uintptr_t>(unlink_site) + 5));
            memcpy(unlink_site, patch, sizeof(patch));
            VirtualProtect(unlink_site, 5, op, &op);
            FlushInstructionCache(GetCurrentProcess(), unlink_site, 5);
        }
    }

    g_mat_patched = true;
}
