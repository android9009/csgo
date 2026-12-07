#pragma once
#include "skeet/config.hpp"
namespace skeet::hud {
// Owned by OtherEspMenu and cleared before its config descriptors are unlinked.
struct WindowSettings {
    const std::uint8_t* hotkeys = nullptr;
    const std::uint8_t* logs = nullptr;
    const std::uint8_t* misses = nullptr;
    const std::int32_t* watermark_options = nullptr;
    ConfigLink* descriptors = nullptr;
    const std::uint32_t* watermark_color = nullptr;
    const std::uint32_t* hit_color = nullptr;
    const std::uint32_t* miss_color = nullptr;
    const std::uint32_t* purchase_color = nullptr;
    const std::uint32_t* indicator_color = nullptr;
    const std::uint32_t* indicator_low_color = nullptr;
};
inline WindowSettings window_settings;
}
