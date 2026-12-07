from pathlib import Path
r=Path(__file__).resolve().parents[2]
menu=(r/'src/menu/root_menu.cpp').read_text()
models=(r/'src/menu/colored_models_menu.cpp').read_text()
movement=(r/'src/menu/movement_menu.cpp').read_text()
parser=(r/'src/script/ui_module.cpp').read_text()
tree=(r/'src/menu_tree.cpp').read_text()
preview=(r/'visuals-preview/app.js').read_text()
logs=(r/'src/rage/jitter_log.cpp').read_text()
assert 'local.perspective = &transparency' in models
assert "active('Local player')?multi('Local player transparency'" in preview
assert 'static_cast<Slider*>(control)->update_value_text()' in menu
assert 'fov_popup.category.config_loaded()' in menu
assert 'script_name = label' in tree and 'equal_menu_name(category->script_name' in parser
assert 'add_script_stub(u"Easy strafe", 3, true, identities)' in movement
assert 'checkbox(0x3095C574, u"Avoid collisions")' in movement
assert 'static_cast<AirOptions*>(context)->config_loaded()' in movement
assert 'for (const auto& binding : other.controls()) binding.widget->set_visible(true);' in menu
assert 'Lua owns visibility of its dynamically appended widgets' in menu
assert 'tie(4, grenade, key(0xDB791DB8))' in (r/'src/menu/misc_menu.cpp').read_text()
assert "checkbox('Automatic grenade release',{bind:active('Automatic grenade release')})" in preview
assert 'case 3:\n        api.pushboolean(state, false);' in (r/'src/script/ui_values.cpp').read_text()
assert '[jitter]' not in logs and 'note_unconfirmed_miss' in logs and 'note_hit()' in logs
print('Transparency dependency, popup text, Lua compatibility aliases, silent jitter feedback OK')
