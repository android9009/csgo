from pathlib import Path
r = Path(__file__).resolve().parents[2]
def read(p): return (r/p).read_text()
s = read('src/rage/defensive_peek.cpp')
owner = read('src/rage/command_owner.cpp')
phase = read('src/network/tick_shift_phase1.cpp')
assert 'src/rage/defensive_peek.cpp' in read('cmake/client-sources.cmake')
assert owner.index('publish_rage_peek(false)') < owner.index('probe_defensive_peek(') < owner.index('prepare_rage_command(')
for text in ('defensive_scan_trigger(state, pending, *bindings.choked_commands', 'state.flags |= 8U', 'send_packet = 1'):
    assert text in read('src/network/tick_shift_runtime.cpp')
for text in ('state.available >= state.limit', 'tick_shift_defensive_flag', 'set_defensive_probe_enabled'):
    assert text in phase
for text in ('trace_movement_world(', 'hit.start_solid', 'hit.all_solid', 'std::clamp(hit.fraction',
             'target_is_eligible(', 'record_time_valid(', 'record_geometry_valid(',
             'record_precedes_discontinuity(', 'age=0', 'examined<2', 'int budget = 16',
             'target_eye_position(', 'frame.origin_dc, target', 'predicted, target',
             'bullet.trace.end == target', 'publish_rage_peek(true)'):
    assert text in s, text
assert 'defensive_guard.block(' in read('src/rage/acquisition_records.cpp')
print('Pre-peek and bounded historical threat probes wired separately from shot guard')
