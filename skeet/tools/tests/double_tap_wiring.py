from pathlib import Path
r = Path(__file__).resolve().parents[2]
read = lambda p:(r/p).read_text()
phase = read('src/network/tick_shift_phase1.cpp')
runtime = read('src/network/tick_shift_runtime.cpp')
control = read('src/network/packet_control.cpp')
hud = read('src/hud/feature_indicators.cpp')
rage = read('src/rage/command_owner.cpp')
for s in (phase,runtime,control): assert 'allocate_double_tap_budget(' in s
assert 'state.timer_124 - *native.tick_interval' in phase
assert 'state.timer_124 - frame_time' not in hud
assert 'recharge_attack_window(state.mode == 1, phases.recharge_charge_next)' in phase
assert phase.index('recharge_attack_window(') < phase.index('command.tick = 0x7F7FFFFF')
assert 'if (full_double_tap_shift_available(state, *bindings.choked_commands))\n                        state.timer_124' in runtime
assert 'full_double_tap_shift_available(state, 0)' in hud
assert 'sub(sub(state.budget, state.limit), 1)' in control
assert 'state.mode == 1 && state.available < state.limit' in control
assert 'full_double_tap_shift_available(state, timing.choked)' in control
assert 'publish_rage_peek(false)' in rage
print('DT budget, tick-clock recharge and pre-hitchance candidate peek wired')
master = read('src/client/command_orchestrator.cpp')
assert 'if (std::bit_cast<std::uint32_t>(command.tick) == 0x7F7FFFFFu)' in master
assert master.index('bindings.order.phase1(player, weapon, command, send)') < master.index('command.tick) == 0x7F7FFFFFu')
assert phase.index('if (command.movement.buttons & 0x801U)') < phase.index('recharge_attack_window(')
assert phase.index('recharge_attack_window(') < phase.index('state.available = add(state.available, 1)')
print('Real-command firing windows precede sentinel recharge and charge accounting')
