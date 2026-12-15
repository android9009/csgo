#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace skeet::ui {
class FontRuntime;
struct GlyphMetrics {
    std::int32_t advance_first = 0;
    std::int32_t advance_second = 0;
};
struct GlyphCache {
    void* context;
    bool (*prepare)(void*, char16_t);
    std::int32_t (*height)(void*) = nullptr;
    bool (*metrics)(void*, char16_t, GlyphMetrics&) = nullptr;
    std::int32_t (*internal_leading)(void*) = nullptr;
    std::int32_t (*ascent)(void*) = nullptr;
    FontRuntime* runtime = nullptr;
};
struct FontLink {
    GlyphCache* cache = nullptr;
    FontLink* next = nullptr;
};
using FontSet = std::array<FontLink, 7>;
struct HeightCacheEntry {
    const void* cache = nullptr;
    const void* context = nullptr;
    float scale = 0.0f;
    std::int32_t height = 0;
    bool valid = false;
};
struct FontBackend {
    float scale = 1.0f;
    FontSet default_fonts;
    FontSet scaled_fonts;
    // Per-slot metric memo. Entries are keyed by the provider/context pointers so
    // a font replacement invalidates them; the scale guards the two font sets.
    std::array<HeightCacheEntry, 7> default_heights;
    std::array<HeightCacheEntry, 7> scaled_heights;
};
FontSet& select_fonts(FontBackend& backend, std::uint32_t flags) noexcept;
void prepare_glyphs(FontBackend* backend, std::u16string_view text, std::uint32_t flags);
} // namespace skeet::ui
