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

inline constexpr GameCatalogEntry kGameCatalog[] = {
    {"neverlose", "Neverlose", GameArt::Neverlose},
    {"skeet", "Skeet", GameArt::Skeet},
    {nullptr, "Valorant", GameArt::Valorant},
    {nullptr, "Apex Legends", GameArt::Apex},
};

inline constexpr int kGameCatalogCount = static_cast<int>(std::size(kGameCatalog));

inline GameArt ArtForGameId(std::string_view id) {
    for (const auto& e : kGameCatalog) {
        if (e.id && id == e.id) return e.art;
    }
    return GameArt::Neverlose;
}

} // namespace nl::ui
