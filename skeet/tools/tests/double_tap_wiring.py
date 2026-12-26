from pathlib import Path
r = Path(__file__).resolve().parents[2]
read = lambda p: (r / p).read_text()
phase = read('src/network/tick_shift_phase1.cpp')
runtime = read('src/network/tick_shift_runtime.cpp')
control = read('src/network/packet_control.cpp')
phase7 = read('src/network/tick_shift_phase7.cpp')
hud = read('src/hud/feature_indicators.cpp')

# The native Skeet DT path uses the common budget/limit calculation and does
# not have the experimental budget/readiness/recharge helpers.
for source in (phase, runtime, control):
    assert 'state.limit = std::clamp' in source
    assert 'allocate_double_tap_budget(' not in source
    assert 'full_double_tap_shift_available(' not in source
assert 'recharge_attack_window(' not in phase
assert 'defensive_scan_trigger(' not in runtime
assert 'state.timer_124 = 0.5f;' in runtime
assert 'state.timer_124 = maximum_number(0.0f, state.timer_124 - frame_time);' in hud
assert 'bool unavailable = state.available < state.limit;' in hud
assert 'frame.tick_shift_mode = state.available < state.limit ? 0 : state.mode;' in control
assert 'return state.mode != 0 || state.available > 0 ? std::min(state.minimum, limit) : limit;' in control
assert 'state.available = state.mode ? (std::max)(subtract(state.available, count), 0) : 0;' in phase7

# Keep the native ordering: real firing guards precede the synthetic recharge
# command, and the charge is accounted only after that command is emitted.
assert 'if (bindings.rage.enabled.value)' in phase
assert phase.index('if (command.movement.buttons & 0x801U)') < phase.index('command.tick = 0x7F7FFFFF')
assert phase.index('command.tick = 0x7F7FFFFF') < phase.index('state.available = add(state.available, 1)')
master = read('src/client/command_orchestrator.cpp')
assert 'if (std::bit_cast<std::uint32_t>(command.tick) == 0x7F7FFFFFu)' in master
assert master.index('bindings.order.phase1(player, weapon, command, send)') < master.index('command.tick) == 0x7F7FFFFFu')
print('Original Skeet DT budget, firing windows, recharge accounting and HUD state are wired')
