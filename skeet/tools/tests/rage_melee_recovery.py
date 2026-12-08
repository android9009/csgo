from pathlib import Path
root = Path(__file__).resolve().parents[2]
def read(name): return (root / name).read_text()
startup = read('src/client/misc_runtime_factories.cpp')
assert 'NativeInitializerCall{0x43483FF8u, &bindings, initialize_knife}' in startup
assert 'NativeInitializerCall{0x43490389u, &bindings, initialize_removed_melee}' in startup
assert 'construct_knife(' in startup and 'construct_zeus(' not in startup
assert 'removed_melee_owner_count = 1' in read('include/skeet/client/runtime_owner_initialization.hpp')
assert 'initialize_knife_config(registries, settings)' not in read('src/misc/knife_owner.cpp')
knife = read('src/misc/knife_runtime.cpp')
assert 'frame.weapon_id_d8 != 31' in knife
assert knife.count('const auto modes = 3U;') == 2
assert knife.index('predicted_hit =') < knife.index('scope.restore();') < knife.index('current_hit =')
assert 'expected_target != target' in read('src/misc/knife_melee.cpp')
assert 'hotkey_active(rage.activation.value.binding' in read('src/client/misc_runtime_owner.cpp')
assert 'id != 31 && !(classification' in read('src/skins/command.cpp')
print('Knife Rage activation, bounded prediction double-check and Zeus selection wired')
