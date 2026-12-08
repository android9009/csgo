from pathlib import Path
root = Path(__file__).resolve().parents[2]
def source(path): return (root / path).read_text()
for path in ('src/lagcomp/history_selection.cpp', 'src/lagcomp/history_selection_live.cpp',
             'src/lagcomp/extrapolated_record.cpp'):
    text = source(path)
    assert 'extrapolate_lag_record(' not in text, path
    assert 'model_alternative_history_record(' not in text, path
assert 'extrapolated_tick(' not in source('src/rage/record_candidates.cpp')
knife = source('src/misc/knife_record.cpp')
assert 'extrapolate_lag_record(scope.player, owner, scope.record, 1,' in knife
assert 'extrapolate_lag_record(' in source('src/movement/extrapolation.cpp')
print('Rage record extrapolation removed; knife prediction capped at one tick')
