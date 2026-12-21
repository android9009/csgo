#include "ragebot_controls.h"
#include "nl_controls.h"
#include "ragebot_diagnostics.h"
#include <Windows.h>
#include <atomic>
#include <new>

namespace ragebot_controls
{
    namespace detail
    {
        constexpr uintptr_t ConstructorAddress = nl_menu::SidebarConstructor;
        // The scalar deleting wrapper at 412AD240 calls this destructor. Its
        // own first seven bytes contain a relative call; hook this six-byte
        // prologue instead so HookFn never relocates a nested relative call.
        constexpr uintptr_t DestructorAddress = 0x413274C0;
        constexpr uintptr_t LocalizationAddress = 0x41B969A0;
        constexpr uint32_t DirectHash = nl_menu::Hash("femboylose_ragebot_direct_shot");
        constexpr uint32_t DirectTooltipHash = nl_menu::Hash("femboylose_ragebot_direct_shot_desc");
        constexpr uint32_t IgnoreMinDamageHash = nl_menu::Hash("femboylose_ragebot_direct_shot_ignore_min_damage");
        constexpr uint32_t IgnoreMinDamageTooltipHash = nl_menu::Hash("femboylose_ragebot_direct_shot_ignore_min_damage_desc");
        constexpr uint32_t ForceHash = nl_menu::Hash("femboylose_ragebot_force_shot");
        constexpr uint32_t ForceTooltipHash = nl_menu::Hash("femboylose_ragebot_force_shot_desc");
        constexpr uint8_t ConstructorGuard[] = {0x55,0x89,0xE5,0x53,0x57};
        constexpr uint8_t DestructorGuard[] = {0x55,0x53,0x57,0x56,0x89,0xCE};
        constexpr uint8_t LocalizationGuard[] = {0x57,0x56,0x89,0xCE,0x51};
        constexpr uint8_t BoolGuard[] = {0x55,0x89,0xE5,0x53,0x57,0x56,0x83,0xEC,0x20};
        using ConstructorFn = nl_menu::Node*(__thiscall*)(nl_menu::Node*);
        using DestructorFn = void(__thiscall*)(nl_menu::Node*);
        using LocalizationFn = nl_menu::NativeString*(__thiscall*)(void*, nl_menu::NativeString*, uint32_t, int, uint32_t);
        void* constructor_trampoline = nullptr;
        void* destructor_trampoline = nullptr;
        void* localization_trampoline = nullptr;
        std::atomic<bool> armed{false};
        SRWLOCK lifetime_lock = SRWLOCK_INIT;
        // Native config operations construct and destroy temporary sidebars.
        // Each tree needs its own settings for native serialization, while
        // gameplay must read only the sidebar published at SidebarPointer.
        struct RootControls
        {
            nl_menu::Node* root = nullptr;
            nl_controls::OwnedBool direct;
            nl_controls::OwnedBool ignore_min_damage;
            // Accuracy has 16 native weapon panes. These stateless rows draw
            // the Global pane's real native setting, preserving one shared
            // Direct Shot toggle, options collection and hotkey state.
            nl_menu::Node* direct_views[15]{};
            nl_controls::OwnedBool force[16];
            RootControls* next = nullptr;
            bool complete = false;
        };
        RootControls* roots = nullptr;

        template<size_t N> bool Matches(uintptr_t address, const uint8_t (&bytes)[N])
        {
            return std::memcmp(reinterpret_cast<const void*>(address), bytes, N) == 0;
        }
        bool GuardsMatch()
        {
            return Matches(ConstructorAddress, ConstructorGuard)
                && Matches(DestructorAddress, DestructorGuard)
                && Matches(LocalizationAddress, LocalizationGuard)
                && Matches(nl_controls::BoolConstructor, BoolGuard)
                && *reinterpret_cast<const uintptr_t*>(nl_controls::BoolVtable) == 0x412A5C50
                && *reinterpret_cast<const uintptr_t*>(nl_controls::BoolVtable + 0x1C) == 0x412D4010
                && *reinterpret_cast<const uintptr_t*>(nl_controls::BoolVtable + 0x20) == 0x412BC980
                && *reinterpret_cast<const uintptr_t*>(nl_controls::BoolVtable + 0xAC) == 0x41BA4D70
                && *reinterpret_cast<const uintptr_t*>(nl_menu::GenericVtable + 0x04) == 0x41BB7750
                && *reinterpret_cast<const uintptr_t*>(nl_menu::GenericVtable + 0x1C) == 0x41BB7D60
                && *reinterpret_cast<const uintptr_t*>(nl_menu::GenericVtable + 0x20) == 0x41BB95B0;
        }
        RootControls* FindUnlocked(nl_menu::Node* root)
        {
            for (auto* owned = roots; owned; owned = owned->next)
                if (owned->root == root) return owned;
            return nullptr;
        }
        RootControls* PublishedUnlocked()
        {
            auto* root = *reinterpret_cast<nl_menu::Node* volatile*>(nl_menu::SidebarPointer);
            auto* owned = FindUnlocked(root);
            return owned && owned->complete ? owned : nullptr;
        }
        RootControls* ViewOwnerUnlocked(const nl_menu::Node* view)
        {
            for (auto* owned = roots; owned; owned = owned->next)
                for (auto* candidate : owned->direct_views)
                    if (candidate == view && view && owned->complete) return owned;
            return nullptr;
        }
        bool __fastcall RenderDirectView(nl_menu::Node* view, void*)
        {
            AcquireSRWLockShared(&lifetime_lock);
            const auto* owned = ViewOwnerUnlocked(view);
            bool result = false;
            if (owned)
            {
                auto* direct = owned->direct.AsNode();
                using RenderFn = bool(__thiscall*)(nl_menu::Node*);
                const auto render = *reinterpret_cast<uintptr_t*>(direct->vtable + 0x14);
                result = reinterpret_cast<RenderFn>(render)(direct);
            }
            ReleaseSRWLockShared(&lifetime_lock);
            return result;
        }
        void* __fastcall SerializeDirectView(nl_menu::Node* view, void*, void* output)
        {
            AcquireSRWLockShared(&lifetime_lock);
            const auto* owned = ViewOwnerUnlocked(view);
            if (owned)
            {
                auto* direct = owned->direct.AsNode();
                using SerializeFn = void*(__thiscall*)(nl_menu::Node*, void*);
                const auto serialize = *reinterpret_cast<uintptr_t*>(direct->vtable + 0x1C);
                reinterpret_cast<SerializeFn>(serialize)(direct, output);
            }
            else if (output)
            {
                *static_cast<uint8_t*>(output) = 0;
                *reinterpret_cast<uintptr_t*>(static_cast<uint8_t*>(output) + 8) = 0;
            }
            ReleaseSRWLockShared(&lifetime_lock);
            return output;
        }
        void __fastcall LoadDirectView(nl_menu::Node*, void*, void*)
        {
            // Only the Global pane owns the saved value. Profile copies may
            // serialize a view to preserve native keybind metadata, but loads
            // and resets of another weapon pane must not change shared state.
        }
        void ReleaseUnlocked(nl_menu::Node* root)
        {
            for (auto** slot = &roots; *slot; slot = &(*slot)->next)
            {
                auto* owned = *slot;
                if (owned->root != root) continue;
                *slot = owned->next;
                for (auto* view : owned->direct_views) nl_menu::Destroy(view);
                for (auto& setting : owned->force) nl_controls::DestroyBool(setting);
                nl_controls::DestroyBool(owned->ignore_min_damage);
                nl_controls::DestroyBool(owned->direct);
                delete owned;
                return;
            }
        }
        bool RegisterUnlocked(nl_menu::Node* root)
        {
            if (auto* existing = FindUnlocked(root))
            {
                if (existing->complete) return true;
                ReleaseUnlocked(root);
            }
            if (!root || root->vtable != nl_menu::SidebarVtable)
            {
                ragebot_diagnostics::Log("Controls registration root=%p rejected: sidebar vtable=%08lX",
                    static_cast<void*>(root), root ? root->vtable : 0);
                return false;
            }
            auto* bytes = reinterpret_cast<uint8_t*>(root);
            auto* accuracy_group = reinterpret_cast<nl_menu::Node*>(bytes + 0x10C0);
            if (accuracy_group->hash != 0x0B5C29D3)
            {
                ragebot_diagnostics::Log("Controls registration root=%p rejected: Accuracy group hash=%08lX",
                    static_cast<void*>(root), accuracy_group->hash);
                return false;
            }
            nl_menu::Node* accuracy[16]{};
            nl_menu::Node* hit_chance[16]{};
            for (size_t i = 0; i < 16; ++i)
            {
                // Sidebar 412E55BB/412E561E: 16 Accuracy instances, 4B8
                // bytes each. Constructor 412F1870 registers Auto Scope then
                // Auto Stop (the shared localized label hash A5574D24).
                accuracy[i] = reinterpret_cast<nl_menu::Node*>(bytes + 0x1188 + i * 0x4B8);
                auto* auto_stop = reinterpret_cast<nl_menu::Node*>(reinterpret_cast<uint8_t*>(accuracy[i]) + 0x1B8);
                const size_t count = nl_menu::ChildCount(accuracy[i]);
                if (auto_stop->hash != 0xA5574D24 || count != 2
                    || accuracy[i]->children_begin[0]->hash != 0xA2F679E4
                    || accuracy[i]->children_begin[1] != auto_stop)
                {
                    ragebot_diagnostics::Log("Controls registration root=%p rejected: Accuracy context=%zu Auto Stop hash=%08lX children=%zu",
                        static_cast<void*>(root), i, auto_stop->hash, count);
                    return false;
                }
                auto* selection = reinterpret_cast<nl_menu::Node*>(bytes + 0x5DD0 + i * 0xA30);
                hit_chance[i] = reinterpret_cast<nl_menu::Node*>(reinterpret_cast<uint8_t*>(selection) + 0x508);
                if (hit_chance[i]->hash != 0xB64FF853 || !nl_menu::Contains(selection, hit_chance[i]))
                {
                    ragebot_diagnostics::Log("Controls registration root=%p rejected: Hit Chance context=%zu hash=%08lX children=%zu",
                        static_cast<void*>(root), i, hit_chance[i]->hash, nl_menu::ChildCount(selection));
                    return false;
                }
            }
            auto* owned = new (std::nothrow) RootControls;
            if (!owned)
            {
                ragebot_diagnostics::Log("Controls registration root=%p failed: owner allocation", static_cast<void*>(root));
                return false;
            }
            owned->root = root;
            owned->next = roots;
            roots = owned;
            owned->direct = nl_controls::CreateBool(accuracy[0], DirectHash, DirectTooltipHash);
            if (owned->direct)
                owned->ignore_min_damage = nl_controls::CreateBool(owned->direct.AsNode(),
                    IgnoreMinDamageHash, IgnoreMinDamageTooltipHash);
            if (!owned->direct || !owned->ignore_min_damage)
            {
                ragebot_diagnostics::Log("Controls registration root=%p failed: Direct Shot/Ignore Min. Damage creation node=%p",
                    static_cast<void*>(root), static_cast<void*>(owned->direct.value));
                ReleaseUnlocked(root);
                return false;
            }
            for (size_t i = 0; i < 16; ++i)
            {
                if (i)
                {
                    auto* view = nl_menu::CreateCallbackRow(accuracy[i], DirectHash, &RenderDirectView);
                    owned->direct_views[i - 1] = view;
                    if (!view)
                    {
                        ragebot_diagnostics::Log("Controls registration root=%p failed: Direct Shot view context=%zu",
                            static_cast<void*>(root), i);
                        ReleaseUnlocked(root);
                        return false;
                    }
                    auto* table = reinterpret_cast<uintptr_t*>(view->vtable);
                    table[0x1C / 4] = reinterpret_cast<uintptr_t>(&SerializeDirectView);
                    table[0x20 / 4] = reinterpret_cast<uintptr_t>(&LoadDirectView);
                }
                owned->force[i] = nl_controls::CreateBool(hit_chance[i], ForceHash, ForceTooltipHash);
                if (!owned->force[i])
                {
                    ragebot_diagnostics::Log("Controls registration root=%p failed: Force Shot context=%zu",
                        static_cast<void*>(root), i);
                    ReleaseUnlocked(root);
                    return false;
                }
            }
            owned->complete = true;
            ragebot_diagnostics::Log("Controls registered root=%p: 18 native settings, 15 Direct Shot views, published=%d",
                static_cast<void*>(root), PublishedUnlocked() == owned);
            return true;
        }
        // The built-in Legitbot tab is an inline native object. Do not remove
        // it from its parent's vector or destroy it: native config and teardown
        // still own the tree. Its visibility virtual at +0x28 reads byte +0x08
        // (412F7E40); the shared visibility check at 41BB9E90 consults it.
        void HideLegitbotUnlocked(nl_menu::Node* root)
        {
            constexpr size_t AimbotOffset = 0xC8;
            constexpr size_t LegitbotOffset = 0x17D70;
            constexpr uint32_t LegitbotHash = 0x7E23C25F;
            constexpr uintptr_t LegitbotVtable = 0x4205BC54;
            if (!root || root->vtable != nl_menu::SidebarVtable) return;
            auto* bytes = reinterpret_cast<uint8_t*>(root);
            auto* aimbot = reinterpret_cast<nl_menu::Node*>(bytes + AimbotOffset);
            auto* tab = reinterpret_cast<nl_menu::Node*>(bytes + LegitbotOffset);
            if (tab->hash != LegitbotHash || tab->vtable != LegitbotVtable
                || tab->parent != aimbot || !nl_menu::Contains(aimbot, tab)
                || *reinterpret_cast<const uintptr_t*>(LegitbotVtable + 0x28) != 0x412F7E40)
            {
                ragebot_diagnostics::Log("Legitbot tab not hidden: native menu layout differs root=%p",
                    static_cast<void*>(root));
                return;
            }
            reinterpret_cast<uint8_t*>(tab)[0x08] = 0;
            ragebot_diagnostics::Log("Legitbot tab hidden root=%p tab=%p", static_cast<void*>(root), static_cast<void*>(tab));
        }
        void Register(nl_menu::Node* root)
        {
            AcquireSRWLockExclusive(&lifetime_lock);
            __try
            {
                HideLegitbotUnlocked(root);
                RegisterUnlocked(root);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                const DWORD code = GetExceptionCode();
                ReleaseUnlocked(root);
                ragebot_diagnostics::Log("Controls registration root=%p fault=%08lX; that root rolled back",
                    static_cast<void*>(root), code);
            }
            ReleaseSRWLockExclusive(&lifetime_lock);
        }
        nl_menu::Node* __fastcall Constructor(nl_menu::Node* root, void*)
        {
            auto* result = reinterpret_cast<ConstructorFn>(constructor_trampoline)(root);
            if (armed.load(std::memory_order_acquire)) Register(root);
            return result;
        }
        void __fastcall Destructor(nl_menu::Node* root, void*)
        {
            AcquireSRWLockExclusive(&lifetime_lock);
            ragebot_diagnostics::Log("Controls teardown root=%p registered=%d published=%d", static_cast<void*>(root),
                FindUnlocked(root) != nullptr,
                root == *reinterpret_cast<nl_menu::Node* volatile*>(nl_menu::SidebarPointer));
            ReleaseUnlocked(root);
            ReleaseSRWLockExclusive(&lifetime_lock);
            reinterpret_cast<DestructorFn>(destructor_trampoline)(root);
        }
        const char* CustomText(uint32_t hash)
        {
            switch (hash)
            {
            case DirectHash: return "Direct Shot";
            case IgnoreMinDamageHash: return "Ignore Min. Damage";
            case ForceHash: return "Force Shot";
            case DirectTooltipHash:
                return "Uses every hitbox and maximum multipoint with native backtrack. Bypasses Hit Chance, Delay Shot, forced safety and body aim. Keeps minimum damage unless Ignore Min. Damage is enabled.";
            case IgnoreMinDamageTooltipHash:
                return "Overrides the configured minimum damage with 1 damage while Direct Shot is enabled.";
            case ForceTooltipHash:
                return "Allows a shot at maximum weapon accuracy even if Hit Chance is not met. Normal shots may fire sooner when Hit Chance passes.";
            default: return nullptr;
            }
        }
        nl_menu::NativeString* String(nl_menu::NativeString* out, const char* text)
        {
            std::memset(out, 0, sizeof(*out));
            out->capacity = 15;
            const size_t length = std::strlen(text);
            char* destination = out->buffer;
            if (length > 15)
            {
                destination = static_cast<char*>(nl_controls::NativeRuntime().allocate(length + 1));
                if (!destination) return out;
                *reinterpret_cast<char**>(out->buffer) = destination;
                out->capacity = static_cast<uint32_t>(length);
            }
            std::memcpy(destination, text, length + 1);
            out->length = static_cast<uint32_t>(length);
            return out;
        }
        nl_menu::NativeString* __fastcall Localization(void* context, void*, nl_menu::NativeString* out,
            uint32_t hash, int language, uint32_t local_context)
        {
            if (const char* text = CustomText(hash)) return String(out, text);
            return reinterpret_cast<LocalizationFn>(localization_trampoline)(context, out, hash, language, local_context);
        }
    }

    bool Ready()
    {
        AcquireSRWLockShared(&detail::lifetime_lock);
        const bool ready = detail::PublishedUnlocked() != nullptr;
        ReleaseSRWLockShared(&detail::lifetime_lock);
        return ready;
    }
    bool DirectShot()
    {
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        const bool value = owned && nl_controls::Value(owned->direct.value);
        ReleaseSRWLockShared(&detail::lifetime_lock);
        return value;
    }
    bool DirectShotIgnoreMinDamage()
    {
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        const bool value = owned && nl_controls::Value(owned->ignore_min_damage.value);
        ReleaseSRWLockShared(&detail::lifetime_lock);
        return value;
    }
    bool ForceShot(unsigned weapon_context)
    {
        if (weapon_context >= 16) return false;
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        const bool value = owned && nl_controls::Value(owned->force[weapon_context].value);
        ReleaseSRWLockShared(&detail::lifetime_lock);
        return value;
    }
    bool Install(HookInstaller install_hook)
    {
        if (detail::armed.load(std::memory_order_acquire)) return true;
        if (!install_hook || !detail::GuardsMatch()) return false;
        HMODULE lifetime = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&detail::Constructor), &lifetime)) return false;
        // Publish rows only after localization and teardown hooks both exist.
        if (!detail::localization_trampoline && !install_hook(detail::LocalizationAddress,
            reinterpret_cast<void*>(&detail::Localization), &detail::localization_trampoline, 0)) return false;
        if (!detail::destructor_trampoline && !install_hook(detail::DestructorAddress,
            reinterpret_cast<void*>(&detail::Destructor), &detail::destructor_trampoline, 1)) return false;
        if (!detail::constructor_trampoline && !install_hook(detail::ConstructorAddress,
            reinterpret_cast<void*>(&detail::Constructor), &detail::constructor_trampoline, 0)) return false;
        detail::armed.store(true, std::memory_order_release);
        return true;
    }
}
