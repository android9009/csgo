#include "skeet/category_selector.hpp"
#include <bit>
#include <stdexcept>

namespace skeet::ui {
namespace {
using i32 = std::int32_t;
i32 add(i32 a, i32 b) noexcept {
    return std::bit_cast<i32>(std::uint32_t(a) + std::uint32_t(b));
}
i32 sub(i32 a, i32 b) noexcept {
    return std::bit_cast<i32>(std::uint32_t(a) - std::uint32_t(b));
}
i32 mul(i32 a, i32 b) noexcept {
    return std::bit_cast<i32>(std::uint32_t(a) * std::uint32_t(b));
}
i32 scale(float value, i32 base) noexcept {
    return i32(float(base) * value);
}
// Иконки нарисованы прямоугольниками и кругами: в рендерере нет ни текстур
// интерфейса, ни шрифтовых глифов под эти символы (см. референс: игрок с
// щитом, игрок с «+», глобус, глаз).
void paint_player(RenderQueue& queue, Point p, i32 s, std::uint32_t color, bool shield) {
    queue.circle({add(p.x, s / 2), add(p.y, s / 5), color, float(s) / 6.0f, 0.0f, 1.0f});
    queue.rectangle({add(p.x, s / 4), add(p.y, s / 3), s / 2, add(s / 2, -s / 8), color});
    if (shield)
        queue.circle_outline({add(p.x, add(s, -s / 4)), add(p.y, s / 2), color, float(s) / 5.0f,
                              0.0f, 1.0f, 2.0f});
}
void paint_globe(RenderQueue& queue, Point p, i32 s, std::uint32_t color) {
    const auto center = add(p.x, s / 2), middle = add(p.y, s / 2);
    queue.circle_outline({center, middle, color, float(s) / 2.0f, 0.0f, 1.0f, 2.0f});
    queue.rectangle({center, sub(middle, 1), s / 2, 2, color});
    queue.rectangle({sub(sub(center, s / 4), 1), middle, 2, s / 2, color});
    queue.rectangle({center, middle, s / 4, 2, color});
}
void paint_eye(RenderQueue& queue, Point p, i32 s, std::uint32_t color) {
    const auto center = add(p.x, s / 2), middle = add(p.y, s / 2);
    queue.circle_outline({center, middle, color, float(s) / 3.0f, 0.0f, 1.0f, 2.0f});
    queue.circle({center, middle, color, float(s) / 8.0f, 0.0f, 1.0f});
    queue.rectangle({p.x, sub(middle, 1), s / 4, 2, color});
    queue.rectangle({add(p.x, s - s / 4), sub(middle, 1), s / 4, 2, color});
}
} // namespace

CategorySelector::CategorySelector(Widget* owner, WidgetIdentities& identities)
    : Widget(owner, u"Category", 2, false, identities) {
    enabled = true;
    geometry.horizontal_offset = 0;
    geometry.default_size = {200, 56};
    geometry.bounds.width = 200;
    geometry.bounds.height = 56;
}
Point CategorySelector::icon_origin(std::int32_t page) const noexcept {
    // Иконки распределены по всей ширине полоски четырьмя равными слотами
    // (в референсе между ними ~65 px при ширине категории ~660 px).
    const auto size = scale(scale_, 24);
    const auto slot = geometry.bounds.width / std::int32_t(page_count);
    const auto x = sub(add(mul(page, slot), slot / 2), size / 2);
    const auto y = sub(geometry.bounds.height / 2, size / 2);
    return {x, y};
}
void CategorySelector::select(std::int32_t page) {
    if (page < 0 || page >= std::int32_t(page_count))
        throw std::out_of_range("VISUALS category page is out of range");
    if (page == active)
        return;
    active = page;
    for (std::size_t i = 0; i < page_count; ++i)
        for (auto* category : pages[i])
            category->set_visible(std::size_t(page) == i);
    if (page_changed)
        page_changed(page_changed_context, page);
}
void CategorySelector::reset_input() {
    Widget::reset_input();
    hovered_page = -1;
}
bool CategorySelector::mouse(const InputMessage& message, Point cursor) {
    const auto size = scale(scale_, 24);
    std::int32_t page = -1;
    for (std::size_t i = 0; i < page_count; ++i) {
        const auto origin = icon_origin(std::int32_t(i));
        if (cursor.x >= origin.x && cursor.x <= add(origin.x, size) && cursor.y >= origin.y &&
            cursor.y <= add(origin.y, size)) {
            page = std::int32_t(i);
            break;
        }
    }
    if (message.message == 0x200)
        hovered_page = page;
    if (message.message == 0x201 && page >= 0) {
        select(page);
        return true;
    }
    return false;
}
void CategorySelector::draw(RenderQueue& queue, Point origin, std::uint32_t accent) const {
    const auto position = Point{add(origin.x, geometry.bounds.x), add(origin.y, geometry.bounds.y)};
    const auto size = scale(scale_, 24);
    for (std::size_t i = 0; i < page_count; ++i) {
        const auto tint = std::int32_t(i) == active ? accent
                            : std::int32_t(i) == hovered_page ? 0xc8ffffffU
                                                              : 0x64ffffffU;
        const auto icon = icon_origin(std::int32_t(i));
        const Point placed{add(position.x, icon.x), add(position.y, icon.y)};
        switch (i) {
        case 0:
            paint_player(queue, placed, size, tint, true);
            break;
        case 1:
            paint_player(queue, placed, size, tint, false);
            queue.rectangle({add(placed.x, add(size, -size / 3)), add(placed.y, size / 8), size / 4, 2,
                             tint});
            queue.rectangle({add(placed.x, add(size, -size / 3)), add(placed.y, size / 8), 2,
                             size / 3, tint});
            break;
        case 2:
            paint_globe(queue, placed, size, tint);
            break;
        default:
            paint_eye(queue, placed, size, tint);
            break;
        }
    }
}
void CategorySelector::dpi_changed(float scale_value, const SliderMetrics&) {
    scale_ = scale_value;
    geometry.bounds.height = geometry.default_size.y = scale(scale_value, 56);
}
} // namespace skeet::ui
