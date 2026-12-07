from pathlib import Path
root = Path(__file__).resolve().parents[2]
def src(name):
    return (root / 'src' / name).read_text()
preamble = src('rage/preamble.cpp')
assert 'w.delay_shot.value &&' in preamble
assert 'hotkey_active(w.delay_shot_key.value.binding, b.input)' in preamble
assert 'result.options[2] = 0;' in preamble  # damage override takes precedence
assert 'settings.option(0xDE)' in src('rage/single_target.cpp')
assert 'settings.option(0xDE)' in src('rage/post_firing_prediction.cpp')
groups = src('menu/rage_weapon_groups.cpp')
assert 'changes.size() > 12' not in groups
assert 'if (save_category_config' in groups
assert 'changes.size() > 12' not in src('config_storage/preset_runtime.cpp')
clipboard = src('menu/rage_clipboard.cpp')
assert 'if (!valid_config_stream(value))' in clipboard
assert 'group == context.state.last_group' in clipboard
command = src('skins/command.cpp')
assert 'group != previous_rage_group_' in command
print('RAGE delay and group persistence source checks passed')
