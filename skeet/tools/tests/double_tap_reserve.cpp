#include "skeet/network/packet_control.hpp"
#include "skeet/network/double_tap_budget.hpp"
#include <cassert>
using namespace skeet::network;
int main() {
    for (int budget=16; budget<=35; ++budget)
        for (int fake_lag=1; fake_lag<=10; ++fake_lag) {
            const auto a=allocate_double_tap_budget(budget, fake_lag);
            TickShiftState state{};
            state.mode=1; state.budget=budget; state.minimum=a.fake_lag;
            state.limit=a.charge; state.available=a.charge;
            state.flags=tick_shift_defensive_flag | tick_shift_peek_flag;
            const auto choke=cap_tick_shift_commands(state, 16);
            assert(choke>=1 && pending_tick_shift_commands(state, choke)>=a.charge);
            state.available=a.charge-1;
            assert(cap_tick_shift_commands(state, 16)==a.fake_lag);
        }
}
