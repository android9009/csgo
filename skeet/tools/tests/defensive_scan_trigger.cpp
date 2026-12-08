#include "skeet/network/defensive_scan_trigger.hpp"
#include <cassert>
using namespace skeet::network;
int main() {
    TickShiftState s{}; s.mode=1; s.budget=16; s.limit=14; s.available=14;
    s.flags=1U | tick_shift_defensive_flag | tick_shift_peek_flag;
    auto trigger = [&](int p=14, unsigned b=0, unsigned f=0, int id=7, unsigned kind=1) {
        return defensive_scan_trigger(s,p,0,b,f,id,kind);
    };
    assert(trigger());
    assert(!defensive_scan_trigger(s, 4, 3, 0, 0, 7, 1));
    assert(!defensive_scan_trigger(s, 5, 3, 0, 0, 7, 1));
    assert(defensive_scan_trigger(s, 16, 1, 0, 0, 7, 1));
    s.history_count=1; s.history[0]=13; assert(!trigger());
    s.history[0]=14; assert(trigger()); s.history_count=0;
    assert(!trigger(0) && !trigger(1) && !trigger(14,1) && !trigger(14,0x800) && !trigger(14,0,0x20000000));
    assert(!trigger(14,0,0,64) && !trigger(14,0,0,31) && !trigger(14,0,0,7,9));
    s.available=13; assert(!trigger()); s.available=14;
    s.flags &= ~tick_shift_peek_flag; assert(!trigger()); s.flags |= tick_shift_peek_flag;
    s.flags &= ~tick_shift_defensive_flag; assert(!trigger()); s.flags |= tick_shift_defensive_flag;
    for (unsigned f : {2u,8u,0x20u,0x80u}) { s.flags |= f; assert(!trigger()); s.flags &= ~f; }
    s.mode=2; assert(!trigger());
}
