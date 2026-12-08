#pragma once
#include "targeting.hpp"
#include <cmath>
#include <array>
#include <utility>
#include <span>
#include <limits>
namespace skeet::rage {
inline bool chance_preference_compatible(const TargetPoint& preferred, const TargetPoint& point,
                                         int health, bool prefer_body, bool prefer_safe) noexcept {
    if (point.damage <= 0 || preferred.damage <= 0)
        return false;
    if (prefer_body && ((preferred.hitgroup == 2 || preferred.hitgroup == 3) !=
                        (point.hitgroup == 2 || point.hitgroup == 3)))
        return false;
    if (prefer_safe && ((preferred.flags & 1U) != (point.flags & 1U)))
        return false;
    if (health > 0 && (1 + (health - 1) / point.damage >
                       1 + (health - 1) / preferred.damage))
        return false;
    return true;
}
inline std::size_t best_chance_point(std::span<const TargetPoint> points,
                                     std::span<const float> chances, std::size_t primary,
                                     int health, bool prefer_body, bool prefer_safe) noexcept {
    if (points.size() != chances.size() || primary >= points.size())
        return std::numeric_limits<std::size_t>::max();
    auto best = primary;
    for (std::size_t i = 0; i < points.size(); ++i)
        if (std::isfinite(chances[i]) && std::isfinite(chances[best]) &&
            chances[i] > chances[best] &&
            chance_preference_compatible(points[primary], points[i], health, prefer_body,
                                         prefer_safe))
            best = i;
    return best;
}
// Rank a bounded number of already-scanned points; preserve scan order on ties.
inline std::array<std::size_t, 2> chance_point_shortlist(
    std::span<const TargetPoint> points, std::span<const float> chances,
    std::size_t primary, int health, bool prefer_body, bool prefer_safe) noexcept {
    constexpr auto none = std::numeric_limits<std::size_t>::max();
    std::array<std::size_t, 2> best{none, none};
    if (points.size() != chances.size() || primary >= points.size()) return best;
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (i == primary || !std::isfinite(chances[i]) || chances[i] < 0.0f ||
            points[i].position == points[primary].position ||
            !chance_preference_compatible(points[primary], points[i], health, prefer_body, prefer_safe))
            continue;
        if (best[0] != none && points[i].position == points[best[0]].position) {
            if (chances[i] > chances[best[0]]) best[0] = i;
            continue;
        }
        if (best[1] != none && points[i].position == points[best[1]].position) {
            if (chances[i] > chances[best[1]]) best[1] = i;
            if (chances[best[1]] > chances[best[0]]) std::swap(best[0], best[1]);
            continue;
        }
        if (best[0] == none || chances[i] > chances[best[0]]) {
            best[1] = best[0]; best[0] = i;
        } else if (best[1] == none || chances[i] > chances[best[1]]) {
            best[1] = i;
        }
    }
    return best;
}

}
