from pathlib import Path
r=Path(__file__).resolve().parents[2]
def read(p): return (r/p).read_text()
s=read('src/rage/local_chance_prediction.cpp')
owner=read('src/rage/command_owner.cpp')
phase=read('src/network/tick_shift_phase1.cpp')
for text in ('initialize_live_movement_simulation(', 'simulate_live_movement_tick(',
             'weapon::evaluate_fire_state(', '!fire.primary_ready || fire.burst_ready',
             'lagcomp::record_time_valid(', 'lagcomp::record_shootable(',
             'next_speed > speed', 'simulation.duck_amount - frame.duck_amount_98',
             'auto predicted = frame;', 'predicted.tick_base_c8 = frame.tick_base_c8 + 1',
             'evaluate_final_target(predicted, owner.state, candidate, evaluation',
             'flags, final, chance, false', 'Retain the current spread samples'):
    assert text in s, text
assert 'extrapolate' not in s.lower()
for text in ('state.chance_wait.allow_prediction(', 'predict_next_local_chance(',
             'state.chance_wait.should_wait(', 'rage::prediction_wait_safe()',
             'rage::defensive_probe_enabled() && rage::rage_peek()',
             '!(command.movement.buttons & 0x801U)'):
    assert text in owner, text
assert 'set_prediction_wait_safe(state.available >= state.limit)' in phase
assert 'src/rage/local_chance_prediction.cpp' in read('cmake/client-sources.cmake')
print('One-tick local movement/record/fire readiness forecast uses current spread without mutating shot selection')
