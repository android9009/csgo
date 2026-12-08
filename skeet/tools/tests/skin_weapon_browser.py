#!/usr/bin/env python3
from pathlib import Path
root = Path(__file__).resolve().parents[2]
ui = (root/'src/menu/root_menu.cpp').read_text()
menu = (root/'src/menu/skins_menu.cpp').read_text()
cache = (root/'src/render/icon_cache.cpp').read_text()
assert 'struct SkinWeaponBrowser final : Widget' in ui
assert 'u"Knives"' in ui and '{512,7,u"Falchion Knife"}' in ui
assert 'select(weapon, options[index])' in ui
assert 'menu.equip_browser_item(draft, selected_side)' in ui
assert 'browser.update_equipped_draft()' in ui
assert 'skins::browser_add(next_inventory,draft)' in ui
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
assert 'row * 5 + col' in ui and 'next < 10' in ui
assert '0x10, std::max(1, right-left-px(6)), labels[i]' in ui
assert 'categories[0]->set_visible(false)' in ui and 'categories[1]->set_visible(false)' in ui
assert '0x10,std::max(1,bw-px(4)),label' in ui
assert '0xffcccccc,0x80,0,text' in ui
print('Browser and item inputs enabled; labels use normal font; legacy panels hidden')

assert 'u"Gloves",u"Agents"' in ui and 'u"Gloves",u"Agents",u"Masks"' not in ui
assert 'catalog.glove_models()' in ui and 'catalog.agent_models(selected_side)' in ui
assert 'skins::browser_is_mask(item)' in ui and 'skins::browser_is_agent(item)' in ui
assert 'skins::browser_agent_team(draft.definition) != selected_side' in ui
assert 'browser.no_attributes(d.definition)' in ui
for value in ['0x5101537E', '0x7439E8B5', '0x7CFD0011', '0xE13F61E0', '0xE5249CA0', '0x3A8EF907', '0x8191D9BC', '0x3EB3F20B', '0x6CAF4832', '0x191A5A61', '0x82097AD3', '0x588FC522', '0xF6D4D395', '0xDE88B6DC']:
    assert value in menu, value
print('Glove, team-specific agent and mask controls wired to existing configs')
assert 'resource/flash/econ/characters/customplayer_' in ui
assert 'paint < 0 && is_glove(item)' in ui
assert 'catalog.paintkits(std::uint16_t(item))' in ui
assert 'Category mask_category;' not in ui and 'mask_enabled.tied.next = &mask_dependency' in ui
assert 'item_category.elements.push_back(&mask_enabled)' in ui and 'item_category.elements.push_back(&mask_model)' in ui
assert 'item_category(this,u"Item",{15,9,0,24}' in ui
assert 'preview_height()' in ui and 'buttons_y()' in ui and 'browser.group == 9 ? px(230) : px(130)' in ui
assert 'y>=buttons_y()' in ui and 'y+buttons_y()' in ui
assert 'const bool show = browser.group == 9' in ui
assert 'const int team = browser.selected_side' in ui
assert 'mask_model.value = reinterpret_cast<std::uint32_t*>' in ui
assert 'item.definition > 0 && !skins::browser_is_mask(item.definition)' in ui
assert '0xF6D4D395 : 0xDE88B6DC' in ui and '0x82097AD3 : 0x588FC522' in ui
print('Glove model thumbnails, agent image paths and team-specific mask changer wired')
assert 'browser.menu.remove_equipped_browser_item(d)' in ui
assert 'for (const int team : {2, 3})' in menu
assert 'browser.select_side(x < geometry.bounds.width/2 ? 2 : 3)' in ui
assert 'u"Equip T"' not in ui and 'u"Equip CT"' not in ui
assert 'menu.equipped_browser_weapon(item,selected_side)' in ui
assert 'weapon_allowed(w.id, selected_side)' in ui
assert 'descriptors.push_back(&skins->browser.team_loadout)' in ui
assert 'equipped ? accent' in ui
assert 'inventory_migration' in ui and '0x72F78021u' in ui
assert 'browser.migrate_legacy_inventory();' in ui
assert 'skins::browser_import_missing(inventory.value, item)' in ui
assert 'record.quality, record.seed, record.stattrak' in ui
assert 'records[ct ? 42 : 59]' in ui
assert 'browser_agent_id(team,index)' in ui
assert 'const auto slot = skins::weapon_config_slot(item.definition, team)' in menu
assert 'record.enabled && record.paintkit == item.paint' in menu
assert 'model->definition != item.definition' in menu
print('Equipped side indicators and one-time non-destructive legacy import wired')

# Previewing cards must not equip or add to inventory.
select = ui.split('    void select(int item, int paint) {', 1)[1].split('    void save_draft()', 1)[0]
assert 'equip_browser_item' not in select and 'browser_add' not in select
assert 'if (!browser.equipped_for_selection() && browser.choose_and_equip()) browser.changed();' in ui
assert 'browser_item_equipped(item,team)' in menu
print('Preview is staged; explicit equip and side-scoped edits wired')

agent=(root/'src/skins/native_agents.cpp').read_text()
dispatch=(root/'src/client/entity_update_dispatch.cpp').read_text()
patch_path=agent.split('void NativeAgentRuntime::update_local_patches',1)[1].split('void NativeAgentRuntime::update_patches',1)[0]
assert 'original_model' not in patch_path and 'interpolation' not in patch_path
assert 'skins::update_local_agent_patches(local)' in dispatch
assert 'active_patch_runtime == this' in agent
print('Local patch updates are independent of model capture and interpolation')

assert 'u"Remove",have)' in ui
assert 'browser.owned() && browser.menu.remove_equipped_browser_item(d)' in ui
assert 'skins::disable_team_weapon' in menu
print('Remove unequips matching items on both sides and is available when owned')

assert 'return skins::browser_is_agent(draft.definition) ? 3 : 0;' in ui
assert 'if (!kit.patch) continue;' in ui
assert 'skins::prepare_local_weapon_stickers' not in dispatch
assert 'u"Patches"' in ui
print('Weapon stickers disabled; agent patch picker retained')

assert 'u"Skin colors"' not in ui and 'skin_colours' not in ui
assert 'tick_skin_colours' not in (root/'src/engine/game_system.cpp').read_text()
assert 'u"Both teams"' in ui and 'set_team_attributes_sides' in ui
assert 'skins::patch_label(' in ui and 'cy+ch-px(17),0xffdddddd,0,cw-px(8),u"none"' in ui
print('Skin colors removed; patch labels and empty none card wired')

assert 'menu.browser_item_equipped(draft, 2) && menu.browser_item_equipped(draft, 3)' in ui
assert 'return record.enabled && record.paintkit == item.paint;' in menu
choose = ui.split('    bool choose_and_equip() {', 1)[1].split('    void select_side(', 1)[0]
assert 'menu.equip_browser_item(draft, selected_side)' in choose
assert 'menu.equip_browser_item(draft, selected_side == 2 ? 3 : 2)' not in choose
assert 'if (editing_both()) menu.update_equipped_browser_item(draft, selected_side == 2 ? 3 : 2);' in ui
print('Both teams is limited to the identical equipped item on both sides')
