#include "skeet/menu/rage_menu.hpp"
#include "config_binding.hpp"
#include <algorithm>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement requirements[] = {
    // Aimbot section controls (matching screenshot exactly)
    {0x23060EC5, ConfigType::boolean},   // Enabled
    {0x65E86322, ConfigType::integer},   // Cycle dropdown (target_selection)
    {0x44440008, ConfigType::integer},   // Head dropdown
    {0x44440009, ConfigType::integer},   // empty dropdown
    {0x3F5E5553, ConfigType::integer},   // Minimum hit chance
    {0x18C0E6BE, ConfigType::integer},   // Minimum damage
    {0xB80303B4, ConfigType::boolean},   // Minimum hit chance override
    {0x44440001, ConfigType::boolean},   // Minimum damage override
    {0x44440002, ConfigType::integer},   // Force safe point dropdown
    {0xECBBD134, ConfigType::integer},   // Avoid unsafe hitboxes dropdown
    {0x2B54548D, ConfigType::boolean},   // Prefer body aim
    {0x44440003, ConfigType::integer},   // Force body aim dropdown
    {0xA09C0D52, ConfigType::boolean},   // Delay shot
    {0xC06FD8CC, ConfigType::boolean},   // Quick stop
    {0x9E2B2E76, ConfigType::boolean},   // Automatic scope
};
}
RageAimbotMenu::RageAimbotMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Aimbot", {0, 12, 0, 24}, 24, true, identities) {
    require_settings(settings, requirements);
    tab.categories.push_back(&category_);
    category_.movable = category_.resizable = false;

    auto checkbox = [&](std::uint32_t hash, std::u16string_view label) -> Checkbox& {
        return add<Checkbox>(category_, hash, label, value<BooleanConfig>(settings, hash),
                             identities);
    };
    auto key = [&](std::uint32_t hash) -> HotkeyWidget& {
        return add<HotkeyWidget>(category_, hash, value<HotkeyConfig>(settings, hash), true,
                                 identities);
    };
    auto multi = [&](std::uint32_t hash, std::u16string_view label,
                     bool require_one = false) -> MultiSelect& {
        return add<MultiSelect>(category_, hash, label, value<IntegerConfig>(settings, hash),
                                identities, require_one);
    };
    auto slider = [&](std::uint32_t hash, std::u16string_view label, int minimum, int maximum,
                      std::uint32_t suffix = 0) -> Slider& {
        return add<Slider>(category_, hash, label, minimum, maximum,
                           value<IntegerConfig>(settings, hash), true, suffix, 1.0f, identities);
    };

    checkbox(0x23060EC5, u"Enabled");

    auto& cycle = add<ComboBox>(category_, 0x65E86322, u"Cycle",
                                value<IntegerConfig>(settings, 0x65E86322), false, identities);
    cycle.set_options({{u"Cycle", 0}, {u"Cycle (2x)", 3}, {u"Near crosshair", 1},
                       {u"Best hit chance", 6}, {u"Highest damage", 2}});

    auto& head = add<ComboBox>(category_, 0x44440008, u"Head",
                               value<IntegerConfig>(settings, 0x44440008), false, identities);
    head.set_options({{u"Head", 2}});

    auto& empty_dropdown = add<ComboBox>(category_, 0x44440009, u"-",
                                         value<IntegerConfig>(settings, 0x44440009), false, identities);
    empty_dropdown.set_options({{u"-", 0}});

    auto& hit_chance = slider(0x3F5E5553, u"Minimum hit chance", 0, 100, 0x25);
    hit_chance.value_labels.emplace(0, L"Off");

    auto& damage = slider(0x18C0E6BE, u"Minimum damage", 0, 100);
    damage.value_labels.emplace(0, L"Off");

    checkbox(0xB80303B4, u"Minimum hit chance override");
    checkbox(0x44440001, u"Minimum damage override");

    auto& safe_point = add<ComboBox>(category_, 0x44440002, u"Force safe point",
                                     value<IntegerConfig>(settings, 0x44440002), false, identities);
    safe_point.set_options({{u"-", 0}});

    auto& unsafe = add<ComboBox>(category_, 0xECBBD134, u"Avoid unsafe hitboxes",
                                 value<IntegerConfig>(settings, 0xECBBD134), false, identities);
    unsafe.set_options({{u"-", 0}});

    checkbox(0x2B54548D, u"Prefer body aim");

    auto& body_aim = add<ComboBox>(category_, 0x44440003, u"Force body aim",
                                   value<IntegerConfig>(settings, 0x44440003), false, identities);
    body_aim.set_options({{u"", 0}});

    checkbox(0xA09C0D52, u"Delay shot");
    checkbox(0xC06FD8CC, u"Quick stop");
    checkbox(0x9E2B2E76, u"Automatic scope");
}

RageAimbotMenu::~RageAimbotMenu() {
    std::erase(tab_.categories, &category_);
}

} // namespace skeet::ui
