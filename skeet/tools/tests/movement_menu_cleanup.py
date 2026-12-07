from pathlib import Path
root = Path(__file__).resolve().parents[2]
menu = (root/'src/menu/movement_menu.cpp').read_text()
preview = (root/'visuals-preview/app.js').read_text()
combat = (root/'src/misc/automatic_weapons.cpp').read_text()
misc_menu = (root/'src/menu/misc_menu.cpp').read_text()
config = (root/'src/misc/config.cpp').read_text()
for name in ('Easy strafe', 'Z-Hop', 'Pre-speed'):
    assert name not in preview
assert 'add_script_stub(u"Easy strafe", 3, true, identities)' in menu
assert 'checkbox(0x3095C574, u"Avoid collisions")' in menu
assert 'u"Options"' in menu and 'add_option("Avoid collisions", 4)' in menu
assert '*self.collision = (self.bits & 4) != 0' in menu
assert 'add_option("Stop on WASD release", 16)' in menu
assert 'self.options[0].enabled = !(self.bits & 16)' in menu
assert 'options[0].enabled = !(bits & 16)' in menu
assert 'if (!options[index].enabled)' in (root/'src/multiselect.cpp').read_text()
assert 'owner.config.easy_strafe.value, infinite_duck' not in (root/'src/movement/command_phase_one.cpp').read_text()
assert 'result.pre_speed_requested = false' in (root/'src/movement/release_command.cpp').read_text()
assert 'return {false,' in (root/'src/movement/command_air.cpp').read_text()
assert 'last_second_defuse_enabled.value' in combat
assert '0x72F77C02u' in config and 'tie(0, defuse, key(0x473CC2DE))' in misc_menu
assert 'checkbox(\'Last second defuse\',{bind:active(\'Last second defuse\')})' in preview
print('Movement cleanup, Options adapter and saved Last second defuse gate OK')
