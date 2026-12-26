from pathlib import Path
r = Path(__file__).resolve().parents[2]
read = lambda p: (r / p).read_text()
scan = read('src/rage/scanning.cpp')
rage = read('src/rage/command_owner.cpp')
runtime = read('src/network/tick_shift_runtime.cpp')
phase7 = read('src/network/tick_shift_phase7.cpp')
master = read('src/client/command_orchestrator.cpp')
assert scan.index('trace_ballistic_bullet(') < scan.index('publish_rage_peek(true)') < scan.index('admit_rage_point(')
assert 'bullet.trace.end == projected.position' in scan
assert rage.index('publish_rage_peek(false)') < rage.index('prepare_rage_command(')
assert 'publish_rage_peek(peek_candidate)' not in rage
# Defensive-peek bookkeeping is independent; it must not reintroduce the
# experimental scan-driven DT trigger or alter the native charge accounting.
assert 'defensive_scan_trigger(' not in runtime
assert 'state.available >= state.limit' in runtime
assert 'state.available = state.mode ? (std::max)(subtract(state.available, count), 0) : 0;' in phase7
assert master.index('frame_phase(4,') < master.index('frame_phase(5,') < master.index('frame_phase(7,')
print('Defensive-peek bookkeeping remains separate from the original DT state machine')
