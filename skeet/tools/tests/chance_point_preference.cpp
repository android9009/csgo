#include "skeet/rage/chance_point_preference.hpp"
#include <array>
#include <cassert>
using namespace skeet::rage;
int main() {
    std::array<TargetPoint, 4> points{};
    for (auto& p : points) { p.damage = 100; p.hitgroup = 1; }
    std::array<float, 4> chances{.12f, .58f, .58f, .2f};
    assert(best_chance_point(points, chances, 0, 100, false, false) == 1);
    chances[1] = .12f; chances[2] = .12f; chances[3] = .12f;
    assert(best_chance_point(points, chances, 0, 100, false, false) == 0);
    chances[1] = .58f; points[1].damage = 50;
    assert(best_chance_point(points, chances, 0, 100, false, false) == 0);
    points[1].damage = 100; points[1].hitgroup = 2;
    assert(best_chance_point(points, chances, 0, 100, true, false) == 0);
    assert(best_chance_point(points, chances, 0, 100, false, false) == 1);
    points[1].hitgroup = 1; points[0].flags = 1;
    assert(best_chance_point(points, chances, 0, 100, false, true) == 0);
    assert(best_chance_point(points, chances, 9, 100, false, false) == std::numeric_limits<std::size_t>::max());
}
