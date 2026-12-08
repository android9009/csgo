from pathlib import Path
import hashlib
root = Path(__file__).resolve().parents[2]
# Recovered source from makavtoJJ1/Skeet-hook-source, commit 4e1d87d.
files = {
    'targeting_commit.cpp': 'c7a22df78f8b82f76b5a31ee3e71366ae1217c175f142e7369dd0d1179eaccf9',
    'targeting_acquired.cpp': '99b528ffabdec50fb3111c99777b78d44c4761016b13ce545121963aea26c574',
    'scanning_refinement.cpp': '93ff6bad84545e3812713dd2623d86c0d518ad243e37f9beb6e3219462862e6b',
    'record_candidates.cpp': '995bd662e9c586076486da382d51a41696ad0d513e7cb75b372dc3be9d0ff4fa',
}
for name, expected in files.items():
    assert hashlib.sha256((root / 'src/rage' / name).read_bytes()).hexdigest() == expected, name
scan = (root / 'src/rage/scanning.cpp').read_text()
assert 'append_rage_regular_hitbox_points(result, settings, index' in scan
assert 'accepted.reserve(points.size())' in scan
runtime = (root / 'src/rage/runtime_owner.cpp').read_text()
assert 'global.extrapolate.value' not in runtime
assert 'global.extrapolate_ticks.value' not in runtime
assert 'rebuild_pose' not in runtime
menu = (root / 'src/menu/rage_other_menu.cpp').read_text()
assert 'u"Extrapolate"' not in menu and 'u"Ticks"' not in menu
assert 'full_seed_hitchance' not in (root / 'src/rage/final_target_context.cpp').read_text()
assert not (root / 'src/rage/shot_quality.cpp').exists()
print('RAGE scan uses allocation optimization; stock hitchance and record paths verified')

for name in ('src/movement/extrapolation_model.cpp', 'include/skeet/movement/extrapolation_model.hpp',
             'src/rage/damage_model.cpp', 'include/skeet/rage/damage_model.hpp',
             'include/skeet/rage/experimental_validation.hpp'):
    assert not (root / name).exists(), name
for name in ('src/movement/extrapolation.cpp', 'src/lagcomp/history_selection_live.cpp',
             'src/lagcomp/extrapolated_record.cpp'):
    assert 'rebuild_pose' not in (root / name).read_text(), name
assert 'CompleteSpread' not in (root / 'include/skeet/rage/spread.hpp').read_text()

# Removed controls must not be registered or serialized, but stock movement extrapolation remains.
for name in ('include/skeet/rage/settings.hpp', 'src/rage/settings.cpp',
             'src/client/global_config_initializers.cpp', 'include/skeet/ui_catalog.hpp',
             'src/menu/rage_other_menu.cpp'):
    content = (root / name).read_text()
    assert '0x7A5C31D9' not in content and '0x2E1F6B84' not in content, name
    assert 'extrapolate_ticks' not in content, name
assert (root / 'src/movement/extrapolation.cpp').exists()
print('Experimental extrapolation config removed; stock extrapolation retained')
