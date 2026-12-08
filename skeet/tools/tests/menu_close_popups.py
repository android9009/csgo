from pathlib import Path
r = Path(__file__).resolve().parents[2]
def read(p): return (r/p).read_text()
cursor = read('src/input/cursor.cpp')
close = cursor[cursor.index('void Runtime::toggle_menu()'):]
assert close.index('window->reset_transient_input();') < close.index('window->transition_state = 1;')
reset = read('src/menu/window_render.cpp').split('void MenuWindow::reset_transient_input()', 1)[1].split('void MenuWindow::update_transition', 1)[0]
for text in ('tab_context_menu->reset_input()', 'for (auto* tab : tabs)', 'tab->reset_input()', 'tab->focus_widget(nullptr)'):
    assert text in reset
misc = read('src/menu/root_menu.cpp').split('struct RootMiscTab final', 1)[1].split('void layout_categories() override', 1)[0]
for text in ('void reset_input() override', 'Tab::reset_input()', 'vm_popup.category.reset_input()', 'fov_popup.category.reset_input()', 'third_popup.category.reset_input()', 'open_popup = -1'):
    assert text in misc
assert 'open = held = false' in read('src/combobox.cpp')
assert 'hovered = open = held = false' in read('src/multiselect.cpp')
assert 'scroll.dragging = false;' in read('src/multiselect.cpp').split('void MultiSelect::reset_input()',1)[1].split('i32 MultiSelect::input_priority()',1)[0]
assert 'popup_.reset_input()' in read('src/menu/scripts_menu.cpp')
print('Menu close resets dropdowns, context menus, detached view popups and focus before fade')
