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
    {0xD23ED2A7, ConfigType::hotkey},
    {0x2B385DC7, ConfigType::integer}, {0x141C9037, ConfigType::boolean},
    {0xEC178029, ConfigType::hotkey},  {0x4F67FC33, ConfigType::integer},
    {0xC9FCBE4B, ConfigType::color},   {0x4CB8E4AA, ConfigType::integer},
    {0x7A5C31D9, ConfigType::boolean}, {0x2E1F6B84, ConfigType::integer},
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
    storage_.reserve(14);
    bindings_.reserve(16);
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
    // 1:1 как в старом сурсе: подпись + клавиша, без чекбокса.
    add<Label>(category_, 0, u"Duck peek assist", identities);
    add<HotkeyWidget>(category_, 0xD23ED2A7, value<HotkeyConfig>(settings, 0xD23ED2A7), true,
                      identities);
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
    // Экстраполяция позы: чекбокс, под ним слайдер тиков (0..16). Слайдер
    // показывается только при включённом чекбоксе.
    auto& extrapolate = checkbox(0x7A5C31D9, u"Extrapolate");
    auto& ticks = add<Slider>(category_, 0x2E1F6B84, u"Ticks", 0, 16,
                              value<IntegerConfig>(settings, 0x2E1F6B84), true, 0, 1.0f,
                              identities);
    ticks.set_visible(false);
    dependencies_[0] = {&ticks, &extrapolate.tied};
    auto* end = &extrapolate.tied;
    while (end->next != &extrapolate.tied)
        end = end->next;
    end->next = &dependencies_[0];
}
RageOtherMenu::~RageOtherMenu() {
    std::erase(tab_.categories, &category_);
}
} // namespace skeet::ui
