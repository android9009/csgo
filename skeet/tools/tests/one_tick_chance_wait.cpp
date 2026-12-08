#include "skeet/rage/one_tick_chance_wait.hpp"
#include <cassert>
#include <limits>
int main() {
    skeet::rage::OneTickChanceWait wait;
    assert(!wait.should_wait(1, .02f, .02f, .5f));
    assert(wait.should_wait(2, .04f, .02f, .5f));
    assert(!wait.should_wait(3, .04f, .02f, .5f));
    assert(wait.should_wait(4, .04f, .02f, .5f));
    assert(!wait.should_wait(5, .04f, .02f, .5f));
    assert(!wait.should_wait(6, .04f, .02f, 1.f));
    assert(!wait.should_wait(7, .04f, .02f, 0.f));
    assert(!wait.should_wait(8, std::numeric_limits<float>::quiet_NaN(), .02f, .5f));
    wait.reset();
    assert(wait.should_wait(UINT32_MAX, .04f, .02f, .5f));
    assert(!wait.should_wait(0, .04f, .02f, .5f));
}
