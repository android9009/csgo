#pragma once
#include <array>
#include <cstdint>
#include <optional>
namespace skeet::skins {
// Separate descriptor: preserves binary layout of existing inventory configs.
struct BrowserDecalRecord {
    std::int32_t definition = 0, paint = 0;
    std::array<std::uint32_t, 5> kits{};
};
using BrowserDecals = std::array<BrowserDecalRecord, 128>;
inline std::optional<std::size_t> find_browser_decals(const BrowserDecals& data, int definition, int paint) noexcept {
    if (definition <= 0 || paint < 0) return {};
    for (std::size_t i = 0; i < data.size(); ++i)
        if (data[i].definition == definition && data[i].paint == paint) return i;
    return {};
}
inline bool set_browser_decal(BrowserDecals& data, int definition, int paint, std::size_t slot, std::uint32_t kit) noexcept {
    if (definition <= 0 || paint < 0 || slot >= 5) return false;
    auto found = find_browser_decals(data, definition, paint);
    if (!found && !kit) return true;
    if (!found) for (std::size_t i = 0; i < data.size(); ++i)
        if (data[i].definition == 0) { found = i; data[i] = {definition, paint, {}}; break; }
    if (!found) return false;
    auto& record = data[*found];
    record.kits[slot] = kit;
    bool empty = true;
    for (auto id : record.kits) if (id) empty = false;
    if (empty) record = {};
    return true;
}
inline void remove_browser_decals(BrowserDecals& data, int definition, int paint) noexcept {
    if (const auto found = find_browser_decals(data, definition, paint)) data[*found] = {};
}
}
