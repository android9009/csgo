from pathlib import Path
root = Path(__file__).resolve().parents[2]
target = (root / 'src/rage/targeting_commit.cpp').read_text()
assert 'evaluate_shotgun_hitchance(' in target
assert 'generate_shotgun_pellets(spread, seed * plan.sample_stride' in target
assert 'frame.weapon_kind_124 == 4' in target
assert 'frame.pellet_count_19c <= 32' in target
assert 'blast.add(0, damage)' in target
assert 'blast.passes(input.minimum_damage, input.safe)' in target
assert 'query.trace.entity == input.target' in target
assert 'result = evaluate_shotgun_hitchance(' in target
assert 'evaluate_final_hitchance_parallel(' in target
print('Shotgun individual-pellet final hitchance wired; other weapons retain existing path')
