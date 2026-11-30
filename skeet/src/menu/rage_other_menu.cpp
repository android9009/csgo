#include "skeet/menu/rage_menu.hpp"
#include "skeet/rage/settings.hpp"
#include "config_binding.hpp"
#include <algorithm>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement requirements[] = {
    {0x4346EDB5, ConfigType::integer}, {0xA4D31376, ConfigType::boolean},
    {0x59BD212A, ConfigType::boolean}, {0x64715C40, ConfigType::boolean},
    {0x86BFE317, ConfigType::boolean}, {0x63660060, ConfigType::boolean},
    {0x4C1B7E92, ConfigType::boolean},  {0xD23ED2A7, ConfigType::hotkey},
    {0x2B385DC7, ConfigType::integer}, {0x141C9037, ConfigType::boolean},
    {0xEC178029, ConfigType::hotkey},  {0x4F67FC33, ConfigType::integer},
    {0xC9FCBE4B, ConfigType::color},   {0x4CB8E4AA, ConfigType::integer},
    {rage::experimental_rage_hash, ConfigType::boolean},
    {rage::experimental_rage_option_hashes[std::size_t(rage::ExperimentalRageOption::animation)],
     ConfigType::boolean},
    {rage::experimental_rage_option_hashes[std::size_t(rage::ExperimentalRageOption::extrapolated_pose)],
     ConfigType::boolean},
};
}
RageOtherMenu::RageOtherMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Other", {12, 12, 0, 24}, 8, true, identities) {
    require_settings(settings, requirements);
    tab.categories.push_back(&category_); //43487B42, before the first bound control.
    // Строки, которые в переработанном меню уехали в другие листы: старые имена
    // остаются доступными скриптам здесь, но на экране их нет.
    category_.add_script_stub(u"Delay shot", 3, true, identities);
    category_.movable = category_.resizable = false;
    storage_.reserve(14 + experimental_links_.size());
    bindings_.reserve(16 + experimental_links_.size());
    auto checkbox = [&](std::uint32_t hash, std::u16string_view label) -> Checkbox& {
        return add<Checkbox>(category_, hash, label, value<BooleanConfig>(settings, hash),
                             identities);
    };
    auto& accuracy = add<ComboBox>(category_, 0x4346EDB5, u"Accuracy boost",
                                   value<IntegerConfig>(settings, 0x4346EDB5), false, identities);
    accuracy.set_options({{u"Low", 1}, {u"Medium", 3}, {u"High", 2}, {u"Maximum", 4}});
    checkbox(0xA4D31376, u"Anti-aim correction");
    checkbox(0x59BD212A, u"Automatic fire");
    checkbox(0x64715C40, u"Automatic penetration");
    checkbox(0x86BFE317, u"Silent aim");
    checkbox(0x63660060, u"Remove recoil");
    // Double tap is per weapon group now and lives in the Aimbot sheet with its
    // key, mode and value sliders; the global sheet keeps no copy of it.
    quick_peek_ = std::make_unique<QuickPeekMenu>(category_, settings, identities);
    const auto peek_bindings = quick_peek_->controls();
    bindings_.insert(bindings_.end(), peek_bindings.begin(), peek_bindings.end());
    // Duck peek assist: the checkbox is the master switch and the hold key
    // below it is only consulted while it is on. The key keeps its own
    // descriptor (0xD23ED2A7), the checkbox is 0x4C1B7E92.
    auto& duck = checkbox(0x4C1B7E92, u"Duck peek assist");
    // В старой раскладке это была подпись + клавиша, и скрипты берут ровно
    // одну ссылку на строку, поэтому чекбокс представляется им как подпись.
    duck.script_name = u"Duck peek assist";
    duck.script_skip = true;
    auto& duck_key = add<HotkeyWidget>(category_, 0xD23ED2A7,
                                       value<HotkeyConfig>(settings, 0xD23ED2A7), true, identities);
    duck_key.set_visible(false);
    experimental_links_[2] = {&duck_key, &duck.tied};
    duck.tied.next = &experimental_links_[2];
    duck.config_loaded();
    // Quick stop belongs to the Aimbot sheet (RageAimbotMenu), not here.
    // Maximum FOV and "Log misses due to spread" are gone from the sheet: the
    // FOV is pinned to 180 in the RAGE logic and the miss log is always on.
    auto& mitigations =
        add<MultiSelect>(category_, 0x2B385DC7, u"Low FPS mitigations",
                         value<IntegerConfig>(settings, 0x2B385DC7), identities, false);
    mitigations.add_option("Force low accuracy boost", 1);
    mitigations.add_option("Disable multipoint: feet", 2);
    mitigations.add_option("Disable multipoint: arms", 4);
    mitigations.add_option("Disable multipoint: legs", 8);
    mitigations.add_option("Disable hitbox: feet", 0x10);
    mitigations.add_option("Lower hit chance precision", 0x40);
    mitigations.add_option("Limit targets per tick", 0x80);
    auto& experimental = checkbox(rage::experimental_rage_hash, u"Experimental RAGE");
    experimental.color = 0xBB82F0F0;
    using Option = rage::ExperimentalRageOption;
    constexpr auto& hashes = rage::experimental_rage_option_hashes;
    auto& animation = checkbox(hashes[std::size_t(Option::animation)], u"Animation rebuild");
    auto& extrapolation = checkbox(hashes[std::size_t(Option::extrapolated_pose)],
                                   u"Extrapolated pose rebuild");
    experimental_links_[0] = {&animation, &experimental_links_[1]};
    experimental_links_[1] = {&extrapolation, &experimental.tied};
    experimental.tied.next = &experimental_links_.front();
    experimental.config_loaded();
}
RageOtherMenu::~RageOtherMenu() {
    std::erase(tab_.categories, &category_);
}
} // namespace skeet::ui
