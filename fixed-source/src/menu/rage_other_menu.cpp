#include "skeet/menu/rage_menu.hpp"
#include "skeet/rage/settings.hpp"
#include "config_binding.hpp"
#include <algorithm>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement requirements[] = {
    // Other section controls (matching screenshot exactly)
    {0x4346EDB5, ConfigType::integer},   // Accuracy boost
    {0xB2467427, ConfigType::boolean},   // Anti-aim fire (on_shot_anti_aim)
    {0x44440004, ConfigType::boolean},   // Skeet Max Fake Lag
    {0x59BD212A, ConfigType::boolean},   // Automatic fire
    {0x44440005, ConfigType::boolean},   // Aim through walls
    {0x86BFE317, ConfigType::boolean},   // Silent aim
    {0x63660060, ConfigType::boolean},   // Remove recoil
    {0x0889939F, ConfigType::boolean},   // Double tap
    {0x8494FC0D, ConfigType::boolean},   // Duck peek assist (fake_peek)
    {0x44440006, ConfigType::integer},   // Quick peek assist slider
    {0x44440007, ConfigType::integer},   // Retreat on shot dropdown
};
}
RageOtherMenu::RageOtherMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Other", {12, 12, 0, 24}, 8, true, identities) {
    require_settings(settings, requirements);
    tab.categories.push_back(&category_);
    category_.movable = category_.resizable = false;

    auto checkbox = [&](std::uint32_t hash, std::u16string_view label) -> Checkbox& {
        return add<Checkbox>(category_, hash, label, value<BooleanConfig>(settings, hash),
                             identities);
    };

    auto& accuracy = add<ComboBox>(category_, 0x4346EDB5, u"Accuracy boost",
                                   value<IntegerConfig>(settings, 0x4346EDB5), false, identities);
    accuracy.set_options({{u"Low", 1}});

    checkbox(0xB2467427, u"Anti-aim fire");
    checkbox(0x44440004, u"Skeet Max Fake Lag");
    checkbox(0x59BD212A, u"Automatic fire");
    checkbox(0x44440005, u"Aim through walls");
    checkbox(0x86BFE317, u"Silent aim");
    checkbox(0x63660060, u"Remove recoil");
    checkbox(0x0889939F, u"Double tap");
    checkbox(0x8494FC0D, u"Duck peek assist");

    add<Slider>(category_, 0x44440006, u"Quick peek assist", 0, 100,
                value<IntegerConfig>(settings, 0x44440006), true, 0x25, 1.0f, identities);

    auto& retreat = add<ComboBox>(category_, 0x44440007, u"Retreat on shot",
                                  value<IntegerConfig>(settings, 0x44440007), false, identities);
    retreat.set_options({{u"Retreat on key", 0}});
}

RageOtherMenu::~RageOtherMenu() {
    std::erase(tab_.categories, &category_);
}

} // namespace skeet::ui
