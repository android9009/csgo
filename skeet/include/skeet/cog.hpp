#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace skeet::ui {
class PopupMenu;
class Widget;
struct WidgetIdentities;
// Строки, которыми управляет шестерёнка строки: их видимостью владеет меню,
// потому что Widget отвечает только за саму иконку и попап.
struct CogState {
    std::vector<Widget*> rows;
    std::uint32_t mask = 0;
};
// Определение попапа живёт в *cog.cpp: widgets.hpp не должен тянуть
// popup_menu.hpp во все таблицы виджетов (там нужен полный тип unique_ptr).
class Cog {
public:
    Cog();
    ~Cog();
    Cog(const Cog&) = delete;
    Cog& operator=(const Cog&) = delete;
    Cog(Cog&&) noexcept;
    Cog& operator=(Cog&&) noexcept;
    void create(Widget* owner, const std::vector<std::u16string>& pages, WidgetIdentities& ids);
    explicit operator bool() const noexcept {
        return menu != nullptr;
    }
    PopupMenu* operator->() const noexcept {
        return menu.get();
    }
    PopupMenu& operator*() const noexcept {
        return *menu;
    }
    std::unique_ptr<PopupMenu> menu;
};
// Нативная часть шестерёнки: popup принадлежит строке, но его тип скрыт.
std::unique_ptr<PopupMenu> make_cog_popup(Widget* owner, std::vector<std::u16string> pages,
                                          WidgetIdentities& ids);
} // namespace skeet::ui
