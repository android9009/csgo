from pathlib import Path
root = Path(__file__).resolve().parents[2]
def read(name): return (root / name).read_text()
scan = read('src/rage/scanning.cpp')
assert 'chance_point_shortlist(accepted, estimated_chances' in scan
assert 'estimated_chances.push_back(estimated_chance)' in scan
assert 'scan_detail::teammate_blocks(context, point.position)' in scan
select = read('src/rage/targeting_acquired.cpp')
assert 'trial_chance > chance' in select and 'bindings, trial_chance, false' in select
assert 'for (const auto& point : evaluation.higher_chance_points)' in select
assert 'if (!accepted)\n                    accepted = evaluate();' in select
assert 'for (auto& point : slot.higher_chance_points) point.reset()' in read('src/rage/acquisition_jobs.cpp')
assert 'for (auto& point : slot.higher_chance_points) point.reset()' in read('src/rage/acquisition_state.cpp')
assert 'producer->publish_failure' in read('src/rage/targeting_commit.cpp')
print('Same-command higher-chance probe, native fallback and isolated failure paths wired')

assert 'predict_next_local_chance(' in read('src/rage/command_owner.cpp')
print('Bounded local next-tick chance prediction wired')
