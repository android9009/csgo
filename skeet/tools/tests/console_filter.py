from pathlib import Path
root=Path(__file__).resolve().parents[2]
implementation=(root/'src/misc/console_filter.cpp').read_text()
menu=(root/'src/menu/root_menu.cpp').read_text()
hud=(root/'src/hud/composite_runtime.cpp').read_text()
preview=(root/'visuals-preview/app.js').read_text()
assert 'u"Console filter"' in menu and "checkbox('Console filter')" in preview
assert 'initialize_boolean_config(b.configuration.descriptors, console_filter_enabled' in menu
assert 'console_filter->update(true)' in menu and 'console_filter.reset()' in menu
assert 'misc::tick_console_filter(context.engine);' in hud and hud.index('misc::tick_console_filter(context.engine);') < hud.index('context.blocked')
assert '"con_filter_enable"' in implementation and '"con_filter_text"' in implementation
assert '"[gamesense]"' in implementation
assert 'set_cvar_raw_int' not in implementation and 'set_cvar_raw_float' not in implementation
assert 'engine::invoke<void>(enable_var_, 14, "1")' in implementation
assert 'gate_.allows(in_game_)' in implementation
signon=(root/'src/network/client_state_signon.cpp').read_text()
assert signon.index('misc::console_filter_before_signon();') < signon.index('metadata->original_table[47]')
assert signon.index('misc::console_filter_after_signon(state, result);') > signon.index('metadata->original_table[47]')
assert 'next_update_ = now + 1000' in implementation
assert 'old_enable_' in implementation and 'old_text_' in implementation
assert 'std::strcmp(value_string(text_var_), filter_text) == 0' in implementation
assert '[gamesense] %s' in (root/'src/misc/logs.cpp').read_text()
assert 'console_filter_active()' in (root/'src/script/client_logging.cpp').read_text()
assert 'src/misc/console_filter.cpp' in (root/'cmake/client-sources.cmake').read_text()
print('Console filter uses safe setters and suspends during sign-on')
