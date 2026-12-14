#pragma once
#include "skeet/core.hpp"
#include "skeet/render_queue.hpp"
#include "skeet/engine/scene_queries.hpp"
#include "skeet/players/state.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace skeet::skins {
class NativeCatalog;
}
namespace skeet::ui {
class IconCache;

// A separate preview panel drawn immediately to the right of the main menu
// window. It owns one slot per player: enemies first, then teammates, then the
// local player. Each slot shows the player's actual agent/skin thumbnail, so
// every player keeps their own preview instead of a shared team icon.
class PlayerPreviewPanel {
public:
    struct Slot {
        std::int32_t index = 0;
        std::int32_t team = 0;
        std::int32_t health = 0;
        bool local = false;
        bool alive = true;
        std::string model_path;
        std::u16string name;
        std::uint32_t texture = UINT32_MAX;
        std::int32_t image_width = 0;
        std::int32_t image_height = 0;
    };

    PlayerPreviewPanel(engine::SceneQueries& queries, skins::NativeCatalog& catalog,
                       IconCache& icons, players::Bindings& bindings);
    ~PlayerPreviewPanel();
    PlayerPreviewPanel(const PlayerPreviewPanel&) = delete;
    PlayerPreviewPanel& operator=(const PlayerPreviewPanel&) = delete;

    // `origin` is the panel's top-left corner, `height` matches the main menu
    // window. Slots are laid out two per row, never overlapping the header.
    void draw(RenderQueue& queue, Point origin, std::int32_t height, float scale,
              std::uint32_t accent);
    std::size_t size() const noexcept {
        return slots_.size();
    }

private:
    void refresh();
    bool load_icon(Slot& slot, bool& budget);
    void draw_slot(RenderQueue& queue, const Slot& slot, const Rectangle& bounds, int inset,
                   int preview, float scale, std::uint32_t accent,
                   std::int32_t local_team) const;

    engine::SceneQueries& queries_;
    skins::NativeCatalog& catalog_;
    IconCache& icons_;
    players::Bindings& bindings_;
    std::int32_t local_team_ = 0;
    std::vector<Slot> slots_;
};

} // namespace skeet::ui
