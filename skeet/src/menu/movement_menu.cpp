#include "skeet/client_menu.hpp"
#include "config_binding.hpp"
#include <algorithm>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement movement_settings[] = {
    {0x4CD278CA, ConfigType::boolean}, {0xD0CA5B87, ConfigType::boolean},
    {0xDB2172A1, ConfigType::boolean}, {0xFE3FDAAB, ConfigType::boolean},
    {0xF2EB89E9, ConfigType::boolean}, {0x6F6ACC9B, ConfigType::integer},
    {0xC94C5F0B, ConfigType::integer}, {0x3095C574, ConfigType::boolean},
    {0x3FDF2566, ConfigType::boolean}, {0x2B499E77, ConfigType::hotkey},
    {0x3027DC11, ConfigType::integer}, {0x3127DE82, ConfigType::integer},
    {0xCA7FC107, ConfigType::boolean}, {0x712C1936, ConfigType::hotkey},
    {0x8E38F1F3, ConfigType::boolean}, {0x6E4E5CC7, ConfigType::color},
    {0x5B1A5C7F, ConfigType::integer}, {0xB2CDBB7D, ConfigType::boolean},
    {0xE2FFCCF0, ConfigType::hotkey},  {0x8C13C109, ConfigType::boolean},
    {0x5BBB224E, ConfigType::hotkey},  {0xB5E64AD1, ConfigType::boolean},
};
// One control over the existing direction bitmask and collision boolean.
struct AirOptions final : MultiSelect {
    std::uint32_t bits = 0;
    std::int32_t* direction;
    std::uint8_t* collision;
    AirOptions(Widget* owner, std::int32_t* d, std::uint8_t* c, WidgetIdentities& ids)
        : MultiSelect(owner, u"Options", &bits, ids, false), direction(d), collision(c) {
        add_option("View angles", 1); add_option("Movement keys", 2); add_option("Avoid collisions", 4);
        add_option("Legit", 8); add_option("Stop on WASD release", 16);
        script_skip = true;
        callbacks.push_back({this, [](void* context, Widget&) {
            auto& self = *static_cast<AirOptions*>(context);
            *self.direction = (*self.direction & ~15) | int(self.bits & 3) |
                              ((self.bits & 8) ? 4 : 0) | ((self.bits & 16) ? 8 : 0);
            self.options[0].enabled = !(self.bits & 16);
            *self.collision = (self.bits & 4) != 0;
        }});
        config_loaded();
    }
    void config_loaded() override {
        bits = std::uint32_t(*direction) & 3u;
        if (*collision) bits |= 4u;
        if (*direction & 4) bits |= 8u;
        if (*direction & 8) bits |= 16u;
        options[0].enabled = !(bits & 16);
        MultiSelect::config_loaded();
    }
};

}

MovementMenu::MovementMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Movement", {12, 12, 0, 12}, 13, true, identities) {
    require_settings(settings, movement_settings);
    storage_.reserve(std::size(movement_settings));
    bindings_.reserve(std::size(movement_settings));
    tab.categories.push_back(&category_);
    auto checkbox = [&](std::uint32_t hash, std::u16string_view label) -> Checkbox& {
        return add<Checkbox>(category_, hash, label, value<BooleanConfig>(settings, hash),
                             identities);
    };
    auto hotkey = [&](std::uint32_t hash) -> HotkeyWidget& {
        return add<HotkeyWidget>(category_, hash, value<HotkeyConfig>(settings, hash), true,
                                 identities);
    };
    // Easy strafe was removed from gameplay. Keep a neutral legacy reference so
    // scripts that temporarily disable it can still initialize safely.
    category_.add_script_stub(u"Easy strafe", 3, true, identities);
    checkbox(0xFE3FDAAB, u"Bunny hop");
    auto& air_strafe = checkbox(0xF2EB89E9, u"Air strafe");
    direction_ = &add<AirOptions>(category_, 0x6F6ACC9B,
                                   value<IntegerConfig>(settings, 0x6F6ACC9B),
                                   value<BooleanConfig>(settings, 0x3095C574), identities);
    direction_->set_visible(false);
    // Keep the original descriptors in tab/category config collection.
    auto& old_direction = add<MultiSelect>(category_, 0x6F6ACC9B, u"", value<IntegerConfig>(settings, 0x6F6ACC9B), identities, false);
    old_direction.script_skip = true; old_direction.set_visible(false);
    auto& old_collision = checkbox(0x3095C574, u"Avoid collisions");
    old_collision.set_visible(false);
    old_collision.callbacks.push_back({direction_, [](void* context, Widget&) {
        static_cast<AirOptions*>(context)->config_loaded();
    }});
    smoothing_ = &add<Slider>(category_, 0xC94C5F0B, u"Air strafe smoothing", 0, 100,
                    value<IntegerConfig>(settings, 0xC94C5F0B), true, 0x25u, 1.0f, identities);
    smoothing_->set_visible(false);
    checkbox(0x4CD278CA, u"Standalone quick stop");
    checkbox(0xD0CA5B87, u"Infinite duck").color = 0xBB82F0F0;
    checkbox(0x8E38F1F3, u"No fall damage");
    checkbox(0xB2CDBB7D, u"Blockbot");
    hotkey(0xE2FFCCF0);
    checkbox(0x8C13C109, u"Jump at edge");
    hotkey(0x5BBB224E);
    auto& air_duck = add<ComboBox>(category_, 0x5B1A5C7F, u"Air duck",
                                   value<IntegerConfig>(settings, 0x5B1A5C7F), false, identities);
    air_duck.set_options({{u"Off", 0}, {u"On", 1}, {u"Spam", 3}, {u"Fake", 2}, {u"On land", 4}});
    air_strafe.callbacks.push_back({this, air_strafe_changed}); // 0x4336E86C
}
MovementMenu::~MovementMenu() {
    std::erase(tab_.categories, &category_);
}

void MovementMenu::air_strafe_changed(void* context, Widget& source) {
    auto& self = *static_cast<MovementMenu*>(context);
    const auto& checkbox = static_cast<Checkbox&>(source);
    const auto visible = checkbox.value && *checkbox.value;
    self.direction_->set_visible(visible);
    self.smoothing_->set_visible(visible);
}

} // namespace skeet::ui
