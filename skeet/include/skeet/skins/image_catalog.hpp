#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace skeet::skins {
// Palette metadata describes the schema, not an applied material override.
// Some paint styles use a pre-painted texture and may not honor these colors.
struct PaintPalette {
    std::int32_t style = -1;
    std::array<std::optional<std::array<std::uint8_t, 4>>, 4> colors{};
};
// Display/localization tokens are deliberately not used as image paths.
struct DecalKit {
    std::string name, item_name, material;
    bool patch = false;
};
struct StickerAttributeIds {
    // Zero means missing; IDs are resolved from this installation's schema.
    std::array<std::array<std::uint32_t, 4>, 6> slots{};
};
struct ImageCatalog {
    std::map<std::uint32_t, std::string> items, paints;
    std::map<std::string, std::string> model_images;
    std::map<std::uint32_t, PaintPalette> palettes;
    // Includes graffiti and other sticker-kit types: classification must be
    // resolved before presenting it as an applicable weapon sticker.
    std::map<std::uint32_t, DecalKit> decals;
    StickerAttributeIds sticker_attributes;
};
inline bool valid_image_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > 128) return false;
    for (char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}
inline bool valid_schema_path(std::string_view name) noexcept {
    if (name.empty() || name.size() > 240 || name.front() == '/' || name.find("..") != name.npos) return false;
    for (char c : name) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                              c == '_' || c == '/' || c == '.' || c == '-')) return false;
    return true;
}
inline std::string inventory_image_path(std::string_view path) {
    if (!valid_schema_path(path) || !path.starts_with("econ/")) return {};
    std::string result = "resource/flash/" + std::string(path);
    if (!path.ends_with(".png")) result += ".png";
    return result;
}
// The schema accepts three RGB components or four RGBA components.
// Reject malformed entries rather than guessing or silently clamping them.
inline std::optional<std::array<std::uint8_t, 4>> parse_paint_color(std::string_view text) noexcept {
    std::array<std::uint8_t, 4> result{0, 0, 0, 255};
    unsigned count = 0;
    while (!text.empty()) {
        while (!text.empty() && static_cast<unsigned char>(text.front()) <= ' ') text.remove_prefix(1);
        if (text.empty()) break;
        if (count == result.size()) return {};
        unsigned value = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr == text.data() || value > 255) return {};
        const auto consumed = std::size_t(parsed.ptr - text.data());
        if (consumed < text.size() && static_cast<unsigned char>(text[consumed]) > ' ') return {};
        result[count++] = static_cast<std::uint8_t>(value);
        text.remove_prefix(consumed);
    }
    return count >= 3 ? std::optional{result} : std::nullopt;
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
inline void read_section(SchemaScanner& scanner, std::map<std::uint32_t, std::string>& out,
                         std::map<std::string, std::string>* model_images = nullptr,
                         std::map<std::uint32_t, PaintPalette>* palettes = nullptr,
                         std::map<std::uint32_t, DecalKit>* decals = nullptr,
                         StickerAttributeIds* attributes = nullptr) {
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
        std::string_view name, player_model, world_model, image;
        PaintPalette palette;
        std::string_view item_name, sticker_material, patch_material, attribute_class, stored_integer;
        bool palette_present = false;
        while (depth > 0) {
            const auto token = scanner.next();
            if (token.empty()) return; // malformed block must not publish partial entry
            if (token == "{") { ++depth; continue; }
            if (token == "}") { --depth; continue; }
            const auto field = scanner.next();
            if (field.empty()) return;
            if (field == "{") { ++depth; continue; }
            if (field == "}") return;
            if (depth == 1) {
                if (token == "name") name = field;
                else if (token == "model_player") player_model = field;
                else if (token == "model_world") world_model = field;
                else if (token == "image_inventory") image = field;
                else if (attributes && token == "attribute_class") attribute_class = field;
                else if (attributes && token == "stored_as_integer") stored_integer = field;
                else if (decals && token == "item_name") item_name = field;
                else if (decals && token == "sticker_material") sticker_material = field;
                else if (decals && token == "patch_material") patch_material = field;
                else if (palettes && token == "style") {
                    std::int32_t style = -1;
                    const auto p = std::from_chars(field.data(), field.data() + field.size(), style);
                    if (p.ec == std::errc{} && p.ptr == field.data() + field.size() && style >= 0) {
                        palette.style = style;
                        palette_present = true;
                    }
                } else if (palettes && token.size() == 6 && token.substr(0, 5) == "color" && token[5] >= '0' && token[5] <= '3') {
                    const auto index = std::size_t(token[5] - '0');
                    palette.colors[index] = parse_paint_color(field);
                    palette_present = true;
                }
            }
        }
        if (valid_id && valid_image_name(name)) out.insert_or_assign(id, std::string(name));
        if (valid_id && id && attributes && name.starts_with("sticker slot ")) {
            // Require exact names, classes and storage type; reject similarly
            // named unrelated attributes instead of relying on fixed IDs.
            static constexpr std::array<std::string_view, 4> kinds{"id", "wear", "scale", "rotation"};
            static constexpr std::array<std::string_view, 4> classes{
                "sticker_slot_id", "sticker_slot_wear", "sticker_slot_scale", "sticker_slot_rotation"};
            const auto suffix = name.substr(13);
            if (suffix.size() >= 3 && suffix[0] >= '0' && suffix[0] <= '5' && suffix[1] == ' ') {
                const auto slot = std::size_t(suffix[0] - '0');
                for (std::size_t i = 0; i < kinds.size(); ++i)
                    if (suffix.substr(2) == kinds[i] && attribute_class == classes[i] &&
                        stored_integer == (i == 0 ? "1" : "0"))
                        attributes->slots[slot][i] = id;
            }
        }
        if (valid_id && palettes && palette_present) palettes->insert_or_assign(id, palette);
        if (valid_id && id != 0 && decals && valid_image_name(name)) {
            const auto material = patch_material.empty() ? sticker_material : patch_material;
            // Names and material paths can later be used for lookup; reject
            // unsafe paths, but never interpret localization tokens as paths.
            if (valid_schema_path(material) && item_name.size() <= 256)
                decals->insert_or_assign(id, DecalKit{std::string(name), std::string(item_name),
                                                       std::string(material), !patch_material.empty()});
        }
        if (valid_id && model_images) {
            const auto path = inventory_image_path(image);
            if (!path.empty()) for (auto model : {player_model, world_model})
                if (model.starts_with("models/") && valid_schema_path(model))
                    model_images->insert_or_assign(std::string(model), path);
        }
    }
}
}
inline ImageCatalog parse_image_catalog(std::string_view schema) {
    ImageCatalog result;
    detail::SchemaScanner scanner{schema};
    for (;;) {
        const auto token = scanner.next();
        if (token.empty()) break;
        if (token != "items" && token != "paint_kits" && token != "sticker_kits" && token != "attributes") continue;
        if (scanner.next() != "{") continue;
        // Decals use their own ID namespace, never insert them into paints.
        std::map<std::uint32_t, std::string> unused;
        detail::read_section(scanner, token == "items" ? result.items : token == "paint_kits" ? result.paints : unused,
                             token == "items" ? &result.model_images : nullptr,
                             token == "paint_kits" ? &result.palettes : nullptr,
                             token == "sticker_kits" ? &result.decals : nullptr,
                             token == "attributes" ? &result.sticker_attributes : nullptr);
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
