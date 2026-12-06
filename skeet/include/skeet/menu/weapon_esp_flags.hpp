#pragma once
#include <cstdint>
namespace skeet::ui {
// Keep the original saved dropped-weapon bitmask, including unknown future bits.
inline std::int32_t set_weapon_esp_flag(std::int32_t bits, std::int32_t flag, bool enabled) noexcept {
    return enabled ? bits | flag : bits & ~flag;
}
}
