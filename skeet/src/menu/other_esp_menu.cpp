#include "skeet/client_menu.hpp"
#include "config_binding.hpp"
#include <algorithm>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement other_esp_settings[] = {
    {0xD7CD1B0B, ConfigType::boolean}, {0x25B4B670, ConfigType::boolean},
    {0xEDF6C582, ConfigType::boolean}, {0x78A1B150, ConfigType::boolean},
    {0xAD37A2EB, ConfigType::boolean}, {0xF2937E07, ConfigType::boolean},
    {0xDC4C1BB9, ConfigType::boolean}, {0x85BDA341, ConfigType::boolean},
    {0x38623779, ConfigType::boolean}, {0x1E7432A5, ConfigType::boolean},
    {0x559F78DC, ConfigType::boolean}, {0x0E533025, ConfigType::boolean},
    {0x6834D5DA, ConfigType::boolean}, {0xCBE162F8, ConfigType::boolean},
    {0xA10DC407, ConfigType::color},   {0xB8C2C5BC, ConfigType::color},
    {0x2B61D25A, ConfigType::color},   {0x2ADA481B, ConfigType::color},
    {0x8428F8F9, ConfigType::color},   {0xC2611C1F, ConfigType::color},
    {0xA6B878A8, ConfigType::color},   {0x6D3D6833, ConfigType::integer},
    {0x59A226C2, ConfigType::integer}, {0x7174D684, ConfigType::hotkey},
};

// New grouping controls are UI-only. Existing feature and spectator settings
// retain their original descriptors and behavior.
// Custom scope is a menu preview; it does not alter scope rendering yet.
struct CustomScopeToggle final : Checkbox {
    std::uint8_t enabled_state = 0;
    std::uint32_t scope_color = 0xffffffffu, type = 0;
    std::int32_t distance = 10, length = 50;
    Slider* distance_control = nullptr;
    Slider* length_control = nullptr;
    MultiSelect* type_control = nullptr;
    CustomScopeToggle(Widget* owner, WidgetIdentities& ids)
        : Checkbox(owner, u"Custom scope", &enabled_state, ids) { script_skip = true; }
    void update_visibility() {
        if (!distance_control || !length_control || !type_control) return;
        distance_control->set_visible(enabled_state != 0);
        length_control->set_visible(enabled_state != 0);
        type_control->set_visible(enabled_state != 0);
    }
    void config_loaded() override { Checkbox::config_loaded(); update_visibility(); }
    void value_changed() override { Checkbox::value_changed(); update_visibility(); }
};
// Keep the normal multi-style popup, but allow only none, X or T.
struct ScopeTypeSelector final : MultiSelect {
    std::uint32_t previous = 0;
    ScopeTypeSelector(Widget* owner, std::uint32_t* setting, WidgetIdentities& ids)
        : MultiSelect(owner, u"Scope type", setting, ids, false) {
        script_skip = true;
        add_option("X", 1);
        add_option("T", 2);
    }
    void value_changed() override {
        if ((*value & 3u) == 3u) {
            const auto newly_selected = (*value & 3u) & ~previous;
            *value = newly_selected == 1u ? 1u : 2u;
        }
        previous = *value & 3u;
        MultiSelect::value_changed();
    }
    void config_loaded() override {
        *value &= 3u;
        if (*value == 3u) *value = 1u;
        previous = *value;
        MultiSelect::config_loaded();
    }
};
// Adapter over the original four saved boolean settings, with no duplicate state.
struct CrosshairOverlays final : MultiSelect {
    std::uint32_t bits = 0;
    std::array<std::uint8_t*, 4> values;
    CrosshairOverlays(Widget* owner, ConfigRegistries& settings, WidgetIdentities& ids)
        : MultiSelect(owner, u"Crosshair overlays", &bits, ids, false),
          values{menu_detail::value<BooleanConfig>(settings, 0xEDF6C582),
                 menu_detail::value<BooleanConfig>(settings, 0x78A1B150),
                 menu_detail::value<BooleanConfig>(settings, 0xAD37A2EB),
                 menu_detail::value<BooleanConfig>(settings, 0x1E7432A5)} {
        script_skip = true;
        add_option("Inaccuracy overlay", 1);
        add_option("Recoil overlay", 2);
        add_option("Crosshair", 4);
        add_option("Penetration reticle", 8);
        config_loaded();
    }
    void config_loaded() override {
        bits = 0;
        for (std::size_t i = 0; i < values.size(); ++i)
            if (*values[i]) bits |= (1u << i);
        MultiSelect::config_loaded();
    }
    void value_changed() override {
        for (std::size_t i = 0; i < values.size(); ++i)
            *values[i] = (bits & (1u << i)) != 0;
        MultiSelect::value_changed();
    }
};
struct IndicatorToggle final : Checkbox {
    std::uint8_t enabled_state = 0;
    std::uint32_t windows = 0;
    MultiSelect* windows_control = nullptr;
    MultiSelect* features_control = nullptr;
    IndicatorToggle(Widget* owner, WidgetIdentities& ids)
        : Checkbox(owner, u"Indicators", &enabled_state, ids) { script_skip = true; }
    void update_visibility() {
        if (!windows_control || !features_control) return;
        windows_control->set_visible(enabled_state != 0);
        features_control->set_visible(enabled_state != 0);
    }
    void config_loaded() override { Checkbox::config_loaded(); update_visibility(); }
    void value_changed() override { Checkbox::value_changed(); update_visibility(); }
};
struct IndicatorWindows final : MultiSelect {
    IndicatorToggle& toggle;
    std::uint8_t* spectators;
    IndicatorWindows(Widget* owner, IndicatorToggle& group, std::uint8_t* value,
                     WidgetIdentities& ids)
        : MultiSelect(owner, u"Windows", &group.windows, ids, false), toggle(group), spectators(value) {
        script_skip = true;
        add_option("Spectators", 1);
        add_option("Hotkeys", 2);
        add_option("Watermark", 4);
        config_loaded();
    }
    void config_loaded() override {
        if (*spectators) toggle.windows |= 1;
        else toggle.windows &= ~std::uint32_t(1);
        MultiSelect::config_loaded();
    }
    void value_changed() override {
        *spectators = (toggle.windows & 1) != 0;
        MultiSelect::value_changed();
    }
};

}

OtherEspMenu::OtherEspMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Other ESP", {12, 12, 0, 12}, 9, true, identities) {
    require_settings(settings, other_esp_settings);
    storage_.reserve(std::size(other_esp_settings) + 1);
    bindings_.reserve(std::size(other_esp_settings) + 1);
    auto checkbox = [&](std::uint32_t hash, std::u16string_view label) -> Checkbox& {
        return add<Checkbox>(category_, hash, label, value<BooleanConfig>(settings, hash),
                             identities);
    };
    auto color = [&](std::uint32_t hash) -> ColorPicker& {
        return add<ColorPicker>(category_, hash, value<ColorConfig>(settings, hash), identities);
    };
    auto tie_pair = [&](Checkbox& owner, std::size_t offset, Widget& first, Widget& second) {
        first.set_visible(false);
        second.set_visible(false);
        dependencies_[offset] = {&first, &dependencies_[offset + 1]};
        dependencies_[offset + 1] = {&second, &owner.tied};
        owner.tied.next = &dependencies_[offset];
    };
    checkbox(0xD7CD1B0B, u"Radar");
    auto& dropped = add<MultiSelect>(category_, 0x6D3D6833, u"Dropped weapons",
                                     value<IntegerConfig>(settings, 0x6D3D6833), identities, false);
    dropped.add_option("Icon", 1);
    dropped.add_option("Text", 2);
    dropped.add_option("Glow", 4);
    dropped.add_option("Ammo", 8);
    dropped.add_option("Distance", 16);
    color(0xA10DC407);
    checkbox(0x25B4B670, u"Grenades");
    color(0xB8C2C5BC);
    auto& trajectory = checkbox(0xDC4C1BB9, u"Grenade trajectory");
    color(0x8428F8F9);
    auto& hit_label = add<Label>(category_, 0, u"Grenade trajectory (hit)", identities);
    auto& hit_color = color(0xC2611C1F);
    tie_pair(trajectory, 0, hit_label, hit_color);
    checkbox(0x85BDA341, u"Grenade proximity warning");
    checkbox(0xF2937E07, u"Bomb");
    color(0x2ADA481B);
    checkbox(0x559F78DC, u"Hostages");
    color(0xA6B878A8);
    auto& custom_scope = add<CustomScopeToggle>(category_, 0, identities);
    auto& scope_color = add<ColorPicker>(category_, 0, &custom_scope.scope_color, identities);
    auto& scope_distance = add<Slider>(category_, 0, u"Scope distance", 0, 100,
                                      &custom_scope.distance, true, 0, 1.0f, identities);
    auto& scope_length = add<Slider>(category_, 0, u"Scope length", 1, 200,
                                    &custom_scope.length, true, 0, 1.0f, identities);
    auto& scope_type = add<ScopeTypeSelector>(category_, 0, &custom_scope.type, identities);
    scope_color.script_skip = scope_distance.script_skip = scope_length.script_skip = scope_type.script_skip = true;
    custom_scope.distance_control = &scope_distance;
    custom_scope.length_control = &scope_length;
    custom_scope.type_control = &scope_type;
    custom_scope.update_visibility();
    add<CrosshairOverlays>(category_, 0, settings, identities);
    color(0x2B61D25A); // Existing inaccuracy-overlay color remains editable.

    auto& group = add<IndicatorToggle>(category_, 0, identities);
    auto& windows = add<IndicatorWindows>(category_, 0, group,
        value<BooleanConfig>(settings, 0x38623779), identities);
    auto& indicators =
        add<MultiSelect>(category_, 0x59A226C2, u"Feature indicators",
                         value<IntegerConfig>(settings, 0x59A226C2), identities, false);
    indicators.add_option("Force safe point", 1);
    indicators.add_option("Force body aim", 2);
    indicators.add_option("Ping spike", 4);
    indicators.add_option("Double tap", 8);
    indicators.add_option("Duck peek assist", 16);
    indicators.add_option("Freestanding", 32);
    indicators.add_option("On shot anti-aim", 64);
    indicators.add_option("Minimum damage override", 256);
    indicators.add_option("Hitchance override", 512);
    group.windows_control = &windows;
    group.features_control = &indicators;
    group.update_visibility();
    auto& shared = checkbox(0x0E533025, u"Shared ESP");
    add<HotkeyWidget>(category_, 0x7174D684, value<HotkeyConfig>(settings, 0x7174D684), true,
                      identities);
    auto& other_team = checkbox(0x6834D5DA, u"Shared ESP with other team");
    auto& restrict_updates = checkbox(0xCBE162F8, u"Restrict shared ESP updates");
    tie_pair(shared, 2, other_team, restrict_updates);
    tab.categories.push_back(&category_);
}
OtherEspMenu::~OtherEspMenu() {
    std::erase(tab_.categories, &category_);
}


} // namespace skeet::ui
