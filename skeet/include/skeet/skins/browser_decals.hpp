#pragma once
#include "skeet/config.hpp"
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
inline constexpr std::uint32_t browser_decals_hash = 0x72F78023u;
inline const BrowserDecals* find_browser_decals_config(ConfigLink* registry) noexcept {
    if (!registry) return nullptr;
    auto* link = find_config(*registry, browser_decals_hash);
    if (!link) return nullptr;
    auto* descriptor = static_cast<ConfigDescriptor*>(link);
    if (descriptor->type != ConfigType::integer_array || descriptor->serialized_size != sizeof(BrowserDecals)) return nullptr;
    return &static_cast<ConfigValue<BrowserDecals>*>(descriptor)->value;
}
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
