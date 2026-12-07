#pragma once
#include <charconv>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace skeet::skins {
// Extract only the item and paint internal names needed for CS:GO inventory
// image paths. Display/localization tokens are deliberately not used as paths.
struct ImageCatalog {
    std::map<std::uint32_t, std::string> items, paints;
};
inline bool valid_image_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > 128) return false;
    for (char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}
namespace detail {
struct SchemaScanner {
    std::string_view source;
    std::size_t cursor = 0;
    std::string_view next() noexcept {
        for (;;) {
            while (cursor < source.size() && static_cast<unsigned char>(source[cursor]) <= ' ') ++cursor;
            if (cursor + 1 < source.size() && source[cursor] == '/' && source[cursor + 1] == '/') {
                while (cursor < source.size() && source[cursor] != '\n') ++cursor;
            } else break;
        }
        if (cursor == source.size()) return {};
        if (source[cursor] == '{' || source[cursor] == '}') return source.substr(cursor++, 1);
        if (source[cursor] == '"') {
            const auto start = ++cursor;
            while (cursor < source.size() && source[cursor] != '"') {
                if (source[cursor] == '\\' && cursor + 1 < source.size()) ++cursor;
                ++cursor;
            }
            if (cursor == source.size()) return {};
            auto result = source.substr(start, cursor - start);
            ++cursor;
            return result;
        }
        const auto start = cursor;
        while (cursor < source.size() && static_cast<unsigned char>(source[cursor]) > ' ' &&
               source[cursor] != '{' && source[cursor] != '}') ++cursor;
        return source.substr(start, cursor - start);
    }
};
inline void read_section(SchemaScanner& scanner, std::map<std::uint32_t, std::string>& out) {
    for (;;) {
        const auto key = scanner.next();
        if (key.empty() || key == "}") return;
        const auto value = scanner.next();
        if (value.empty()) return;
        if (value != "{") continue;
        std::uint32_t id = 0;
        const auto parsed = std::from_chars(key.data(), key.data() + key.size(), id);
        const bool valid_id = parsed.ec == std::errc{} && parsed.ptr == key.data() + key.size();
        int depth = 1;
        std::string_view name;
        while (depth > 0) {
            const auto token = scanner.next();
            if (token.empty()) return; // malformed block must not publish partial entry
            if (token == "{") { ++depth; continue; }
            if (token == "}") { --depth; continue; }
            const auto field = scanner.next();
            if (field.empty()) return;
            if (field == "{") { ++depth; continue; }
            if (field == "}") return;
            if (depth == 1 && token == "name") name = field;
        }
        if (valid_id && valid_image_name(name)) out.insert_or_assign(id, std::string(name));
    }
}
}
inline ImageCatalog parse_image_catalog(std::string_view schema) {
    ImageCatalog result;
    detail::SchemaScanner scanner{schema};
    for (;;) {
        const auto token = scanner.next();
        if (token.empty()) break;
        if (token != "items" && token != "paint_kits") continue;
        if (scanner.next() != "{") continue;
        detail::read_section(scanner, token == "items" ? result.items : result.paints);
    }
    return result;
}
inline std::string base_image_path(std::string_view item) {
    if (!valid_image_name(item)) return {};
    return "resource/flash/econ/weapons/base_weapons/" + std::string(item) + ".png";
}
inline std::string finish_image_path(std::string_view item, std::string_view paint,
                                     std::string_view suffix = "_light_large.png") {
    if (!valid_image_name(item) || !valid_image_name(paint) ||
        (suffix != "_light_large.png" && suffix != "_light.png" &&
         suffix != "_medium.png" && suffix != "_large.png")) return {};
    return "resource/flash/econ/default_generated/" + std::string(item) + "_" + std::string(paint) + std::string(suffix);
}
} // namespace skeet::skins
