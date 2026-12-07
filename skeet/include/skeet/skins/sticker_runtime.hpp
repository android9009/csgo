#pragma once
#include "skeet/skins/browser_decals.hpp"
#include "skeet/config.hpp"
#include <array>
#include <cstdint>
#include <map>

namespace skeet::skins {
inline constexpr std::uint32_t browser_decals_hash = 0x72F78023u;
inline const BrowserDecals* find_browser_decals_config(ConfigLink* registry) noexcept {
    if (!registry) return nullptr;
    auto* link = find_config(*registry, browser_decals_hash);
    if (!link) return nullptr;
    auto* descriptor = static_cast<ConfigDescriptor*>(link);
    if (descriptor->type != ConfigType::integer_array || descriptor->serialized_size != sizeof(BrowserDecals)) return nullptr;
    return &static_cast<ConfigValue<BrowserDecals>*>(descriptor)->value;
}
// A complete current snapshot, built only from locally owned weapons already
// accepted by the existing skin changer. Keys are IEconItemInterface pointers.
using StickerTargets = std::map<void*, std::array<std::uint32_t, 5>>;
class StickerRuntime {
public:
    StickerRuntime() = default;
    ~StickerRuntime();
    StickerRuntime(const StickerRuntime&) = delete;
    StickerRuntime& operator=(const StickerRuntime&) = delete;
    void update(StickerTargets targets);
};
}
