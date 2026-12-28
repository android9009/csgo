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
        constexpr uint32_t ForceTooltipHash = nl_menu::Hash("femboylose_ragebot_force_shot_desc");
        // Field of View lives in the Ragebot tab's "Main" group, which is the
        // only group that exists once instead of per weapon.
        constexpr uint32_t FieldOfViewHash = 0xA0E1F43E;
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
        // One Force Shot row per Hit Chance context (the Ragebot tab builds 16
        // of them, one per weapon setup), with a single Main-group row kept as
        // the fallback for a config that has no Hit Chance row at all.
        constexpr size_t kMaxForceRows = 16;
        constexpr uint32_t HitChanceHash = 0xB64FF853;

        struct RootControls
        {
            nl_menu::Node* root = nullptr;
            nl_controls::OwnedBool force[kMaxForceRows];
            size_t force_count = 0;
            bool under_hit_chance = false;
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
        void ReleaseUnlocked(nl_menu::Node* root)
        {
            for (auto** slot = &roots; *slot; slot = &(*slot)->next)
            {
                auto* owned = *slot;
                if (owned->root != root) continue;
                *slot = owned->next;
                for (size_t i = 0; i < owned->force_count; ++i)
                    nl_controls::DestroyBool(owned->force[i]);
                delete owned;
                return;
            }
        }
        // One row, always visible: the Ragebot tab's "Main" group is found by
        // its Field of View child instead of a fixed offset, so the same lookup
        // works for every per-weapon layout of this build.
        // Walks the built sidebar instead of trusting fixed byte offsets: the
        // row hashes are stable, the object layout is not.
        void CollectHitChance(nl_menu::Node* node, nl_menu::Node** out, size_t& count, int depth)
        {
            if (!node || count >= kMaxForceRows || depth > 8)
                return;
            if (node->hash == HitChanceHash)
            {
                out[count++] = node;
                return;
            }
            const size_t children = nl_menu::ChildCount(node);
            for (size_t i = 0; i < children && count < kMaxForceRows; ++i)
                CollectHitChance(node->children_begin[i], out, count, depth + 1);
        }

        bool g_main_group_fallback = false;
        nl_menu::Node* FindMainGroup(nl_menu::Node* root)
        {
            const size_t count = nl_menu::ChildCount(root);
            nl_menu::Node* largest = nullptr;
            size_t largest_children = 0;
            for (size_t i = 0; i < count; ++i)
            {
                nl_menu::Node* group = root->children_begin[i];
                if (!group)
                    continue;
                if (nl_menu::FindChild(group, FieldOfViewHash))
                {
                    g_main_group_fallback = false;
                    return group;
                }
                // A config can drop or move Field of view, so remember the
                // biggest group as a fallback instead of giving up on the row.
                const size_t children = nl_menu::ChildCount(group);
                if (children > largest_children)
                {
                    largest = group;
                    largest_children = children;
                }
            }
            g_main_group_fallback = largest != nullptr;
            return largest;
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
            auto* owned = new (std::nothrow) RootControls;
            if (!owned)
            {
                ragebot_diagnostics::Log("Controls registration root=%p failed: owner allocation", static_cast<void*>(root));
                return false;
            }
            owned->root = root;
            owned->next = roots;
            roots = owned;

            nl_menu::Node* hit_chance[kMaxForceRows]{};
            size_t hit_chance_count = 0;
            CollectHitChance(root, hit_chance, hit_chance_count, 0);
            for (size_t i = 0; i < hit_chance_count; ++i)
            {
                nl_controls::OwnedBool row = nl_controls::CreateBool(hit_chance[i], ForceHash, ForceTooltipHash);
                if (row)
                    owned->force[owned->force_count++] = row;
                else
                    ragebot_diagnostics::Log("Controls registration root=%p: Force Shot context=%zu rejected at %p",
                        static_cast<void*>(root), i, static_cast<void*>(hit_chance[i]));
            }
            owned->under_hit_chance = owned->force_count > 0;

            if (owned->force_count == 0)
            {
                auto* main_group = FindMainGroup(root);
                if (!main_group || nl_menu::ChildCount(main_group) < 3)
                {
                    ragebot_diagnostics::Log("Controls registration root=%p rejected: no Hit Chance row and Main group=%p children=%zu",
                        static_cast<void*>(root), static_cast<void*>(main_group),
                        main_group ? nl_menu::ChildCount(main_group) : 0u);
                    ReleaseUnlocked(root);
                    return false;
                }
                nl_controls::OwnedBool row = nl_controls::CreateBool(main_group, ForceHash, ForceTooltipHash);
                if (!row)
                {
                    ragebot_diagnostics::Log("Controls registration root=%p failed: Force Shot row in Main group=%p",
                        static_cast<void*>(root), static_cast<void*>(main_group));
                    ReleaseUnlocked(root);
                    return false;
                }
                owned->force[owned->force_count++] = row;
            }

            owned->complete = true;
            ragebot_diagnostics::Log("Controls registered root=%p: %zu Force Shot row(s) under %s, published=%d",
                static_cast<void*>(root), owned->force_count,
                owned->under_hit_chance ? "Hit Chance" : (g_main_group_fallback ? "the fallback group" : "Main"),
                PublishedUnlocked() == owned);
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
            case ForceHash: return "Force Shot";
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
    bool ForceShot()
    {
        AcquireSRWLockShared(&detail::lifetime_lock);
        const auto* owned = detail::PublishedUnlocked();
        // Any ticked row forces: with the per-weapon rows this means the gear
        // of the weapon you are holding, and the Main-group fallback row also
        // counts on its own.
        bool value = false;
        if (owned)
        {
            for (size_t i = 0; i < owned->force_count && !value; ++i)
                value = nl_controls::Value(owned->force[i].value);
        }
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
