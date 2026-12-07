#pragma once
#include <cstdint>
namespace skeet::esp {
inline constexpr bool viewmodel_view_enabled(std::int32_t mask, bool thirdperson) noexcept {
    return (mask & (thirdperson ? 2 : 1)) != 0;
}
}
