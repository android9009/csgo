from pathlib import Path
root = Path(__file__).resolve().parents[2]
impl = (root / 'src/misc/console_filter.cpp').read_text()
header = (root / 'include/skeet/misc/console_filter.hpp').read_text()
hud = (root / 'src/hud/composite_runtime.cpp').read_text()
signon = (root / 'src/network/client_state_signon.cpp').read_text()
menu = (root / 'src/menu/root_menu.cpp').read_text()
assert 'u"Console filter"' in menu and 'console_filter->update(true)' in menu
assert 'misc::tick_console_filter();' in hud and hud.index('misc::tick_console_filter();') < hud.index('context.blocked')
assert 'con_filter_enable' in impl and 'con_filter_text' in impl and '[gamesense]' in impl
assert 'engine::invoke<void>(text_var_, 14, filter_text)' in impl
assert 'engine::invoke<void>(enable_var_, 14, "1")' in impl
assert 'set_cvar_raw_int' not in impl and 'set_cvar_raw_float' not in impl
assert 'gate_' not in impl + header and 'console_filter_before_signon' not in signon
assert 'restore(); relinquished_ = false' in impl
assert '[gamesense] %s' in (root / 'src/misc/logs.cpp').read_text()
assert 'console_filter_active()' in (root / 'src/script/client_logging.cpp').read_text()
print('Console filter uses normal setters and remains enabled during sign-on')
