#include "skeet/lagcomp/defensive_guard.hpp"
#include <cassert>
#include <limits>
int main() {
    skeet::lagcomp::DefensiveGuard g;
    constexpr float interval = 1.0f / 64.0f;
    g.observe(1.0f, interval, 100);
    g.observe(1.0f + interval, interval, 101);
    assert(!g.block(101));
    g.observe(0.9f, interval, 102);
    assert(g.block(102) && g.block(118) && !g.block(119));
    g.observe(0.9f, interval, 103);
    assert(g.block(103));
    g.observe(0.9f + interval, interval, 104);
    assert(g.block(104));
    g.observe(0.9f + interval * 2, interval, 105);
    assert(!g.block(105));
    g.observe(0.8f, interval, 106);
    assert(g.block(106));
    g.observe(0.7f, interval, 107);
    assert(g.block(107));
    g.observe(std::numeric_limits<float>::quiet_NaN(), interval, 108);
    assert(!g.block(108));
    g.observe(1.0f, interval, 1);
    g.observe(0.9f, interval, 2);
    g.reset();
    assert(!g.block(2));
}
