from pathlib import Path
r = Path(__file__).resolve().parents[2]
live = (r/'src/movement/command_air.cpp').read_text()
release = (r/'src/movement/release_command.cpp').read_text()
for code in (live, release):
    assert code.count('optimal_air_strafe_step(') == 1
    assert 'ordinary_strafe && !' in code
    assert 'avoid_collisions.value' in code and 'duck_button' in code
    assert 'on_ground | 2u' in code and 'up_move == 0.0f' in code
    assert 'ordinary_strafe = false;' in code
assert 'use_legit_air_strafe(direction)' in (r/'src/movement/command_runtime.cpp').read_text()
print('Optimized raw rage strafe guarded; collision, ground, duck, and special modes retain original paths')
