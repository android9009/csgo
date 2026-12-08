#include "skeet/skins/browser_team_attributes.hpp"
#include "skeet/skins/skin_colours.hpp"
#include "skeet/misc/viewmodel_lua_override.hpp"
#include "skeet/skins/browser_counters.hpp"
#include "skeet/skins/browser_decals.hpp"
#include "skeet/skins/browser_decals.hpp"
#include "skeet/misc/console_filter.hpp"
#include "skeet/misc/thirdperson_distance.hpp"
#include "skeet/misc/viewmodel_adjustment.hpp"
#include "skeet/misc/runtime.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <cstring>
#include "skeet/engine/interface_call.hpp"
#include "skeet/esp/local_esp_config.hpp"
#include "skeet/menu/root_menu.hpp"
#include "skeet/menu/weapon_esp_flags.hpp"
#include "skeet/esp/team_esp_config.hpp"
#include "config_binding.hpp"
#include "skeet/config_storage/load_state.hpp"
#include "skeet/menu/category_config.hpp"
#include "skeet/menu/anti_aim_menu.hpp"
#include "skeet/menu/anti_aim_extra_menu.hpp"
#include "skeet/menu/legit_menu.hpp"
#include "skeet/menu/rage_menu.hpp"
#include "skeet/rage/group_storage.hpp"
#include "skeet/menu/skins_menu.hpp"
#include "skeet/menu/players_menu.hpp"
#include "skeet/menu/config_menu.hpp"
#include "skeet/misc/settings_runtime.hpp"
#include "skeet/skins/native_catalog.hpp"
#include "skeet/skins/models.hpp"
#include "skeet/skins/team_loadout.hpp"
#include "skeet/script/owner.hpp"
#include "skeet/script/cvar_api.hpp"
#include <cmath>
#include "skeet/render/icon_cache.hpp"
#include "skeet/render/backend_container.hpp"
#include "skeet/render/menu_window_assets.hpp"
#include "skeet/render/dpi_bridge.hpp"
#include "skeet/input/runtime.hpp"
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>

namespace skeet::ui {

namespace {
struct ScopedTabConfigLoad {
    const bool previous = std::exchange(config_loading_flag(), true);
    ~ScopedTabConfigLoad() { config_loading_flag() = previous; }
};
void aa_notification(MenuWindow&, std::uint32_t);
struct AANotification {
    MenuWindow& window;
    WindowNotification node{0x16, aa_notification, nullptr};
    explicit AANotification(MenuWindow& owner) : window(owner) {
        if (window.notifications.size() < 2)
            throw std::logic_error("Main menu requires initialized window notifications");
        const auto bucket = node.key % (window.notifications.size() - 1);
        node.next = window.notifications[bucket];
        window.notifications[bucket] = &node;
    }
    ~AANotification() {
        if (window.notifications.size() < 2)
            return;
        auto** link = &window.notifications[node.key % (window.notifications.size() - 1)];
        while (*link && *link != window.notifications.back() && *link != &node)
            link = &(*link)->next;
        if (*link == &node)
            *link = node.next;
    }
};
struct RootRageTab final : Tab {
    RootMenuBindings& bindings;
    std::uint32_t selected = 0;
    RageWeaponGroupState group_state;
    RageWeaponClipboardContext clipboard;
    RageWeaponMenu weapon;
    RageAimbotMenu aimbot;
    RageOtherMenu other;
    RootRageTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"RAGE", next, b.identities),
          bindings(b), group_state{window,
                                   b.configuration.descriptors,
                                   b.rage_groups.blob_descriptors(),
                                   b.baseline_a,
                                   b.baseline_b,
                                   0},
          clipboard{group_state, &selected, &b.clipboard},
          weapon(*this, selected, b.rage_groups.enabled_descriptors(),
                 rage_weapon_clipboard_actions(clipboard), b.identities),
          aimbot(*this, b.configuration, b.identities),
          other(*this, b.configuration, b.identities) {
        weapon.selector().icons = b.icons.selector_provider();
        append_legacy_rage_aliases(aimbot, other, b.identities);
    }
    void activate() override {
        update_rage_hit_chance_visibility(*aimbot.find(0x3f5e5553), bindings.engine,
                                          bindings.accuracy_variable);
    }
};
struct RootAntiAimTab final : Tab {
    AANotification notification;
    AntiAimMenu angles;
    FakeLagMenu fake_lag;
    AntiAimOtherMenu other;
    RootAntiAimTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"AA", next, b.identities),
          notification(window), angles(*this, b.configuration, b.identities),
          fake_lag(*this, b.configuration, b.identities),
          other(*this, b.configuration, b.identities) {}
};
void aa_notification(MenuWindow& window, std::uint32_t) { // 4334191F
    if (window.tabs.size() > static_cast<std::size_t>(RootTab::anti_aim))
        static_cast<RootAntiAimTab*>(window.tabs[static_cast<std::size_t>(RootTab::anti_aim)])
            ->fake_lag.limit_slider()
            .update_value_text();
}
struct RootLegitTab final : Tab {
    LegitMenu menu;
    RootLegitTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"LEGIT", next, b.identities),
          menu(*this, b.configuration, b.identities) {
        menu.weapon_selector().icons = b.icons.weapon_provider();
    }
};
// Five non-config selector buttons; this is navigation, not an ESP setting.
// Atlas cells are 48px; display size and hit areas scale with the menu DPI.
void draw_category_icons(RenderQueue& q, Point origin, const Rectangle& b, float scale,
                         std::uint32_t atlas, unsigned count, unsigned first, unsigned selected) {
    const auto icon_size = std::max(1, round_layout_coordinate(23.0f * scale));
    for (unsigned i = 0; i < count; ++i) {
        const auto left = b.width * int(i) / int(count);
        const auto right = b.width * int(i + 1) / int(count);
        const auto x = origin.x + b.x + (left + right - icon_size) / 2;
        const auto y = origin.y + b.y + (b.height - icon_size) / 2;
        q.texture({x, y, atlas, i == selected ? 0xffffffffu : 0xff777777u,
                   int(first + i) * 48, 0, 48, 48, 0, float(icon_size) / 48.0f});
    }
}
struct VisualGroupSelector final : Widget {
    unsigned selected = 0;
    std::uint32_t icon_atlas = UINT32_MAX;
    bool held = false;
    float current_scale = 1.0f;
    void* callback_context = nullptr;
    void (*changed)(void*, unsigned) = nullptr;
    VisualGroupSelector(Category& owner, WidgetIdentities& ids)
        : Widget(&owner, u"", 14, true, ids) {
        geometry.horizontal_offset = 0;
        geometry.bounds = {0, 0, 100, 25};
        geometry.default_size = {100, 25};
        script_skip = true;
    }
    void resize(const SliderMetrics&) override {
        geometry.bounds.width = std::max(4, parent->geometry.bounds.width -
                                              round_layout_coordinate(40.0f * current_scale));
    }
    void dpi_changed(float factor, const SliderMetrics& metrics) override {
        current_scale = factor;
        geometry.bounds.height = round_layout_coordinate(25.0f * factor);
        resize(metrics);
    }
    void reset_input() override { held = false; Widget::reset_input(); }
    bool mouse(const InputMessage& message, Point cursor) override {
        if (message.message == 0x201 && hit_test(cursor)) { held = true; return true; }
        if (message.message == 0x202 && held) {
            held = false;
            if (hit_test(cursor) && changed) {
                const auto x = cursor.x - geometry.bounds.x;
                const auto width = std::max(1, geometry.bounds.width);
                const unsigned count = 5;
                selected = std::min(count - 1, unsigned((std::int64_t(x) * count) / width));
                changed(callback_context, selected);
            }
            return true;
        }
        return false;
    }
    void draw(RenderQueue& q, Point origin, std::uint32_t) const override {
        draw_category_icons(q, origin, geometry.bounds, current_scale, icon_atlas, 5, 0, selected);
    }
};
// The displayed multiselect is an adapter over the original saved booleans.
struct RemovalSelector final : MultiSelect {
    std::uint32_t bits = 0;
    std::array<Checkbox*, 8> boxes{};
    RemovalSelector(Category& owner, WidgetIdentities& ids, EffectsMenu& effects)
        : MultiSelect(&owner, u"Removals", &bits, ids, false) {
        constexpr std::uint32_t hashes[]{0x461D3721, 0x623BD4F2, 0x3359E29C, 0xFBD4768D,
                                         0x171EED00, 0xA8321370, 0x4CBB0E86, 0xB589F662};
        constexpr const char* names[]{"Flash", "Smoke", "Fog", "Sky", "Scope", "Post processing",
                                      "Teammates", "Ragdolls"};
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            boxes[i] = static_cast<Checkbox*>(effects.find(hashes[i]));
            add_option(names[i], std::uint32_t(1) << i);
        }
        callbacks.push_back({this, [](void* context, Widget&) {
            auto& self = *static_cast<RemovalSelector*>(context);
            for (std::size_t i = 0; i < self.boxes.size(); ++i)
                self.boxes[i]->set_value((self.bits & (std::uint32_t(1) << i)) != 0);
        }});
        script_skip = true;
        sync();
    }
    void sync() {
        bits = 0;
        for (std::size_t i = 0; i < boxes.size(); ++i)
            if (boxes[i]->value && *boxes[i]->value) bits |= std::uint32_t(1) << i;
        refresh_display();
    }
    void config_loaded() override { sync(); MultiSelect::config_loaded(); }
};
struct NightModeCheckbox final : Checkbox {
    std::uint8_t state = 0;
    ComboBox* brightness;
    NightModeCheckbox(Category& owner, WidgetIdentities& ids, ComboBox& source)
        : Checkbox(&owner, u"Night mode", &state, ids), brightness(&source) {
        script_skip = true;
        callbacks.push_back({this, [](void* context, Widget&) {
            auto& self = *static_cast<NightModeCheckbox*>(context);
            self.brightness->set_value(self.state ? 2 : 0);
        }});
        config_loaded();
    }
    void config_loaded() override {
        // Fullbright has no control in this layout; avoid an invisible active mode.
        if (brightness->value && *brightness->value == 1) brightness->set_value(0);
        state = brightness->value && *brightness->value == 2;
        Checkbox::config_loaded();
    }
};
// Adapt individual weapon checkboxes to the existing saved dropped-weapons bitmask.
struct WeaponEspCheckbox final : Checkbox {
    std::uint8_t state = 0;
    std::int32_t* bits;
    std::int32_t flag;
    WeaponEspCheckbox(Category& owner, WidgetIdentities& ids, std::u16string_view label,
                      std::int32_t* saved_bits, std::int32_t mask)
        : Checkbox(&owner, label, &state, ids), bits(saved_bits), flag(mask) {
        script_skip = true;
        config_loaded();
    }
    void config_loaded() override {
        state = (*bits & flag) != 0;
        Checkbox::config_loaded();
    }
    void value_changed() override {
        *bits = set_weapon_esp_flag(*bits, flag, state != 0);
        Checkbox::value_changed();
    }
};
// New world-item rows default to menu-only; explicitly supplied settings
// connect existing weapon and world-ESP functionality.
struct WorldItemPreview {
    Category category;
    std::uint8_t enabled = 0;
    RegisteredHotkey binding{};
    std::unique_ptr<Checkbox> enable_control;
    std::unique_ptr<HotkeyWidget> binding_control;
    struct ModelPreview {
        std::uint8_t enabled = 0;
        std::uint32_t color = 0xffffffffu;
        std::int32_t material = 0;
        std::unique_ptr<Checkbox> checkbox;
        std::unique_ptr<ColorPicker> picker;
        std::unique_ptr<ComboBox> choice;
        ModelPreview(Category& category, WidgetIdentities& ids, std::u16string_view label,
                     std::uint8_t* saved_enable, std::uint32_t* saved_color, std::int32_t* saved_material) {
            checkbox = std::make_unique<Checkbox>(&category, label, saved_enable ? saved_enable : &enabled, ids);
            picker = std::make_unique<ColorPicker>(&category, saved_color ? saved_color : &color, ids);
            choice = std::make_unique<ComboBox>(&category, u"", saved_material ? saved_material : &material, false, ids);
            choice->set_options({{u"Default", 0}, {u"Solid", 1}, {u"Shaded", 2},
                                 {u"Metallic", 3}, {u"Glow", 4}, {u"Bubble", 5}, {u"Original", 6}});
            checkbox->script_skip = picker->script_skip = choice->script_skip = true;
            checkbox->callbacks.push_back({this, [](void* context, Widget&) {
                auto& self = *static_cast<ModelPreview*>(context);
                self.choice->set_visible(self.checkbox->value && *self.checkbox->value);
            }});
            choice->set_visible(false);
            category.elements.push_back(checkbox.get());
            category.elements.push_back(picker.get());
            category.elements.push_back(choice.get());
        }
    };
    std::vector<std::unique_ptr<ModelPreview>> models;
    struct EspOption {
        std::uint8_t state = 0;
        std::uint32_t color = 0xffffffffu;
        std::unique_ptr<Checkbox> checkbox;
        std::unique_ptr<ColorPicker> picker;
        EspOption(Category& owner, WidgetIdentities& ids, std::u16string_view label,
                  std::int32_t* saved_bits, std::int32_t mask, ColorPicker* existing_color,
                  std::uint32_t* saved_color, std::uint8_t* saved_state) {
            if (saved_bits)
                checkbox = std::make_unique<WeaponEspCheckbox>(owner, ids, label, saved_bits, mask);
            else
                checkbox = std::make_unique<Checkbox>(&owner, label, saved_state ? saved_state : &state, ids);
            checkbox->script_skip = true;
            owner.elements.push_back(checkbox.get());
            if (existing_color) {
                existing_color->parent = &owner;
                owner.elements.push_back(existing_color);
            } else {
                picker = std::make_unique<ColorPicker>(&owner, saved_color ? saved_color : &color, ids);
                picker->script_skip = true;
                owner.elements.push_back(picker.get());
            }
        }
    };
    std::vector<std::unique_ptr<EspOption>> esp_options;
    WorldItemPreview(Tab& tab, WidgetIdentities& ids, std::u16string_view name,
                     std::uint8_t* saved_enable = nullptr, RegisteredHotkey* saved_key = nullptr)
        : category(&tab, name, {12, 12, 0, 5}, 12, true, ids) {
        enable_control = std::make_unique<Checkbox>(&category, u"Enable", saved_enable ? saved_enable : &enabled, ids);
        binding_control = std::make_unique<HotkeyWidget>(&category, saved_key ? saved_key : &binding, true, ids);
        enable_control->script_skip = binding_control->script_skip = true;
        category.elements.push_back(enable_control.get());
        category.elements.push_back(binding_control.get());
    }
    void add_model(WidgetIdentities& ids, std::u16string_view label,
                   std::uint8_t* enabled = nullptr, std::uint32_t* color = nullptr, std::int32_t* material = nullptr) {
        models.push_back(std::make_unique<ModelPreview>(category, ids, label, enabled, color, material));
    }
    void add_esp(WidgetIdentities& ids, std::initializer_list<const char16_t*> options,
                 std::int32_t* saved_bits = nullptr, ColorPicker* first_color = nullptr,
                 std::array<std::uint32_t*, 5> colors = {},
                 std::array<std::uint8_t*, 5> states = {}) {
        std::int32_t mask = 1;
        std::size_t index = 0;
        for (const auto* label : options) {
            esp_options.push_back(std::make_unique<EspOption>(category, ids, label, saved_bits,
                                                              mask, first_color, colors.at(index), states.at(index)));
            ++index;
            first_color = nullptr;
            mask <<= 1;
        }
    }

};
// Material controls reuse the existing effect toggles and saved descriptors.
struct EffectMaterialControls {
    Checkbox* owner;
    std::int32_t* material;
    std::unique_ptr<ColorPicker> picker;
    std::unique_ptr<ComboBox> choice;
    std::unique_ptr<ColorPicker> secondary_picker;
    EffectMaterialControls(Category& category, Checkbox& box, WidgetIdentities& ids,
                           std::int32_t* kind, std::uint32_t* primary, std::uint32_t* secondary)
        : owner(&box), material(kind) {
        auto at = std::find(category.elements.begin(), category.elements.end(), &box);
        if (at == category.elements.end()) throw std::logic_error("Material owner missing");
        auto index = std::size_t(at - category.elements.begin()) + 1;
        if (primary) {
            picker = std::make_unique<ColorPicker>(&category, primary, ids);
            picker->script_skip = true;
            category.elements.insert(category.elements.begin() + index++, picker.get());
        } else if (index < category.elements.size() && category.elements[index]->kind == 12) {
            ++index;
        }
        choice = std::make_unique<ComboBox>(&category, u"", material, false, ids);
        choice->set_options({{u"Default", 0}, {u"Solid", 1}, {u"Shaded", 2},
                             {u"Metallic", 3}, {u"Glow", 4}, {u"Bubble", 5}, {u"Original", 6}});
        secondary_picker = std::make_unique<ColorPicker>(&category, secondary, ids);
        choice->script_skip = secondary_picker->script_skip = true;
        category.elements.insert(category.elements.begin() + index++, choice.get());
        category.elements.insert(category.elements.begin() + index, secondary_picker.get());
        box.callbacks.push_back({this, [](void* context, Widget&) {
            static_cast<EffectMaterialControls*>(context)->sync();
        }});
        choice->callbacks.push_back({this, [](void* context, Widget&) {
            static_cast<EffectMaterialControls*>(context)->sync();
        }});
        sync();
    }
    void sync() {
        const bool visible = owner->visible && owner->value && *owner->value;
        choice->set_visible(visible);
        if (picker) picker->set_visible(visible);
        secondary_picker->set_visible(visible && *material >= 2 && *material <= 5);
    }
};
struct CheckboxColorPair {
    Checkbox* box;
    ColorPicker* picker;
    void sync() { picker->set_visible(box->visible && box->value && *box->value); }
};
struct RootVisualsTab final : Tab {
    Category selector_category;
    VisualGroupSelector selector;
    PlayerEspMenu player;
    ColoredModelsMenu models;
    OtherEspMenu other;
    EffectsMenu effects;
    Category local_preview;
    Category teammate_player;
    Category enemy_other;
    WorldItemPreview weapon_items;
    WorldItemPreview bomb_items;
    WorldItemPreview other_items;
    WorldItemPreview grenade_items;
    std::unique_ptr<RemovalSelector> removals;
    std::unique_ptr<NightModeCheckbox> night_mode;
    std::vector<std::unique_ptr<Widget>> teammate_controls;
    std::array<std::uint8_t, 8> preview_values{};
    std::vector<std::unique_ptr<Checkbox>> preview_controls;
    std::uint8_t local_enable = 0;
    RegisteredHotkey local_binding;
    std::unique_ptr<Checkbox> local_enable_control;
    std::unique_ptr<HotkeyWidget> local_binding_control;
    std::array<std::uint8_t, 3> world_preview_values{};
    std::int32_t weather_type = 0;
    std::vector<std::unique_ptr<Widget>> world_preview_controls;
    ComboBox* weather_choice = nullptr;
    std::vector<std::unique_ptr<EffectMaterialControls>> effect_materials;
    std::vector<std::unique_ptr<CheckboxColorPair>> color_pairs;
    RootVisualsTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"VISUALS", next, b.identities),
          selector_category(this, u"Category", {0, 24, 0, -1}, 1, false, b.identities),
          selector(selector_category, b.identities),
          player(*this, b.configuration, b.identities),
          models(*this, b.configuration, b.identities), other(*this, b.configuration, b.identities),
          effects(*this, b.configuration, b.identities, b.camera),
          local_preview(this, u"Player ESP", {12, 12, 0, 24}, 8, false, b.identities),
          teammate_player(this, u"Player ESP", {0, 12, 0, 24}, 16, false, b.identities),
          enemy_other(this, u"Other ESP", {12, 12, 16, 8}, 4, false, b.identities),
          weapon_items(*this, b.identities, u"Weapon", menu_detail::value<BooleanConfig>(b.configuration, 0x72F77805u), menu_detail::value<HotkeyConfig>(b.configuration, 0x72F77801u)),
          bomb_items(*this, b.identities, u"C4", menu_detail::value<BooleanConfig>(b.configuration, 0xF2937E07u), menu_detail::value<HotkeyConfig>(b.configuration, 0x72F77803u)),
          other_items(*this, b.identities, u"Hostages", menu_detail::value<BooleanConfig>(b.configuration, 0x559F78DCu), menu_detail::value<HotkeyConfig>(b.configuration, 0x72F77804u)),
          grenade_items(*this, b.identities, u"Grenades", menu_detail::value<BooleanConfig>(b.configuration, 0x72F77701u), menu_detail::value<HotkeyConfig>(b.configuration, 0x72F77802u)) {
        selector_category.default_fixed_height = selector_category.fixed_height = 55;
        selector_category.movable = selector_category.resizable = false;
        selector_category.elements.push_back(&selector);
        selector.callback_context = this;
        selector.changed = [](void* owner, unsigned group) {
            static_cast<RootVisualsTab*>(owner)->select_group(group);
        };
        local_enable_control = std::make_unique<Checkbox>(&local_preview, u"Enable", menu_detail::value<BooleanConfig>(b.configuration, esp::local_enable), b.identities);
        local_binding_control = std::make_unique<HotkeyWidget>(&local_preview, menu_detail::value<HotkeyConfig>(b.configuration, esp::local_activation), true, b.identities);
        local_enable_control->script_skip = local_binding_control->script_skip = true;
        local_preview.elements.push_back(local_enable_control.get());
        local_preview.elements.push_back(local_binding_control.get());
        constexpr std::u16string_view labels[]{u"Bounding box", u"Health bar", u"Name", u"Flags",
                                                u"Weapon text", u"Weapon icon", u"Ammo", u"Skeleton"};
        constexpr std::uint32_t local_hashes[]{esp::local_box, esp::local_health, esp::local_name, esp::local_flags,
                                                esp::local_weapon_text, esp::local_weapon_icon, esp::local_ammo, esp::local_skeleton};
        for (std::size_t i = 0; i < std::size(labels); ++i) {
            auto item = std::make_unique<Checkbox>(&local_preview, labels[i], menu_detail::value<BooleanConfig>(b.configuration, local_hashes[i]), b.identities);
            item->script_skip = true;
            local_preview.elements.push_back(item.get());
            preview_controls.push_back(std::move(item));
        }
        // Keep night mode bound to the existing brightness descriptor; remove the
        // redundant brightness combobox and put its color alongside the checkbox.
        auto* brightness = static_cast<ComboBox*>(effects.find(0x2E5DD918));
        auto* night_color = effects.find(0x2A0B0DF3);
        night_mode = std::make_unique<NightModeCheckbox>(models.category(), b.identities, *brightness);
        std::erase(effects.category().elements, night_color);
        night_color->parent = &models.category();
        models.category().elements.insert(models.category().elements.begin(), night_color);
        models.category().elements.insert(models.category().elements.begin(), night_mode.get());
        auto weather = std::make_unique<Checkbox>(&models.category(), u"Weather",
                                                   &world_preview_values[2], b.identities);
        weather->script_skip = true;
        weather->callbacks.push_back({this, [](void* context, Widget&) {
            auto& self = *static_cast<RootVisualsTab*>(context);
            self.weather_choice->set_visible(self.selector.selected == 4 && self.world_preview_values[2]);
        }});
        models.category().elements.insert(models.category().elements.begin() + 2, weather.get());
        world_preview_controls.push_back(std::move(weather));
        auto choice = std::make_unique<ComboBox>(&models.category(), u"", &weather_type, false, b.identities);
        choice->set_options({{u"Rain", 0}, {u"Snow", 1}});
        choice->script_skip = true;
        weather_choice = choice.get();
        models.category().elements.insert(models.category().elements.begin() + 3, choice.get());
        world_preview_controls.push_back(std::move(choice));
        removals = std::make_unique<RemovalSelector>(effects.category(), b.identities, effects);
        effects.category().elements.insert(effects.category().elements.begin(), removals.get());
        using namespace skeet::esp;
        auto team_box_control = [&](std::uint32_t hash, std::u16string_view name) {
            auto control = std::make_unique<Checkbox>(&teammate_player, name,
                menu_detail::value<BooleanConfig>(b.configuration, hash), b.identities);
            control->script_skip = true;
            teammate_player.elements.push_back(control.get());
            teammate_controls.push_back(std::move(control));
        };
        auto team_color_control = [&](std::uint32_t hash) {
            auto control = std::make_unique<ColorPicker>(&teammate_player,
                menu_detail::value<ColorConfig>(b.configuration, hash), b.identities);
            control->script_skip = true;
            teammate_player.elements.push_back(control.get());
            teammate_controls.push_back(std::move(control));
        };
        team_box_control(team_enable, u"Enable");
        auto team_key = std::make_unique<HotkeyWidget>(&teammate_player,
            menu_detail::value<HotkeyConfig>(b.configuration, team_activation), true, b.identities);
        team_key->script_skip = true;
        teammate_player.elements.push_back(team_key.get());
        teammate_controls.push_back(std::move(team_key));
        team_box_control(team_box, u"Bounding box"); team_color_control(team_box_color);
        team_box_control(team_health, u"Health bar"); team_color_control(team_health_color);
        team_box_control(team_name, u"Name"); team_color_control(team_name_color);
        team_box_control(team_flags, u"Flags");
        team_box_control(team_distance, u"Distance");
        team_box_control(team_skeleton, u"Skeleton"); team_color_control(team_skeleton_color);
        team_box_control(team_weapon_text, u"Weapon text");
        team_box_control(team_weapon_icon, u"Weapon icon"); team_color_control(team_weapon_color);
        team_box_control(team_ammo, u"Ammo"); team_color_control(team_ammo_color);
        if (auto* old_teammates = player.find(0x45D9D2AC)) old_teammates->set_visible(false);
        // Reparent the existing shared-ESP controls, keeping their saved settings,
        // hotkey and visibility dependencies intact and only in Enemy.
        constexpr std::uint32_t shared_controls[]{0x0E533025, 0x7174D684, 0x6834D5DA, 0xCBE162F8};
        for (auto hash : shared_controls) {
            auto* control = other.find(hash);
            if (!control) throw std::logic_error("Shared ESP control is missing");
            std::erase(other.category().elements, control);
            control->parent = &enemy_other;
            enemy_other.elements.push_back(control);
            if (!control->name.empty() && control->kind == 3)
                player.category().add_script_stub(control->name, control->kind, true, b.identities, control);
        }
        // Preserve the real saved settings, bindings, callbacks and pickers when
        // moving existing world controls into their new categories.
        auto move_control = [](BoundMenuControls& source, Category& destination, std::uint32_t hash) {
            auto* control = source.find(hash);
            if (!control) throw std::logic_error("World item control is missing");
            std::erase(static_cast<Category*>(control->parent)->elements, control);
            control->parent = &destination;
            destination.elements.push_back(control);
            return control;
        };
        // Keep the original saved bitmask and its shared renderer color.
        auto* old_weapon_options = other.find(0x6D3D6833);
        auto* old_weapon_color = static_cast<ColorPicker*>(other.find(0xA10DC407));
        if (!old_weapon_options || !old_weapon_color) throw std::logic_error("Weapon ESP controls missing");
        std::erase(other.category().elements, old_weapon_options);
        std::erase(other.category().elements, old_weapon_color);
        // The adapter checkboxes contain temporary booleans. Keep the original
        // hidden multiselect so its bitmask remains in tab config collection.
        old_weapon_options->parent = &weapon_items.category;
        old_weapon_options->set_visible(false);
        weapon_items.category.elements.push_back(old_weapon_options);
        weapon_items.add_esp(b.identities, {u"Icon", u"Text", u"Glow", u"Ammo", u"Distance"},
            menu_detail::value<IntegerConfig>(b.configuration, 0x6D3D6833), old_weapon_color,
            {nullptr, menu_detail::value<ColorConfig>(b.configuration, 0x72F77501u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77502u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77503u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77504u)});
        auto* weapon_model = move_control(models, weapon_items.category, 0x92EBAD93);
        weapon_model->script_name = u"Weapons";
        weapon_model->name = u"Chams visible";
        for (auto hash : {0x83BE3FA7u, 0x118A8443u, 0x6D66C717u})
            move_control(models, weapon_items.category, hash);
        weapon_items.add_model(b.identities, u"Chams behind wall",
            menu_detail::value<BooleanConfig>(b.configuration, 0x72F77901u),
            menu_detail::value<ColorConfig>(b.configuration, 0x72F77902u),
            menu_detail::value<IntegerConfig>(b.configuration, 0x72F77903u));
        bomb_items.add_esp(b.identities, {u"Box", u"Text", u"Timer", u"Glow", u"Distance"}, nullptr, nullptr,
            {menu_detail::value<ColorConfig>(b.configuration, 0x72F77A02u), menu_detail::value<ColorConfig>(b.configuration, 0x72F77602u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77604u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77606u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77608u)},
            {menu_detail::value<BooleanConfig>(b.configuration, 0x72F77A01u), menu_detail::value<BooleanConfig>(b.configuration, 0x72F77601u),
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F77603u),
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F77605u),
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F77607u)});
        bomb_items.add_model(b.identities, u"Chams visible",
            menu_detail::value<BooleanConfig>(b.configuration, 0x72F77B09u),
            menu_detail::value<ColorConfig>(b.configuration, 0x72F77B0Au),
            menu_detail::value<IntegerConfig>(b.configuration, 0x72F77B0Bu));
        bomb_items.add_model(b.identities, u"Chams behind wall",
            menu_detail::value<BooleanConfig>(b.configuration, 0x72F77B0Du),
            menu_detail::value<ColorConfig>(b.configuration, 0x72F77B0Eu),
            menu_detail::value<IntegerConfig>(b.configuration, 0x72F77B0Fu));
        other_items.add_esp(b.identities, {u"Box", u"Text", u"Health", u"Glow", u"Distance"}, nullptr, nullptr,
            {menu_detail::value<ColorConfig>(b.configuration, 0x72F7760Au),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F7760Cu), nullptr, nullptr,
             menu_detail::value<ColorConfig>(b.configuration, 0x72F7760Eu)},
            {menu_detail::value<BooleanConfig>(b.configuration, 0x72F77609u),
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F7760Bu), nullptr, nullptr,
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F7760Du)});
        other_items.add_model(b.identities, u"Chams visible",
            menu_detail::value<BooleanConfig>(b.configuration, 0x72F77B11u),
            menu_detail::value<ColorConfig>(b.configuration, 0x72F77B12u),
            menu_detail::value<IntegerConfig>(b.configuration, 0x72F77B13u));
        other_items.add_model(b.identities, u"Chams behind wall",
            menu_detail::value<BooleanConfig>(b.configuration, 0x72F77B15u),
            menu_detail::value<ColorConfig>(b.configuration, 0x72F77B16u),
            menu_detail::value<IntegerConfig>(b.configuration, 0x72F77B17u));
        categories.push_back(&weapon_items.category);
        categories.push_back(&bomb_items.category);
        categories.push_back(&other_items.category);
        grenade_items.add_esp(b.identities, {u"Icon", u"Text", u"Glow", u"Distance"}, nullptr, nullptr,
            {menu_detail::value<ColorConfig>(b.configuration, 0x72F77703u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77705u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77709u),
             menu_detail::value<ColorConfig>(b.configuration, 0x72F77707u)},
            {menu_detail::value<BooleanConfig>(b.configuration, 0x72F77702u),
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F77704u),
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F77708u),
             menu_detail::value<BooleanConfig>(b.configuration, 0x72F77706u)});
        grenade_items.add_model(b.identities, u"Chams visible",
            menu_detail::value<BooleanConfig>(b.configuration, 0x72F77B01u),
            menu_detail::value<ColorConfig>(b.configuration, 0x72F77B02u),
            menu_detail::value<IntegerConfig>(b.configuration, 0x72F77B03u));
        grenade_items.add_model(b.identities, u"Chams behind wall",
            menu_detail::value<BooleanConfig>(b.configuration, 0x72F77B05u),
            menu_detail::value<ColorConfig>(b.configuration, 0x72F77B06u),
            menu_detail::value<IntegerConfig>(b.configuration, 0x72F77B07u));
        categories.push_back(&grenade_items.category);
        struct EffectMaterialBinding { std::uint32_t box, kind, primary, secondary; };
        constexpr EffectMaterialBinding material_bindings[] = {
            {0x67F8885Cu, 0x72F77401u, 0, 0x72F77402u},
            {0x8CCAF8DCu, 0x72F77403u, 0x72F77404u, 0x72F77405u},
            {0x72F77101u, 0x72F77406u, 0x72F77407u, 0x72F77408u},
        };
        for (const auto& binding : material_bindings) {
            auto* box = static_cast<Checkbox*>(models.find(binding.box));
            if (!box) throw std::logic_error("Material owner missing");
            auto* kind = menu_detail::value<IntegerConfig>(b.configuration, binding.kind);
            auto* primary = binding.primary ? menu_detail::value<ColorConfig>(b.configuration, binding.primary) : nullptr;
            auto* secondary = menu_detail::value<ColorConfig>(b.configuration, binding.secondary);
            effect_materials.push_back(std::make_unique<EffectMaterialControls>(models.category(), *box, b.identities, kind, primary, secondary));
        }
        // A picker immediately following a checkbox belongs to that checkbox.
        // Material secondary colors and label-owned pickers retain their own rules.
        for (auto* category : {&player.category(), &models.category(), &other.category(),
                               &effects.category(), &teammate_player, &weapon_items.category,
                               &bomb_items.category, &other_items.category, &grenade_items.category}) {
            for (std::size_t i = 1; i < category->elements.size(); ++i) {
                auto* previous = category->elements[i - 1];
                auto* current = category->elements[i];
                if (previous->kind != 3 || current->kind != 12) continue;
                auto pair = std::make_unique<CheckboxColorPair>();
                pair->box = static_cast<Checkbox*>(previous);
                pair->picker = static_cast<ColorPicker*>(current);
                pair->box->callbacks.push_back({pair.get(), [](void* context, Widget&) {
                    static_cast<CheckboxColorPair*>(context)->sync();
                }});
                color_pairs.push_back(std::move(pair));
            }
        }
        categories.insert(categories.begin(), &selector_category);
        categories.push_back(&local_preview);
        categories.push_back(&teammate_player);
        categories.push_back(&enemy_other);
        select_group(0);
    }
    void layout_categories() override {
        auto place = [](Category& c, int col, int row, int height, int width = 12) {
            c.column = static_cast<std::int8_t>(col); c.column_span = static_cast<std::int8_t>(width);
            c.row = static_cast<std::int8_t>(row); c.row_span = static_cast<std::int8_t>(height);
            c.movable = c.resizable = false;
        };
        selector_category.column = 0; selector_category.column_span = 24;
        selector_category.row = 0; selector_category.row_span = -1;
        if (selector.selected == 4) {
            place(models.category(), 0, 0, 9);
            place(effects.category(), 0, 9, 15);
            place(other.category(), 12, 0, 24);
        } else if (selector.selected == 3) {
            place(weapon_items.category, 0, 0, 13);
            place(grenade_items.category, 0, 13, 11);
            place(bomb_items.category, 12, 0, 12);
            place(other_items.category, 12, 12, 12);
        } else {
            place(models.category(), 12, 0, selector.selected == 0 ? 16 : 24);
            place(player.category(), 0, 0, 24);
        }
        place(enemy_other, 12, 16, 8);
        place(local_preview, 0, 0, 24);
        place(teammate_player, 0, 0, 24);
        Tab::layout_categories();
    }
    void select_group(unsigned group) {
        focus_widget(nullptr);
        selector.selected = group < 5 ? group : 0;
        const bool world = selector.selected == 4;
        const bool weapon = selector.selected == 3;
        const bool local = selector.selected == 2;
        selector_category.default_fixed_height = 55;
        selector_category.fixed_height = round_layout_coordinate(55 * selector.current_scale);
        models.select_visual_group(selector.selected >= 3 ? 3 : selector.selected);
        // Restore base visibility first, then run dependency callbacks. Doing
        // this in one pass re-showed children after their parent hid them.
        for (const auto& binding : other.controls()) binding.widget->set_visible(true);
        for (const auto& binding : other.controls()) {
            binding.widget->config_loaded();
            if (binding.widget->kind != 9) binding.widget->value_changed();
        }
        // Keep legacy settings in config collection, but never show their rows.
        for (auto hash : {0xF2937E07u, 0x2ADA481Bu, 0x559F78DCu, 0xA6B878A8u}) {
            auto* control = other.find(hash);
            if (!control) throw std::logic_error("Legacy world item control is missing");
            control->set_visible(false);
        }
        constexpr std::uint32_t hidden[] = {0x461D3721, 0x623BD4F2, 0x3359E29C, 0xFBD4768D,
            0x171EED00, 0xA8321370, 0x4CBB0E86, 0xB589F662, 0x2E5DD918, 0x2A0B0DF3,
            0xD35F8540, 0x3685FCE3, 0x264E3E21};
        for (const auto& binding : effects.controls()) {
            if (binding.config_hash == 0x2A0B0DF3) continue; // displayed in World
            bool visible = std::find(std::begin(hidden), std::end(hidden), binding.config_hash) == std::end(hidden);
            if (binding.config_hash == 0x4C044F71) {
                const auto* box = static_cast<Checkbox*>(effects.find(0xD54A1CBD));
                visible = visible && box->value && *box->value;
            } else if (binding.config_hash == 0x921CAA0A) {
                const auto* box = static_cast<Checkbox*>(effects.find(0xC82CBD3B));
                visible = visible && box->value && *box->value;
            }
            binding.widget->set_visible(visible);
        }
        night_mode->config_loaded();
        night_mode->set_visible(world);
        auto* night_color = effects.find(0x2A0B0DF3);
        night_color->set_visible(world && night_mode->state);
        for (auto& control : world_preview_controls)
            control->set_visible(world && (control.get() != weather_choice || world_preview_values[2]));
        removals->sync();
        for (auto& material : effect_materials) material->sync();
        for (auto& pair : color_pairs) pair->sync();
        player.category().set_visible(selector.selected == 0);
        enemy_other.set_visible(selector.selected == 0);
        teammate_player.set_visible(selector.selected == 1);
        local_preview.set_visible(local);
        models.category().set_visible(!weapon);
        other.category().name = u"Other ESP";
        other.category().set_visible(world);
        weapon_items.category.set_visible(weapon);
        bomb_items.category.set_visible(weapon);
        other_items.category.set_visible(weapon);
        grenade_items.category.set_visible(weapon);
        effects.category().name = u"Effects";
        effects.category().set_visible(world);
        layout_categories();
        reflow_categories();
        if (menu_input) resize(menu_input->slider_metrics);
    }
    bool keyboard(const InputMessage& message) override {
        for (auto* category : categories)
            if (category->visible && category->keyboard(message)) return true;
        return false;
    }
    void config_loaded() override {
        Tab::config_loaded();
        select_group(selector.selected);
    }
};
// Three non-config navigation buttons, matching the VISUALS selector.
struct MiscGroupSelector final : Widget {
    unsigned selected = 0;
    std::uint32_t icon_atlas = UINT32_MAX;
    bool held = false;
    float current_scale = 1.0f;
    void* callback_context = nullptr;
    void (*changed)(void*, unsigned) = nullptr;
    MiscGroupSelector(Category& owner, WidgetIdentities& ids)
        : Widget(&owner, u"", 14, true, ids) {
        geometry.horizontal_offset = 0;
        geometry.bounds = {0, 0, 100, 25};
        geometry.default_size = {100, 25};
        script_skip = true;
    }
    void resize(const SliderMetrics&) override {
        geometry.bounds.width = std::max(4, parent->geometry.bounds.width -
                                              round_layout_coordinate(40.0f * current_scale));
    }
    void dpi_changed(float factor, const SliderMetrics& metrics) override {
        current_scale = factor;
        geometry.bounds.height = round_layout_coordinate(25.0f * factor);
        resize(metrics);
    }
    void reset_input() override { held = false; Widget::reset_input(); }
    bool mouse(const InputMessage& message, Point cursor) override {
        if (message.message == 0x201 && hit_test(cursor)) { held = true; return true; }
        if (message.message == 0x202 && held) {
            held = false;
            if (hit_test(cursor) && changed) {
                const auto x = cursor.x - geometry.bounds.x;
                const auto width = std::max(1, geometry.bounds.width);
                selected = std::min(2u, unsigned((std::int64_t(x) * 3) / width));
                changed(callback_context, selected);
            }
            return true;
        }
        return false;
    }
    void draw(RenderQueue& q, Point origin, std::uint32_t) const override {
        draw_category_icons(q, origin, geometry.bounds, current_scale, icon_atlas, 3, 5, selected);
    }
};
// Menu-only controls. They deliberately do not alter game state or configs.
struct ViewGearRow final : Widget {
    unsigned index;
    bool held = false;
    float scale = 1.f;
    void* callback_context = nullptr;
    void (*toggle)(void*, unsigned) = nullptr;
    ViewGearRow(Category& owner, WidgetIdentities& ids, std::u16string_view label, unsigned i)
        : Widget(&owner, label, 14, true, ids), index(i) {
        geometry.default_size = {180, 18}; geometry.bounds = {0,0,180,18};
        geometry.horizontal_offset = 0; script_skip = true;
    }
    void resize(const SliderMetrics&) override {
        geometry.bounds.width = std::max(20, parent->geometry.bounds.width - int(40 * scale));
    }
    void dpi_changed(float s, const SliderMetrics& m) override {
        scale=s; geometry.bounds.height=round_layout_coordinate(18*s); resize(m);
    }
    void reset_input() override { held=false; Widget::reset_input(); }
    bool mouse(const InputMessage& m, Point p) override {
        const auto b=geometry.bounds;
        const bool over=hit_test(p) && p.x >= b.x+b.width-round_layout_coordinate(25*scale);
        if(m.message==0x201 && over) { held=true; return true; }
        if(m.message==0x202 && held) { held=false; if(over && toggle) toggle(callback_context,index); return true; }
        return false;
    }
    void draw(RenderQueue& q, Point origin, std::uint32_t accent) const override {
        const auto b=geometry.bounds;
        const int x=origin.x+b.x, y=origin.y+b.y;
        q.text(x,y,0xc8ffffffu,0, b.width, name);
        // Circular vector ring with eight short teeth. Uses subpixel-scaled
        // circle geometry instead of a low-resolution bitmap or font fallback.
        const int cx=x+b.width-round_layout_coordinate(10*scale);
        const int cy=y+round_layout_coordinate(7*scale);
        constexpr std::uint32_t tint=0xffa3a3a3u;
        q.circle_outline({cx,cy,tint,3.7f*scale,0,1.0f,std::max(0.8f,1.0f*scale)});
        constexpr float dirs[][2]={{1,0},{0.7071f,0.7071f},{0,1},{-0.7071f,0.7071f},
                                    {-1,0},{-0.7071f,-0.7071f},{0,-1},{0.7071f,-0.7071f}};
        for (const auto& d:dirs)
            q.line({cx+round_layout_coordinate(d[0]*3.4f*scale),
                    cy+round_layout_coordinate(d[1]*3.4f*scale),
                    cx+round_layout_coordinate(d[0]*5.3f*scale),
                    cy+round_layout_coordinate(d[1]*5.3f*scale),tint});
        (void)accent;
    }
};
// October 2023 ClientModeCSNormal::GetViewModelFOV, slot 35. The verified
// object owns 59 virtual entries; clone its table rather than patching shared
// read-only client memory. The table storage survives until this DLL unloads.
struct ViewmodelFovHook {
    inline static std::array<void*,60> table{}; // RTTI COL plus 59 entries
    inline static std::atomic<unsigned> requested{0};
    inline static engine::MemberFunction<float> original = nullptr;
    void*** receiver = nullptr;
    void** original_table = nullptr;
    static float __fastcall get_fov(void* object, void*) {
        const auto state=requested.load(std::memory_order_acquire);
        if (state & 0x100u) return float(state & 0xffu);
        return original(object);
    }
    void install() noexcept {
        auto* base=reinterpret_cast<std::byte*>(GetModuleHandleW(L"client.dll"));
        if (!base) return;
        const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew != 0x150) return;
        const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
            nt->FileHeader.TimeDateStamp != 0x65272025u || nt->OptionalHeader.SizeOfImage != 0x5509000u ||
            nt->OptionalHeader.CheckSum != 0xFA635Fu) return;
        auto* expected=reinterpret_cast<void**>(base+0xC04980);
        auto*** mode=reinterpret_cast<void***>(base+0x525E110);
        if (*mode != expected || expected[35] != base+0x278BD0 ||
            expected[-1] != base+0xD61D9C ||
            std::memcmp(base+0x278BD0, "\x55\x8b\xec\x8b\x4d\x04", 6) != 0) return;
        for (unsigned i=0;i<59;++i) {
            const auto address=reinterpret_cast<std::uintptr_t>(expected[i]);
            const auto start=reinterpret_cast<std::uintptr_t>(base);
            if (address < start+0x1000 || address >= start+0xB39409) return;
        }
        std::memcpy(table.data(), expected-1, sizeof(void*)*60);
        original=reinterpret_cast<engine::MemberFunction<float>>(expected[35]);
        table[36]=reinterpret_cast<void*>(&get_fov);
        requested.store(0,std::memory_order_release);
        if (InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(mode),
                                              table.data()+1, expected) == expected) {
            receiver=mode; original_table=expected;
        }
    }
    void update(bool enabled, int value) noexcept {
        requested.store(enabled ? 0x100u | unsigned(std::clamp(value,0,120)) : 0u,
                        std::memory_order_release);
    }
    ~ViewmodelFovHook() {
        requested.store(0,std::memory_order_release);
        if (receiver)
            InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(receiver),
                                              original_table, table.data()+1);
    }
};

// Apply real client ConVars through ICvar/ConVar, not raw memory writes.
// A missing variable is ignored; the engine remains responsible for clamping.
struct ViewmodelBobConVars {
    static constexpr std::array<const char*,6> names{
        "cl_bobamt_lat", "cl_bobamt_vert", "cl_bob_lower_amt", "cl_bobcycle",
        "cl_wpn_sway_scale", "cl_wpn_sway_interp"};
    struct Entry { void* variable=nullptr; float previous=0, applied=0; };
    std::array<Entry,6> entries{};
    void* cvar() const noexcept {
        auto module=GetModuleHandleA("vstdlib.dll");
        if (!module) return nullptr;
        using Factory=void* (__cdecl*)(const char*, int*);
        auto factory=reinterpret_cast<Factory>(GetProcAddress(module,"CreateInterface"));
        return factory ? factory("VEngineCvar007",nullptr) : nullptr;
    }
    void restore() {
        // Do not overwrite a value another component changed after our last write.
        for (auto& entry : entries) {
            if (entry.variable && std::fabs(script::cvar_float(entry.variable)-entry.applied)<0.0001f)
                engine::invoke<void>(entry.variable,15,entry.previous);
            entry={};
        }
    }
    void apply(bool enabled, const std::array<IntegerConfig,6>& values) {
        if (!enabled) { restore(); return; }
        auto* cvar_interface=cvar();
        if (!cvar_interface) return;
        for (std::size_t i=0;i<entries.size();++i) {
            auto& entry=entries[i];
            if (!entry.variable) {
                void* variable=script::find_cvar(cvar_interface,names[i]);
                if (!variable || engine::invoke<bool>(variable,1)) continue;
                const float previous=script::cvar_float(variable);
                if (!std::isfinite(previous)) continue;
                entry.variable=variable; entry.previous=previous;
            }
            const int maximum=i==2 ? 3000 : 200;
            const float desired=float(std::clamp(values[i].value,0,maximum))*0.01f;
            engine::invoke<void>(entry.variable,15,desired);
            entry.applied=script::cvar_float(entry.variable); // engine may clamp
        }
    }
    ~ViewmodelBobConVars() { restore(); }
};

// Neutralize engine offsets while the separate XYZ hook supplies its offsets.
// Lua setter writes are blocked separately while this mode is enabled.
struct ViewmodelOffsetOverride {
    struct Entry { void* var = nullptr; float previous = 0, applied = 0; };
    std::array<Entry,3> entries{};
    void apply(bool enabled) {
        if (!enabled) { restore(); return; }
        auto* vars=ViewmodelBobConVars{}.cvar();
        if (!vars) return;
        constexpr const char* names[]{"viewmodel_offset_x","viewmodel_offset_y","viewmodel_offset_z"};
        for (int i=0;i<3;++i) {
            auto& e=entries[i];
            if (!e.var) {
                auto* v=script::find_cvar(vars,names[i]);
                if (!v || engine::invoke<bool>(v,1)) continue;
                const float value=script::cvar_float(v);
                if (!std::isfinite(value)) continue;
                e.var=v; e.previous=value;
            }
            if (std::fabs(script::cvar_float(e.var))>0.0001f) engine::invoke<void>(e.var,15,0.f);
            e.applied=script::cvar_float(e.var);
        }
    }
    void restore() {
        for (auto& e: entries) {
            if (e.var && std::fabs(script::cvar_float(e.var)-e.applied)<0.0001f)
                engine::invoke<void>(e.var,15,e.previous);
            e={};
        }
    }
    ~ViewmodelOffsetOverride() { restore(); }
};

struct ViewPopup {
    Category category;
    std::vector<std::unique_ptr<Widget>> owned;
    std::array<std::uint8_t, 6> checks{};
    std::array<std::int32_t, 16> values{};
    struct Dependency { Checkbox* box; std::vector<Widget*> controls; };
    std::vector<Dependency> dependencies;
    ViewPopup(Tab& tab, WidgetIdentities& ids) : category(&tab,u"",{0,12,0,24},20,false,ids) {
        category.show_title=false; category.movable=category.resizable=false;
    }
    Checkbox& add_check(WidgetIdentities& ids, std::u16string_view name, unsigned i) {
        auto p=std::make_unique<Checkbox>(&category,name,&checks.at(i),ids); auto& ref=*p;
        ref.script_skip=true; category.elements.push_back(p.get()); owned.push_back(std::move(p)); return ref;
    }
    Slider& add_slider(WidgetIdentities& ids, std::u16string_view name, unsigned i,
                       int lo,int hi,int initial, std::uint32_t suffix=0, float multiplier=1.f) {
        values.at(i)=initial;
        auto p=std::make_unique<Slider>(&category,name,lo,hi,&values.at(i),true,suffix,multiplier,ids);
        auto& ref=*p; ref.script_skip=true; category.elements.push_back(p.get()); owned.push_back(std::move(p)); return ref;
    }
    void depend(Checkbox& box, std::initializer_list<Widget*> controls) {
        dependencies.push_back({&box,controls});
        box.callbacks.push_back({this,[](void* ctx,Widget&) { static_cast<ViewPopup*>(ctx)->sync(); }});
    }
    void sync() {
        for(auto& dep:dependencies) for(auto* w:dep.controls) w->set_visible(*dep.box->value != 0);
        category.reflow();
    }
};

struct RootMiscTab final : Tab {
    RootMenuBindings& bindings;
    Category selector_category;
    MiscGroupSelector selector;
    MiscellaneousMenu miscellaneous;
    MovementMenu movement;
    SettingsMenu settings;
    Category advanced_settings, menu_other, matchmaking, view;
    ViewPopup vm_popup, fov_popup, third_popup;
    std::array<std::unique_ptr<ViewGearRow>,3> gear;
    int open_popup = -1;
    HotkeyWidget* thirdperson_key = nullptr;
    BooleanConfig vm_fov_enabled, vm_offsets_enabled, vm_rotation_enabled, vm_bob_enabled, vm_lua_override;
    ViewmodelOffsetOverride vm_offset_override;
    std::array<IntegerConfig,6> vm_bob_values;
    ViewmodelBobConVars vm_bob_cvars;
    std::array<IntegerConfig,7> vm_values;
    IntegerConfig third_distance;
    BooleanConfig console_filter_enabled;
    std::unique_ptr<misc::ConsoleFilter> console_filter;
    std::unique_ptr<Checkbox> console_filter_control;
    ViewmodelFovHook vm_fov_hook;
    RootMiscTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"MISC", next, b.identities),
          bindings(b), selector_category(this, u"Category", {0, 24, 0, -1}, 1, false, b.identities),
          selector(selector_category, b.identities),
          miscellaneous(*this, b.configuration, b.identities, b.miscellaneous),
          movement(*this, b.configuration, b.identities),
          settings(*this, b.configuration, b.identities, b.settings_values, b.settings_runtime),
          advanced_settings(this, u"Other settings", {12, 12, 9, 15}, 20, false, b.identities),
          menu_other(this, u"Menu other", {12, 12, 0, 9}, 3, false, b.identities),
          matchmaking(this, u"Matchmaking", {12, 12, 0, 24}, 4, false, b.identities),
          view(this, u"View", {0, 12, 0, 10}, 6, false, b.identities),
          vm_popup(*this,b.identities), fov_popup(*this,b.identities), third_popup(*this,b.identities) {
        selector_category.default_fixed_height = selector_category.fixed_height = 55;
        selector_category.movable = selector_category.resizable = false;
        selector_category.elements.push_back(&selector);
        // Move existing controls, not their settings or callbacks. Retain named
        // script references as aliases in their original categories.
        auto move_with_alias = [&](Category& source, Category& destination, Widget* control) {
            const auto label = control->script_name.empty() ? control->name : control->script_name;
            const auto kind = control->kind;
            std::erase(source.elements, control);
            if (!label.empty() && (kind == 3 || kind == 4 || kind == 5 || kind == 6 ||
                                   kind == 9 || kind == 12 || kind == 13))
                source.add_script_stub(label, kind, true, b.identities, control);
            control->parent = &destination;
            destination.elements.push_back(control);
        };
        auto* boundary = settings.find(0x851E6ABEu);
        const auto first = std::find(settings.category().elements.begin(), settings.category().elements.end(), boundary);
        if (!boundary || first == settings.category().elements.end())
            throw std::logic_error("Settings split boundary is missing");
        const std::vector<Widget*> technical(first, settings.category().elements.end());
        const auto lock_it = std::find_if(settings.category().elements.begin(), settings.category().elements.end(),
                                           [](const Widget* w) { return w->name == u"Lock menu layout"; });
        if (lock_it == settings.category().elements.end())
            throw std::logic_error("Lock menu layout control is missing");
        auto* lock_layout = *lock_it;
        auto* hide_obs = settings.find(0x643364E6u);
        auto* fps_warning = settings.find(0x740C32AEu);
        const auto unload_it = std::find_if(technical.begin(), technical.end(),
                                            [](const Widget* w) { return w->name == u"Unload"; });
        if (!hide_obs || !fps_warning || unload_it == technical.end())
            throw std::logic_error("Menu settings controls are missing");
        auto* unload = *unload_it;
        for (auto* control : technical)
            if (control != hide_obs && control != fps_warning && control != unload)
                move_with_alias(settings.category(), advanced_settings, control);
        for (auto* control : {lock_layout, fps_warning, hide_obs})
            move_with_alias(settings.category(), menu_other, control);
        initialize_boolean_config(b.configuration.descriptors, console_filter_enabled, 0x72F77F10u);
        console_filter = std::make_unique<misc::ConsoleFilter>(console_filter_enabled.value);
        console_filter_control = std::make_unique<Checkbox>(&miscellaneous.category(), u"Console filter",
                                                            &console_filter_enabled.value, b.identities);
        console_filter_control->callbacks.push_back({this, [](void* context, Widget&) {
            static_cast<RootMiscTab*>(context)->console_filter->update(true);
        }});
        auto& misc_elements = miscellaneous.category().elements;
        const auto console_output = std::find(misc_elements.begin(), misc_elements.end(), miscellaneous.find(0x52EADF91u));
        if (console_output == misc_elements.end()) throw std::logic_error("Console output control is missing");
        misc_elements.insert(console_output, console_filter_control.get());
        auto* rebuy = miscellaneous.find(0x6ED248E1u);
        if (!rebuy) throw std::logic_error("Rebuy fix control is missing");
        move_with_alias(miscellaneous.category(), advanced_settings, rebuy);
        const auto end = std::find_if(advanced_settings.elements.begin(), advanced_settings.elements.end(),
                                      [](const Widget* w) { return w->name == u"Fix viewmodel lag"; });
        advanced_settings.elements.insert(end, rebuy);
        advanced_settings.elements.pop_back();
        for (auto hash : {0x30E0CFE7u, 0xD351D519u, 0x141F80B7u}) {
            auto* control = miscellaneous.find(hash);
            if (!control) throw std::logic_error("Matchmaking control is missing");
            move_with_alias(miscellaneous.category(), matchmaking, control);
        }
        const auto wins_it = std::find_if(miscellaneous.category().elements.begin(),
                                          miscellaneous.category().elements.end(),
                                          [](const Widget* w) { return w->name == u"Dump MM wins"; });
        if (wins_it == miscellaneous.category().elements.end())
            throw std::logic_error("Matchmaking wins button is missing");
        move_with_alias(miscellaneous.category(), matchmaking, *wins_it);
        // Preserve the pre-existing camera script aliases and attach them to
        // the actual widgets before moving the controls into View.
        for (auto [hash, label] : {std::pair{0xFC225A4Fu, u"Override FOV"},
                                   std::pair{0xCA80F9EDu, u"Override zoom FOV"},
                                   std::pair{0x77D31850u, u"Free look"}}) {
            auto* target = miscellaneous.find(hash);
            if (!target) throw std::logic_error("View control is missing");
            for (auto* item : miscellaneous.category().elements)
                if (item->script_stub && item->script_name == label) item->script_target = target;
        }
        for (auto hash : {0xFC225A4Fu, 0xCA80F9EDu})
            move_with_alias(miscellaneous.category(), fov_popup.category, miscellaneous.find(hash));
        const char16_t* gear_names[]{u"Viewmodel",u"FOV changer",u"Thirdperson options"};
        for (unsigned n=0;n<gear.size();++n) {
            gear[n]=std::make_unique<ViewGearRow>(view,b.identities,gear_names[n],n);
            gear[n]->callback_context=this;
            gear[n]->toggle=[](void* ctx,unsigned index) {
                auto& self=*static_cast<RootMiscTab*>(ctx);
                self.open_popup=self.open_popup==int(index) ? -1 : int(index);
                self.layout_popup();
            };
            view.elements.push_back(gear[n].get());
        }
        initialize_boolean_config(b.configuration.descriptors, vm_lua_override, 0x72F77D17u);
        initialize_boolean_config(b.configuration.descriptors, vm_fov_enabled, 0x72F77D01u);
        initialize_boolean_config(b.configuration.descriptors, vm_offsets_enabled, 0x72F77D02u);
        initialize_boolean_config(b.configuration.descriptors, vm_rotation_enabled, 0x72F77D0Au);
        initialize_boolean_config(b.configuration.descriptors, vm_bob_enabled, 0x72F77D10u);
        constexpr std::array<int,6> bob_defaults{40,25,2100,98,100,10};
        for (unsigned i=0;i<6;++i)
            initialize_integer_config(b.configuration.descriptors, vm_bob_values[i], 0x72F77D11u+i, bob_defaults[i]);
        for (unsigned i=0;i<7;++i)
            initialize_integer_config(b.configuration.descriptors, vm_values[i], 0x72F77D03u+i, i==0 ? 68 : 0);
        vm_fov_hook.install();
        auto& lua_override=vm_popup.add_check(b.identities,u"Override Lua viewmodel",4);
        lua_override.value=&vm_lua_override.value;
        lua_override.callbacks.push_back({this,[](void* ctx,Widget&) { static_cast<RootMiscTab*>(ctx)->apply_viewmodel_cvars(); }});
        misc::viewmodel_lua_override = {&vm_lua_override.value,&vm_offsets_enabled.value,&vm_fov_enabled.value,&vm_bob_enabled.value};
        auto& vf=vm_popup.add_check(b.identities,u"Viewmodel FOV",0);
        auto& vfs=vm_popup.add_slider(b.identities,u"Viewmodel FOV",0,0,120,68,0xb0);
        auto& changer=vm_popup.add_check(b.identities,u"Viewmodel changer",1);
        auto& x=vm_popup.add_slider(b.identities,u"X",1,-100,100,0,0,0.1f);
        auto& y=vm_popup.add_slider(b.identities,u"Y",2,-100,100,0,0,0.1f);
        auto& z=vm_popup.add_slider(b.identities,u"Z",3,-100,100,0,0,0.1f);
        vf.value=&vm_fov_enabled.value; changer.value=&vm_offsets_enabled.value;
        vfs.value=&vm_values[0].value; x.value=&vm_values[1].value;
        y.value=&vm_values[2].value; z.value=&vm_values[3].value;
        for (Widget* control : {static_cast<Widget*>(&vf), static_cast<Widget*>(&changer),
                                static_cast<Widget*>(&vfs), static_cast<Widget*>(&x),
                                static_cast<Widget*>(&y), static_cast<Widget*>(&z)})
            control->callbacks.push_back({this, [](void* ctx, Widget&) {
                static_cast<RootMiscTab*>(ctx)->apply_viewmodel_cvars();
            }});
        auto& roll=vm_popup.add_check(b.identities,u"Roll",2);
        auto& r=vm_popup.add_slider(b.identities,u"Roll",4,-180,180,0,0xb0);
        auto& p=vm_popup.add_slider(b.identities,u"Pitch",5,-180,180,0,0xb0);
        auto& yaw=vm_popup.add_slider(b.identities,u"Yaw",6,-180,180,0,0xb0);
        roll.value=&vm_rotation_enabled.value;
        r.value=&vm_values[4].value; p.value=&vm_values[5].value; yaw.value=&vm_values[6].value;
        misc::viewmodel_adjustment = {&vm_offsets_enabled.value, &vm_rotation_enabled.value,
            {&vm_values[1].value, &vm_values[2].value, &vm_values[3].value},
            {&vm_values[4].value, &vm_values[5].value, &vm_values[6].value}};
        auto& mod=vm_popup.add_check(b.identities,u"Custom bob / sway",3);
        mod.value=&vm_bob_enabled.value;
        constexpr std::array<const char16_t*,6> labels{u"Sideways bob",u"Vertical bob",
            u"Weapon lowering",u"Bob cycle",u"Weapon sway",u"Sway interpolation"};
        std::array<Widget*,6> bob_controls{};
        for (unsigned i=0;i<6;++i) {
            auto& slider=vm_popup.add_slider(b.identities,labels[i],7+i,0,i==2 ? 3000 : 200,
                                             bob_defaults[i],0,0.01f);
            slider.value=&vm_bob_values[i].value;
            slider.callbacks.push_back({this,[](void* ctx,Widget&) {
                static_cast<RootMiscTab*>(ctx)->apply_viewmodel_cvars();
            }});
            bob_controls[i]=&slider;
        }
        mod.callbacks.push_back({this,[](void* ctx,Widget&) {
            static_cast<RootMiscTab*>(ctx)->apply_viewmodel_cvars();
        }});
        vm_popup.depend(vf,{&vfs}); vm_popup.depend(changer,{&x,&y,&z});
        vm_popup.depend(roll,{&r,&p,&yaw});
        vm_popup.dependencies.push_back({&mod,{bob_controls.begin(),bob_controls.end()}});
        mod.callbacks.push_back({&vm_popup,[](void* ctx,Widget&) { static_cast<ViewPopup*>(ctx)->sync(); }});
        auto& third=third_popup.add_check(b.identities,u"Thirdperson",0);
        third.value=menu_detail::value<BooleanConfig>(b.configuration, 0xD35F8540u);
        third.callbacks.push_back({this, [](void* ctx, Widget& source) {
            auto& self=*static_cast<RootMiscTab*>(ctx);
            auto& check=static_cast<Checkbox&>(source);
            self.bindings.camera.alive_changed(check.value && *check.value);
        }});
        auto key=std::make_unique<HotkeyWidget>(&third_popup.category,
            menu_detail::value<HotkeyConfig>(b.configuration, 0x3685FCE3u), true, b.identities);
        key->script_skip=true;
        key->geometry.horizontal_offset = 0;
        thirdperson_key = key.get();
        third_popup.category.elements.push_back(key.get());
        third_popup.owned.push_back(std::move(key));
        initialize_integer_config(b.configuration.descriptors, third_distance, 0x72F77D0Bu, 100);
        auto& distance=third_popup.add_slider(b.identities,u"Distance",0,0,150,100);
        distance.value=&third_distance.value;
        misc::thirdperson_distance = {third.value, &third_distance.value};
        auto& dead=third_popup.add_check(b.identities,u"Thirdperson on death",1);
        dead.value=menu_detail::value<BooleanConfig>(b.configuration, 0x264E3E21u);
        dead.callbacks.push_back({this, [](void* ctx, Widget&) {
            static_cast<RootMiscTab*>(ctx)->bindings.camera.dead_changed();
        }});
        third_popup.add_check(b.identities,u"Avoid collision",2);
        third_popup.depend(third,{thirdperson_key,&distance}); vm_popup.sync(); third_popup.sync();
        const auto free_look = std::find_if(miscellaneous.category().elements.begin(),
                                            miscellaneous.category().elements.end(),
                                            [](const Widget* w) { return !w->script_stub && w->name == u"Free look"; });
        if (free_look == miscellaneous.category().elements.end())
            throw std::logic_error("Free look label is missing");
        (*free_look)->geometry.horizontal_offset = 0;
        move_with_alias(miscellaneous.category(), view, *free_look);
        move_with_alias(miscellaneous.category(), view, miscellaneous.find(0x77D31850u));
        categories.push_back(&view);
        categories.push_back(&matchmaking);
        categories.push_back(&menu_other);
        categories.push_back(&advanced_settings);
        categories.insert(categories.begin(), &selector_category);
        selector.callback_context = this;
        selector.changed = [](void* context, unsigned group) {
            static_cast<RootMiscTab*>(context)->select_group(group);
        };
        select_group(0);
    }
    void apply_viewmodel_cvars() {
        vm_offset_override.apply(vm_lua_override.value && vm_offsets_enabled.value);
        vm_fov_hook.update(vm_fov_enabled.value != 0, vm_values[0].value);
        vm_bob_cvars.apply(vm_bob_enabled.value != 0, vm_bob_values);
    }
    ~RootMiscTab() override {
        misc::viewmodel_adjustment = {};
        misc::viewmodel_lua_override = {};
        vm_offset_override.restore();
        misc::thirdperson_distance = {};
        console_filter.reset();
        std::erase(miscellaneous.category().elements, console_filter_control.get());
        if (console_filter_enabled.previous && console_filter_enabled.next) {
            console_filter_enabled.previous->next = console_filter_enabled.next;
            console_filter_enabled.next->previous = console_filter_enabled.previous;
        }
        vm_fov_enabled.value=0;
        vm_bob_enabled.value=0;
        apply_viewmodel_cvars();
        for (auto& item : vm_bob_values)
            if (item.previous && item.next) { item.previous->next=item.next; item.next->previous=item.previous; }
        for (ConfigLink* link : {static_cast<ConfigLink*>(&vm_fov_enabled), static_cast<ConfigLink*>(&vm_offsets_enabled),
                                  static_cast<ConfigLink*>(&vm_values[0]), static_cast<ConfigLink*>(&vm_values[1]),
                                  static_cast<ConfigLink*>(&vm_values[2]), static_cast<ConfigLink*>(&vm_values[3]),
                                  static_cast<ConfigLink*>(&vm_values[4]), static_cast<ConfigLink*>(&vm_values[5]),
                                  static_cast<ConfigLink*>(&vm_values[6]), static_cast<ConfigLink*>(&vm_bob_enabled), static_cast<ConfigLink*>(&third_distance), static_cast<ConfigLink*>(&vm_rotation_enabled), static_cast<ConfigLink*>(&vm_lua_override)}) {
            if (link->previous && link->next) { link->previous->next=link->next; link->next->previous=link->previous; }
        }
    }
    void layout_categories() override {
        selector_category.column = 0; selector_category.column_span = 24;
        selector_category.row = 0; selector_category.row_span = -1;
        for (auto* category : {&miscellaneous.category(), &movement.category(), &settings.category(), &advanced_settings, &menu_other, &matchmaking, &view}) {
            category->column = 0; category->column_span = 12;
            category->row = 0; category->row_span = 24;
            category->movable = category->resizable = false;
        }
        if (selector.selected == 1) {
            view.row = 0; view.row_span = 10;
            miscellaneous.category().row = 10; miscellaneous.category().row_span = 14;
        }
        movement.category().column = 12;
        matchmaking.column = 12;
        menu_other.column = advanced_settings.column = 12;
        menu_other.row = 0; menu_other.row_span = 9;
        advanced_settings.row = 9; advanced_settings.row_span = 15;
        Tab::layout_categories();
    }
    ViewPopup& popup() { return open_popup==0 ? vm_popup : open_popup==1 ? fov_popup : third_popup; }
    void layout_popup() {
        if (open_popup<0 || !menu_input) return;
        auto& c=popup().category; const float scale=menu_input->scale;
        // Slider text is cached; refresh it from its actual backing value even
        // when a config or script changed the value without dragging the slider.
        for (auto* control : c.elements)
            if (!control->script_stub && control->kind == 5)
                static_cast<Slider*>(control)->update_value_text();
        const int width=std::min(round_layout_coordinate(260*scale), menu_geometry.size.x);
        const int maximum_height=std::max(1, menu_geometry.size.y-round_layout_coordinate(10*scale));
        c.padding=round_layout_coordinate(12*scale);
        c.geometry.bounds.width=width;
        c.geometry.bounds.height=maximum_height;
        c.resize(menu_input->slider_metrics);
        c.reflow();
        int content_bottom=c.padding;
        for (const auto* control : c.elements)
            if (control->visible)
                content_bottom=std::max(content_bottom, control->geometry.bounds.y + control->geometry.bounds.height);
        const int height=std::min(maximum_height, content_bottom+c.padding);
        const auto& row=gear[open_popup]->geometry.bounds; const auto& parent=view.geometry.bounds;
        c.geometry.bounds={std::clamp(parent.x+row.x+row.width+round_layout_coordinate(5*scale),0,std::max(0,menu_geometry.size.x-width)),
                           std::clamp(parent.y+row.y,0,std::max(0,menu_geometry.size.y-height)),width,height};
        c.reflow();
    }
    void dpi_changed(float scale, const SliderMetrics& m) override {
        Tab::dpi_changed(scale,m);
        for(auto* p:{&vm_popup,&fov_popup,&third_popup}) p->category.dpi_changed(scale,m);
        layout_popup();
    }
    bool mouse(const InputMessage& message, Point cursor) override {
        if(navigation && navigation->active_tab==identity && selector.selected==1 && open_popup>=0) {
            auto& c=popup().category;
            if (open_popup == 2 && thirdperson_key && thirdperson_key->capturing &&
                (message.message == 0x201 || message.message == 0x204))
                return thirdperson_key->keyboard(message);
            if(c.mouse(message,cursor)) {
                // Popup categories are intentionally outside the tab's category
                // grid, so they have no FocusPath. Focus the tab itself to route
                // subsequent key messages to RootMiscTab::keyboard.
                focus_widget(this);
                return true;
            }
            if(message.message==0x201 && !c.hit_test(cursor)) {
                const auto& b=gear[open_popup]->geometry.bounds;
                const auto& v=view.geometry.bounds;
                const Point local{cursor.x-v.x,cursor.y-v.y};
                const bool same_gear=gear[open_popup]->hit_test(local) &&
                    local.x >= b.x+b.width-round_layout_coordinate(25*menu_input->scale);
                if(!same_gear) { c.reset_input(); open_popup=-1; }
            }
        }
        return Tab::mouse(message,cursor);
    }
    bool keyboard(const InputMessage& message) override {
        if (navigation && navigation->active_tab == identity && selector.selected == 1 && open_popup >= 0) {
            if (popup().category.keyboard(message)) return true;
            if (message.message==0x100 && message.parameter==0x1b) {
                popup().category.reset_input(); open_popup=-1; return true;
            }
        }
        return Tab::keyboard(message);
    }
    void draw(RenderQueue& queue, Point origin, std::uint32_t accent) const override {
        Tab::draw(queue,origin,accent);
        if(navigation && navigation->active_tab==identity && selector.selected==1 && open_popup>=0) {
            auto& self=*const_cast<RootMiscTab*>(this); self.layout_popup();
            const bool old=queue.is_bounds_reset(); const auto bounds=old ? queue.get_bounds() : std::array<std::int32_t,4>{};
            const auto depth=queue.get_depth(); queue.reset_bounds(false); queue.set_depth(0.15f);
            self.popup().category.draw(queue,origin,accent);
            if(old) queue.set_bounds(bounds); else queue.reset_bounds(false);
            queue.set_depth(depth);
        }
    }
    void select_group(unsigned group) {
        open_popup=-1;
        focus_widget(nullptr);
        selector.selected = group < 3 ? group : 0;
        // The Miscellaneous controls stay in their original category for script
        // lookup and config ownership. The existing construction order has the
        // main tools before Clan tag spammer and the remaining tools after it.
        bool general = false;
        auto* boundary = miscellaneous.find(0x9F6C4676u);
        if (!boundary) throw std::logic_error("Misc section boundary is missing");
        for (auto* control : miscellaneous.category().elements) {
            if (control == boundary) general = true;
            // Lua owns visibility of its dynamically appended widgets.
            const auto built_in = control == console_filter_control.get() || std::any_of(miscellaneous.controls().begin(), miscellaneous.controls().end(),
                [control](const BoundControl& binding) { return binding.widget == control; });
            if (built_in) {
                const bool moved_log = control == miscellaneous.find(0x5086BCF5u) ||
                                       control == miscellaneous.find(0x0CE14F5Au);
                control->set_visible(!moved_log && selector.selected < 2 && general == (selector.selected == 1));
            }
        }
        // Reapply built-in dependencies, without changing Lua widget visibility.
        for (const auto& binding : miscellaneous.controls()) {
            auto* control = binding.widget;
            if (control->parent == &miscellaneous.category() && control->visible && control->kind == 3)
                static_cast<Checkbox*>(control)->config_loaded();
        }
        miscellaneous.category().scroll.position = 0;
        miscellaneous.category().set_visible(selector.selected < 2);
        movement.category().set_visible(selector.selected == 0);
        matchmaking.set_visible(selector.selected == 1);
        view.set_visible(selector.selected == 1);
        settings.category().set_visible(selector.selected == 2);
        advanced_settings.set_visible(selector.selected == 2);
        menu_other.set_visible(selector.selected == 2);
        selector_category.default_fixed_height = 55;
        selector_category.fixed_height = round_layout_coordinate(55 * selector.current_scale);
        layout_categories();
        reflow_categories();
        if (menu_input) resize(menu_input->slider_metrics);
    }
    void config_loaded() override {
        Tab::config_loaded();
        vm_popup.category.config_loaded();
        fov_popup.category.config_loaded();
        vm_popup.sync();
        third_popup.category.config_loaded();
        third_popup.sync();
        apply_viewmodel_cvars();
        select_group(selector.selected);
    }
    void activate() override { // 433F4A39
        auto* slider = settings.max_usercmd_ticks_slider();
        if (!slider || !slider->visible ||
            bindings.settings_values.maximum_usercmd_ticks ==
                bindings.globals.previous_max_usercmd_ticks)
            return;
        bindings.globals.previous_max_usercmd_ticks =
            bindings.settings_values.maximum_usercmd_ticks;
        slider->value_changed();
    }
};
// Card browser owns a local, config-backed inventory; previews never equip items.
struct SkinWeaponBrowser final : Widget {
    struct Weapon { std::uint16_t id; unsigned group; const char16_t* name; };
    static constexpr Weapon weapons[]{
        {1,1,u"Desert Eagle"},{2,1,u"Dual Berettas"},{3,1,u"Five-SeveN"},{4,1,u"Glock-18"},
        {30,1,u"Tec-9"},{32,1,u"P2000"},{36,1,u"P250"},{61,1,u"USP-S"},{63,1,u"CZ75-Auto"},{64,1,u"R8 Revolver"},
        {17,2,u"MAC-10"},{19,2,u"P90"},{23,2,u"MP5-SD"},{24,2,u"UMP-45"},{26,2,u"PP-Bizon"},{33,2,u"MP7"},{34,2,u"MP9"},
        {7,3,u"AK-47"},{8,3,u"AUG"},{10,3,u"FAMAS"},{13,3,u"Galil AR"},{16,3,u"M4A4"},{39,3,u"SG 553"},{60,3,u"M4A1-S"},
        {9,4,u"AWP"},{11,4,u"G3SG1"},{38,4,u"SCAR-20"},{40,4,u"SSG 08"},
        {25,5,u"XM1014"},{27,5,u"MAG-7"},{29,5,u"Sawed-Off"},{35,5,u"Nova"},
        {14,6,u"M249"},{28,6,u"Negev"},
        {500,7,u"Bayonet"},{503,7,u"Classic Knife"},{505,7,u"Flip Knife"},{506,7,u"Gut Knife"},
        {507,7,u"Karambit"},{508,7,u"M9 Bayonet"},{509,7,u"Huntsman Knife"},{512,7,u"Falchion Knife"},
        {514,7,u"Bowie Knife"},{515,7,u"Butterfly Knife"},{516,7,u"Shadow Daggers"},
        {517,7,u"Paracord Knife"},{518,7,u"Survival Knife"},{519,7,u"Ursus Knife"},{520,7,u"Navaja Knife"},
        {521,7,u"Nomad Knife"},{522,7,u"Stiletto Knife"},{523,7,u"Talon Knife"},{525,7,u"Skeleton Knife"}
    };
    SkinsMenu& menu;
    skins::NativeCatalog& catalog;
    IconCache& icons;
    ConfigValue<skins::BrowserInventory> inventory;
    ConfigValue<skins::BrowserDecals> decals;
    ConfigValue<skins::BrowserCounters> counters;
    ConfigValue<skins::BrowserTeamAttributeList> team_attributes;
    std::array<std::uint32_t,5> draft_decals{};
    int draft_counter = 0;
    int decal_slot = -1;
    int decal_scroll = 0;
    IntegerConfig inventory_migration;
    skins::TeamWeaponConfig team_loadout;
    ConfigRegistries& config;
    skins::BrowserItem draft{};
    unsigned group = 1;
    int selected_side = 2;
    std::uint8_t both_teams = 0;
    std::uint16_t weapon = 0;
    int scroll = 0;
    float scale = 1.f;
    bool held = false;
    void* change_context = nullptr;
    void (*on_selection_changed)(void*) = nullptr;
    void changed() { if (on_selection_changed) on_selection_changed(change_context); }
    SkinWeaponBrowser(Category& category, WidgetIdentities& ids, SkinsMenu& owner,
                      skins::NativeCatalog& data, IconCache& cache, ConfigRegistries& config)
        : Widget(&category, u"", 14, true, ids), menu(owner), catalog(data), icons(cache), config(config) {
        geometry.horizontal_offset = 0; geometry.bounds = {0, 0, 100, 100}; script_skip = true;
        team_attributes.hash = skins::browser_team_attributes_hash;
        team_attributes.type = ConfigType::integer_array;
        team_attributes.serialized_size = sizeof(team_attributes.value);
        append_config_link(config.descriptors, team_attributes);
        counters.hash = skins::browser_counters_hash;
        counters.type = ConfigType::integer_array;
        counters.serialized_size = sizeof(counters.value);
        append_config_link(config.descriptors, counters);
        decals.hash = skins::browser_decals_hash;
        decals.type = ConfigType::integer_array;
        decals.serialized_size = sizeof(decals.value);
        append_config_link(config.descriptors, decals);
        inventory.hash = 0x72F78020u;
        inventory.type = ConfigType::integer_array;
        inventory.serialized_size = sizeof(inventory.value);
        append_config_link(config.descriptors, inventory);
        initialize_integer_config(config.descriptors, inventory_migration, 0x72F78021u, 0);
        team_loadout.hash = skins::team_loadout_hash;
        team_loadout.type = ConfigType::integer_array;
        team_loadout.serialized_size = sizeof(team_loadout.value);
        append_config_link(config.descriptors, team_loadout);
    }
    ~SkinWeaponBrowser() override {
        if (team_attributes.previous && team_attributes.next) { team_attributes.previous->next=team_attributes.next; team_attributes.next->previous=team_attributes.previous; }
        if (counters.previous && counters.next) { counters.previous->next=counters.next; counters.next->previous=counters.previous; }
        if (decals.previous && decals.next) {
            decals.previous->next = decals.next; decals.next->previous = decals.previous;
        }
        if (team_loadout.previous && team_loadout.next) {
            team_loadout.previous->next = team_loadout.next;
            team_loadout.next->previous = team_loadout.previous;
        }
        if (inventory_migration.previous && inventory_migration.next) {
            inventory_migration.previous->next = inventory_migration.next;
            inventory_migration.next->previous = inventory_migration.previous;
        }
        if (inventory.previous && inventory.next) {
            inventory.previous->next = inventory.next; inventory.next->previous = inventory.previous;
        }
    }
    // One-time per config: import the old active selections without overwriting
    // existing browser entries or touching the native skin settings.
    void migrate_legacy_inventory() {
        if (inventory_migration.value != 0 || !catalog.available()) return;
        auto add_missing = [&](skins::BrowserItem item) {
            skins::browser_import_missing(inventory.value, item);
        };
        auto& records = static_cast<skins::WeaponSkinsConfig&>(menu_detail::descriptor(config, 0xB6218FEC)).value;
        for (const auto& weapon : weapons) {
            if (weapon.group >= 7) continue;
            const auto& record = records[weapon.id];
            if (record.enabled && record.paintkit >= 0 && record.paintkit <= 65535)
                add_missing({weapon.id, record.paintkit, record.quality, record.seed, record.stattrak});
        }
        for (const int team : {2, 3}) {
            const bool ct = team == 3;
            const auto enabled = [&](std::uint32_t t, std::uint32_t c) { return *menu_detail::value<BooleanConfig>(config, ct ? c : t) != 0; };
            const auto number = [&](std::uint32_t t, std::uint32_t c) { return *menu_detail::value<IntegerConfig>(config, ct ? c : t); };
            if (enabled(0xD347BC87, 0xD4F2A320)) {
                const auto* model = skins::knife_model(number(0xE0BDA969, 0xB3C4B6CA));
                const auto& record = records[ct ? 42 : 59];
                if (model && record.enabled && record.paintkit >= 0 && record.paintkit <= 65535)
                    add_missing({model->definition,record.paintkit,record.quality,record.seed,record.stattrak});
            }
            if (enabled(0x3A8EF907, 0xE5249CA0)) {
                const int definition = number(0x7439E8B5, 0x5101537E), paint = number(0xE13F61E0, 0x7CFD0011);
                if (definition > 0 && definition <= 65535 && paint >= 0 && paint <= 65535)
                    add_missing({definition,paint,100,0,0});
            }
            if (enabled(0x191A5A61, 0x6CAF4832)) {
                const int index = number(0x3EB3F20B, 0x8191D9BC);
                if (index >= 0 && index < skins::browser_agent_ct_offset)
                    add_missing({skins::browser_agent_id(team,index),0,100,0,0});
            }
        }
        inventory_migration.value = 1;
    }
    int px(float n) const { return std::max(1, round_layout_coordinate(n * scale)); }
    void resize(const SliderMetrics&) override {
        geometry.bounds.width = std::max(30, parent->geometry.bounds.width - px(40));
        geometry.bounds.height = std::max(40, parent->geometry.bounds.height - px(42));
    }
    void dpi_changed(float factor, const SliderMetrics& metrics) override { scale = factor; resize(metrics); }
    void reset_input() override { held = false; Widget::reset_input(); }
    static bool weapon_allowed(int id, int team) {
        switch (id) {
            case 4: case 7: case 11: case 13: case 17: case 29: case 30: case 39: return team == 2;
            case 3: case 8: case 10: case 16: case 27: case 32: case 34: case 38: case 60: case 61: return team == 3;
            default: return true;
        }
    }
    std::vector<Weapon> group_weapons() const {
        std::vector<Weapon> result;
        for (auto w : weapons) if (w.group == group && weapon_allowed(w.id, selected_side)) result.push_back(w);
        if (group == 8) for (const auto& glove : catalog.glove_models())
            if (glove.value <= 65535) result.push_back({std::uint16_t(glove.value), 8, glove.name.c_str()});
        return result;
    }
    std::vector<std::uint16_t> paints() const {
        const auto all = catalog.paintkits(weapon);
        return {all.begin(), all.end()};
    }
    std::vector<skins::BrowserItem> owned_items() const {
        std::vector<skins::BrowserItem> result;
        for (const auto& item : inventory.value) if (item.definition > 0 && !skins::browser_is_mask(item.definition)) result.push_back(item);
        return result;
    }
    static constexpr std::u16string_view masks[]{u"Hoxton",u"Doll",u"Skull",u"Samurai",u"Clown",u"Wolf",u"Sheep",u"Gold bunny",u"Anaglyph",u"Japanese",u"Dallas",u"Pumpkin",u"Bloody sheep",u"Devil",u"Boar",u"Chains",u"Tiki",u"Bunny",u"Gold sheep",u"Zombie",u"Chicken",u"Gold skull"};
    bool is_glove(int item) const {
        for (const auto& glove : catalog.glove_models()) if (glove.value == std::uint32_t(item)) return true;
        return false;
    }
    bool no_attributes(int item) const { return skins::browser_is_agent(item) || skins::browser_is_mask(item) || is_glove(item); }
    std::vector<skins::BrowserItem> category_models() const {
        std::vector<skins::BrowserItem> result;
        if (group == 9) {
            for (const auto& agent : catalog.agent_models(selected_side))
                if (agent.value < skins::browser_agent_ct_offset)
                    result.push_back({skins::browser_agent_id(selected_side, int(agent.value)),0,100,0,0});
        }
        return result;
    }
    std::u16string item_name(int item) const {
        for (const auto& w : weapons) if (w.id == item) return w.name;
        for (const auto& glove : catalog.glove_models()) if (glove.value == std::uint32_t(item)) return glove.name;
        if (skins::browser_is_agent(item)) {
            const auto team = skins::browser_agent_team(item);
            const auto index = skins::browser_agent_index(item);
            for (const auto& agent : catalog.agent_models(team)) if (agent.value == std::uint32_t(index)) return agent.name;
        }
        if (skins::browser_is_mask(item)) return std::u16string(masks[item-skins::browser_mask_base]);
        return u"Unknown item";
    }
    std::u16string paint_name(int paint) const {
        if (!catalog.available()) return u"Unknown skin";
        return catalog.paintkit_name(std::uint32_t(paint)).value_or(u"Unknown skin");
    }
    bool owned() const { return skins::browser_find(inventory.value, draft.definition, draft.paint).has_value(); }
    void select(int item, int paint) {
        draft = {item, paint, 100, 0, 0};
        draft_counter = 0;
        draft_decals = {};
        if (skins::browser_is_agent(item))
            if (const auto found=skins::find_browser_decals(decals.value,item,paint)) draft_decals=decals.value[*found].kits;
        if (const auto found=skins::find_team_attributes(team_attributes.value,item,paint,selected_side)) {
            const auto& saved=team_attributes.value[*found];
            draft.quality=std::clamp(saved.quality,0,100); draft.seed=std::clamp(saved.seed,0,1000);
            draft.stattrak=saved.stattrak!=0; draft_counter=std::clamp(saved.counter,0,skins::browser_stattrak_max);
        } else if (const auto equipped=menu.equipped_browser_weapon(item,selected_side); equipped && equipped->paint==paint) {
            // Existing configs keep their current side's native settings.
            draft=*equipped;
            if (const auto counter=skins::find_browser_counter(counters.value,item,paint))
                draft_counter=std::clamp(counters.value[*counter].count,0,skins::browser_stattrak_max);
        }
    }
    bool supports_both_teams() const {
        return draft.definition > 0 && !skins::browser_is_agent(draft.definition) &&
               !skins::browser_is_mask(draft.definition) &&
               (draft.definition >= 500 || (weapon_allowed(draft.definition, 2) && weapon_allowed(draft.definition, 3)));
    }
    bool editing_both() const { return both_teams && supports_both_teams(); }
    void save_draft() {
        if (owned()) skins::set_team_attributes_sides(team_attributes.value, draft, selected_side, draft_counter, editing_both());
    }
    void update_equipped_draft() {
        if (!owned()) return;
        menu.update_equipped_browser_item(draft, selected_side);
        if (editing_both()) menu.update_equipped_browser_item(draft, selected_side == 2 ? 3 : 2);
    }
    bool equipped_for_selection() const {
        return menu.browser_item_equipped(draft, selected_side) &&
               (!editing_both() || menu.browser_item_equipped(draft, selected_side == 2 ? 3 : 2));
    }
    bool choose_and_equip() {
        if (skins::browser_is_agent(draft.definition) && skins::browser_agent_team(draft.definition) != selected_side) return false;
        if (draft.definition < 500 && !weapon_allowed(draft.definition, selected_side)) return false;
        if (!menu.can_equip_browser_item(draft, selected_side) ||
            (editing_both() && !menu.can_equip_browser_item(draft, selected_side == 2 ? 3 : 2))) return false;
        const bool already_owned = owned();
        auto next_inventory=inventory.value;
        auto next_attributes=team_attributes.value;
        auto next_decals=decals.value;
        if (!already_owned && !skins::browser_add(next_inventory,draft)) return false;
        if (!skins::set_team_attributes_sides(next_attributes, draft, selected_side, draft_counter, editing_both())) return false;
        if (skins::browser_is_agent(draft.definition))
            for (std::size_t i=0;i<draft_decals.size();++i)
                if (!skins::set_browser_decal(next_decals,draft.definition,draft.paint,i,draft_decals[i])) return false;
        // Publish settings before refresh so the game sees the chosen decals.
        const auto previous_inventory=inventory.value;
        const auto previous_attributes=team_attributes.value;
        const auto previous_decals=decals.value;
        inventory.value=next_inventory; team_attributes.value=next_attributes; decals.value=next_decals;
        if (!menu.equip_browser_item(draft, selected_side)) {
            inventory.value=previous_inventory; team_attributes.value=previous_attributes; decals.value=previous_decals;
            return false;
        }
        if (editing_both() && !menu.equip_browser_item(draft, selected_side == 2 ? 3 : 2))
            return false;
        return true;
    }
    void select_side(int side) {
        if (side == selected_side) return;
        selected_side = side; weapon = 0; scroll = 0; decal_slot = -1; draft = {};
        changed();
    }
    int decal_count() const {
        return skins::browser_is_agent(draft.definition) ? 3 : 0;
    }
    std::vector<std::uint32_t> decal_options() const {
        std::vector<std::uint32_t> result;
        for (const auto& [id, kit] : catalog.image_catalog().decals) {
            if (!kit.patch) continue;
            result.push_back(id);
        }
        return result;
    }
    std::uint32_t decal_for(int slot) const {
        return slot >= 0 && slot < 5 ? draft_decals[std::size_t(slot)] : 0;
    }
    void draw_decal(RenderQueue& q, int x, int y, int width, int height, std::uint32_t id, bool& budget) const {
        const auto& choices = catalog.image_catalog().decals;
        const auto it = choices.find(id);
        if (it == choices.end()) return;
        const auto& d = it->second;
        const std::string path = std::string("resource/flash/econ/patches/") + d.material + ".png";
        CachedIcon image;
        if (!icons.load_skin_image(path, budget, image) || image.width <= 0 || image.height <= 0) return;
        const auto factor = std::min(float(std::max(1,width))/float(image.width), float(std::max(1,height))/float(image.height));
        const int w=int(image.width*factor), h=int(image.height*factor);
        q.texture({x+(width-w)/2,y+(height-h)/2,std::uint32_t(image.texture),0xffffffff,0,0,image.width,image.height,0,factor});
    }
    int row_height() const { return px(106); }
    int header_height() const { return weapon ? px(72) : px(52); }
    int count() const { return group == 0 ? int(owned_items().size()) : group >= 9 ? int(category_models().size()) : weapon ? int(paints().size()) : int(group_weapons().size()); }
    int max_scroll() const {
        return std::max(0, ((count() + 2) / 3) * row_height() - std::max(0, geometry.bounds.height - header_height()));
    }
    bool mouse(const InputMessage& m, Point p) override {
        if (m.message == 0x20a && hit_test(p) && decal_slot >= 0) {
            const auto wheel = static_cast<std::int16_t>(m.parameter >> 16);
            const int rows = (int(decal_options().size()) + 3) / 3;
            const int maximum = std::max(0, rows * row_height() - std::max(0, geometry.bounds.height - px(30)));
            decal_scroll = std::clamp(decal_scroll + (wheel > 0 ? -row_height() : row_height()), 0, maximum);
            return true;
        }
        if (m.message == 0x20a && hit_test(p)) {
            const auto wheel = static_cast<std::int16_t>(m.parameter >> 16);
            scroll = std::clamp(scroll + (wheel > 0 ? -row_height() : row_height()), 0, max_scroll()); return true;
        }
        if (m.message == 0x201 && hit_test(p)) { held = true; return true; }
        if (m.message != 0x202 || !held) return false;
        held = false;
        if (!hit_test(p)) return true;
        const auto x = p.x - geometry.bounds.x, y = p.y - geometry.bounds.y;
        if (decal_slot >= 0) {
            if (y < px(26)) { decal_slot = -1; return true; }
            const int index = ((y - px(30) + decal_scroll) / row_height()) * 3 +
                              std::min(2, x * 3 / std::max(1, geometry.bounds.width));
            const auto options = decal_options();
            if (y >= px(30) && index >= 0 && std::size_t(index) <= options.size()) {
                const auto kit=index == 0 ? 0 : options[std::size_t(index - 1)];
                draft_decals[std::size_t(decal_slot)]=kit;
                if (owned() && skins::set_browser_decal(decals.value, draft.definition, draft.paint, std::size_t(decal_slot),kit) &&
                    (menu.browser_item_equipped(draft,2) || menu.browser_item_equipped(draft,3)))
                    menu.refresh_browser_decals();
                decal_slot = -1;
            }
            return true;
        }
        if (y < px(46)) {
            const auto col = std::min(4, x * 5 / std::max(1, geometry.bounds.width));
            const auto row = y / px(23);
            const auto next = row * 5 + col;
            if (row < 2 && next < 10) { group = unsigned(next); weapon = 0; scroll = 0; changed(); }
            return true;
        }
        if (weapon && y < header_height()) { weapon = 0; scroll = 0; return true; }
        if (y < header_height()) return true;
        const auto index = ((y - header_height() + scroll) / row_height()) * 3 +
                           std::min(2, x * 3 / std::max(1, geometry.bounds.width));
        if (group == 0) {
            const auto options = owned_items();
            if (index >= 0 && std::size_t(index) < options.size()) { select(options[index].definition,options[index].paint); changed(); }
        } else if (group >= 9) {
            const auto options = category_models();
            if (index >= 0 && std::size_t(index) < options.size()) { select(options[index].definition, 0); changed(); }
        } else if (weapon) {
            const auto options = paints();
            if (index >= 0 && std::size_t(index) < options.size()) { select(weapon, options[index]); changed(); }
        } else {
            const auto options = group_weapons();
            if (index >= 0 && std::size_t(index) < options.size()) { weapon = options[index].id; scroll = 0; }
        }
        return true;
    }
    void draw_image(RenderQueue& q, int x, int y, int width, int height, int item, int paint,
                    bool& budget) const {
        if (skins::browser_is_agent(item)) {
            const auto team = skins::browser_agent_team(item);
            const auto index = skins::browser_agent_index(item);
            const auto paths = catalog.agent_paths(team);
            if (index < 0 || std::size_t(index) >= paths.size()) return;
            const auto& model = paths[std::size_t(index)];
            const auto slash = model.find_last_of('/'), dot = model.find_last_of('.');
            if (slash == std::string::npos || dot == std::string::npos || dot <= slash + 1) return;
            const auto stem = model.substr(slash + 1, dot - slash - 1);
            if (!skins::valid_image_name(stem)) return;
            CachedIcon image;
            const auto& image_paths = catalog.image_catalog().model_images;
            auto mapped = image_paths.find(model);
            bool loaded = mapped != image_paths.end() && icons.load_skin_image(mapped->second, budget, image);
            if (!loaded) loaded = icons.load_skin_image("resource/flash/econ/characters/customplayer_" + stem + ".png", budget, image);
            if (!loaded) loaded = icons.load_skin_image("resource/flash/econ/characters/" + stem + ".png", budget, image);
            if (loaded && image.width > 0 && image.height > 0) {
                const auto s = std::min(float(std::max(1,width))/float(image.width), float(std::max(1,height))/float(image.height));
                const int w=int(image.width*s), h=int(image.height*s);
                q.texture({x+(width-w)/2,y+(height-h)/2,std::uint32_t(image.texture),0xffffffff,0,0,image.width,image.height,0,s});
            }
            return;
        }
        const auto& paths = catalog.image_catalog();
        auto item_name = paths.items.find(std::uint32_t(item));
        if (item_name == paths.items.end()) return;
        CachedIcon image;
        bool loaded = false;
        // The game has painted glove PNGs but often no base image for the
        // model. Use an actual finish from this glove as its category image.
        if (paint < 0 && is_glove(item)) {
            unsigned tried = 0;
            for (const auto kit : catalog.paintkits(std::uint16_t(item))) {
                auto name = paths.paints.find(kit);
                if (name == paths.paints.end()) continue;
                if (icons.load_skin_image(skins::finish_image_path(item_name->second, name->second), budget, image)) {
                    loaded = true; break;
                }
                if (++tried == 4) break;
            }
        }
        if (paint >= 0) {
            auto name = paths.paints.find(std::uint32_t(paint));
            if (name != paths.paints.end()) {
                for (const auto* suffix : {"_light_large.png", "_light.png", "_medium.png", "_large.png"}) {
                    auto path = skins::finish_image_path(item_name->second, name->second, suffix);
                    if (icons.load_skin_image(path, budget, image)) { loaded = true; break; }
                    if (!budget) break;
                }
            }
        }
        if (!loaded) loaded = icons.load_skin_image(skins::base_image_path(item_name->second), budget, image);
        if (!loaded || image.width <= 0 || image.height <= 0) return;
        const auto s = std::min(float(std::max(1,width))/float(image.width), float(std::max(1,height))/float(image.height));
        const int w = int(image.width*s), h = int(image.height*s);
        q.texture({x+(width-w)/2,y+(height-h)/2,std::uint32_t(image.texture),0xffffffff,
                   0,0,image.width,image.height,0,s});
    }
    void draw(RenderQueue& q, Point origin, std::uint32_t accent) const override {
        const auto b = geometry.bounds;
        const int x = origin.x + b.x, y = origin.y + b.y;
        if (decal_slot >= 0) {
            q.text(x+px(3),y+px(5),0xffdddddd,0,b.width-px(6),
                   skins::browser_is_agent(draft.definition) ? u"<  Patches (experimental)" : u"<  Stickers (experimental)");
            const auto options = decal_options();
            const auto prior = q.get_bounds();
            q.set_bounds({x,y+px(30),b.width,std::max(0,b.height-px(30))});
            bool budget = true;
            for (std::size_t i=0; i<=options.size(); ++i) {
                const int left=b.width*int(i%3)/3, right=b.width*int(i%3+1)/3;
                const int cy=y+px(30)+int(i/3)*row_height()-decal_scroll;
                if (cy+row_height() <= y+px(30) || cy >= y+b.height) continue;
                const int cw=right-left-px(4), ch=row_height()-px(5);
                q.rectangle({x+left,cy,cw,ch,0xff1c1c1c});
                q.rectangle_outline({x+left,cy,cw,ch,0xff343434},1);
                if (i) {
                    draw_decal(q,x+left+px(4),cy+px(3),cw-px(8),px(65),options[i-1],budget);
                    const auto& name=catalog.image_catalog().decals.at(options[i-1]).name;
                    q.text(x+left+px(4),cy+ch-px(17),0xffdddddd,0,cw-px(8),std::u16string(name.begin(),name.end()));
                } else q.text(x+left+px(4),cy+px(25),0xffdddddd,0,cw-px(8),u"None");
            }
            q.set_bounds(prior);
            return;
        }
        constexpr std::u16string_view labels[]{u"Inventory",u"Pistols",u"SMGs",u"Rifles",u"Snipers",u"Shotguns",u"MGs",u"Knives",u"Gloves",u"Agents"};
        for (int i=0; i<10; ++i) {
            const int left = b.width * (i%5)/5, right = b.width * (i%5+1)/5;
            const int top = y + (i/5)*px(23);
            q.rectangle({x+left, top, right-left-px(3), px(20), 0xff202020});
            q.rectangle_outline({x+left, top, right-left-px(3), px(20), 0xff090909}, 1);
            q.text(x+(left+right)/2, top+px(10), i == int(group) ? accent : 0xff999999,
                   0x10, std::max(1, right-left-px(6)), labels[i]);
        }
        if (weapon) q.text(x+px(3), y+px(48), 0xffdddddd, 0, b.width-px(6), u"<  Back to weapons");
        const auto all_weapons = group_weapons(); const auto all_paints = paints(); const auto all_owned = owned_items(); const auto all_models = category_models();
        const int amount = group == 0 ? int(all_owned.size()) : group >= 9 ? int(all_models.size()) : weapon ? int(all_paints.size()) : int(all_weapons.size());
        const auto prior = q.get_bounds();
        q.set_bounds({x,y+header_height(),b.width,std::max(0,b.height-header_height())});
        bool budget = true;
        for (int i=0;i<amount;++i) {
            const int left=b.width*(i%3)/3, right=b.width*(i%3+1)/3;
            const int cy=y+header_height()+(i/3)*row_height()-scroll;
            if (cy+row_height() <= y+header_height() || cy >= y+b.height) continue;
            const int cw=right-left-px(4), ch=row_height()-px(5);
            const int item = group==0 ? all_owned[i].definition : group>=9 ? all_models[i].definition : weapon ? weapon : all_weapons[i].id;
            const int paint = group==0 ? all_owned[i].paint : group>=9 ? 0 : weapon ? all_paints[i] : -1;
            q.rectangle({x+left,cy,cw,ch,0xff1c1c1c});
            q.rectangle_outline({x+left,cy,cw,ch,paint >= 0 && draft.definition==item && draft.paint==paint ? accent : 0xff343434},1);
            const auto equipped = paint < 0 && !is_glove(item) ? menu.equipped_browser_weapon(item, selected_side) : std::nullopt;
            draw_image(q,x+left+px(4),cy+px(3),cw-px(8),px(65),item,equipped ? equipped->paint : paint,budget);
            const bool direct = skins::browser_is_agent(item) || skins::browser_is_mask(item);
            const auto title=paint>=0 && !direct ? paint_name(paint) : item_name(item);
            q.text(x+left+px(5),cy+ch-px(28),0xffdddddd,0,std::max(0,cw-px(10)),title);
            auto subtitle = paint>=0 && !direct ? item_name(item) : std::u16string{};
            if (skins::browser_is_agent(item)) subtitle = skins::browser_agent_team(item)==3 ? u"CT side" : u"T side";
            else if (skins::browser_is_mask(item)) subtitle = u"Mask";
            if (paint<0) {
                if (equipped) subtitle = paint_name(equipped->paint);
                else { const auto n=std::to_string(catalog.paintkits(std::uint16_t(item)).size())+" skins"; subtitle.assign(n.begin(),n.end()); }
            }
            q.text(x+left+px(5),cy+ch-px(14),0xff888888,0,std::max(0,cw-px(10)),subtitle);
        }
        q.set_bounds(prior);
    }
};
// Staged edits change the menu inventory only. Equip explicitly updates the
// old native per-team knife/weapon configuration and triggers its refresh.
struct SkinItemPanel final : Widget {
    SkinWeaponBrowser& browser;
    float scale = 1.f;
    int drag = 0;
    bool held = false;
    SkinItemPanel(Category& owner, WidgetIdentities& ids, SkinWeaponBrowser& source)
        : Widget(&owner,u"",14,true,ids), browser(source) { geometry.bounds={0,0,100,245}; geometry.horizontal_offset=0; script_skip=true; }
    int px(float n) const { return std::max(1,round_layout_coordinate(n*scale)); }
    void resize_panel() {
        geometry.bounds.width = std::max(20, parent->geometry.bounds.width - px(40));
        // Leave room below the mask selector for its eight-row popup; otherwise
        // it would open outside the menu and its lower options could not be clicked.
        const int reserve = browser.group == 9 ? px(230) : px(130);
        geometry.bounds.height = std::max(px(245), parent->geometry.bounds.height - px(45) - reserve);
    }
    void resize(const SliderMetrics&) override { resize_panel(); }
    int preview_top() const { return px(29); }
    int buttons_y() const { return geometry.bounds.height - px(23); }
    int preview_height() const {
        const bool attributes = browser.draft.definition > 0 && !browser.no_attributes(browser.draft.definition);
        const int decal_space = browser.decal_count() ? 48 : 0;
        return std::max(px(50), buttons_y() - preview_top() - px((attributes ? (browser.draft.stattrak ? 134 : 101) : 8) + decal_space));
    }
    void dpi_changed(float s,const SliderMetrics& m) override { scale=s; resize(m); }
    void reset_input() override { held=false; drag=0; Widget::reset_input(); }
    void update_slider(int local_x) {
        auto& d=browser.draft;
        const int width=std::max(1,geometry.bounds.width-px(12));
        const int x=std::clamp(local_x-px(6),0,width);
        if (drag==1) d.quality=x*100/width;
        if (drag==2) d.seed=x*1000/width;
        if (drag==3) {
            browser.draft_counter=int(std::int64_t(x)*skins::browser_stattrak_max/width);

        }
        browser.save_draft();
    }
    bool mouse(const InputMessage& m,Point p) override {
        const int x=p.x-geometry.bounds.x,y=p.y-geometry.bounds.y;
        if (m.message==0x200 && drag) { update_slider(x); return true; }
        if (m.message==0x201 && hit_test(p)) {
            held=true;
            if (browser.draft.definition > 0 && !browser.no_attributes(browser.draft.definition)) {
                const int top = preview_top() + preview_height();
                if (y>=top+px(18) && y<top+px(36)) drag=1;
                else if (y>=top+px(51) && y<top+px(69)) drag=2;
                else if (browser.draft.stattrak && y>=top+px(108) && y<top+px(128)) drag=3;
            }
            if (drag) update_slider(x);
            return true;
        }
        if (m.message!=0x202 || !held) return false;
        held=false;
        if (drag) {
            update_slider(x); drag=0;
            browser.update_equipped_draft();
            return true;
        }
        if (!hit_test(p)) return true;
        if (y < px(22)) { browser.select_side(x < geometry.bounds.width/2 ? 2 : 3); return true; }
        auto& d=browser.draft;
        if (d.definition <= 0) return true;
        const int decal_count = browser.decal_count();
        if (decal_count && y >= buttons_y()-px(40) && y < buttons_y()-px(4) ) {
            browser.decal_slot = std::clamp(x * decal_count / std::max(1,geometry.bounds.width), 0, decal_count-1);
            browser.decal_scroll = 0;
            return true;
        }
        if (!browser.no_attributes(d.definition) && y>=preview_top()+preview_height()+px(75) && y<preview_top()+preview_height()+px(96)) {
            d.stattrak=!d.stattrak; browser.save_draft();
            browser.update_equipped_draft();
        }
        else if (y>=buttons_y() && y<buttons_y()+px(23)) {
            if (x < geometry.bounds.width/2) {
                if (!browser.equipped_for_selection()) browser.choose_and_equip();
            } else if (browser.owned() && browser.menu.remove_equipped_browser_item(d)) {
                skins::browser_remove(browser.inventory.value,d.definition,d.paint);
                skins::remove_browser_decals(browser.decals.value,d.definition,d.paint);
                skins::remove_team_attributes(browser.team_attributes.value,d.definition,d.paint);
                if (const auto found=skins::find_browser_counter(browser.counters.value,d.definition,d.paint)) browser.counters.value[*found]={};
            }
        }
        return true;
    }
    void draw(RenderQueue& q,Point origin,std::uint32_t accent) const override {
        const int x=origin.x+geometry.bounds.x,y=origin.y+geometry.bounds.y,w=geometry.bounds.width;
        const auto& d=browser.draft;
        for (int side : {2, 3}) {
            const int bx = x + (side == 3 ? w/2+px(2) : 0), bw = w/2-px(2);
            q.rectangle({bx,y,bw,px(22),0xff242424});
            q.rectangle_outline({bx,y,bw,px(22),side == browser.selected_side ? accent : 0xff101010},1);
            q.text(bx+bw/2,y+px(11),side == browser.selected_side ? accent : 0xff999999,0x10,bw,side == 2 ? u"T" : u"CT");
        }
        if (d.definition<=0) { q.text(x,y+preview_top(),0xff999999,0,w,u"Select a skin"); return; }
        const int preview = preview_height(), top = preview_top();
        q.rectangle({x,y+top,w,preview,0xff202020}); q.rectangle_outline({x,y+top,w,preview,0xff393939},1);
        bool budget=true; browser.draw_image(q,x+px(3),y+top+px(2),w-px(6),std::max(1,preview-px(32)),d.definition,d.paint,budget);
        const bool direct = skins::browser_is_agent(d.definition) || skins::browser_is_mask(d.definition);
        q.text(x+px(5),y+top+preview-px(27),0xffeeeeee,0,w-px(10),direct ? browser.item_name(d.definition) : browser.paint_name(d.paint));
        const bool unavailable = (skins::browser_is_agent(d.definition) && skins::browser_agent_team(d.definition) != browser.selected_side) ||
            (d.definition < 500 && !browser.weapon_allowed(d.definition, browser.selected_side));
        const std::u16string subtitle = unavailable ? (browser.selected_side == 3 ? u"Unavailable for CT" : u"Unavailable for T") :
            direct ? (skins::browser_is_agent(d.definition) ? (skins::browser_agent_team(d.definition)==3 ? u"CT side" : u"T side") : u"Mask") : browser.item_name(d.definition);
        q.text(x+px(5),y+top+preview-px(14),0xff999999,0,w-px(10),subtitle);
        const auto slider=[&](int yy,std::u16string_view label,int value,int max) {
            auto number=std::to_string(value); const std::u16string text(number.begin(),number.end());
            q.text(x+px(3),y+top+preview+yy,0xffcccccc,0,w,label);
            q.text(x+w-px(3),y+top+preview+yy,0xffcccccc,0x80,0,text);
            q.rectangle({x+px(6),y+top+preview+yy+px(16),w-px(12),px(5),0xff353535});
            q.rectangle({x+px(6),y+top+preview+yy+px(16),int(std::int64_t(w-px(12))*value/max),px(5),accent});
        };
        if (!browser.no_attributes(d.definition)) {
            slider(px(5),u"Quality",std::clamp(d.quality,0,100),100);
            slider(px(38),u"Seed",std::clamp(d.seed,0,1000),1000);
            q.rectangle({x+px(3),y+top+preview+px(77),px(9),px(9),d.stattrak ? accent : 0xff414141});
            q.text(x+px(18),y+top+preview+px(76),0xffcccccc,0,w-px(18),u"StatTrak");
            if (d.stattrak) slider(px(94),u"Kills",std::clamp(browser.draft_counter,0,skins::browser_stattrak_max),skins::browser_stattrak_max);
        }
        const int decal_count = browser.decal_count();
        if (decal_count) {
            q.text(x+px(2),y+buttons_y()-px(48),0xff999999,0,w-px(4),u"Patches");
            bool image_budget = true;
            for (int i=0;i<decal_count;++i) {
                const int left=w*i/decal_count, right=w*(i+1)/decal_count;
                q.rectangle({x+left,y+buttons_y()-px(37),right-left-px(3),px(32),0xff242424});
                q.rectangle_outline({x+left,y+buttons_y()-px(37),right-left-px(3),px(32),0xff444444},1);
                const auto id=browser.decal_for(i);
                if (id) browser.draw_decal(q,x+left+px(2),y+buttons_y()-px(35),right-left-px(7),px(28),id,image_budget);
                else q.text(x+(left+right)/2,y+buttons_y()-px(20),0xff888888,0x10,right-left-px(4),u"+");
            }
        }
        const auto button=[&](int bx,int by,int bw,std::u16string_view label,bool active, bool equipped = false) {
            q.rectangle({bx,by,bw,px(22),0xff242424}); q.rectangle_outline({bx,by,bw,px(22),equipped ? accent : 0xff101010},1);
            q.text(bx+bw/2,by+px(11),equipped ? accent : active ? 0xffdddddd : 0xff666666,0x10,std::max(1,bw-px(4)),label);
        };
        const bool have=browser.owned();
        const bool equipped = browser.equipped_for_selection();
        const int half=w/2;
        button(x,y+buttons_y(),half-px(2),equipped ? u"Equipped" : u"Equip",!equipped && !unavailable,equipped);
        button(x+half+px(2),y+buttons_y(),w-half-px(2),u"Remove",have);
    }
};
struct RootSkinsTab final : Tab {
    SkinsMenu menu;
    Category browser_category;
    SkinWeaponBrowser browser;
    Category item_category;
    SkinItemPanel item_panel;
    Checkbox mask_enabled;
    ComboBox mask_model;
    VisibilityLink mask_dependency;
    skins::SkinColours skin_colours;
    ConfigValue<skins::SkinColourSettings> colour_settings{};
    BooleanConfig both_teams_setting{};
    std::unique_ptr<Checkbox> both_teams_control;
    std::uint8_t colours_enabled = 0;
    std::array<std::uint32_t, 4> colour_values = skins::default_skin_colours;
    int colour_definition = 0, colour_paint = 0, colour_team = 0;
    std::unique_ptr<Checkbox> colours_toggle;
    std::array<std::unique_ptr<Label>, 4> colour_labels;
    std::array<std::unique_ptr<ColorPicker>, 4> colour_pickers;
    ConfigRegistries& config;
    skins::Refresh& colours_refresh;
    int mask_team = 0;
    RootSkinsTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"SKINS", next, b.identities),
          menu(*this, b.configuration, b.identities, b.skins_catalog, b.skins_refresh),
          browser_category(this,u"Inventory",{0,15,0,24},1,false,b.identities),
          browser(browser_category,b.identities,menu,b.skins_catalog,b.icons,b.configuration),
          item_category(this,u"Item",{15,9,0,24},3,false,b.identities),
          item_panel(item_category,b.identities,browser),
          mask_enabled(&item_category,u"Mask changer",menu_detail::value<BooleanConfig>(b.configuration,0xDE88B6DC),b.identities),
          mask_model(&item_category,u"",menu_detail::value<IntegerConfig>(b.configuration,0x588FC522),false,b.identities),
          config(b.configuration), colours_refresh(b.skins_refresh) {
        auto categories = menu.categories();
        // Keep the legacy categories and their widgets for configs/Lua and
        // runtime bindings, but do not display their old controls in SKINS.
        categories[0]->set_visible(false);
        categories[1]->set_visible(false);
        browser_category.elements.push_back(&browser); item_category.elements.push_back(&item_panel);
        this->categories.push_back(&browser_category); this->categories.push_back(&item_category);
        item_category.elements.push_back(&mask_enabled); item_category.elements.push_back(&mask_model);
        mask_enabled.script_skip = mask_model.script_skip = true;
        initialize_boolean_config(config.descriptors, both_teams_setting, 0x72F78036u);
        both_teams_control = std::make_unique<Checkbox>(&item_category, u"Both teams", &both_teams_setting.value, b.identities);
        both_teams_control->script_skip = true;
        both_teams_control->callbacks.push_back({this, [](void* context, Widget&) {
            auto* self = static_cast<RootSkinsTab*>(context);
            self->browser.both_teams = self->both_teams_setting.value;
            if (self->browser.editing_both()) {
                self->browser.save_draft();
                self->browser.update_equipped_draft();
                if (self->colour_paint > 0) self->save_skin_colours();
            }
        }});
        item_category.elements.push_back(both_teams_control.get());
        colour_settings.hash = 0x72F78035u;
        colour_settings.type = ConfigType::integer_array;
        colour_settings.serialized_size = sizeof(colour_settings.value);
        append_config_link(config.descriptors, colour_settings);
        constexpr const char16_t* names[]{u"Color 1", u"Color 2", u"Color 3", u"Color 4"};
        colours_toggle = std::make_unique<Checkbox>(&item_category, u"Skin colors", &colours_enabled, b.identities);
        colours_toggle->script_skip = true;
        colours_toggle->callbacks.push_back({this, [](void* context, Widget&) {
            static_cast<RootSkinsTab*>(context)->save_skin_colours();
        }});
        item_category.elements.push_back(colours_toggle.get());
        for (std::size_t i = 0; i < 4; ++i) {
            colour_labels[i] = std::make_unique<Label>(&item_category, names[i], b.identities);
            colour_pickers[i] = std::make_unique<ColorPicker>(&item_category, &colour_values[i], b.identities);
            colour_labels[i]->script_skip = colour_pickers[i]->script_skip = true;
            colour_pickers[i]->callbacks.push_back({this, [](void* context, Widget&) {
                static_cast<RootSkinsTab*>(context)->save_skin_colours();
            }});
            item_category.elements.push_back(colour_labels[i].get());
            item_category.elements.push_back(colour_pickers[i].get());
        }
        skins::bind_skin_colours_tick(this, [](void* context, bool in_game) {
            static_cast<RootSkinsTab*>(context)->sync_skin_colours(in_game);
        });
        std::vector<ComboBoxOption> options;
        for (std::uint32_t i = 0; i < std::size(SkinWeaponBrowser::masks); ++i)
            if (i != 2) options.push_back({std::u16string(SkinWeaponBrowser::masks[i]), i});
        mask_model.set_options(std::move(options));
        mask_dependency = {&mask_model, &mask_enabled.tied};
        mask_enabled.tied.next = &mask_dependency;
        browser.change_context = this;
        browser.on_selection_changed = [](void* ctx) { static_cast<RootSkinsTab*>(ctx)->sync_mask(); };
        sync_mask();
    }
    void save_skin_colours() {
        if (!skins::set_skin_colours_sides(colour_settings.value, colour_definition, colour_paint,
                                           colour_team, colours_enabled != 0, colour_values, browser.editing_both())) {
            colours_enabled = 0;
            colours_toggle->config_loaded();
        }
    }
    void load_skin_colours(bool force = false) {
        const auto& draft = browser.draft;
        if (!force && colour_definition == draft.definition && colour_paint == draft.paint && colour_team == browser.selected_side) return;
        colour_definition = draft.definition; colour_paint = draft.paint; colour_team = browser.selected_side;
        colours_enabled = 0;
        colour_values = skins::default_skin_colours;
        if (const auto index = skins::find_skin_colours(colour_settings.value, colour_definition, colour_paint, colour_team)) {
            const auto& item = colour_settings.value[*index];
            colours_enabled = item.enabled != 0;
            colour_values = item.colors;
        }
        colours_toggle->config_loaded();
        for (auto& picker : colour_pickers) picker->config_loaded();
    }
    void sync_skin_colours(bool in_game) {
        const int team = in_game ? colours_refresh.agent_team() : 0;
        const auto desired = skins::selected_skin_palettes(colour_settings.value, team, [&](const auto& setting) {
            const skins::BrowserItem item{setting.definition, setting.paint, 100, 0, 0};
            return menu.browser_item_equipped(item, team);
        });
        if (skin_colours.sync(desired) && in_game) {
            colours_refresh.invalidate_weapon_models();
            colours_refresh.schedule_full_update(colours_refresh.current_time() + 0.6f);
        }
    }
    void sync_mask() {
        const bool show = browser.group == 9;
        load_skin_colours();
        const bool show_colours = !show && browser.draft.definition > 0 && browser.draft.paint > 0 && !skins::browser_is_agent(browser.draft.definition) && !skins::browser_is_mask(browser.draft.definition);
        both_teams_control->set_visible(!show && browser.supports_both_teams());
        colours_toggle->set_visible(show_colours);
        for (std::size_t i = 0; i < 4; ++i) {
            colour_labels[i]->set_visible(show_colours);
            colour_pickers[i]->set_visible(show_colours);
        }
        mask_enabled.set_visible(show);
        if (!show) {
            mask_model.set_visible(false);
            item_panel.resize_panel();
            item_category.reflow();
            return;
        }
        const int team = browser.selected_side;
        if (mask_team != team) {
            mask_model.reset_input();
            mask_team = team;
            mask_enabled.value = menu_detail::value<BooleanConfig>(config,team == 3 ? 0xF6D4D395 : 0xDE88B6DC);
            mask_model.value = reinterpret_cast<std::uint32_t*>(menu_detail::value<IntegerConfig>(config,team == 3 ? 0x82097AD3 : 0x588FC522));
            mask_enabled.name = team == 3 ? u"Mask changer (CT)" : u"Mask changer (T)";
        }
        mask_enabled.config_loaded();
        mask_model.config_loaded();
        item_panel.resize_panel();
        item_category.reflow();
    }
    ~RootSkinsTab() override {
        skins::unbind_skin_colours_tick(this);
        skin_colours.restore();
        auto unlink = [](ConfigLink& link) {
            if (link.previous && link.next) { link.previous->next = link.next; link.next->previous = link.previous; }
        };
        unlink(colour_settings);
        unlink(both_teams_setting);
        std::erase(categories,&browser_category); std::erase(categories,&item_category);
    }
    void resize(const SliderMetrics& metrics) override {
        Tab::resize(metrics); browser.resize(metrics); browser_category.reflow(); item_category.reflow();
    }
    void draw(RenderQueue& q,Point p,std::uint32_t accent) const override {
        if (navigation && navigation->active_tab==identity) {
            const_cast<SkinWeaponBrowser&>(browser).migrate_legacy_inventory();
            browser.icons.begin_skin_image_frame();
        }
        Tab::draw(q,p,accent);
    }
    void config_loaded() override {
        Tab::config_loaded();
        menu.select_weapon(menu.selected_weapon(), menu.selected_weapon_team());
        browser.migrate_legacy_inventory();
        browser.both_teams = both_teams_setting.value;
        both_teams_control->config_loaded();
        sync_mask();
        load_skin_colours(true);
    }
    void activate() override { menu.activate(); browser.migrate_legacy_inventory(); sync_mask(); }
};
struct RootPlayersTab final : Tab {
    PlayersMenu menu;
    RootPlayersTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"PLAYERS", next, b.identities),
          menu(*this, b.identities, b.player_state, b.player_bindings) {}
    void activate() override {
        menu.activate();
    }
};
struct RootConfigTab final : Tab {
    ConfigPresetsMenu presets;
    ScriptsMenu scripts;
    RootConfigTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"CONFIG", next, b.identities),
          presets(*this, b.identities, b.presets),
          scripts(*this, b.identities, b.script_values, b.scripts.modules().manager()) {
        scripts.bind_presets(presets);
        presets.refresh();
    }
    void activate() override {
        scripts.activate();
    }
};
struct RootLuaTab final : Tab {
    std::unique_ptr<Category> first, second;
    RootLuaTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"Lua", next, b.identities) {}
    void construct_categories(WidgetIdentities& identities) {
        first =
            std::make_unique<Category>(this, u"A", GridPosition{0, 12, 0, 24}, 0, true, identities);
        categories.push_back(first.get());
        second = std::make_unique<Category>(this, u"B", GridPosition{12, 12, 0, 24}, 0, true,
                                            identities);
        categories.push_back(second.get());
    }
};
void reset_tab(void* raw) {
    static_cast<Tab*>(raw)->reset_input();
}
void activate_tab(void* raw) {
    static_cast<Tab*>(raw)->activate();
}
}

struct RootMenu::Data {
    struct TabConfigPopup : PopupMenu {
        Data& owner;
        TabConfigPopup(Data& data, WidgetIdentities& identities)
            : PopupMenu(nullptr, {u"Copy", u"Paste"}, identities), owner(data) {
            selected = [](Widget& tab, PopupMenu& popup, std::uint32_t action) {
                static_cast<TabConfigPopup&>(popup).owner.clipboard_action(static_cast<Tab&>(tab),
                                                                          action);
            };
        }
    };
    MenuWindow& window;
    RootMenuBindings bindings;
    script::UiBindings& script_ui;
    script::ClientBindings& script_client;
    std::optional<TabConfigPopup> tab_config_popup;
    MenuWindow* window_address;
    PlayersMenu* player_menu_address = nullptr;
    MainMenuAssets assets;
    std::optional<RendererDpiBridge> renderer_dpi;
    std::array<MenuTab, 9> navigation{};
    RootRageTab* rage = nullptr;
    RootAntiAimTab* anti_aim = nullptr;
    RootLegitTab* legit = nullptr;
    RootVisualsTab* visuals = nullptr;
    RootMiscTab* misc = nullptr;
    RootSkinsTab* skins = nullptr;
    RootPlayersTab* players = nullptr;
    RootConfigTab* config = nullptr;
    RootLuaTab* lua = nullptr;
    Data(MenuWindow& w, RootMenuBindings b)
        : window(w), bindings(b), script_ui(b.scripts.modules().ui_bindings()),
          script_client(b.scripts.modules().client().bindings), window_address(&w) {}
    template <class Type> Type* add(Point& next) {
        auto tab = std::make_unique<Type>(window, bindings, next);
        auto* result = tab.get();
        append_menu_tab(window, std::move(tab));
        return result;
    }
    std::vector<ConfigDescriptor*> tab_descriptors(Tab& tab) {
        auto descriptors = collect_tab_config(tab, bindings.configuration.descriptors);
        if (&tab == rage) {
            const auto enabled = bindings.rage_groups.enabled_descriptors();
            descriptors.insert(descriptors.end(), enabled.begin(), enabled.end());
            const auto groups = bindings.rage_groups.blob_descriptors();
            descriptors.insert(descriptors.end(), groups.begin(), groups.end());
        } else if (&tab == legit) {
            legit->menu.append_weapon_keys(descriptors);
        } else if (&tab == skins) {
            skins->menu.append_team_config(descriptors);
            descriptors.push_back(&skins->browser.inventory);
            descriptors.push_back(&skins->browser.inventory_migration);
            descriptors.push_back(&skins->browser.team_loadout);
            descriptors.push_back(&skins->browser.team_attributes);
            descriptors.push_back(&skins->browser.counters);
            descriptors.push_back(&skins->browser.decals);
        }
        for (const auto& record : script_ui.records)
            if (record.widget && record.configuration && owning_tab(record.widget) == &tab)
                descriptors.push_back(record.configuration);
        std::vector<ConfigDescriptor*> scope;
        scope.reserve(descriptors.size());
        for (auto* descriptor : descriptors) {
            auto& header = config_native_header(*descriptor);
            if (config_value_supported(header) && std::ranges::find(scope, &header) == scope.end())
                scope.push_back(&header);
        }
        return scope;
    }
    void copy_tab_config(Tab& tab, std::span<ConfigDescriptor*> descriptors) {
        ConfigBytes group;
        const ConfigDescriptor* active_group = nullptr;
        if (&tab == rage && rage->selected < rage->group_state.groups.size()) {
            auto& state = rage->group_state;
            if (save_category_config(window, state.registry, "rage", "aimbot", group,
                                     state.baseline_a.bytes(), state.baseline_b.bytes()) &&
                group.size() < UINT16_MAX)
                active_group = &config_native_header(*state.groups[rage->selected]);
        }
        ConfigBytes stream;
        initialize_config_stream(stream);
        for (const auto* descriptor : descriptors) {
            if (descriptor == active_group) {
                auto key = config_record_key(*descriptor);
                key.size = static_cast<std::uint16_t>(group.size());
                append_config_record(stream, key, group);
            } else {
                serialize_config_value(*descriptor, stream);
            }
        }
        write_config_clipboard(stream, bindings.clipboard, window.native_window);
    }
    void paste_tab_config(Tab& tab, std::span<ConfigDescriptor*> descriptors) {
        ConfigBytes stream;
        read_config_clipboard(stream, bindings.clipboard);
        if (!valid_config_stream(stream))
            return;
        // A header-only preset represents defaults. Other streams must
        // contain at least one setting belonging to the clicked tab.
        const auto contains_setting = [&](const ConfigDescriptor* descriptor) {
            return find_config_record(stream, config_record_key(*descriptor)).has_value();
        };
        if (stream.size() > 12 && !std::ranges::any_of(descriptors, contains_setting))
            return;
        if (&tab == rage) {
            for (const auto* group : bindings.rage_groups.blob_descriptors()) {
                const auto record = find_config_record(stream, config_record_key(*group));
                if (record && !record->value.empty() && !valid_config_stream(record->value))
                    return;
            }
        }
        ScopedTabConfigLoad loading;
        load_category_config_values(descriptors, stream, bindings.baseline_a.bytes(),
                                    bindings.baseline_b.bytes());
        if (&tab == rage) {
            const auto* global = rage->group_state.groups[0];
            reload_rage_weapon_groups_from_preset(rage->group_state, rage->selected,
                                                  !contains_setting(global));
        }
        tab.config_loaded();
    }
    void clipboard_action(Tab& tab, std::uint32_t action) {
        auto descriptors = tab_descriptors(tab);
        if (descriptors.empty())
            return;
        if (action == 0)
            copy_tab_config(tab, descriptors);
        else if (action == 1)
            paste_tab_config(tab, descriptors);
    }
    RootMenuLayoutTargets targets() const {
        const auto legit_categories = legit->menu.categories();
        return {{{&rage->aimbot.category(), &rage->other.category(), &anti_aim->angles.category(),
                  &anti_aim->other.category(), &anti_aim->fake_lag.category(), legit_categories[1],
                  legit_categories[2], legit_categories[3], &visuals->player.category(),
                  &visuals->models.category(), &visuals->other.category(),
                  &visuals->effects.category(), &misc->miscellaneous.category(),
                  &misc->movement.category(), &misc->settings.category(),
                  &config->presets.category(), &config->scripts.category()}},
                {{&players->menu.players_category(), &players->menu.adjustments_category()}}};
    }
};
RootMenu::RootMenu(MenuWindow& window, RootMenuBindings bindings)
    : data_(std::make_unique<Data>(window, bindings)) {
    auto& modules = bindings.scripts.modules();
    if (!bindings.baseline_a.same_source(bindings.presets.baseline_view()) ||
        !bindings.baseline_b.is_script_state(modules.shutdown_state()))
        throw std::invalid_argument(
            "Main menu requires the preset baseline and its script owner's live configuration");
    modules.validate_menu(window, bindings.configuration, bindings.identities,
                          bindings.player_state, bindings.input);
    modules.validate_renderer_binding(bindings.renderer, bindings.dpi);
    modules.bind_script_settings(bindings.script_values);
    if (!window.tabs.empty())
        throw std::invalid_argument("Main menu composition requires its initialized empty window");
    if (bindings.input.main_menu != &window)
        throw std::invalid_argument("Main menu composition requires the canonical input window");
    if ((bindings.input.hotkey_registry &&
         bindings.input.hotkey_registry != &bindings.configuration.hotkeys) ||
        (bindings.input.menu_hotkey &&
         bindings.input.menu_hotkey != &bindings.settings_values.menu_key))
        throw std::invalid_argument("Main menu and input must use the same registered menu hotkey");
    if (static_cast<const void*>(&bindings.settings_values.lock_layout) !=
        static_cast<const void*>(&window.event_state->window_size_locked))
        throw std::invalid_argument("Main menu layout lock must use the native window-state byte");
    if (&bindings.settings_values.dpi_scale != &bindings.dpi.selection)
        throw std::invalid_argument("Main menu DPI must use the shared settings value");
    bindings.input.bind_configuration(bindings.configuration, bindings.settings_values.menu_key);
    auto& d = *data_;
    d.renderer_dpi.emplace(bindings.dpi, bindings.renderer);
    bindings.settings_runtime.gui_dpi = &bindings.dpi;
    bindings.settings_runtime.main_menu = &window;
    bindings.settings_runtime.engine = bindings.engine;
    window.tabs.reserve(9);
    Point next{6, 20};
    d.rage = d.add<RootRageTab>(next);
    d.anti_aim = d.add<RootAntiAimTab>(next);
    bindings.settings_runtime.fakelag_limit = &d.anti_aim->fake_lag.limit_slider();
    d.legit = d.add<RootLegitTab>(next);
    d.visuals = d.add<RootVisualsTab>(next);
    d.misc = d.add<RootMiscTab>(next);
    d.skins = d.add<RootSkinsTab>(next);
    d.players = d.add<RootPlayersTab>(next);
    d.player_menu_address = &d.players->menu;
    d.config = d.add<RootConfigTab>(next);
    d.lua = d.add<RootLuaTab>(next);
    d.lua->construct_categories(bindings.identities);
    d.lua->set_visible(false);
    bindings.skins_catalog.initialize(d.skins->menu);
    d.lua->resize(window.input.slider_metrics);
    const auto targets = d.targets();
    constexpr std::array<std::size_t, 15> reset_indices{2,  3,  4,  5,  6,  7,  8, 9,
                                                        10, 11, 12, 13, 14, 15, 16};
    for (std::size_t i = 0; i < reset_indices.size(); ++i)
        bindings.settings_runtime.reset_targets.categories[i] =
            targets.categories[reset_indices[i]];
    bindings.settings_runtime.reset_targets.additional_categories = targets.players;
    for (std::size_t i = 0; i < d.navigation.size(); ++i)
        d.navigation[i] = {window.tabs[i], reset_tab, activate_tab};
    window.navigation.tabs = d.navigation;
    modules.bind_menu(window, bindings.configuration, bindings.identities, bindings.player_state,
                      bindings.input, d.players->menu);
    auto& popup = d.tab_config_popup.emplace(d, bindings.identities);
    popup.dpi_changed(window.input.scale, window.input.slider_metrics);
    window.tab_context_menu = &popup;
}
RootMenu::~RootMenu() {
    auto& d = *data_;
    if (d.tab_config_popup && d.window.tab_context_menu == &*d.tab_config_popup)
        d.window.tab_context_menu = nullptr;
    if (d.bindings.input.main_menu == d.window_address &&
        d.window.navigation.tabs.data() == d.navigation.data())
        d.window.navigation.tabs = {};
    if (d.script_ui.window == d.window_address)
        d.script_ui.window = nullptr;
    if (d.script_client.players_menu == d.player_menu_address)
        d.script_client.players_menu = nullptr;
}
Tab& RootMenu::tab(RootTab index) const {
    return *data_->window.tabs.at(static_cast<std::size_t>(index));
}
const std::uintptr_t& RootMenu::native_window() const noexcept {
    return data_->window.native_window;
}
MenuWindow& RootMenu::window() const noexcept {
    return data_->window;
}
RageWeaponMenu& RootMenu::rage_weapon_menu() const {
    return data_->rage->weapon;
}
RageWeaponGroupState& RootMenu::rage_group_state() const {
    return data_->rage->group_state;
}
std::uint32_t& RootMenu::selected_rage_group() const {
    return data_->rage->selected;
}
SkinsMenu& RootMenu::skins_menu() const {
    return data_->skins->menu;
}
LegitMenu& RootMenu::legit_menu() const {
    return data_->legit->menu;
}
PlayersMenu& RootMenu::players_menu() const {
    return data_->players->menu;
}
ConfigPresetsMenu& RootMenu::presets_menu() const {
    return data_->config->presets;
}
ConfigPresetsManager& RootMenu::preset_manager() const noexcept {
    return data_->bindings.presets;
}
ScriptsMenu& RootMenu::scripts_menu() const {
    return data_->config->scripts;
}
script::ScriptModulesOwner& RootMenu::script_modules() const noexcept {
    return data_->bindings.scripts.modules();
}
script::ScriptOwner& RootMenu::script_owner() const noexcept {
    return data_->bindings.scripts;
}
void RootMenu::initialize_renderer_resources(RendererContainer& renderer) {
    initialize_main_menu_assets(data_->window, renderer.backend(), data_->assets);
    data_->visuals->selector.icon_atlas = data_->assets.category_atlas;
    data_->misc->selector.icon_atlas = data_->assets.category_atlas;
}
std::uint32_t RootMenu::tab_atlas_texture() const noexcept {
    return data_->assets.tab_atlas;
}
RootMenuLayoutTargets RootMenu::layout_targets() const {
    return data_->targets();
}
void RootMenu::capture_layout(std::array<std::int32_t, 21>& destination) {
    auto& runtime = data_->bindings.settings_runtime;
    capture_menu_layout(data_->targets(), destination, &destination == &runtime.default_layout,
                        runtime.reset_targets.additional_defaults);
}
}
