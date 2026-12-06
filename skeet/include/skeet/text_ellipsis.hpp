#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace skeet::ui {
// Measure with the renderer's glyph advances, reserving room for three dots.
// The callback returns the width of a single UTF-16 code unit.
template <class Advance>
std::u16string single_line_ellipsis(std::u16string_view text, std::int32_t max_width,
                                    Advance advance) {
    if (max_width <= 0) return {};
    std::u16string clean(text);
    for (auto& ch : clean)
        if (ch == u'\n' || ch == u'\r') ch = u' ';
    std::int64_t width = 0;
    for (auto ch : clean) width += advance(ch);
    // The renderer clips a glyph whose right edge equals the limit.
    if (width < max_width) return clean;
    const auto dots_width = std::int64_t(advance(u'.')) * 3;
    if (dots_width >= max_width) return {};
    std::u16string result;
    std::int64_t used = 0;
    for (std::size_t i = 0; i < clean.size(); ++i) {
        const char16_t ch = clean[i];
        const bool pair = ch >= 0xd800 && ch <= 0xdbff && i + 1 < clean.size() &&
                          clean[i + 1] >= 0xdc00 && clean[i + 1] <= 0xdfff;
        const auto n = pair ? 2u : 1u;
        const auto w = std::int64_t(advance(ch)) + (pair ? advance(clean[i + 1]) : 0);
        if (used + w + dots_width >= max_width) break;
        result.append(clean, i, n);
        used += w;
        if (pair) ++i;
    }
    result += u"...";
    return result;
}
}
