#include "skeet/network/recharge_attack_window.hpp"
#include <cassert>
using namespace skeet::network;
int main() {
    bool charge_next = false;
    float next_time = 0.0f;
    // Without a measured interval the previous packet alternation stays:
    // the first boundary is skipped, the second one carries the charge.
    assert(recharge_pacing_window(true, charge_next, 0.0f, 0.0f, next_time));
    assert(!recharge_pacing_window(true, charge_next, 0.0f, 0.0f, next_time));
    assert(recharge_pacing_window(true, charge_next, 0.0f, 0.0f, next_time));
    // With a 0.25 s interval a charge is possible at most once per interval.
    charge_next = false;
    next_time = 0.25f;
    assert(recharge_pacing_window(true, charge_next, 0.2f, 0.25f, next_time));
    assert(recharge_pacing_window(true, charge_next, 0.25f, 0.25f, next_time) == false);
    assert(next_time == 0.5f);
    assert(recharge_pacing_window(true, charge_next, 0.49f, 0.25f, next_time));
    assert(recharge_pacing_window(true, charge_next, 0.5f, 0.25f, next_time) == false);
    assert(next_time == 0.75f);
    // A non-double-tap mode resets the timer: the next double tap starts clean.
    assert(!recharge_pacing_window(false, charge_next, 0.0f, 0.25f, next_time));
    assert(next_time == 0.0f);
    // A short interval still advances the deadline instead of bursting.
    next_time = 0.0f;
    assert(recharge_pacing_window(true, charge_next, 0.0f, 0.01f, next_time) == false);
    assert(next_time == 0.01f);
}
