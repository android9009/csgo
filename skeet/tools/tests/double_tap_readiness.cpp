#include "skeet/network/double_tap_readiness.hpp"
#include <cassert>
using namespace skeet::network;
int main() {
    TickShiftState s{}; s.mode=1; s.budget=16; s.limit=14; s.available=14;
    assert(full_double_tap_shift_available(s, 0));
    assert(full_double_tap_shift_available(s, 1));
    assert(!full_double_tap_shift_available(s, 2));
    assert(!full_double_tap_shift_available(s, -1));
    s.available=13; assert(!full_double_tap_shift_available(s, 0)); s.available=14;
    s.history_count=2; s.history_first=7; s.history[7]=14; s.history[0]=13;
    assert(!full_double_tap_shift_available(s, 0));
    s.history[0]=14; assert(full_double_tap_shift_available(s, 0));
    s.history_count=9; assert(!full_double_tap_shift_available(s, 0));
    s.history_count=0; s.limit=0; assert(!full_double_tap_shift_available(s, 0));
}
