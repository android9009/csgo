#include "skeet/network/packet_control.hpp"
#include <cassert>
using namespace skeet::network;
int main() {
    TickShiftGates gates{};
    gates.connected = true;
    gates.checksum_available = true;
    gates.double_tap_active = true;

    TickShiftState state{};
    state.fake_lag_limit = 2;
    select_tick_shift_mode(state, 16, gates);
    assert(state.mode == 1);
    assert(state.minimum == 2);
    assert(state.limit == 13); // 16 - fake_lag(2) - 1, clamped to 1..15

    TickShiftFrame frame{};
    TickShiftCommand command{};
    TickShiftTiming timing{};
    timing.interval = 1.0f / 64.0f;
    std::uint32_t flags = 0;

    state.available = 12;
    update_tick_shift_command(state, frame, command, timing, flags);
    assert(frame.tick_shift_mode == 0);
    assert(cap_tick_shift_commands(state, 13) == 2);

    state.available = 13;
    update_tick_shift_command(state, frame, command, timing, flags);
    assert(frame.tick_shift_mode == 1);
    assert(cap_tick_shift_commands(state, 13) == 2);

    // History and choke counts do not replace the original readiness rule.
    state.history_count = 1;
    state.history[0] = 0;
    timing.choked = 2;
    update_tick_shift_command(state, frame, command, timing, flags);
    assert(frame.tick_shift_mode == 1);

    state.mode = 0;
    state.available = 0;
    assert(cap_tick_shift_commands(state, 13) == 13);
}
