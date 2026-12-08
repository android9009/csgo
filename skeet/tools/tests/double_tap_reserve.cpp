#include "skeet/network/packet_control.hpp"
#include "skeet/network/double_tap_budget.hpp"
#include <cassert>
using namespace skeet::network;
int main() {
    {
        TickShiftState state{}; state.mode=1; state.budget=16;
        state.limit=14; state.minimum=1; state.available=13;
        TickShiftFrame frame{}; TickShiftCommand command{};
        TickShiftTiming timing{}; timing.interval=1.0f/64.0f;
        std::uint32_t flags=0;
        update_tick_shift_command(state, frame, command, timing, flags);
        assert(frame.tick_shift_mode == 0);
        assert(cap_tick_shift_commands(state, 13) == 13);
        state.available=14;
        update_tick_shift_command(state, frame, command, timing, flags);
        assert(frame.tick_shift_mode == 1);
        timing.choked=2;
        update_tick_shift_command(state, frame, command, timing, flags);
        assert(frame.tick_shift_mode == 0);
        timing.choked=0; state.history_count=1; state.history[0]=13;
        update_tick_shift_command(state, frame, command, timing, flags);
        assert(frame.tick_shift_mode == 0);
        state.history[0]=14;
        update_tick_shift_command(state, frame, command, timing, flags);
        assert(frame.tick_shift_mode == 1);
        state.mode=2; state.available=13; state.minimum=2;
        assert(cap_tick_shift_commands(state, 13)==2);
    }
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
            assert(cap_tick_shift_commands(state, 16)==16);
        }
}
