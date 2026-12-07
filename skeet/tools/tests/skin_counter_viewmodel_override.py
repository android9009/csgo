from pathlib import Path
r=Path(__file__).resolve().parents[2]
menu=(r/'src/menu/root_menu.cpp').read_text()
runtime=(r/'src/skins/native_inventory.cpp').read_text()
lua=(r/'src/script/cvar_api.cpp').read_text()
assert 'u"Override Lua viewmodel"' in menu and '0x72F77D17u' in menu
assert 'vm_offset_override.apply(vm_lua_override.value && vm_offsets_enabled.value)' in menu
assert 'misc::viewmodel_lua_override = {};' in menu
for method in ('set_string', 'set_float', 'set_raw_float', 'set_int', 'set_raw_int'):
    body=lua.split('int CvarModule::'+method+'(void* state)',1)[1].split('\n}',1)[0]
    assert 'viewmodel_lua_write_blocked(engine_cvar_, variable)' in body
assert 'if (d.stattrak) slider(px(94),u"Kills"' in menu
assert 'std::int64_t(x)*skins::browser_stattrak_max/width' in menu
assert 'find_browser_counters_config' in runtime and 'old->second.configured!=count' in runtime
print('Counter slider and Lua override wiring OK')

assert 'find_team_attributes_config' in runtime and 'old->second.team!=team' in runtime
