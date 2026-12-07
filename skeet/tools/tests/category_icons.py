#!/usr/bin/env python3
"""Guard native and preview category navigation against reverting to labels."""
from pathlib import Path
import re
import xml.etree.ElementTree as ET
root = Path(__file__).resolve().parents[2]
source = (root/'src/menu/root_menu.cpp').read_text()
preview = (root/'visuals-preview/app.js').read_text()
html = (root/'visuals-preview/index.html').read_text()
assert source.count('selector_category(this, u"Category"') == 2
assert 'u"Select tab"' not in source and 'Select tab' not in html
assert 'draw_category_icons(q, origin, geometry.bounds, current_scale, icon_atlas, 5, 0, selected)' in source
assert 'draw_category_icons(q, origin, geometry.bounds, current_scale, icon_atlas, 3, 5, selected)' in source
assert 'data_->visuals->selector.icon_atlas = data_->assets.category_atlas' in source
assert 'data_->misc->selector.icon_atlas = data_->assets.category_atlas' in source
assert 'aria-label="${name}"' in preview and 'category-icons.svg?v=2#${name.toLowerCase()}' in preview
sprite = ET.parse(root/'visuals-preview/category-icons.svg').getroot()
assert [x.get('id') for x in sprite] == ['enemy','teammate','local','weapon','world','main','general','settings']
atlas = (root/'src/render/category_atlas.inc').read_text()
values = re.findall(r'0x[0-9a-f]{2}', atlas)
assert len(values) == 384*48
assert any(0 < int(v, 16) < 255 for v in values)
print('category icons: OK')
