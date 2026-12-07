#include "skeet/hud/extra_indicators.hpp"
#include <cassert>
#include <cmath>
#include <limits>
int main() {
    using namespace skeet::hud;
    ExtraIndicatorState s;
    assert(!s.valid);
    s.record(1, 0, 0, 1.f);
    assert(s.valid && s.desync==57.f && s.choked[0]==0);
    s.record(2, 5, 0, 0.5f);
    s.record(3, 3, 0, 0.5f);
    assert(s.choked[0]==3 && s.choked[1]==5 && s.desync==57.f);
    s.record(3, 10, 0, 0.5f);
    assert(s.choked[0]==3 && s.choked[1]==5);
    s.record(4, 0, 1u<<5, 1.f);
    assert(s.desync==0.f);
    s.record(5, 0, 0, 0.25f);
    assert(std::fabs(s.desync-30.f)<0.001f);
    s.record(6, 0, 0, std::numeric_limits<float>::quiet_NaN());
    assert(s.desync==0.f);
    s.record(7, 100, 0, 0.f); assert(s.choked[0]==64);
    assert(indicator_gradient(0xff0000ffu,0xff00ff00u,0.f)==0xff0000ffu);
    assert(indicator_gradient(0xff0000ffu,0xff00ff00u,1.f)==0xff00ff00u);
    assert(indicator_gradient(0xff0000ffu,0xff00ff00u,-4.f)==0xff0000ffu);
    s.reset(); assert(!s.valid && s.last_command==-1 && s.choked[0]==0);
}
