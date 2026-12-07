from pathlib import Path
root=Path(__file__).resolve().parents[2]
frame=(root/'src/esp/frame.cpp').read_text()
render=(root/'src/effects/model_render.cpp').read_text()
menu=(root/'src/menu/colored_models_menu.cpp').read_text()
config=(root/'src/esp/model_color_config.cpp').read_text()
overlay=(root/'src/esp/player_overlay.cpp').read_text()
assert 'local_thirdperson && c.local_config' in frame
assert 'camera_input, 32' in frame and 'c.camera_input && *c.camera_input' in frame
assert 'weapon_viewmodel_views, 0x72F77C01u, 3' in config
assert menu.count('0x72F77C01') >= 4
assert 'perspectives.add_option("First person", 1)' in menu
assert 'perspectives.add_option("Third person", 2)' in menu
assert 'settings.weapon_viewmodel.enabled.value && !thirdperson' in render
assert 'settings.weapon_viewmodel.enabled.value && thirdperson' in render
assert 'sub(b.x, 9)' in overlay and 'number_color, 0x84' in overlay
print('Local ESP camera gate, weapon viewmodel selector and health alignment wired')
