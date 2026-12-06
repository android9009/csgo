#include "skeet/menu/root_menu.hpp"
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
#include "skeet/script/owner.hpp"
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
// Four non-config selector buttons; this is navigation, not an ESP setting.
struct VisualGroupSelector final : Widget {
    unsigned selected = 0;
    bool world_subtabs = false;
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
                const unsigned count = world_subtabs ? 6u : 4u;
                selected = std::min(count - 1, unsigned((std::int64_t(x) * count) / width));
                changed(callback_context, selected);
            }
            return true;
        }
        return false;
    }
    void draw(RenderQueue& q, Point origin, std::uint32_t accent) const override {
        constexpr std::u16string_view main_names[]{u"Enemy", u"Teammate", u"Local", u"World"};
        constexpr std::u16string_view world_names[]{u"World", u"ESP", u"Danger", u"Camera", u"Removals", u"Effects"};
        const auto* names = world_subtabs ? world_names : main_names;
        const int count = world_subtabs ? 6 : 4;
        const auto& b = geometry.bounds;
        for (unsigned i = 0; i < unsigned(count); ++i) {
            const auto left = b.width * int(i) / count;
            const auto right = b.width * int(i + 1) / count;
            const int x = origin.x + b.x + left;
            const int y = origin.y + b.y;
            q.rectangle({x, y, right - left - 2, b.height, i == selected ? 0xff303030u : 0xff202020u});
            q.rectangle_outline({x, y, right - left - 2, b.height, 0xff0c0c0cu}, 1);
            if (i == selected) q.rectangle({x + 1, y + b.height - 2, right - left - 4, 1, accent});
            q.text(x + (right - left) / 2, y + b.height / 2, 0xc8ffffffu, 0x12, 0, names[i]);
        }
    }
};
struct RootVisualsTab final : Tab {
    Category selector_category;
    VisualGroupSelector selector;
    VisualGroupSelector world_selector;
    PlayerEspMenu player;
    ColoredModelsMenu models;
    OtherEspMenu other;
    EffectsMenu effects;
    Category local_preview;
    Category teammate_player;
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
    RootVisualsTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"VISUALS", next, b.identities),
          selector_category(this, u"Select tab", {0, 24, 0, -1}, 1, false, b.identities),
          selector(selector_category, b.identities), world_selector(selector_category, b.identities),
          player(*this, b.configuration, b.identities),
          models(*this, b.configuration, b.identities), other(*this, b.configuration, b.identities),
          effects(*this, b.configuration, b.identities, b.camera),
          local_preview(this, u"Player ESP (preview only)", {12, 12, 0, 24}, 8, false, b.identities),
          teammate_player(this, u"Player ESP", {12, 12, 0, 24}, 16, false, b.identities) {
        selector_category.default_fixed_height = selector_category.fixed_height = 55;
        selector_category.movable = selector_category.resizable = false;
        selector_category.elements.push_back(&selector);
        world_selector.world_subtabs = true;
        selector_category.elements.push_back(&world_selector);
        world_selector.callback_context = this;
        world_selector.changed = [](void* owner, unsigned) {
            static_cast<RootVisualsTab*>(owner)->select_group(3);
        };
        selector.callback_context = this;
        selector.changed = [](void* owner, unsigned group) {
            static_cast<RootVisualsTab*>(owner)->select_group(group);
        };
        local_enable_control = std::make_unique<Checkbox>(&local_preview, u"Enable", &local_enable, b.identities);
        local_binding_control = std::make_unique<HotkeyWidget>(&local_preview, &local_binding, true, b.identities);
        local_enable_control->script_skip = local_binding_control->script_skip = true;
        local_preview.elements.push_back(local_enable_control.get());
        local_preview.elements.push_back(local_binding_control.get());
        constexpr std::u16string_view labels[]{u"Bounding box", u"Health bar", u"Name", u"Flags",
                                                u"Weapon text", u"Weapon icon", u"Ammo", u"Skeleton"};
        for (std::size_t i = 0; i < std::size(labels); ++i) {
            auto item = std::make_unique<Checkbox>(&local_preview, labels[i], &preview_values[i], b.identities);
            item->script_skip = true; // UI-only; never exposed as a working setting.
            local_preview.elements.push_back(item.get());
            preview_controls.push_back(std::move(item));
        }
        // Visual placeholders only: no descriptor is registered or applied to the engine.
        constexpr std::u16string_view world_labels[]{u"Night mode", u"Post processing", u"Weather"};
        for (std::size_t i = 0; i < std::size(world_labels); ++i) {
            auto item = std::make_unique<Checkbox>(&models.category(), world_labels[i],
                                                   &world_preview_values[i], b.identities);
            item->script_skip = true;
            if (i == 2) item->callbacks.push_back({this, [](void* context, Widget&) {
                auto& self = *static_cast<RootVisualsTab*>(context);
                self.weather_choice->set_visible(self.selector.selected == 3 &&
                                                 self.world_preview_values[2] != 0);
            }});
            models.category().elements.push_back(item.get());
            world_preview_controls.push_back(std::move(item));
        }
        auto choice = std::make_unique<ComboBox>(&models.category(), u"", &weather_type, false,
                                                  b.identities);
        choice->set_options({{u"Rain", 0}, {u"Snow", 1}});
        choice->script_skip = true;
        weather_choice = choice.get();
        models.category().elements.push_back(choice.get());
        world_preview_controls.push_back(std::move(choice));
        // World/environment controls first, then existing weapon and prop models.
        std::rotate(models.category().elements.begin(),
                    models.category().elements.end() - world_preview_controls.size(),
                    models.category().elements.end());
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
        categories.insert(categories.begin(), &selector_category);
        categories.push_back(&local_preview);
        categories.push_back(&teammate_player);
        select_group(0);
    }
    void layout_categories() override {
        auto place = [](Category& c, int col, int row, int height) {
            c.column = static_cast<std::int8_t>(col); c.column_span = 12;
            c.row = static_cast<std::int8_t>(row); c.row_span = static_cast<std::int8_t>(height);
            c.movable = c.resizable = false;
        };
        selector_category.column = 0; selector_category.column_span = 24;
        selector_category.row = 0; selector_category.row_span = -1;
        if (selector.selected == 3) {
            place(models.category(), 0, 0, 24);
            place(effects.category(), 12, 0, 24);
            place(other.category(), 0, 0, 24);
        } else {
            place(models.category(), 0, 0, 24); place(player.category(), 12, 0, 24);
        }
        place(local_preview, 12, 0, 24);
        place(teammate_player, 12, 0, 24);
        Tab::layout_categories();
    }
    void select_group(unsigned group) {
        focus_widget(nullptr);
        selector.selected = group < 4 ? group : 0;
        const bool world = selector.selected == 3;
        const bool local = selector.selected == 2;
        world_selector.set_visible(world);
        selector_category.default_fixed_height = world ? 90 : 55;
        selector_category.fixed_height = round_layout_coordinate(
            selector_category.default_fixed_height * selector.current_scale);
        models.select_visual_group(selector.selected);
        // Other ESP and Danger Zone share a category; restore native dependencies,
        // then restrict it to the selected section without exposing hidden controls.
        for (auto* control : other.category().elements) control->set_visible(true);
        other.category().config_loaded();
        auto danger = std::find(other.category().elements.begin(), other.category().elements.end(),
                                other.find(0x553D3C3F)); // tablet belongs with Danger Zone
        for (auto it = other.category().elements.begin(); it != other.category().elements.end(); ++it) {
            const bool in_danger = danger != other.category().elements.end() && it >= danger;
            if ((world_selector.selected == 2) != in_danger) (*it)->set_visible(false);
        }
        // Split the former catch-all Effects category into meaningful sections.
        constexpr std::uint32_t environment[] = {0x3359E29C, 0xFBD4768D, 0x9B4090D9, 0x8BED781E,
            0x2E5DD918, 0x2A0B0DF3, 0xA8321370, 0xC82CBD3B, 0xF9200DEF, 0x921CAA0A};
        constexpr std::uint32_t camera[] = {0x70BA27E0, 0x171EED00, 0xEAFCEAD9,
            0xD35F8540, 0x3685FCE3, 0x264E3E21};
        constexpr std::uint32_t removals[] = {0x461D3721, 0x623BD4F2, 0x4CBB0E86, 0xB589F662};
        constexpr std::uint32_t feedback[] = {0x3A5285A6, 0x635F47DE, 0xD54A1CBD, 0x4C044F71};
        const std::span<const std::uint32_t> effect_sections[] = {environment, {}, {}, camera, removals, feedback};
        const auto chosen = effect_sections[world_selector.selected];
        auto enabled = [&](std::uint32_t hash) {
            const auto* box = static_cast<Checkbox*>(effects.find(hash));
            return box && box->value && *box->value;
        };
        for (const auto& binding : effects.controls()) {
            bool visible = std::find(chosen.begin(), chosen.end(), binding.config_hash) != chosen.end();
            if (binding.config_hash == 0x2A0B0DF3) {
                const auto* brightness = static_cast<ComboBox*>(effects.find(0x2E5DD918));
                visible = visible && brightness && brightness->value && *brightness->value == 2;
            } else if (binding.config_hash == 0x4C044F71) visible = visible && enabled(0xD54A1CBD);
            else if (binding.config_hash == 0x921CAA0A) visible = visible && enabled(0xC82CBD3B);
            binding.widget->set_visible(visible);
        }
        for (auto& control : world_preview_controls)
            control->set_visible(world && world_selector.selected == 0 &&
                                 (control.get() != weather_choice || world_preview_values[2]));
        player.category().set_visible(selector.selected == 0);
        teammate_player.set_visible(selector.selected == 1);
        local_preview.set_visible(local);
        models.category().set_visible(!world || world_selector.selected == 0);
        other.category().name = world_selector.selected == 2 ? u"Danger Zone" : u"Other ESP";
        other.category().set_visible(world && (world_selector.selected == 1 || world_selector.selected == 2));
        constexpr std::u16string_view section_names[]{u"Environment", u"", u"", u"Camera", u"Removals", u"Effects"};
        effects.category().name = section_names[world_selector.selected];
        effects.category().set_visible(world && (world_selector.selected == 0 || world_selector.selected >= 3));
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
struct RootMiscTab final : Tab {
    RootMenuBindings& bindings;
    MiscellaneousMenu miscellaneous;
    MovementMenu movement;
    SettingsMenu settings;
    RootMiscTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"MISC", next, b.identities),
          bindings(b), miscellaneous(*this, b.configuration, b.identities, b.miscellaneous,
                                     b.upgrade_tablet, b.expose_tablet),
          movement(*this, b.configuration, b.identities),
          settings(*this, b.configuration, b.identities, b.settings_values, b.settings_runtime) {}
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
struct RootSkinsTab final : Tab {
    SkinsMenu menu;
    RootSkinsTab(MenuWindow& window, RootMenuBindings& b, Point& next)
        : Tab(window.navigation, window.input, window.geometry, u"SKINS", next, b.identities),
          menu(*this, b.configuration, b.identities, b.skins_catalog, b.skins_refresh) {}
    void activate() override {
        menu.activate();
    }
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
