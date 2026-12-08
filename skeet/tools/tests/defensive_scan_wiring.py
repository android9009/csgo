from pathlib import Path
r = Path(__file__).resolve().parents[2]
read = lambda p: (r/p).read_text()
scan = read('src/rage/scanning.cpp')
rage = read('src/rage/command_owner.cpp')
runtime = read('src/network/tick_shift_runtime.cpp')
phase7 = read('src/network/tick_shift_phase7.cpp')
master = read('src/client/command_orchestrator.cpp')
assert scan.index('trace_ballistic_bullet(') < scan.index('publish_rage_peek(true)') < scan.index('admit_rage_point(')
assert 'bullet.trace.end == projected.position' in scan
assert rage.index('publish_rage_peek(false)') < rage.index('prepare_rage_command(')
assert 'publish_rage_peek(peek_candidate)' not in rage
arm = runtime.index('// A successful Rage scan can arm')
block = runtime[arm:runtime.index('if (frame.flags & 0x20000000U)', arm)]
for gate in ('defensive_scan_trigger(', 'state.flags |= 8U', 'send_packet = 1'):
    assert gate in block, gate
assert '(state.flags & 9U) != 9U' in phase7
assert master.index('frame_phase(4,') < master.index('frame_phase(5,') < master.index('frame_phase(7,')
print('Existing scan trace signals defensive shift before admission; phase 7 consumes it')
