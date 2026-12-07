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
