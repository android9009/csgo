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
inline bool browser_remove(BrowserInventory& items, std::int32_t definition, std::int32_t paint) noexcept {
    auto slot = browser_find(items, definition, paint);
    if (!slot) return false;
    items[*slot] = {};
    return true;
}
} // namespace skeet::skins
