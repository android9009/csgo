from pathlib import Path
root = Path(__file__).resolve().parents[2]
def read(p): return (root / p).read_text()

tree = read('src/menu_tree.cpp')
focus = tree.split('void Tab::focus_widget(', 1)[1].split('void Tab::reset_input()', 1)[0]
# Moving focus from the tab to one of its controls must not run the tab-wide
# reset: RootMiscTab::reset_input() closes the View gear panel, so any handled
# click inside the panel (mouse-up, slider drag) used to dismiss it.
assert 'previous != this || !target' in focus, 'focus_widget must skip tab reset when focusing a child'
assert focus.index('if (previous && (previous != this || !target))') < focus.index('previous->reset_input();')
assert 'focus = path_to(target);' in focus

menu = read('src/menu/root_menu.cpp')
root_misc = menu.split('struct RootMiscTab final', 1)[1].split('bool keyboard(const InputMessage& message) override', 1)[0]
mouse = root_misc.split('bool mouse(const InputMessage& message, Point cursor) override', 1)[1]
# The View gear panel is outside the tab's category grid: keep the tab focused
# while the panel is open so ESC still reaches RootMiscTab::keyboard after the
# gear rows (normal category children) take focus on click.
assert 'focus = path_to(this);' in mouse
assert 'open_popup>=0 && navigation && navigation->active_tab==identity' in mouse
assert 'if(!same_gear) { c.reset_input(); open_popup=-1; }' in mouse
assert 'focus_widget(this);' in menu

misc_reset = root_misc.split('void reset_input() override', 1)[1].split('void layout_categories() override', 1)[0]
assert 'open_popup = -1;' in misc_reset
print('View gear panel survives inside clicks; focus stays on the tab while open')
