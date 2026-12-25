#define NOMINMAX
#include <Windows.h>

#include "internal_fixes.h"
#include "nl_menu.h"

// Native pages this build does not use are unlinked from the navigation. The
// page object keeps living inside the sidebar allocation and every one of its
// settings stays serialized; only the entry in the parent's child vector is
// dropped, so the tab cannot be drawn or selected any more.
namespace
{
    // Sidebar constructor 0x412E5808 creates this page with djb2("legitbot").
    constexpr uint32_t LegitbotPageHash = 0x7E23C25F;

    nl_menu::Node* FindChildDeep(nl_menu::Node* node, uint32_t hash, int depth)
    {
        if (!node || depth > 3)
            return nullptr;
        const size_t count = nl_menu::ChildCount(node);
        for (size_t index = 0; index < count; ++index)
        {
            auto* child = node->children_begin[index];
            if (!child)
                continue;
            if (child->hash == hash)
                return child;
            if (auto* found = FindChildDeep(child, hash, depth + 1))
                return found;
        }
        return nullptr;
    }

    // Retried every 20 frames until the page is gone, and again after a native
    // sidebar rebuild hands out a new root.
    nl_menu::Node* g_hidden_root = nullptr;
    int g_hide_attempts = 0;
}

void hide_legitbot_tab()
{
    auto* root = nl_menu::SidebarRoot();
    if (!root)
    {
        g_hidden_root = nullptr;
        return;
    }
    if (root == g_hidden_root || ++g_hide_attempts % 20 != 0)
        return;
    __try
    {
        auto* page = FindChildDeep(root, LegitbotPageHash, 0);
        if (page)
        {
            if (nl_menu::RemoveChild(page->parent, page))
                g_hidden_root = root;
        }
        else if (nl_menu::ChildCount(root) > 4)
            g_hidden_root = root; // the tree is built and the page is gone
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}
