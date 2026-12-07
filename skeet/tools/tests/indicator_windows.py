from pathlib import Path
r=Path(__file__).resolve().parents[2]
other=(r/'src/menu/other_esp_menu.cpp').read_text()
misc=(r/'src/menu/misc_menu.cpp').read_text()
root=(r/'src/menu/root_menu.cpp').read_text()
preview=(r/'visuals-preview/app.js').read_text()
assert 'dependencies_[index] = {&target, source.tied.next}' in misc
assert 'tie(4, grenade, key(0xDB791DB8))' in misc and 'tie(2, grenade, slider' in misc
assert 'add_option("Logs", 8)' in other
assert 'watermark_control->set_visible(enabled_state && (windows & 4))' in other
assert 'logs_control->set_visible(enabled_state && (windows & 8))' in other
assert '0x5086BCF5' in other and '0x0CE14F5A' in other
assert '*purchases = (bits & 1) != 0' in other and '*damage = (bits & 2) != 0' in other
assert 'logs_saved_control->set_visible(false)' in other
assert 'control == miscellaneous.find(0x5086BCF5u)' in root
for name in ('Username','Server IP','Connection','Ping','FPS','Packet loss','Tickrate','Time'):
    assert name in other and name in preview
assert "windows.includes('Watermark')" in preview and "windows.includes('Logs')" in preview
print('Grenade binding dependency chain and indicator window options wired')
