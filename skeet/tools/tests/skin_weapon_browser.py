#!/usr/bin/env python3
from pathlib import Path
root = Path(__file__).resolve().parents[2]
ui = (root/'src/menu/root_menu.cpp').read_text()
menu = (root/'src/menu/skins_menu.cpp').read_text()
cache = (root/'src/render/icon_cache.cpp').read_text()
assert 'struct SkinWeaponBrowser final : Widget' in ui
assert 'u"Knives"' in ui and '{512,7,u"Falchion Knife"}' in ui
assert 'select(weapon, options[index])' in ui
assert 'browser.menu.equip_browser_item(d,x<geometry.bounds.width/2 ? 2 : 3)' in ui
assert 'browser.menu.update_equipped_browser_item(browser.draft)' in ui
assert 'skins::browser_add(browser.inventory.value,d)' in ui
assert 'descriptors.push_back(&skins->browser.inventory)' in ui
assert 'ConfigType::integer_array' in ui and 'append_config_link(config.descriptors, inventory)' in ui
assert 'const auto slot = skins::weapon_config_slot(item.definition, team)' in menu
assert 'models[i].definition == item.definition' in menu
assert '*value<BooleanConfig>(settings_, team == 3 ? 0xD4F2A320 : 0xD347BC87) = 1;' in menu
assert 'skin_png_dimensions' in cache and '8u * 1024u * 1024u' in cache
assert 'it->frame == skin_frame_' in cache and 'if (!load_budget) return false;' in cache
print('Skin browser, inventory config and knife equip wiring: OK')
assert ': Widget(&category, u"", 14, true, ids)' in ui
assert ': Widget(&owner,u"",14,true,ids)' in ui
assert 'row * 5 + col' in ui and 'next < 8' in ui
assert '0x10, std::max(1, right-left-px(6)), labels[i]' in ui
assert 'categories[0]->set_visible(false)' in ui and 'categories[1]->set_visible(false)' in ui
assert '0x10,std::max(1,bw-px(4)),label' in ui
assert '0xffcccccc,0x80,0,text' in ui
print('Browser and item inputs enabled; labels use normal font; legacy panels hidden')
