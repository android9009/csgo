from pathlib import Path
root=Path(__file__).resolve().parents[2]
menu=(root/'src/menu/root_menu.cpp').read_text()
model=(root/'src/menu/colored_models_menu.cpp').read_text()
preview=(root/'visuals-preview/app.js').read_text()
events=(root/'src/menu/window_events.cpp').read_text()
assert 'u"Viewmodel FOV",0,0,120,68' in menu
assert 'expected[35] != base+0x278BD0' in menu and 'table[36]' in menu
assert 'state & 0x100u' in menu and 'return original(object)' in menu
assert 'InterlockedCompareExchangePointer' in menu and 'original_table, table.data()+1' in menu
assert 'focus_widget(this);' in menu and 'thirdperson_key->keyboard(message)' in menu
assert 'key->geometry.horizontal_offset = 0' in menu
assert 'group.perspective->set_visible(enabled)' in model
assert "active('Weapon viewmodel')?multi('Weapon viewmodel in'" in preview
assert '{0x207, window_character}' in events and '{0x20b, window_character}' in events
print('Viewmodel FOV hook, conditional selector and popup hotkey routing OK')
