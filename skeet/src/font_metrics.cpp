#include "skeet/font_metrics.hpp"
#include <stdexcept>

namespace skeet::ui {
std::int32_t font_height(FontBackend& backend, std::uint32_t index) { // 0x4334113A / 0x4336C370
    const auto scaled = backend.scale != 1.0f;
    auto& fonts = scaled ? backend.scaled_fonts : backend.default_fonts;
    if (index >= fonts.size())
        throw std::out_of_range("Font metric index exceeds native font roots");
    const auto* cache = fonts[index].cache;
    if (!cache)
        return 0;
    auto& entries = scaled ? backend.scaled_heights : backend.default_heights;
    auto& entry = entries[index];
    if (entry.valid && entry.cache == cache && entry.context == cache->context &&
        entry.scale == backend.scale)
        return entry.height;
    if (!cache->height)
        throw std::logic_error("Font provider has no height callback");
    // Height is a property of the provider and the requested scale, not of the
    // frame; player overlays ask for the same two slots on every entity.
    entry = HeightCacheEntry{cache, cache->context, backend.scale, cache->height(cache->context), true};
    return entry.height;
}
} // namespace skeet::ui
