from pathlib import Path
root=Path(__file__).resolve().parents[2]
menu=(root/'src/menu/root_menu.cpp').read_text()
preview=(root/'visuals-preview/app.js').read_text()
for name in ('cl_bobamt_lat','cl_bobamt_vert','cl_bob_lower_amt','cl_bobcycle','cl_wpn_sway_scale','cl_wpn_sway_interp'):
    assert name in menu
for label in ('Sideways bob', 'Vertical bob', 'Weapon lowering', 'Bob cycle', 'Weapon sway', 'Sway interpolation'):
    assert label in menu and label in preview
for name in ('Override modifier','Disable landing bob','Lower weapon','Ladder bob'):
    assert name not in menu and name not in preview
assert 'script::find_cvar(cvar_interface,names[i])' in menu
assert 'engine::invoke<void>(entry.variable,15,desired)' in menu
assert 'entry.applied=script::cvar_float(entry.variable)' in menu
assert 'vm_bob_cvars.apply(vm_bob_enabled.value != 0, vm_bob_values)' in menu
assert 'entry.previous' in menu and 'vm_bob_enabled.value=0' in menu
assert 'vm_popup.category.config_loaded()' in menu
print('Bob and sway ConVar controls wired; originals conditionally restored')
