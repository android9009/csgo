#include "skeet/cog.hpp"
#include "skeet/popup_menu.hpp"

namespace skeet::ui {
Cog::Cog() = default;
Cog::~Cog() = default;
Cog::Cog(Cog&&) noexcept = default;
Cog& Cog::operator=(Cog&&) noexcept = default;
void Cog::create(Widget* owner, const std::vector<std::u16string>& pages, WidgetIdentities& ids) {
    menu = std::make_unique<PopupMenu>(owner, pages, ids);
}
std::unique_ptr<PopupMenu> make_cog_popup(Widget* owner, std::vector<std::u16string> pages,
                                          WidgetIdentities& ids) {
    return std::make_unique<PopupMenu>(owner, std::move(pages), ids);
}
} // namespace skeet::ui
