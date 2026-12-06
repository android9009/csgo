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
struct IndicatorToggle final : Checkbox {
    std::uint8_t enabled_state = 0;
    std::uint32_t categories = 0, windows = 0;
    MultiSelect* category_control = nullptr;
    MultiSelect* windows_control = nullptr;
    MultiSelect* features_control = nullptr;
    IndicatorToggle(Widget* owner, WidgetIdentities& ids)
        : Checkbox(owner, u"Indicators", &enabled_state, ids) { script_skip = true; }
    void update_visibility() {
        if (!category_control || !windows_control || !features_control) return;
        category_control->set_visible(enabled_state != 0);
        windows_control->set_visible(enabled_state && (categories & 1));
        features_control->set_visible(enabled_state && (categories & 2));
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
    checkbox(0xEDF6C582, u"Inaccuracy overlay");
    color(0x2B61D25A);
    checkbox(0x78A1B150, u"Recoil overlay");
    checkbox(0xAD37A2EB, u"Crosshair");
    checkbox(0x1E7432A5, u"Penetration reticle");
    auto& group = add<IndicatorToggle>(category_, 0, identities);
    auto& choice = add<MultiSelect>(category_, 0, u"Indicator groups", &group.categories, identities, false);
    choice.script_skip = true;
    choice.add_option("Windows", 1);
    choice.add_option("Features indicators", 2);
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
    group.category_control = &choice;
    group.windows_control = &windows;
    group.features_control = &indicators;
    choice.callbacks.push_back({&group, [](void* context, Widget&) {
        static_cast<IndicatorToggle*>(context)->update_visibility();
    }});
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
