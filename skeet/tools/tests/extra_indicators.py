from pathlib import Path
r=Path(__file__).resolve().parents[2]
menu=(r/'src/menu/other_esp_menu.cpp').read_text()
hud=(r/'src/hud/simple_owners.cpp').read_text()
command=(r/'src/client/command_orchestrator.cpp').read_text()
for item in ('Local desync', 'Fake lag', 'Desync circle', 'Fake lag circle', 'Fake peek', 'On shot anti-aim', 'Force safe point', 'Force body aim'):
    assert f'add_option("{item}"' in menu
assert 'common.pose_parameters' in command and 'extra_indicator_state.record' in command
assert '0xF9BBEC7Bu' in hud and '0x27D21BD4u' in hud and '0xF17FEF11u' in hud
assert '0x96C0EF29u' in hud and '0x4D6D88C6u' in hud
assert 'mask&4096u' in hud and 'mask&8192u' in hud
assert 'FL %d - %d - %d - %d - %d' in hud
print('Extra indicators wired to real pose, command choke, settings and circles')
