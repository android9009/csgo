#ifndef NEVERLOSE_NL_CONTROLS_H
#define NEVERLOSE_NL_CONTROLS_H

#include "nl_menu.h"

// Native typed settings are not nl_menu::Node containers: their +0x80 area
// holds hotkeys and a mutex, not the group's child vector. Keep them opaque.
namespace nl_controls
{
    inline constexpr uintptr_t BoolConstructor = 0x412E9ED0;
    inline constexpr uintptr_t BoolDestructor = 0x412E8970;
    inline constexpr uintptr_t BoolVtable = 0x4206B564;

    struct alignas(4) Bool { unsigned char bytes[0xF0]; };
    struct BoolArguments
    {
        uint32_t label;
        nl_menu::Node* parent;
        uint32_t default_value;
        uint32_t tooltip;
        uint32_t visibility_callable[10];
        uint32_t change_callable[10];
    };
    static_assert(sizeof(Bool) == 0xF0);
    static_assert(sizeof(BoolArguments) == 0x60);
    static_assert(offsetof(BoolArguments, visibility_callable) + 9 * 4 == 0x34);
    static_assert(offsetof(BoolArguments, change_callable) + 9 * 4 == 0x5C);

    // nl_listing.asm 412E9ED0: label/parent/tooltip at args +0/+4/+C,
    // bool default at +8, callable pointers +34/+5C, callee returns with ret60.
    using ConstructBoolFn = Bool*(__thiscall*)(Bool*, BoolArguments);
    using DestroyBoolFn = void(__thiscall*)(Bool*);
    struct Runtime
    {
        nl_menu::AllocateFn allocate = reinterpret_cast<nl_menu::AllocateFn>(0x41DA7C36);
        nl_menu::FreeFn free = reinterpret_cast<nl_menu::FreeFn>(0x41DA7C3F);
        ConstructBoolFn construct = reinterpret_cast<ConstructBoolFn>(BoolConstructor);
        DestroyBoolFn destroy = reinterpret_cast<DestroyBoolFn>(BoolDestructor);
        uintptr_t bool_vtable = BoolVtable;
    };
    inline Runtime& NativeRuntime() { static Runtime runtime; return runtime; }

    struct OwnedBool
    {
        Bool* value = nullptr;
        nl_menu::Node* container = nullptr;
        explicit operator bool() const { return value != nullptr; }
        nl_menu::Node* AsNode() const { return reinterpret_cast<nl_menu::Node*>(value); }
    };

    inline bool ParentVirtual(nl_menu::Node* parent, size_t offset)
    {
        using Fn = bool(__thiscall*)(nl_menu::Node*);
        return reinterpret_cast<Fn>(*reinterpret_cast<uintptr_t*>(parent->vtable + offset))(parent);
    }
    inline nl_menu::Node* ChildContainer(nl_menu::Node* parent)
    {
        if (!parent) return nullptr;
        if (ParentVirtual(parent, 0x10)) return parent;
        if (!ParentVirtual(parent, 0x44)) return nullptr;
        return *reinterpret_cast<nl_menu::Node**>(reinterpret_cast<uint8_t*>(parent) + 0x78);
    }
    inline OwnedBool CreateBool(nl_menu::Node* parent, uint32_t label, uint32_t tooltip = 0,
        bool default_value = false)
    {
        if (!parent || (!ParentVirtual(parent, 0x10) && !ParentVirtual(parent, 0x44))) return {};
        if (auto* children = ChildContainer(parent))
            if (nl_menu::FindChild(children, label)) return {};
        Runtime& api = NativeRuntime();
        auto* setting = static_cast<Bool*>(api.allocate(sizeof(Bool)));
        if (!setting) return {};
        std::memset(setting, 0, sizeof(*setting));
        BoolArguments arguments{};
        arguments.label = label;
        arguments.parent = parent;
        arguments.default_value = default_value ? 1u : 0u;
        arguments.tooltip = tooltip;
        api.construct(setting, arguments);
        *reinterpret_cast<uintptr_t*>(setting) = api.bool_vtable;
        auto* container = ChildContainer(parent);
        auto* node = reinterpret_cast<nl_menu::Node*>(setting);
        if (!container || !nl_menu::Contains(container, node))
        {
            node->parent = nullptr;
            api.destroy(setting);
            api.free(setting);
            return {};
        }
        return {setting, container};
    }
    inline void DestroyBool(OwnedBool& owner)
    {
        if (!owner.value) return;
        nl_menu::RemoveChild(owner.container, owner.AsNode());
        owner.AsNode()->parent = nullptr;
        NativeRuntime().destroy(owner.value);
        NativeRuntime().free(owner.value);
        owner = {};
    }
    inline bool Value(const Bool* setting)
    {
        if (!setting) return false;
        // Same effective value rule as native bool virtual +0x94 (412D03B0):
        // a Lua override at +BD applies only while its +BE flag is set.
        const volatile unsigned char* bytes = setting->bytes;
        return bytes[bytes[0xBE] ? 0xBD : 0xBC] != 0;
    }
}

#endif
