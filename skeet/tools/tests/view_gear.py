from pathlib import Path
root=Path(__file__).resolve().parents[2]
menu=(root/'src/menu/root_menu.cpp').read_text()
gear=menu.split('struct ViewGearRow final',1)[1].split('struct ViewPopup',1)[0]
layout=menu.split('void layout_popup()',1)[1].split('void dpi_changed',1)[0]
assert 'q.circle_outline' in gear and 'q.line(' in gear
assert 'constexpr float dirs' in gear
assert 'constexpr const char* pixels[]' not in gear
assert 'content_bottom+c.padding' in layout and '400*scale' not in layout
print('Compact DPI-scaled gear and content-sized popup OK')
