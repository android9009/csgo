#pragma once
#include "menu_tree.hpp"
#include "popup_menu.hpp"

namespace skeet::ui {
// Полоска «Category» над вкладкой VISUALS (см. референс): четыре иконки,
// каждая включает свою страницу категорий. Виджет живёт в собственном
// контейнере-категории, потому что обычная категория не умеет держать
// постоянную высоту без прокрутки.
class CategorySelector final : public Widget {
public:
    // Позиции иконок в полоске. Порядок совпадает с порядком страниц.
    static constexpr std::size_t page_count = 4;
    CategorySelector() {
        kind = 2;
    }
    CategorySelector(Widget* owner, WidgetIdentities& identities);

    std::int32_t active = 0;
    std::int32_t hovered_page = -1;
    // Страницы задаёт вкладка: видимостью категорий владеет она.
    std::array<std::vector<Category*>, page_count> pages{};
    void (*page_changed)(void*, std::int32_t) = nullptr;
    void* page_changed_context = nullptr;

    void select(std::int32_t page);
    bool mouse(const InputMessage& message, Point cursor) override;
    void draw(RenderQueue& queue, Point origin, std::uint32_t accent) const override;
    void reset_input() override;
    void dpi_changed(float scale, const SliderMetrics& metrics) override;

private:
    Point icon_origin(std::int32_t page) const noexcept;
    float scale_ = 1.0f;
};
} // namespace skeet::ui
