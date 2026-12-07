#pragma once
#include <array>
#include <cstdint>
#include <optional>
namespace skeet::skins {
inline std::optional<std::uint32_t> sticker_index_value(const std::array<std::uint32_t, 5>& kits,
                                                        int slot, int attribute) noexcept {
    if (attribute != 0 || slot < 0 || slot >= int(kits.size())) return {};
    return kits[std::size_t(slot)];
}
inline std::optional<float> sticker_float_value(int slot, int attribute) noexcept {
    if (slot < 0 || slot >= 5) return {};
    switch (attribute) { case 1: return 0.f; case 2: return 1.f; case 3: return 0.f; default: return {}; }
}
}
