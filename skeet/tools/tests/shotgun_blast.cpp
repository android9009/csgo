#include "skeet/rage/shotgun_hitchance.hpp"
#include <cassert>
#include <limits>
using skeet::rage::ShotgunBlastDamage;
int main() {
    ShotgunBlastDamage blast;
    assert(!blast.passes(40, false));
    blast.add(0, 21); blast.add(0, 19);
    assert(blast.passes(40, false));
    assert(!blast.passes(40, true));
    blast.add(1, 40); blast.add(2, 39);
    assert(!blast.passes(40, true));
    blast.add(2, 1);
    assert(blast.passes(40, true));
    blast.add(0, -500);
    assert(blast.passes(40, true));
    blast.add(1, std::numeric_limits<int>::max());
    blast.add(1, std::numeric_limits<int>::max());
    assert(blast.damage[1] > std::numeric_limits<int>::max());
}
