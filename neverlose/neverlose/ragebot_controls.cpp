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
        constexpr uint32_t ForceHash = nl_menu::Hash("femboylose_ragebot_force_shot");
        constexpr uint32_t PatcherTabHash = nl_menu::Hash("femboylose_patcher_tab");
        constexpr uint32_t ForceTooltipHash = nl_menu::Hash("femboylose_ragebot_force_shot_desc");
        constexpr uint32_t BacktrackFixHash = nl_menu::Hash("femboylose_patcher_backtrack_fix");
        constexpr uint32_t BacktrackFixTooltipHash = nl_menu::Hash("femboylose_patcher_backtrack_fix_desc");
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
            nl_controls::OwnedBool force[16];
            // Empty placeholder tab in the Legitbot slot of the Aimbot section.
            nl_menu::Node* patcher_tab = nullptr;
            nl_controls::OwnedBool backtrack_fix;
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
        // The Legitbot tab is hidden, not removed, so the Patcher tab is
        // inserted in front of it: it takes the Legitbot slot while Legitbot
        // stays invisible. Layout checks match HideLegitbotUnlocked.
        nl_menu::Node* CreatePatcherTabUnlocked(nl_menu::Node* root)
        {
            constexpr size_t AimbotOffset = 0xC8;
            constexpr size_t LegitbotOffset = 0x17D70;
            constexpr uint32_t LegitbotHash = 0x7E23C25F;
            constexpr uintptr_t LegitbotVtable = 0x4205BC54;
            if (!root || root->vtable != nl_menu::SidebarVtable) return nullptr;
            auto* bytes = reinterpret_cast<uint8_t*>(root);
            auto* aimbot = reinterpret_cast<nl_menu::Node*>(bytes + AimbotOffset);
            auto* legit = reinterpret_cast<nl_menu::Node*>(bytes + LegitbotOffset);
            if (legit->hash != LegitbotHash || legit->vtable != LegitbotVtable
                || legit->parent != aimbot || !nl_menu::Contains(aimbot, legit))
            {
                ragebot_diagnostics::Log("Patcher tab skipped: native menu layout differs root=%p",
                    static_cast<void*>(root));
                return nullptr;
            }
            // Reuse the Legitbot icon so the placeholder sits in the same slot.
            char icon[16]{};
            if (legit->icon.capacity == 15 && legit->icon.length <= 15)
                std::memcpy(icon, legit->icon.buffer, legit->icon.length);
            auto* tab = nl_menu::CreateTab(aimbot, PatcherTabHash, icon);
            if (!tab)
            {
                ragebot_diagnostics::Log("Patcher tab creation failed root=%p", static_cast<void*>(root));
                return nullptr;
            }
            nl_menu::MoveBefore(aimbot, tab, legit);
            return tab;
        }
        void ReleaseUnlocked(nl_menu::Node* root)
        {
            for (auto** slot = &roots; *slot; slot = &(*slot)->next)
            {
                auto* owned = *slot;
                if (owned->root != root) continue;
                *slot = owned->next;
                for (auto& setting : owned->force) nl_controls::DestroyBool(setting);
                nl_controls::DestroyBool(owned->backtrack_fix);
                nl_menu::Destroy(owned->patcher_tab);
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
            for (size_t i = 0; i < 16; ++i)
            {
                owned->force[i] = nl_controls::CreateBool(hit_chance[i], ForceHash, ForceTooltipHash);
                if (!owned->force[i])
                {
                    ragebot_diagnostics::Log("Controls registration root=%p failed: Force Shot context=%zu",
                        static_cast<void*>(root), i);
                    ReleaseUnlocked(root);
                    return false;
                }
            }
            owned->patcher_tab = CreatePatcherTabUnlocked(root);
            if (owned->patcher_tab)
            {
                owned->backtrack_fix = nl_controls::CreateBool(owned->patcher_tab, BacktrackFixHash, BacktrackFixTooltipHash);
                if (!owned->backtrack_fix)
                    ragebot_diagnostics::Log("Patcher checkbox not created root=%p", static_cast<void*>(root));
            }
            owned->complete = true;
            ragebot_diagnostics::Log("Controls registered root=%p: 16 Force Shot settings, published=%d",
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
            case ForceHash: return "Force Shot";
            case PatcherTabHash: return "Patcher";
            case BacktrackFixHash: return "Backtrack fix";
            case BacktrackFixTooltipHash:
                return "Custom lag record selection from viera utils: uses the head record when it is within 8 units and 8 degrees, otherwise the oldest valid record. Also removes the break-distance delay and keeps valid records.";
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
    bool ForceShot(unsigned weapon_context)
    {
        if (weapon_context >= 16) return false;
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        const bool value = owned && nl_controls::Value(owned->force[weapon_context].value);
        ReleaseSRWLockShared(&detail::lifetime_lock);
        return value;
    }
    bool BacktrackFix()
    {
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        const bool value = owned && nl_controls::Value(owned->backtrack_fix.value);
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
