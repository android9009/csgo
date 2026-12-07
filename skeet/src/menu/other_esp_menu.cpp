#include "skeet/client_menu.hpp"
#include "skeet/hud/window_settings.hpp"
#include "config_binding.hpp"
#include <algorithm>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement other_esp_settings[] = {
    {0x5086BCF5, ConfigType::boolean}, {0x0CE14F5A, ConfigType::boolean},
    {0x72F77F01, ConfigType::boolean}, {0xD7CD1B0B, ConfigType::boolean}, {0x25B4B670, ConfigType::boolean},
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
    std::uint32_t windows = 0;
    MultiSelect* windows_control = nullptr;
    MultiSelect* features_control = nullptr;
    MultiSelect* watermark_control = nullptr;
    MultiSelect* logs_control = nullptr;
    Checkbox* logs_saved_control = nullptr;
    Widget *watermark_color_label=nullptr, *watermark_color=nullptr;
    std::array<Widget*,6> log_color_controls{};
    std::array<Widget*,4> feature_color_controls{};
    IndicatorToggle(Widget* owner, WidgetIdentities& ids)
        : Checkbox(owner, u"Indicators", &enabled_state, ids) { script_skip = true; }
    void update_visibility() {
        if (!windows_control || !features_control) return;
        windows_control->set_visible(enabled_state != 0);
        features_control->set_visible(enabled_state != 0);
        if (watermark_control) watermark_control->set_visible(enabled_state && (windows & 4));
        if (logs_control) logs_control->set_visible(enabled_state && (windows & 8));
        if (logs_saved_control) logs_saved_control->set_visible(false);
        if (watermark_color_label) watermark_color_label->set_visible(enabled_state && (windows & 4));
        if (watermark_color) watermark_color->set_visible(enabled_state && (windows & 4));
        for (auto* widget : log_color_controls) if (widget) widget->set_visible(enabled_state && (windows & 8));
        for (auto* widget : feature_color_controls) if (widget) widget->set_visible(enabled_state != 0);
    }
    void config_loaded() override { Checkbox::config_loaded(); update_visibility(); }
    void value_changed() override { Checkbox::value_changed(); update_visibility(); }
};
struct IndicatorWindows final : MultiSelect {
    IndicatorToggle& toggle;
    std::uint8_t* spectators;
    std::uint8_t* watermark;
    std::uint8_t* hotkeys;
    std::uint8_t* logs;
    IndicatorWindows(Widget* owner, IndicatorToggle& group, std::uint8_t* value,
                     std::uint8_t* watermark_value, std::uint8_t* logs_value, std::uint8_t* hotkeys_value, WidgetIdentities& ids)
        : MultiSelect(owner, u"Windows", &group.windows, ids, false), toggle(group), spectators(value), watermark(watermark_value), hotkeys(hotkeys_value), logs(logs_value) {
        script_skip = true;
        add_option("Spectators", 1);
        add_option("Hotkeys", 2);
        add_option("Watermark", 4);
        add_option("Logs", 8);
        config_loaded();
    }
    void config_loaded() override {
        if (*spectators) toggle.windows |= 1;
        else toggle.windows &= ~std::uint32_t(1);
        if (*hotkeys) toggle.windows |= 2; else toggle.windows &= ~std::uint32_t(2);
        if (*watermark) toggle.windows |= 4;
        else toggle.windows &= ~std::uint32_t(4);
        if (*logs) toggle.windows |= 8;
        else toggle.windows &= ~std::uint32_t(8);
        MultiSelect::config_loaded();
        toggle.update_visibility();
    }
    void value_changed() override {
        *spectators = (toggle.windows & 1) != 0;
        *hotkeys = (toggle.windows & 2) != 0;
        *watermark = (toggle.windows & 4) != 0;
        *logs = (toggle.windows & 8) != 0;
        MultiSelect::value_changed();
        toggle.update_visibility();
    }
};

struct LogOptions final : MultiSelect {
    std::uint32_t bits = 0;
    std::uint8_t* purchases;
    std::uint8_t* damage;
    std::uint8_t* misses;
    LogOptions(Widget* owner, std::uint8_t* p, std::uint8_t* d, std::uint8_t* m, WidgetIdentities& ids)
        : MultiSelect(owner, u"Log options", &bits, ids, false), purchases(p), damage(d), misses(m) {
        script_skip = true;
        add_option("Weapon purchases", 1);
        add_option("Damage dealt", 2);
        add_option("Misses", 4);
        config_loaded();
    }
    void config_loaded() override {
        bits = (*purchases ? 1u : 0u) | (*damage ? 2u : 0u) | (*misses ? 4u : 0u);
        MultiSelect::config_loaded();
    }
    void value_changed() override {
        *purchases = (bits & 1) != 0;
        *damage = (bits & 2) != 0;
        *misses = (bits & 4) != 0;
        MultiSelect::value_changed();
    }
};

}

OtherEspMenu::OtherEspMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Other ESP", {12, 12, 0, 12}, 9, true, identities) {
    require_settings(settings, other_esp_settings);
    initialize_boolean_config(settings.descriptors, logs_window_, 0x72F77F02u);
    initialize_boolean_config(settings.descriptors, hotkeys_window_, 0x72F77F04u);
    initialize_boolean_config(settings.descriptors, misses_log_, 0x72F77F05u);
    initialize_color_config(settings.descriptors, watermark_color_, 0x72F77F06u, 0xff2bca9fu);
    initialize_color_config(settings.descriptors, hit_color_, 0x72F77F07u, 0xff2bca9fu);
    initialize_color_config(settings.descriptors, miss_color_, 0x72F77F08u, 0xff5050ffu);
    initialize_color_config(settings.descriptors, purchase_color_, 0x72F77F09u, 0xff2bca9fu);
    initialize_color_config(settings.descriptors, indicator_color_, 0x72F77F0Au, 0xff3cc896u);
    initialize_color_config(settings.descriptors, indicator_low_color_, 0x72F77F0Bu, 0xff0000ffu);
    hud::window_settings = {&hotkeys_window_.value, &logs_window_.value, &misses_log_.value,
        &watermark_options_.value, &settings.descriptors, &watermark_color_.value,
        &hit_color_.value, &miss_color_.value, &purchase_color_.value, &indicator_color_.value, &indicator_low_color_.value};
    initialize_integer_config(settings.descriptors, watermark_options_, 0x72F77F03u, 0);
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
    checkbox(0xD7CD1B0B, u"Radar reveal").script_name = u"Radar";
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
    auto& windows = add<IndicatorWindows>(category_, 0, group,
        value<BooleanConfig>(settings, 0x38623779), value<BooleanConfig>(settings, 0x72F77F01),
        &logs_window_.value, &hotkeys_window_.value, identities);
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
    indicators.add_option("Fake peek", 128);
    indicators.add_option("Minimum damage override", 256);
    indicators.add_option("Hitchance override", 512);
    indicators.add_option("Local desync", 1024);
    indicators.add_option("Fake lag", 2048);
    indicators.add_option("Desync circle", 4096);
    indicators.add_option("Fake lag circle", 8192);
    group.feature_color_controls = {
        &add<Label>(category_, 0, u"Indicator color", identities),
        &add<ColorPicker>(category_, 0x72F77F0Au, &indicator_color_.value, identities),
        &add<Label>(category_, 0, u"Indicator low color", identities),
        &add<ColorPicker>(category_, 0x72F77F0Bu, &indicator_low_color_.value, identities)};
    auto& watermark = add<MultiSelect>(category_, 0x72F77F03u, u"Watermark options",
                                       &watermark_options_.value, identities, false);
    watermark.script_skip = true;
    for (auto [name, mask] : {std::pair{"Username", 1u}, {"Server IP", 2u},
                              {"Connection", 4u}, {"Ping", 8u}, {"FPS", 16u},
                              {"Packet loss", 32u}, {"Tickrate", 64u}, {"Time", 128u}})
        watermark.add_option(name, mask);
    group.watermark_color_label = &add<Label>(category_, 0, u"Watermark color", identities);
    group.watermark_color = &add<ColorPicker>(category_, 0x72F77F06u, &watermark_color_.value, identities);
    auto& logs = add<LogOptions>(category_, 0, value<BooleanConfig>(settings, 0x5086BCF5),
                                 value<BooleanConfig>(settings, 0x0CE14F5A), &misses_log_.value, identities);
    group.log_color_controls = {
        &add<Label>(category_, 0, u"Hit color", identities),
        &add<ColorPicker>(category_, 0x72F77F07u, &hit_color_.value, identities),
        &add<Label>(category_, 0, u"Miss color", identities),
        &add<ColorPicker>(category_, 0x72F77F08u, &miss_color_.value, identities),
        &add<Label>(category_, 0, u"Purchase color", identities),
        &add<ColorPicker>(category_, 0x72F77F09u, &purchase_color_.value, identities)};
    auto& logs_saved = add<Checkbox>(category_, 0x72F77F02u, u"", &logs_window_.value, identities);
    logs_saved.script_skip = true;
    group.logs_saved_control = &logs_saved;
    group.windows_control = &windows;
    group.features_control = &indicators;
    group.watermark_control = &watermark;
    group.logs_control = &logs;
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
    hud::window_settings = {};
    for (ConfigLink* link : {static_cast<ConfigLink*>(&logs_window_), static_cast<ConfigLink*>(&watermark_options_), static_cast<ConfigLink*>(&hotkeys_window_), static_cast<ConfigLink*>(&misses_log_), static_cast<ConfigLink*>(&watermark_color_), static_cast<ConfigLink*>(&hit_color_), static_cast<ConfigLink*>(&miss_color_), static_cast<ConfigLink*>(&purchase_color_), static_cast<ConfigLink*>(&indicator_color_), static_cast<ConfigLink*>(&indicator_low_color_)})
        if (link->previous && link->next) { link->previous->next = link->next; link->next->previous = link->previous; }
    std::erase(tab_.categories, &category_);
}


} // namespace skeet::ui
