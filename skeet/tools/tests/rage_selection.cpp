#include "skeet/rage_selection.hpp"
#include <array>
#include <cassert>

int main() {
    using namespace skeet;
    const std::array points{
        RagePointScore{80, 1, 1, 0.8f, 100},
        RagePointScore{100, 2, 0, 0.9f, 90},
        RagePointScore{60, 3, 0, 0.7f, 80}};
    const auto chosen = select_rage_points(points, ~0u, true, true, 0);
    assert(chosen.primary == 0);
    assert(chosen.alternate_first == 1);
    assert(chosen.candidate_flags & 8u);
    const auto no_points = select_rage_points({}, ~0u, true, true, 0);
    assert(no_points.primary == no_rage_point);
    const std::array tie{RagePointScore{1, 1, 0, 1.f, 1}, RagePointScore{1, 2, 0, 1.f, 1}};
    assert(select_rage_points(tie, ~0u, false, false, 0).primary == 0);
}
