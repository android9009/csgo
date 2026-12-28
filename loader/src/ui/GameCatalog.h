#pragma once
#include <iterator>
#include <string_view>

namespace nl::ui {

// Artwork slot of a card. The first two are the injectable cheats; the rest are
// placeholders whose cards stay dimmed behind the blur.
enum class GameArt {
    Neverlose,
    Skeet,
    Valorant,
    Apex,
};

struct GameCatalogEntry {
    const char* id;         // product id in the store, null for "coming soon"
    const char* fallbackName;
    GameArt art;
};

// Only the cheats the loader can inject. The old "coming soon" placeholders are
// gone: their cards were drawn through a blur overlay that ended up covering the
// real cards, and there is nothing to wait for there anyway.
inline constexpr GameCatalogEntry kGameCatalog[] = {
    {"neverlose", "Neverlose", GameArt::Neverlose},
    {"skeet", "Skeet", GameArt::Skeet},
};

inline constexpr int kGameCatalogCount = static_cast<int>(std::size(kGameCatalog));

inline GameArt ArtForGameId(std::string_view id) {
    for (const auto& e : kGameCatalog) {
        if (e.id && id == e.id) return e.art;
    }
    return GameArt::Neverlose;
}

} // namespace nl::ui
