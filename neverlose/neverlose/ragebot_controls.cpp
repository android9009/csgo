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
        constexpr uint32_t AimbotHash = nl_menu::Hash("aimbot");
        constexpr uint32_t LegitbotHash = nl_menu::Hash("legitbot");
        constexpr uint32_t PatchesHash = nl_menu::Hash("femboylose_patches");
        constexpr uint32_t PatchesGroupHash = nl_menu::Hash("femboylose_patches_options");
        constexpr uint32_t BacktrackFixHash = nl_menu::Hash("femboylose_patches_backtrack_fix");
        constexpr uint32_t BacktrackFixTooltipHash = nl_menu::Hash("femboylose_patches_backtrack_fix_desc");
        constexpr uint32_t BacktrackCustomFallbackHash = nl_menu::Hash("femboylose_patches_backtrack_custom_fallback");
        constexpr uint32_t BacktrackCustomFallbackTooltipHash = nl_menu::Hash("femboylose_patches_backtrack_custom_fallback_desc");
        // Exact subobjects recovered from this image's Sidebar constructor.
        constexpr size_t AimbotOffset = 200;
        constexpr size_t LegitbotOffset = 97648;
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
            nl_menu::Node* aimbot = nullptr;
            nl_menu::Node* legitbot = nullptr;
            nl_menu::Node* legitbot_next = nullptr;
            nl_menu::Node* patches_tab = nullptr;
            nl_menu::Node* patches_group = nullptr;
            bool legitbot_hidden = false;
            nl_controls::OwnedBool backtrack_fix;
            nl_controls::OwnedBool backtrack_custom_fallback;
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
        bool InsertChildBefore(nl_menu::Node* parent, nl_menu::Node* child, nl_menu::Node* before)
        {
            if (!parent || !child) return false;
            if (nl_menu::Contains(parent, child))
            {
                child->parent = parent;
                return true;
            }
            const size_t count = nl_menu::ChildCount(parent);
            if (!parent->children_begin || !parent->children_end || !parent->children_capacity
                || parent->children_end >= parent->children_capacity)
                return false;

            size_t insertion = count;
            if (before)
                for (size_t i = 0; i < count; ++i)
                    if (parent->children_begin[i] == before)
                    {
                        insertion = i;
                        break;
                    }
            for (size_t i = count; i > insertion; --i)
                parent->children_begin[i] = parent->children_begin[i - 1];
            parent->children_begin[insertion] = child;
            ++parent->children_end;
            child->parent = parent;
            return true;
        }
        void RestorePatchesTab(RootControls* owned)
        {
            if (!owned) return;
            if (owned->patches_tab)
            {
                nl_menu::Destroy(owned->patches_tab);
                owned->patches_tab = nullptr;
            }
            owned->patches_group = nullptr;
            if (owned->legitbot_hidden)
            {
                if (!InsertChildBefore(owned->aimbot, owned->legitbot, owned->legitbot_next))
                {
                    ragebot_diagnostics::Log("Patches teardown root=%p could not restore native Legitbot node=%p",
                        static_cast<void*>(owned->root), static_cast<void*>(owned->legitbot));
                    return;
                }
                owned->legitbot_hidden = false;
                ragebot_diagnostics::Log("Patches teardown root=%p restored native Legitbot at its original position",
                    static_cast<void*>(owned->root));
            }
            owned->aimbot = nullptr;
            owned->legitbot = nullptr;
            owned->legitbot_next = nullptr;
        }
        bool InstallPatchesTab(RootControls* owned)
        {
            if (!owned || !owned->root) return false;
            auto* bytes = reinterpret_cast<uint8_t*>(owned->root);
            auto* aimbot = nl_menu::FindChild(owned->root, AimbotHash);
            auto* expected_aimbot = reinterpret_cast<nl_menu::Node*>(bytes + AimbotOffset);
            auto* expected_legitbot = reinterpret_cast<nl_menu::Node*>(bytes + LegitbotOffset);
            auto* legitbot = aimbot ? nl_menu::FindChild(aimbot, LegitbotHash) : nullptr;
            if (!aimbot || aimbot != expected_aimbot || aimbot->hash != AimbotHash
                || aimbot->parent != owned->root || !legitbot || legitbot != expected_legitbot
                || legitbot->hash != LegitbotHash || legitbot->parent != aimbot
                || !nl_menu::Contains(aimbot, legitbot)
                || nl_menu::FindChild(aimbot, PatchesHash))
            {
                ragebot_diagnostics::Log("Patches registration root=%p rejected: native Aimbot/Legitbot layout mismatch",
                    static_cast<void*>(owned->root));
                return false;
            }

            nl_menu::Node* next = nullptr;
            const size_t count = nl_menu::ChildCount(aimbot);
            for (size_t i = 0; i < count; ++i)
                if (aimbot->children_begin[i] == legitbot)
                {
                    if (i + 1 < count) next = aimbot->children_begin[i + 1];
                    break;
                }
            owned->aimbot = aimbot;
            owned->legitbot = legitbot;
            owned->legitbot_next = next;

            auto* patches = nl_menu::CreateTab(aimbot, PatchesHash);
            if (!patches)
            {
                ragebot_diagnostics::Log("Patches registration root=%p failed: native tab creation",
                    static_cast<void*>(owned->root));
                return false;
            }
            owned->patches_tab = patches;
            owned->patches_group = nl_menu::CreateGroup(patches, PatchesGroupHash, 0);
            if (!owned->patches_group)
            {
                ragebot_diagnostics::Log("Patches registration root=%p failed: content group creation",
                    static_cast<void*>(owned->root));
                RestorePatchesTab(owned);
                return false;
            }

            // Legitbot is an inline native sidebar subobject. Detach it only
            // from the visible Aimbot child list; retain it intact and restore
            // it before the original Sidebar destructor runs.
            owned->legitbot_hidden = true;
            if (!nl_menu::RemoveChild(aimbot, legitbot))
            {
                ragebot_diagnostics::Log("Patches registration root=%p failed: could not detach Legitbot navigation",
                    static_cast<void*>(owned->root));
                RestorePatchesTab(owned);
                return false;
            }
            if (next && !nl_menu::MoveBefore(aimbot, patches, next))
            {
                ragebot_diagnostics::Log("Patches registration root=%p failed: could not preserve tab position",
                    static_cast<void*>(owned->root));
                RestorePatchesTab(owned);
                return false;
            }
            ragebot_diagnostics::Log("Patches registered root=%p: Legitbot hidden, Patches occupies its navigation position",
                static_cast<void*>(owned->root));
            return true;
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
                nl_controls::DestroyBool(owned->backtrack_custom_fallback);
                nl_controls::DestroyBool(owned->backtrack_fix);
                nl_controls::DestroyBool(owned->ignore_min_damage);
                nl_controls::DestroyBool(owned->direct);
                RestorePatchesTab(owned);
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
            if (!InstallPatchesTab(owned))
            {
                ragebot_diagnostics::Log("Controls registration root=%p failed: Patches page replacement",
                    static_cast<void*>(root));
                ReleaseUnlocked(root);
                return false;
            }
            owned->backtrack_fix = nl_controls::CreateBool(owned->patches_group,
                BacktrackFixHash, BacktrackFixTooltipHash);
            if (!owned->backtrack_fix)
            {
                ragebot_diagnostics::Log("Controls registration root=%p failed: Backtrack Fix creation",
                    static_cast<void*>(root));
                ReleaseUnlocked(root);
                return false;
            }
            owned->backtrack_custom_fallback = nl_controls::CreateBool(
                owned->backtrack_fix.AsNode(), BacktrackCustomFallbackHash,
                BacktrackCustomFallbackTooltipHash);
            if (!owned->backtrack_custom_fallback)
            {
                ragebot_diagnostics::Log("Controls registration root=%p failed: Custom Fallback creation",
                    static_cast<void*>(root));
                ReleaseUnlocked(root);
                return false;
            }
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
            ragebot_diagnostics::Log("Controls registered root=%p: 20 native settings, 15 Direct Shot views, published=%d",
                static_cast<void*>(root), PublishedUnlocked() == owned);
            return true;
        }
        void Register(nl_menu::Node* root)
        {
            AcquireSRWLockExclusive(&lifetime_lock);
            __try
            {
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
            case PatchesHash: return "Patches";
            case PatchesGroupHash: return "Patch options";
            case BacktrackFixHash: return "Backtrack Fix";
            case BacktrackFixTooltipHash:
                return "Prefer a stable eligible historical record. Enable Custom Fallback below to let the custom selector replace the native choice more broadly. Experimental; target signatures and record layout are not verified. Does not change shot settings.";
            case BacktrackCustomFallbackHash: return "Custom Fallback";
            case BacktrackCustomFallbackTooltipHash:
                return "Use the custom history walk as the primary selection: attempt to replace the native choice with its oldest eligible record, even outside the origin/yaw stability window or when the current record fails its expected check. Candidates still must pass native valid/expiry, flag, chronology and ring-window guards; expired records are not forced. Experimental; target layout is not verified.";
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
    bool BacktrackFix()
    {
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        const bool value = owned && nl_controls::Value(owned->backtrack_fix.value);
        ReleaseSRWLockShared(&detail::lifetime_lock);
        return value;
    }
    bool BacktrackCustomFallback()
    {
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        const bool value = owned && nl_controls::Value(owned->backtrack_custom_fallback.value);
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
