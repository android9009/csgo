#include "skeet/menu/rage_menu.hpp"
#include "skeet/rage/settings.hpp"
#include "config_binding.hpp"
#include <algorithm>
#include <array>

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
};
// The stress-test switch turns ordinary feature switches on. These descriptors
// are preserved: the first group removes or suppresses rendering (including
// the camera), the second is diagnostic/network noise that would distort a
// timing run, and the third opens auxiliary windows or changes engine state.
constexpr std::array<std::uint32_t, 26> test_mode_preserved_hashes = {
    0x3359E29C, // Remove fog
    0xFBD4768D, // Remove skybox
    0xA8321370, // Disable post processing
    0x4CBB0E86, // Disable rendering of teammates
    0xB589F662, // Disable rendering of ragdolls
    0x8E0781AE, // Disable model occlusion
    0x72F77102, // Disable model occlusion (teammate)
    0xD35F8540, // Force third person (alive)
    0x264E3E21, // Force third person (dead)
    0x9F6C4676, // Clan tag spammer
    0x916F47DA, // Ping spike
    0x141F80B7, // Auto-accept matchmaking
    0x30E0CFE7, // Reveal competitive ranks
    0xD351D519, // Reveal Overwatch players
    0x5086BCF5, // Log weapon purchases
    0x0CE14F5A, // Log damage dealt
    0x52EADF91, // Draw console output
    0x740C32AE, // Low FPS warning
    0x643364E6, // Hide from OBS
    0x851E6ABE, // Anti-untrusted
    0x526A2BF4, // Allow custom game events
    0x177AB88C, // Disable sv_pure
    0x72F77F02, // Logs window
    0x72F77F04, // Hotkeys window
    0x72F77F05, // Misses log
    0x331C4230, // Unlock hidden cvars
};
}
RageOtherMenu::RageOtherMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Other", {12, 12, 0, 24}, 8, true, identities) {
    require_settings(settings, requirements);
    settings_ = &settings;
    tab.categories.push_back(&category_); //43487B42, before the first bound control.
    // Строки, которые в переработанном меню уехали в другие листы: старые имена
    // остаются доступными скриптам здесь, но на экране их нет.
    category_.add_script_stub(u"Delay shot", 3, true, identities);
    category_.movable = category_.resizable = false;
    storage_.reserve(15);
    bindings_.reserve(17);
    // Diagnostic switch: temporarily force every ordinary feature toggle on so
    // the shipped aim/ESP path can be profiled. The value is a menu-local byte,
    // not a saved configuration descriptor; the snapshot below restores the
    // user's real settings when the switch is turned off.
    auto& test_cheat = add<Checkbox>(category_, 0, u"Test cheat", &test_mode_, identities);
    test_cheat.callbacks.push_back({this, test_cheat_changed});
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

}
void RageOtherMenu::test_cheat_changed(void* context, Widget& source) {
    auto& self = *static_cast<RageOtherMenu*>(context);
    (void)source;
    // Category::config_loaded also calls value_changed() on every control. Only
    // an actual change in the checkbox byte may enter or leave test mode.
    const auto current = self.test_mode_ != 0;
    if (current == self.test_seen_)
        return;
    self.test_seen_ = current;
    if (self.test_active_) {
        restore_boolean_configs(self.test_snapshot_);
        self.test_snapshot_.clear();
        self.test_active_ = false;
        return;
    }
    // Snapshot first: a failed allocation must not leave half the toggles
    // forced on with no way back to the user's values.
    try {
        self.test_snapshot_ = capture_boolean_configs(self.settings_->descriptors,
                                                      test_mode_preserved_hashes);
        apply_boolean_configs(self.test_snapshot_, 1);
        self.test_active_ = true;
    } catch (...) {
        self.test_mode_ = 0;
        self.test_seen_ = false;
    }
}
RageOtherMenu::~RageOtherMenu() {
    std::erase(tab_.categories, &category_);
}
} // namespace skeet::ui
