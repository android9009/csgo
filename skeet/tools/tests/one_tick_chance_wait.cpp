#include "skeet/rage/one_tick_chance_wait.hpp"
#include <cassert>
#include <limits>
int main() {
    skeet::rage::OneTickChanceWait w;
    assert(w.allow_prediction(1));
    assert(!w.should_wait(1,.12f,.20f,true));
    assert(!w.should_wait(1,.12f,.45f,false));
    assert(w.should_wait(1,.12f,.45f,true));
    assert(!w.allow_prediction(2));
    assert(w.allow_prediction(3));
    assert(!w.should_wait(3,.95f,1.0f,true));
    assert(!w.should_wait(3,.12f,std::numeric_limits<float>::quiet_NaN(),true));
    assert(!w.should_wait(3,0,.45f,true));
    w.reset();
    assert(w.allow_prediction(UINT32_MAX));
    assert(w.should_wait(UINT32_MAX,.12f,.45f,true));
    assert(!w.allow_prediction(0));
}
