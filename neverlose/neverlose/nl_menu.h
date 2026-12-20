#ifndef NEVERLOSE_NL_MENU_H
#define NEVERLOSE_NL_MENU_H

#include <cstddef>
#include <cstdint>
#include <cstring>

// The native menu's node hierarchy, distinct from its ImGui API and value
// controls. Verified against this nl.bin's constructors and menu traversal.
// Call only while the native UI tree is not being traversed (the sidebar
// constructor hook is suitable). Native constructors register children.
namespace nl_menu
{
    static_assert(sizeof(void*) == 4, "nl_menu requires the native x86 image");

    inline constexpr uintptr_t SidebarPointer = 0x424F639C;
    inline constexpr uintptr_t SidebarVtable = 0x4206A674;
    inline constexpr uintptr_t GenericVtable = 0x420694C4;
    inline constexpr uintptr_t SidebarConstructor = 0x412E54D0;
    inline constexpr uint32_t VisualsHash = 0x7C681DAC;
    inline constexpr uint32_t WorldHash = 0x10A7356D;
    inline constexpr uint32_t InventoryHash = 0xAC696FF3;
    inline constexpr uint32_t HASH_VISUALS = VisualsHash;
    inline constexpr uint32_t HASH_WORLD = WorldHash;
    inline constexpr uint32_t HASH_INVENTORY = InventoryHash;
    inline constexpr uintptr_t ADDR_SIDEBAR_CONSTRUCTOR = SidebarConstructor;
    inline constexpr size_t VtableEntries = 35; // through render-card slot +0x88

    constexpr uint32_t Hash(const char* text)
    {
        uint32_t value = 5381;
        while (*text)
            value = value * 33u + static_cast<unsigned char>(*text++);
        return value;
    }

    struct NativeString
    {
        char buffer[16];
        uint32_t length;
        uint32_t capacity;
    };

    struct Node
    {
        uintptr_t vtable;
        uint32_t reserved04;
        uint32_t flags;
        uint32_t hash;
        uint32_t key;
        uint32_t hash_copy;
        unsigned char reserved18[0x3C];
        float alpha;
        uint32_t reserved58;
        Node* parent;
        unsigned char reserved60[0x28];
        Node** children_begin;
        Node** children_end;
        Node** children_capacity;
        unsigned char reserved94[0x14];
        NativeString icon;
        int column;
        int automatic_column;
    };

    static_assert(sizeof(NativeString) == 24);
    static_assert(offsetof(Node, hash) == 0x0C);
    static_assert(offsetof(Node, alpha) == 0x54);
    static_assert(offsetof(Node, parent) == 0x5C);
    static_assert(offsetof(Node, children_begin) == 0x88);
    static_assert(offsetof(Node, icon) == 0xA8);
    static_assert(offsetof(Node, column) == 0xC0);
    static_assert(sizeof(Node) == 0xC8);

    using RenderFn = bool(__fastcall*)(Node*, void*);
    using AllocateFn = void*(__cdecl*)(size_t);
    using FreeFn = void(__cdecl*)(void*);
    using ConstructGroupFn = Node*(__thiscall*)(Node*, uint32_t, Node*, int);
    using ConstructTabFn = Node*(__thiscall*)(Node*, uint32_t, Node*, const char*, int);
    using DestroyFn = void(__thiscall*)(Node*);

    // Injectable only for isolated x86 tests. Production defaults call native
    // allocation and real constructors, preserving allocator/vector ownership.
    struct Runtime
    {
        AllocateFn allocate = reinterpret_cast<AllocateFn>(0x41DA7C36);
        FreeFn free = reinterpret_cast<FreeFn>(0x41DA7C3F);
        ConstructGroupFn construct_group = reinterpret_cast<ConstructGroupFn>(0x41301C30);
        ConstructTabFn construct_tab = reinterpret_cast<ConstructTabFn>(0x412CE250);
        DestroyFn destroy = reinterpret_cast<DestroyFn>(0x412B8C80);
        uintptr_t generic_vtable = GenericVtable;
    };

    inline Runtime& NativeRuntime()
    {
        static Runtime runtime;
        return runtime;
    }

    inline size_t ChildCount(const Node* parent)
    {
        if (!parent || !parent->children_begin)
            return 0;
        const uintptr_t first = reinterpret_cast<uintptr_t>(parent->children_begin);
        const uintptr_t last = reinterpret_cast<uintptr_t>(parent->children_end);
        const uintptr_t cap = reinterpret_cast<uintptr_t>(parent->children_capacity);
        if (last < first || cap < last || (last - first) % sizeof(Node*) ||
            (cap - first) % sizeof(Node*) || cap - first > 4096 * sizeof(Node*))
            return 0;
        return (last - first) / sizeof(Node*);
    }

    inline Node* SidebarRoot()
    {
        Node* root = *reinterpret_cast<Node**>(SidebarPointer);
        return root && root->vtable == SidebarVtable ? root : nullptr;
    }

    inline Node* FindChild(Node* parent, uint32_t hash)
    {
        const size_t count = ChildCount(parent);
        for (size_t i = 0; i < count; ++i)
        {
            Node* child = parent->children_begin[i];
            if (child && child->hash == hash)
                return child;
        }
        return nullptr;
    }

    inline bool Contains(const Node* parent, const Node* node)
    {
        const size_t count = ChildCount(parent);
        for (size_t i = 0; i < count; ++i)
            if (parent->children_begin[i] == node)
                return true;
        return false;
    }

    // Rotates pointers in the existing native vector. It never swaps the
    // vector allocation or changes native child ownership/selection state.
    inline bool MoveBefore(Node* parent, Node* node, Node* before)
    {
        const size_t count = ChildCount(parent);
        size_t source = count, target = count;
        for (size_t i = 0; i < count; ++i)
        {
            if (parent->children_begin[i] == node) source = i;
            if (parent->children_begin[i] == before) target = i;
        }
        if (!node || !before || source == count || target == count)
            return false;
        if (source == target)
            return true;
        if (source < target)
        {
            for (size_t i = source; i + 1 < target; ++i)
                parent->children_begin[i] = parent->children_begin[i + 1];
            parent->children_begin[target - 1] = node;
        }
        else
        {
            for (size_t i = source; i > target; --i)
                parent->children_begin[i] = parent->children_begin[i - 1];
            parent->children_begin[target] = node;
        }
        return true;
    }

    inline bool RemoveChild(Node* parent, Node* node)
    {
        const size_t count = ChildCount(parent);
        for (size_t i = 0; i < count; ++i)
        {
            if (parent->children_begin[i] != node)
                continue;
            for (size_t j = i; j + 1 < count; ++j)
                parent->children_begin[j] = parent->children_begin[j + 1];
            --parent->children_end;
            *parent->children_end = nullptr;
            if (node->parent == parent)
                node->parent = nullptr;
            return true;
        }
        return false;
    }

    inline Node* CreateGroup(Node* parent, uint32_t hash, int column = -1)
    {
        if (!parent || column < -1 || column > 1)
            return nullptr;
        if (Node* existing = FindChild(parent, hash))
            return existing;
        Runtime& api = NativeRuntime();
        Node* node = static_cast<Node*>(api.allocate(sizeof(Node)));
        if (!node)
            return nullptr;
        std::memset(node, 0, sizeof(Node));
        api.construct_group(node, hash, parent, column);
        node->vtable = api.generic_vtable;
        if (!Contains(parent, node))
        {
            api.destroy(node);
            api.free(node);
            return nullptr;
        }
        return node;
    }

    inline Node* CreateTab(Node* category, uint32_t hash, const char* icon = "")
    {
        if (!category || !icon)
            return nullptr;
        if (Node* existing = FindChild(category, hash))
            return existing;
        const size_t icon_length = std::strlen(icon);
        if (icon_length > 15)
            return nullptr;
        Runtime& api = NativeRuntime();
        Node* node = static_cast<Node*>(api.allocate(sizeof(Node)));
        if (!node)
            return nullptr;
        std::memset(node, 0, sizeof(Node));
        api.construct_tab(node, hash, category, icon, static_cast<int>(icon_length));
        node->vtable = api.generic_vtable;
        if (!Contains(category, node))
        {
            api.destroy(node);
            api.free(node);
            return nullptr;
        }
        return node;
    }

    namespace detail
    {
        struct CallbackNode
        {
            Node node;
            uintptr_t table[VtableEntries + 1]; // RTTI locator plus virtuals
        };

        inline bool __fastcall Visible(Node*, void*) { return true; }
    }

    // The native card renderer calls child virtual +0x14 directly. A generic
    // callback node has no config value; persistence belongs to its callback.
    // The complete-object locator at vptr[-1] is retained for native RTTI casts.
    inline Node* CreateCallbackRow(Node* group, uint32_t hash, RenderFn render)
    {
        if (!group || !render)
            return nullptr;
        if (Node* existing = FindChild(group, hash))
            return existing;
        Runtime& api = NativeRuntime();
        auto* block = static_cast<detail::CallbackNode*>(api.allocate(sizeof(detail::CallbackNode)));
        if (!block)
            return nullptr;
        std::memset(block, 0, sizeof(*block));
        Node* node = &block->node;
        api.construct_group(node, hash, group, -1);
        if (!Contains(group, node))
        {
            api.destroy(node);
            api.free(block);
            return nullptr;
        }
        const uintptr_t* source = reinterpret_cast<const uintptr_t*>(api.generic_vtable);
        std::memcpy(block->table, source - 1, sizeof(block->table));
        uintptr_t* table = block->table + 1;
        table[0x14 / 4] = reinterpret_cast<uintptr_t>(render);
        table[0x24 / 4] = reinterpret_cast<uintptr_t>(&detail::Visible);
        node->vtable = reinterpret_cast<uintptr_t>(table);
        return node;
    }

    // Only for nodes created by this header. Native built-in nodes contain
    // inline descendants and must retain their own derived destructors.
    // Unregister before destroying so no native vector retains the pointer.
    inline void Destroy(Node* node)
    {
        if (!node)
            return;
        while (ChildCount(node))
            Destroy(node->children_end[-1]);
        if (node->parent)
            RemoveChild(node->parent, node);
        Runtime& api = NativeRuntime();
        api.destroy(node);
        api.free(node);
    }
}

#endif
