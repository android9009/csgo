from pathlib import Path

root = Path(__file__).resolve().parents[2]
menu = (root / 'src/menu/misc_menu.cpp').read_text()
startup = (root / 'src/client/misc_runtime_factories.cpp').read_text()
preview = (root / 'visuals-preview/app.js').read_text()
catalog = (root / 'include/skeet/ui_catalog.hpp').read_text()
for token in ('Knifebot', 'Zeusbot', '0x7A5909EE', '0xA7C81D9B', '0x2E314CE2'):
    assert token not in menu, token
for token in ('Knifebot', 'Zeusbot', 'Knife mode'):
    assert token not in preview and token not in catalog, token
for token in ('construct_knife(', 'construct_zeus(', 'initialize_knife_config(', 'initialize_zeus_config('):
    assert token not in startup, token
for address in ('0x43483FF8u', '0x43490389u'):
    assert f'NativeInitializerCall{{{address}, &bindings, initialize_removed_melee}}' in startup
assert 'void initialize_removed_melee(void*) {}' in startup
assert 'Automatic weapons' in menu and 'Quick switch' in menu
print('Removed melee bots: menu, preview and production startup OK')
# All three lifecycle guards must distinguish 57 dispatch slots from 55
# actual owners: knife and Zeus each used to append exactly one owner.
header = (root / 'include/skeet/client/runtime_owner_initialization.hpp').read_text()
owner_init = (root / 'src/client/runtime_owner_initialization.cpp').read_text()
hooks = (root / 'src/client/source_feature_runtime.cpp').read_text()
final = (root / 'src/client/final_patch_startup.cpp').read_text()
assert 'runtime_factory_slot_count = 57' in header
assert 'removed_melee_owner_count = 2' in header
assert 'runtime_factory_slot_count - removed_melee_owner_count' in header
assert 'std::array<std::uint32_t, runtime_factory_slot_count>' in owner_init
assert hooks.count('!= expected_runtime_owner_count') == 1
assert final.count('!= expected_runtime_owner_count') == 2
assert '!= 57' not in hooks and '!= 57' not in final
import re
recipe = owner_init.split('owner_initializers{', 1)[1].split('}};', 1)[0]
slots = re.findall(r'0x[0-9a-fA-F]+', recipe)
assert len(slots) == 57 and len(set(slots)) == 57
assert sum(a.lower() in ('0x43483ff8', '0x43490389') for a in slots) == 2
for name in ('knife_owner.cpp', 'zeus_owner.cpp'):
    assert (root / 'src/misc' / name).read_text().count('lifecycle.append(this)') == 1
print('Startup recipe: 57 factory slots, 55 registered lifecycle owners expected')
