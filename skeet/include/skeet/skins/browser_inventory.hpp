#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace skeet::skins {
// The menu inventory is local config data, not Steam inventory. One entry is a
// distinct model/paint pair. Explicit equip copies it into the old skin config.
struct BrowserItem {
    std::int32_t definition = 0, paint = 0, quality = 100, seed = 0, stattrak = 0;
};
static_assert(sizeof(BrowserItem) == 20);
using BrowserInventory = std::array<BrowserItem, 128>;
// Separate namespace from CS:GO definition IDs. Agent IDs include their side;
// mask IDs are the original 0..21 model indices, not Steam inventory IDs.
inline constexpr std::int32_t browser_agent_base = 0x10000;
inline constexpr std::int32_t browser_agent_ct_offset = 0x4000;
inline constexpr std::int32_t browser_mask_base = 0x20000;
inline bool browser_is_agent(std::int32_t id) noexcept { return id >= browser_agent_base && id < browser_mask_base; }
inline bool browser_is_mask(std::int32_t id) noexcept { return id >= browser_mask_base && id < browser_mask_base + 22; }
inline int browser_agent_team(std::int32_t id) noexcept {
    return browser_is_agent(id) ? (id >= browser_agent_base + browser_agent_ct_offset ? 3 : 2) : 0;
}
inline std::int32_t browser_agent_index(std::int32_t id) noexcept {
    return id - browser_agent_base - (browser_agent_team(id) == 3 ? browser_agent_ct_offset : 0);
}
inline std::int32_t browser_agent_id(std::int32_t team, std::int32_t index) noexcept {
    return browser_agent_base + (team == 3 ? browser_agent_ct_offset : 0) + index;
}

inline std::optional<std::size_t> browser_find(const BrowserInventory& items,
                                               std::int32_t definition, std::int32_t paint) noexcept {
    if (definition <= 0 || paint < 0) return std::nullopt;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].definition == definition && items[i].paint == paint) return i;
    return std::nullopt;
}
inline std::optional<std::size_t> browser_add(BrowserInventory& items, BrowserItem item) noexcept {
    if (item.definition <= 0 || item.paint < 0) return std::nullopt;
    item.quality = std::clamp(item.quality, 0, 100);
    item.seed = std::clamp(item.seed, 0, 1000);
    item.stattrak = item.stattrak != 0;
    auto slot = browser_find(items, item.definition, item.paint);
    if (!slot) for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].definition <= 0) { slot = i; break; }
    if (!slot) return std::nullopt;
    items[*slot] = item;
    return slot;
}
// Legacy imports must not replace attributes already saved in the new inventory.
inline bool browser_import_missing(BrowserInventory& items, BrowserItem item) noexcept {
    if (browser_find(items, item.definition, item.paint)) return true;
    return browser_add(items, item).has_value();
}
inline bool browser_remove(BrowserInventory& items, std::int32_t definition, std::int32_t paint) noexcept {
    auto slot = browser_find(items, definition, paint);
    if (!slot) return false;
    items[*slot] = {};
    return true;
}
} // namespace skeet::skins
