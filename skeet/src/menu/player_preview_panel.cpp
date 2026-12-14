#include "skeet/menu/player_preview_panel.hpp"
#include "skeet/gui_layout.hpp"
#include "skeet/misc/runtime.hpp"
#include "skeet/esp/player_overlay.hpp"
#include "skeet/render/icon_cache.hpp"
#include "skeet/skins/native_catalog.hpp"
#include "skeet/skins/image_catalog.hpp"
#include "skeet/menu/window_render.hpp"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace skeet::ui {
namespace {
template <class T> T read(const void* object, std::ptrdiff_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
} // namespace

PlayerPreviewPanel::PlayerPreviewPanel(engine::SceneQueries& queries, skins::NativeCatalog& catalog,
                                       IconCache& icons, players::Bindings& bindings)
    : queries_(queries), catalog_(catalog), icons_(icons), bindings_(bindings) {}

PlayerPreviewPanel::~PlayerPreviewPanel() = default;

void PlayerPreviewPanel::refresh() {
    slots_.clear();
    auto* engine_object = bindings_.engine_instance();
    auto* local_player = bindings_.local_player_instance();
    auto* entity_list = bindings_.entity_list_instance();
    const void* resource = bindings_.resource_instance();
    if (!engine_object || !local_player || !entity_list || !resource)
        return;
    if (!engine::invoke<bool>(engine_object, 26))
        return;
    local_team_ = read<std::int32_t>(local_player, bindings_.local_team_offset());
    const auto local_index = engine::invoke<std::int32_t>(engine_object, 12);
    const auto limit = bindings_.client_limit();
    if (limit <= 0 || limit > 64)
        return;
    std::vector<Slot> enemies, teammates, locals;
    enemies.reserve(std::size_t(limit));
    teammates.reserve(std::size_t(limit));
    locals.reserve(1);
    bool budget = true;
    for (std::int32_t index = 1; index <= limit; ++index) {
        if (!read<std::uint8_t>(resource, bindings_.connected_offset() + index))
            continue;
        const auto team = read<std::int32_t>(resource, bindings_.team_offset() + index * 4);
        if (team != 2 && team != 3)
            continue;
        misc::PlayerInfo info;
        if (!engine::invoke<bool>(engine_object, 8, index, &info) || info.is_hltv())
            continue;
        auto* entity = engine::invoke<void*>(entity_list, 3, index);
        if (!entity)
            continue;
        Slot slot;
        slot.index = index;
        slot.team = team;
        slot.local = index == local_index;
        slot.health = engine::invoke<std::int32_t>(entity, 122);
        slot.alive = slot.health > 0;
        const auto* utf8 = info.name();
        slot.name = utf8 ? esp::player_name(std::string_view(utf8)) : std::u16string{};
        if (slot.name.empty())
            slot.name = u"?";
        // IClientRenderable::GetStudioModel returns the studio model; the
        // model-info slot 3 turns that handle back into its path. This mirrors
        // the weapon-model lookup already used by the entity command owner.
        auto* renderable = read<void*>(entity, 4);
        auto* model = renderable ? engine::invoke<void*>(renderable, 8) : nullptr;
        const char* path = nullptr;
        if (model && queries_.model_info())
            path = engine::invoke<const char*>(queries_.model_info(), 3, model);
        if (path && *path)
            slot.model_path = path;
        if (slot.model_path.empty()) {
            // Fall back to the team's default agent when the live model handle
            // is unavailable (e.g. during a spawn transition).
            const auto paths = catalog_.agent_paths(team);
            if (!paths.empty())
                slot.model_path = paths.front();
        }
        load_icon(slot, budget);
        if (slot.local)
            locals.push_back(std::move(slot));
        else if (team == local_team_)
            teammates.push_back(std::move(slot));
        else
            enemies.push_back(std::move(slot));
    }
    slots_.reserve(enemies.size() + teammates.size() + locals.size());
    slots_.insert(slots_.end(), std::make_move_iterator(enemies.begin()),
                  std::make_move_iterator(enemies.end()));
    slots_.insert(slots_.end(), std::make_move_iterator(teammates.begin()),
                  std::make_move_iterator(teammates.end()));
    slots_.insert(slots_.end(), std::make_move_iterator(locals.begin()),
                  std::make_move_iterator(locals.end()));
}

bool PlayerPreviewPanel::load_icon(Slot& slot, bool& budget) {
    std::string icon;
    const auto& images = catalog_.image_catalog().model_images;
    if (!slot.model_path.empty()) {
        const auto found = images.find(slot.model_path);
        if (found != images.end())
            icon = found->second;
    }
    if (icon.empty()) {
        std::string stem;
        const auto slash = slot.model_path.find_last_of('/');
        const auto dot = slot.model_path.find_last_of('.');
        if (slash != std::string::npos && dot != std::string::npos && dot > slash + 1)
            stem = slot.model_path.substr(slash + 1, dot - slash - 1);
        if (skins::valid_image_name(stem)) {
            icon = "resource/flash/econ/characters/customplayer_" + stem + ".png";
            CachedIcon image;
            if (icons_.load_skin_image(icon, budget, image) && image.width > 0 &&
                image.height > 0) {
                slot.texture = std::uint32_t(image.texture);
                slot.image_width = image.width;
                slot.image_height = image.height;
                return true;
            }
            icon = "resource/flash/econ/characters/" + stem + ".png";
        }
    }
    CachedIcon image;
    if (icon.empty() || !icons_.load_skin_image(icon, budget, image) || image.width <= 0 ||
        image.height <= 0)
        return false;
    slot.texture = std::uint32_t(image.texture);
    slot.image_width = image.width;
    slot.image_height = image.height;
    return true;
}

void PlayerPreviewPanel::draw(RenderQueue& queue, Point origin, std::int32_t height, float scale,
                              std::uint32_t accent) {
    icons_.begin_skin_image_frame();
    refresh();
    if (slots_.empty())
        return;
    const auto px = [scale](float value) { return std::max(1, round_layout_coordinate(value * scale)); };
    // One tab is about 75 px wide; keep the panel close to that column while
    // leaving room for a readable label under each agent.
    const int width = std::max(88, round_layout_coordinate(92.0f * scale));
    const int panel_height = std::max(80, height);
    const Rectangle panel{origin.x, origin.y, width, panel_height};
    draw_window_frame(queue, {panel, UINT32_MAX});
    draw_window_accent(queue, {panel, UINT32_MAX});
    queue.text(panel.x + px(10), panel.y + px(30), 0xc8ffffffu, 0x18, 0, u"ПРЕВЬЮ ИГРОКОВ");
    const int header = px(44);
    const int pad = px(8);
    const int gap = px(6);
    const int inset = px(3);
    const int label_height = px(18);
    const Rectangle inner{panel.x + pad, panel.y + header, panel.width - pad * 2,
                           panel.height - header - pad};
    if (inner.width <= 0 || inner.height <= 0)
        return;
    const int minimum_row = std::max(52, round_layout_coordinate(58.0f * scale));
    int rows = std::max(1, std::min<int>(slots_.size(), int((inner.height + gap) /
                                                            (minimum_row + gap))));
    int footer = 0;
    if (slots_.size() > std::size_t(rows)) {
        footer = px(20);
        rows = std::max(1, std::min<int>(slots_.size(),
                                        int((inner.height - footer + gap) / (minimum_row + gap))));
    }
    const int available = inner.height - footer;
    if (available <= 0)
        return;
    const int row_height = (available - gap * (rows - 1)) / rows;
    const int preview = std::max(8, std::min(inner.width - inset * 2,
                                             row_height - label_height - inset * 2));
    for (std::size_t index = 0; index < std::size_t(rows); ++index) {
        const Rectangle bounds{inner.x, inner.y + int(index) * (row_height + gap), inner.width,
                               row_height};
        draw_slot(queue, slots_[index], bounds, inset, preview, scale, accent, local_team_);
    }
    if (footer) {
        const auto overflow =
            esp::player_name(std::to_string(int(slots_.size() - std::size_t(rows))));
        queue.text(inner.x + inner.width / 2, inner.y + inner.height - footer / 2,
                   0xc8ffffffu, 0x18, 0, std::u16string(u"+") + overflow);
    }
}

void PlayerPreviewPanel::draw_slot(RenderQueue& queue, const Slot& slot, const Rectangle& bounds,
                                   int inset, int preview, float scale, std::uint32_t accent,
                                   std::int32_t local_team) const {
    const auto px = [scale](float value) { return std::max(1, round_layout_coordinate(value * scale)); };
    const std::uint32_t border =
        slot.local ? accent : (slot.team == local_team ? 0xff5a8affu : 0xffff5a5au);
    queue.rectangle_outline({bounds.x, bounds.y, bounds.width, bounds.height, border}, 1);
    queue.rectangle({bounds.x + 1, bounds.y + 1, bounds.width - 2, bounds.height - 2, 0xff171717});
    const int tag_height = px(14);
    const int preview_x = bounds.x + (bounds.width - preview) / 2;
    const int area_height = std::max(8, preview - tag_height);
    if (slot.texture != UINT32_MAX && slot.image_width > 0 && slot.image_height > 0) {
        const float fit = std::min(float(preview) / float(slot.image_width),
                                   float(area_height) / float(slot.image_height));
        const int width = std::max(1, int(slot.image_width * fit));
        const int height = std::max(1, int(slot.image_height * fit));
        queue.texture({preview_x + (preview - width) / 2,
                       bounds.y + inset + tag_height + (area_height - height) / 2,
                       slot.texture, slot.alive ? 0xffffffffu : 0x80ffffffu, 0, 0,
                       slot.image_width, slot.image_height, 0, fit});
    }
    queue.text(bounds.x + bounds.width / 2, bounds.y + bounds.height - px(16), 0xc8ffffffu, 0x18,
               0, slot.name);
    const int bar_y = bounds.y + bounds.height - px(5);
    const int bar_width = bounds.width - inset * 2;
    queue.rectangle({bounds.x + inset, bar_y, bar_width, 3, 0x66000000u});
    const int filled = bar_width * std::clamp(slot.health, 0, 100) / 100;
    if (filled > 0)
        queue.rectangle({bounds.x + inset, bar_y, filled, 3,
                         slot.alive ? 0xff50e178u : 0xff808080u});
    const std::uint32_t tag_color = slot.local ? accent : (slot.team == 2 ? 0xff8ab4ffu : 0xffff8a8au);
    queue.text(bounds.x + inset, bounds.y + inset, tag_color, 0x14, 0,
               slot.local ? u"YOU" : (slot.team == 2 ? u"CT" : u"T"));
}

} // namespace skeet::ui
