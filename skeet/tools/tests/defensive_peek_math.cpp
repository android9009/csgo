#include "skeet/rage/defensive_peek_math.hpp"
#include <cassert>
#include <cmath>
#include <limits>
using namespace skeet::rage;
int main() {
    auto p = defensive_peek_displacement({200, -100, 30}, 1.0f/64.0f);
    assert(p[0] == 25 && p[1] == -12.5f);
    p = defensive_peek_displacement({200, 0, 0}, 1.0f/128.0f);
    assert(p[0] == 12.5f);
    p = defensive_peek_displacement({200, 0, 0}, 0.05f);
    assert(p[0] == 25);
    for (auto q : {defensive_peek_displacement({0,0,0}, 0.015625f),
                   defensive_peek_displacement({500,0,0}, 0.015625f),
                   defensive_peek_displacement({100,0,0}, 0),
                   defensive_peek_displacement({100,0,0}, 0.2f),
                   defensive_peek_displacement({NAN,0,0}, 0.015625f)})
        assert(q[0] == 0 && q[1] == 0);
}
