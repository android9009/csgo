#pragma once
#include <algorithm>
#include <cstdint>
namespace skeet::network {
struct DoubleTapBudget { std::int32_t fake_lag; std::int32_t charge; };
// A full DT needs 14 stored commands plus the current command and room for
// one choked command. Never invent server budget if it is smaller than 16.
inline DoubleTapBudget allocate_double_tap_budget(std::int32_t budget, std::int32_t requested_lag) noexcept {
    const auto available_budget = std::max<std::int64_t>(0, budget);
    auto lag = std::min(std::max<std::int64_t>(1, requested_lag),
                        std::max<std::int64_t>(1, available_budget - 2));
    if (available_budget >= 16)
        lag = std::min(lag, available_budget - 15);
    const auto charge = std::clamp<std::int64_t>(available_budget - lag - 1, 1, 15);
    return {static_cast<std::int32_t>(lag), static_cast<std::int32_t>(charge)};
}
}
