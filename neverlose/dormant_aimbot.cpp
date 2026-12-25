#include "dormant_aimbot.h"

#include "neverlose.h"

#include <cstdint>
#include <cstring>

#include "HookFn.h"
#include "nl_imgui.h"
#include "nl_menu.h"

// Loader-owned toggle, persisted by the embedded Rust backend.
extern "C"
{
    int nl_dormant_aimbot_state();
    void nl_dormant_aimbot_set(int value);
}

namespace
{
    // Aimbot > Ragebot > Main card builder; it pushes the native "Dormant Aimbot" label
    // hash 0x462E0606 and creates that row (verified in nl.bin at 0x412BE61D).
    constexpr uintptr_t RagebotMainCardCtor = 0x412BE510;
    constexpr unsigned char RagebotMainCardGuard[] = {
        0x55, 0x89, 0xE5, 0x53, 0x57, 0x56, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00
    };
    // Whole instructions in the prologue above -> 5-byte jump plus 10 nops.
    constexpr size_t RagebotMainCardNops = 10;

    // Bool control layout (see nl_controls.h): +BC = stored value, +BD = override
    // value, +BE = "the override is active" flag.
    constexpr size_t StoredValueOffset = 0xBC;
    constexpr size_t OverrideValueOffset = 0xBD;
    constexpr size_t OverrideFlagOffset = 0xBE;

    nl_menu::Node* g_native_node = nullptr;
    nl_menu::Node* g_card = nullptr;      // card the native row lives in
    nl_menu::Node* g_own_row = nullptr;
    bool g_row_ready = false;
    bool g_have_baseline = false;
    unsigned char g_baseline_stored = 0;
    void* g_ctor_trampoline = nullptr;
    bool g_installed = false;

    // ------------------------------------------------------------ injection
    void PrepareCard(nl_menu::Node* card);
    bool InstallCtorHook(dormant_aimbot::InstallHookFn installer);
    void StartWorker();

    // -------------------------------------------------------------- helpers
    nl_menu::Node* FindNativeRow(nl_menu::Node* root)
    {
        if (!root)
            return nullptr;

        int budget = 4096;
        struct Search
        {
            static nl_menu::Node* Run(nl_menu::Node* node, uint32_t hash, int depth, int& budget)
            {
                if (!node || depth > 8 || budget <= 0)
                    return nullptr;
                --budget;

                if (node->hash == hash)
                    return node;

                const size_t count = nl_menu::ChildCount(node);
                for (size_t i = 0; i < count && budget > 0; ++i)
                {
                    if (auto* found = Run(node->children_begin[i], hash, depth + 1, budget))
                        return found;
                }
                return nullptr;
            }
        };

        return Search::Run(root, dormant_aimbot::NativeLabelHash, 0, budget);
    }

    // The row is identified by its label hash only: the cheat swaps derived
    // vtables after construction, so comparing vtable pointers is unreliable.
    bool IsNativeRow(nl_menu::Node* node)
    {
        return node && node->hash == dormant_aimbot::NativeLabelHash;
    }

    // The cheat's own dormant aimbot stays impossible to switch on: the value
    // override (+BD / +BE) is pinned to "off" while the stored value (+BC) is
    // left alone so the user's old keybind keeps flipping it and we can see it.
    void PinNative(nl_menu::Node* node)
    {
        if (!IsNativeRow(node))
            return;
        auto* bytes = reinterpret_cast<unsigned char*>(node);
        bytes[OverrideValueOffset] = 0;
        bytes[OverrideFlagOffset] = 1;
    }

    // Moves the native row out of its card so nothing draws it again. The object
    // itself stays alive, so its stored value is still readable for the bind.
    void DetachNative(nl_menu::Node* node)
    {
        if (!node)
            return;
        if (nl_menu::Node* parent = node->parent)
        {
            if (nl_menu::Contains(parent, node))
                nl_menu::RemoveChild(parent, node);
        }
    }

    // Our row goes into the same card the native one was built in (the Ragebot
    // "Enabled" gear), so it sits exactly where the old checkbox used to.
    void EnsureOwnRow(nl_menu::Node* card)
    {
        if (!card)
            return;
        if (g_own_row && nl_menu::Contains(card, g_own_row))
            return;
        g_row_ready = false;
        g_own_row = nl_menu::CreateCallbackRow(card, dormant_aimbot::SettingsRowHash,
            dormant_aimbot::RenderRow);
        g_row_ready = g_own_row != nullptr;
    }

    void PrepareCard(nl_menu::Node* card)
    {
        if (!card)
            return;

        nl_menu::Node* native = FindNativeRow(card);
        if (!native)
            native = g_native_node;
        if (!native)
            return;

        g_native_node = native;
        g_card = card;
        PinNative(native);

        // our row has to live where the native one lived: the Ragebot "Enabled"
        // gear card, right below everything else
        EnsureOwnRow(card);
        DetachNative(native);
    }

    using CardCtorFn = void* (__fastcall*)(void*, void*);

    // The card constructor is the only place that hands out the node our row has
    // to live in; registers nothing else.
    void* __fastcall CardCtor(void* card, void* second)
    {
        const auto construct = reinterpret_cast<CardCtorFn>(g_ctor_trampoline);
        if (!construct)
            return nullptr;
        void* result = construct(card, second);
        __try
        {
            PrepareCard(static_cast<nl_menu::Node*>(card));
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
        return result;
    }

    bool InstallCtorHook(dormant_aimbot::InstallHookFn installer)
    {
        if (g_ctor_trampoline)
            return true;
        if (std::memcmp(reinterpret_cast<const void*>(RagebotMainCardCtor),
                RagebotMainCardGuard, sizeof(RagebotMainCardGuard)) != 0)
            return false;
        if (!installer)
            return false;

        return installer(RagebotMainCardCtor, reinterpret_cast<void*>(&CardCtor),
            &g_ctor_trampoline, RagebotMainCardNops);
    }

    // ---------------------------------------------------------- bind forward
    void ForwardBind()
    {
        if (!IsNativeRow(g_native_node))
            return;

        auto* bytes = reinterpret_cast<unsigned char*>(g_native_node);
        const unsigned char stored = bytes[StoredValueOffset];

        if (!g_have_baseline)
        {
            g_have_baseline = true;
            g_baseline_stored = stored;
            // migrate: someone who had the old checkbox on gets ours on
            if (stored)
                dormant_aimbot::SetEnabled(true);
        }
        else if (stored != g_baseline_stored)
        {
            g_baseline_stored = stored;
            dormant_aimbot::SetEnabled(stored != 0);
        }

        // a hold-style bind drives the override slot instead
        if (bytes[OverrideValueOffset] != 0)
            dormant_aimbot::SetEnabled(true);

        PinNative(g_native_node);
    }

    DWORD __stdcall Worker(void*)
    {
        for (;;)
        {
            Sleep(50);
            __try
            {
                dormant_aimbot::Poll();
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
            }
        }
        return 0;
    }

    void StartWorker()
    {
        HANDLE thread = nullptr;
        if (NT_SUCCESS(NtCreateThreadEx(&thread, THREAD_ALL_ACCESS, nullptr, NtCurrentProcess(),
                reinterpret_cast<PUSER_THREAD_START_ROUTINE>(&Worker), nullptr,
                THREAD_CREATE_FLAGS_NONE, 0, 0, 0, nullptr)))
            NtClose(thread);
    }
}

namespace dormant_aimbot
{
    bool Install(InstallHookFn installer)
    {
        if (g_installed)
            return true;

        if (!InstallCtorHook(installer))
        {
            OutputDebugStringA("[dormant aimbot] card constructor hook was not applied.\n");
        }

        __try
        {
            if (auto* native = FindNativeRow(nl_menu::SidebarRoot()))
            {
                g_native_node = native;
                if (!g_card)
                    g_card = native->parent;
                PinNative(native);
                EnsureOwnRow(g_card);
                DetachNative(native);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }

        StartWorker();
        g_installed = true;
        return true;
    }

    bool Enabled()
    {
        __try
        {
            return nl_dormant_aimbot_state() != 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    void SetEnabled(bool value)
    {
        __try
        {
            nl_dormant_aimbot_set(value ? 1 : 0);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    bool __fastcall RenderRow(nl_menu::Node*, void*)
    {
        __try
        {
            bool value = Enabled();
            if (nl_imgui::Checkbox("dormant aimbot", &value))
                SetEnabled(value);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
        return false;
    }

    void Poll()
    {
        __try
        {
            if (!IsNativeRow(g_native_node))
            {
                if (auto* native = FindNativeRow(nl_menu::SidebarRoot()))
                    g_native_node = native;
            }

            if (IsNativeRow(g_native_node))
            {
                ForwardBind();
                PinNative(g_native_node);
            }
            EnsureOwnRow(g_card);
            DetachNative(g_native_node);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }
}
