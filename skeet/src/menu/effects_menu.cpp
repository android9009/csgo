#include "skeet/client_menu.hpp"
#include "config_binding.hpp"
#include <algorithm>
#include <stdexcept>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement effects_settings[] = {
    {0x461D3721, ConfigType::boolean}, {0x623BD4F2, ConfigType::boolean},
    {0x3359E29C, ConfigType::boolean}, {0xFBD4768D, ConfigType::boolean},
    {0x171EED00, ConfigType::boolean}, {0xEAFCEAD9, ConfigType::boolean},
    {0xA8321370, ConfigType::boolean}, {0xD35F8540, ConfigType::boolean},
    {0x264E3E21, ConfigType::boolean}, {0x4CBB0E86, ConfigType::boolean},
    {0xB589F662, ConfigType::boolean}, {0x3A5285A6, ConfigType::boolean},
    {0xD54A1CBD, ConfigType::boolean}, {0xC82CBD3B, ConfigType::boolean},
    {0x2A0B0DF3, ConfigType::color},   {0x635F47DE, ConfigType::color},
    {0xF9200DEF, ConfigType::color},   {0x70BA27E0, ConfigType::integer},
    {0x9B4090D9, ConfigType::integer}, {0x8BED781E, ConfigType::integer},
    {0x2E5DD918, ConfigType::integer}, {0x4C044F71, ConfigType::integer},
    {0x921CAA0A, ConfigType::integer}, {0x3685FCE3, ConfigType::hotkey},
};
}

EffectsMenu::EffectsMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities,
                         effects::CameraRuntime& camera)
    : tab_(tab), category_(&tab, u"Effects", {12, 12, 12, 12}, 9, true, identities),
      camera_(camera) {
    require_settings(settings, effects_settings);
    if (&camera.force_dead != value<BooleanConfig>(settings, 0x264E3E21) ||
        &camera.alive_hotkey != value<HotkeyConfig>(settings, 0x3685FCE3))
        throw std::invalid_argument("Effects camera runtime must reference this menu's settings");
    storage_.reserve(std::size(effects_settings) + 2);
    bindings_.reserve(std::size(effects_settings) + 2);
    auto checkbox = [&](std::uint32_t hash, std::u16string_view label) -> Checkbox& {
        return add<Checkbox>(category_, hash, label, value<BooleanConfig>(settings, hash),
                             identities);
    };
    auto color = [&](std::uint32_t hash) -> ColorPicker& {
        return add<ColorPicker>(category_, hash, value<ColorConfig>(settings, hash), identities);
    };
    auto slider = [&](std::uint32_t hash, std::u16string_view label, std::int32_t minimum,
                      std::int32_t maximum, std::uint32_t suffix) -> Slider& {
        return add<Slider>(category_, hash, label, minimum, maximum,
                           value<IntegerConfig>(settings, hash), true, suffix, 1.0f, identities);
    };
    // Шестерёнка живёт на строке, а её под-настройки появляются ниже строки,
    // пока в попапе выбрана соответствующая страница (см. референс).
    auto cog = [&](Widget& row, std::size_t index, std::initializer_list<const char16_t*> pages,
                   std::initializer_list<Widget*> rows) {
        std::vector<std::u16string> labels;
        for (auto* page : pages)
            labels.emplace_back(page);
        row.cog.create(&row, labels, identities);
        row.cog->selected = cog_selected;
        row.cog_state = &cogs_[index];
        cogs_[index].rows.assign(rows.begin(), rows.end());
        cogs_[index].mask = 1;
        for (auto* target : cogs_[index].rows)
            target->set_visible(false);
    };
    // Порядок строк повторяет референс.
    checkbox(0x461D3721, u"Remove flashbang effects");
    checkbox(0x623BD4F2, u"Remove smoke grenades");
    checkbox(0x3359E29C, u"Remove fog");
    checkbox(0xFBD4768D, u"Remove skybox");
    slider(0x9B4090D9, u"Transparent walls", 1, 100, 0x25);
    slider(0x8BED781E, u"Transparent props", 1, 100, 0x25);
    auto& brightness = add<ComboBox>(category_, 0x2E5DD918, u"Brightness adjustment",
                                     value<IntegerConfig>(settings, 0x2E5DD918), false, identities);
    brightness.set_options({{u"Off", 0}, {u"Fullbright", 1}, {u"Night mode", 2}});
    brightness.callbacks.push_back({this, brightness_changed}); // 0x433EFA40
    night_color_ = &color(0x2A0B0DF3);
    night_color_->set_visible(false);
    checkbox(0xA8321370, u"Disable post processing");
    checkbox(0x4CBB0E86, u"Disable rendering of teammates");
    checkbox(0xB589F662, u"Disable rendering of ragdolls");
    checkbox(0x3A5285A6, u"Bullet tracers");
    color(0x635F47DE);
    auto& impacts = checkbox(0xD54A1CBD, u"Bullet impacts");
    auto& duration = slider(0x4C044F71, u"", 1, 20, 0x73);
    duration.set_visible(false);
    dependencies_[0] = {&duration, &impacts.tied};
    impacts.tied.next = &dependencies_[0];
    auto& molotovs = checkbox(0xC82CBD3B, u"Modulate harmless molotovs");
    color(0xF9200DEF);
    auto& amount = slider(0x921CAA0A, u"", 0, 100, 0x25);
    amount.set_visible(false);
    dependencies_[1] = {&amount, &molotovs.tied};
    molotovs.tied.next = &dependencies_[1];
    // --- страница Effects с шестерёнками (референс: Override FOV / aspect
    // ratio / scoped view / viewmodel) ---------------------------------------
    auto& fov = slider(0xFC225A4F, u"Override FOV", 1, 135, 0xB0);
    auto& aspect = checkbox(0x8C1F4A62, u"Override aspect ratio");
    auto& aspect_value = slider(0x5D2B7E14, u"", 33, 233, 0x25);
    auto& scoped = checkbox(0x39A6C2F0, u"Override scoped view");
    auto& scoped_value = slider(0x7E40B315, u"", 0, 100, 0x25);
    auto& viewmodel = checkbox(0x2B7D94E1, u"Override viewmodel");
    auto& viewmodel_value = slider(0x4F18A6C3, u"", 54, 68, 0x25);
    cog(fov, 0, {u"Override aspect ratio", u"Override scoped view", u"Override viewmodel"},
        {&aspect, &aspect_value, &scoped, &scoped_value, &viewmodel, &viewmodel_value});
    add<Slider>(category_, 0xCA80F9ED, u"Override zoom FOV", 0, 100,
                value<IntegerConfig>(settings, 0xCA80F9ED), true, 0x25, 1.0f, identities);
    add<ComboBox>(category_, 0x70BA27E0, u"Visual recoil adjustment",
                  value<IntegerConfig>(settings, 0x70BA27E0), false, identities)
        .set_options({{u"Off", 0}, {u"Remove shake", 1}, {u"Remove all", 2}});
    auto& third_person = checkbox(0xD35F8540, u"Force third person");
    third_person.callbacks.push_back({this, alive_camera_changed});
    add<HotkeyWidget>(category_, 0x3685FCE3, value<HotkeyConfig>(settings, 0x3685FCE3), true,
                      identities);
    checkbox(0x264E3E21, u"Force third person (dead)")
        .callbacks.push_back({this, dead_camera_changed});
    // Free look переехал из MISC вслед за эффектами камеры.
    add<Label>(category_, 0, u"Free look", identities);
    add<HotkeyWidget>(category_, 0x77D31850, value<HotkeyConfig>(settings, 0x77D31850), true,
                      identities);
    tab.categories.push_back(&category_);
}
EffectsMenu::~EffectsMenu() {
    std::erase(tab_.categories, &category_);
}

void EffectsMenu::brightness_changed(void* context, Widget& source) { // 0x433B6FB3
    auto& combo = static_cast<ComboBox&>(source);
    static_cast<EffectsMenu*>(context)->night_color_->set_visible(combo.value && *combo.value == 2);
}
void EffectsMenu::alive_camera_changed(void* context, Widget& source) { // 0x433FFD9B / 0x4332C2FB
    auto& checkbox = static_cast<Checkbox&>(source);
    static_cast<EffectsMenu*>(context)->camera_.alive_changed(checkbox.value &&
                                                              *checkbox.value != 0);
}
void EffectsMenu::dead_camera_changed(void* context, Widget&) { // 0x434076B5 / 0x433662E6
    static_cast<EffectsMenu*>(context)->camera_.dead_changed();
}
void EffectsMenu::cog_selected(Widget& owner, PopupMenu& menu, std::uint32_t index) {
    // Выбор в попапе шестерёнки переключает под-настройки под строкой.
    menu.set_selected(index);
    menu.open = false;
    auto& row = static_cast<Widget&>(owner);
    auto* state = row.cog_state;
    if (!state)
        return;
    state->mask = 1U << index;
    for (std::size_t i = 0; i < state->rows.size(); ++i)
        state->rows[i]->set_visible((state->mask & (1U << i)) != 0);
}

} // namespace skeet::ui
