#!/usr/bin/env python3
from pathlib import Path
root = Path(__file__).resolve().parents[2]
ui = (root/'src/menu/root_menu.cpp').read_text()
menu = (root/'src/menu/skins_menu.cpp').read_text()
cache = (root/'src/render/icon_cache.cpp').read_text()
assert 'struct SkinWeaponBrowser final : Widget' in ui
assert 'menu.select_weapon(weapon, menu.selected_team())' in ui
assert 'menu.choose_paintkit(weapon, options[index])' in ui
assert 'menu.selected_paintkit() == all_paints[i]' in ui
assert 'menu.categories()' in ui and 'browser_category' in ui
assert 'std::find(choices.begin(), choices.end(), paint)' in menu
assert '*skin_->value = paint;' in menu and 'skin_->value_changed()' in menu
assert 'skin_png_dimensions' in cache and '8u * 1024u * 1024u' in cache
assert 'it->frame == skin_frame_' in cache and 'if (!load_budget) return false;' in cache
print('Weapon browser wiring and image cache guards: OK')
