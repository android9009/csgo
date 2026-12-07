from pathlib import Path
root = Path(__file__).resolve().parents[2]
menu = (root / 'src/menu/root_menu.cpp').read_text()
preview = (root / 'visuals-preview/app.js').read_text()
third = menu.split('auto& third=third_popup.add_check', 1)[1].split('third_popup.depend', 1)[0]
assert '0xD35F8540u' in third and '0x3685FCE3u' in third and '0x264E3E21u' in third
assert 'camera.alive_changed' in third and 'camera.dead_changed' in third
assert 'third_popup.category.elements.push_back(key.get())' in third
assert 'popup().category.keyboard(message)' in menu
hidden = menu.split('constexpr std::uint32_t hidden[]', 1)[1].split('};', 1)[0]
for value in ('0xD35F8540', '0x3685FCE3', '0x264E3E21'):
    assert value in hidden
world = preview.split('function effectsPanel()',1)[1].split('function otherPanel()',1)[0]
assert 'Force third person' not in world
popup = preview.split('function viewPopupContents',1)[1].split("let out=checkbox('Viewmodel FOV')",1)[0]
assert "checkbox('Thirdperson',{bind:active('Thirdperson')})" in popup
assert "checkbox('Thirdperson on death')" in popup
print('Thirdperson controls reuse original config, camera callbacks and hotkey; hidden from Visuals')

assert 'third_popup.depend(third,{thirdperson_key,&distance})' in menu
assert 'distance.value=&third_distance.value' in menu
assert 'misc::thirdperson_distance = {third.value, &third_distance.value}' in menu
for file in ('src/client/local_client_animation.cpp', 'src/effects/free_look_view.cpp'):
    assert 'misc::camera_distance(misc::thirdperson_distance,' in (root / file).read_text()
