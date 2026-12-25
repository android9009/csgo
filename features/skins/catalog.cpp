#include "catalog.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace skin_catalog
{
	namespace
	{
		struct catalog_data
		{
			std::map< int, std::vector< int > > weapon_paints{};
			std::map< int, item_info > items{};
			std::map< int, paint_kit_info > paints{};
			std::map< std::pair< int, int >, std::string > icons{};
		};

		catalog_data data{};
		bool is_loaded = false;

		class tokenizer
		{
		public:
			explicit tokenizer(std::string_view source) : source_(source) {}

			std::string next()
			{
				skip_space_and_comments();
				if (cursor_ >= source_.size())
					return {};

				const char c = source_[cursor_];
				if (c == '{' || c == '}')
				{
					++cursor_;
					return std::string(1, c);
				}

				if (c == '"')
				{
					++cursor_;
					std::string result;
					while (cursor_ < source_.size())
					{
						char current = source_[cursor_++];
						if (current == '"')
							return result;
						if (current == '\\' && cursor_ < source_.size())
						{
							const char escaped = source_[cursor_++];
							result.push_back(escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped);
						}
						else
							result.push_back(current);
					}
					return result;
				}

				const auto begin = cursor_;
				while (cursor_ < source_.size())
				{
					const char current = source_[cursor_];
					if (current <= ' ' || current == '{' || current == '}' || current == '"')
						break;
					++cursor_;
				}
				return std::string(source_.substr(begin, cursor_ - begin));
			}

		private:
			void skip_space_and_comments()
			{
				for (;;)
				{
					while (cursor_ < source_.size() && static_cast< unsigned char >(source_[cursor_]) <= ' ')
						++cursor_;
					if (cursor_ + 1 >= source_.size() || source_[cursor_] != '/' || source_[cursor_ + 1] != '/')
						return;
					while (cursor_ < source_.size() && source_[cursor_] != '\n')
						++cursor_;
				}
			}

			std::string_view source_{};
			std::size_t cursor_{};
		};

		bool parse_int(std::string_view text, int& value)
		{
			if (text.empty())
				return false;
			const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
			return result.ec == std::errc{} && result.ptr == text.data() + text.size();
		}

		bool parse_uint(std::string_view text, std::uint32_t& value)
		{
			if (text.empty() || text.front() == '-')
				return false;
			const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
			return result.ec == std::errc{} && result.ptr == text.data() + text.size();
		}

		void skip_block(tokenizer& tokens)
		{
			// The opening brace has already been consumed.
			int depth = 1;
			while (depth > 0)
			{
				const auto token = tokens.next();
				if (token.empty())
					return;
				if (token == "{")
					++depth;
				else if (token == "}")
					--depth;
			}
		}

		bool parse_color(std::string_view text, std::array< std::uint8_t, 4 >& result)
		{
			std::array< std::uint8_t, 4 > parsed_color{ 255, 255, 255, 255 };
			int count = 0;
			while (!text.empty())
			{
				while (!text.empty() && static_cast< unsigned char >(text.front()) <= ' ')
					text.remove_prefix(1);
				if (text.empty())
					break;
				if (count == 4)
					return false;

				int value = 0;
				const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
				if (parsed.ec != std::errc{} || parsed.ptr == text.data() || value < 0 || value > 255)
					return false;
				const auto consumed = static_cast< std::size_t >(parsed.ptr - text.data());
				if (consumed < text.size() && static_cast< unsigned char >(text[consumed]) > ' ')
					return false;
				parsed_color[static_cast< std::size_t >(count++)] = static_cast< std::uint8_t >(value);
				text.remove_prefix(consumed);
			}

			// Paint-kit colors are RGB or RGBA. Do not turn a truncated or
			// malformed value into a seemingly valid white/black material.
			if (count < 3)
				return false;
			result = parsed_color;
			return true;
		}

		bool valid_image_name(std::string_view name)
		{
			if (name.empty() || name.size() > 128)
				return false;
			return std::all_of(name.begin(), name.end(), [](char c)
			{
				return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
			});
		}

		bool valid_icon_path(std::string_view path)
		{
			if (path.empty() || path.size() > 240 || path.front() == '/' || path.find("..") != std::string_view::npos)
				return false;
			return std::all_of(path.begin(), path.end(), [](char c)
			{
				return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '/' || c == '.' || c == '-';
			});
		}

		void add_paint_mapping(std::uint32_t packed, const std::string& icon_path = {})
		{
			if (packed == 0 || packed == 0xFFFFFFFFu)
				return;
			const int item = static_cast< int >((packed >> 16) & 0xFFFFu);
			const int paint = static_cast< int >((packed >> 2) & 0x3FFFu);
			if (item <= 0 || paint <= 0 || paint == 9001)
				return;

			auto& paints = data.weapon_paints[item];
			if (std::find(paints.begin(), paints.end(), paint) == paints.end())
				paints.push_back(paint);

			if (!valid_icon_path(icon_path))
				return;
			const auto key = std::make_pair(item, paint);
			auto found = data.icons.find(key);
			const bool light = icon_path.size() >= 6 && icon_path.compare(icon_path.size() - 6, 6, "_light") == 0;
			const bool old_light = found != data.icons.end() && found->second.size() >= 6
				&& found->second.compare(found->second.size() - 6, 6, "_light") == 0;
			if (found == data.icons.end() || (light && !old_light))
				data.icons[key] = icon_path;
		}

		void parse_named_section(tokenizer& tokens, bool paints)
		{
			for (;;)
			{
				const auto key = tokens.next();
				if (key.empty() || key == "}")
					return;
				if (tokens.next() != "{")
					continue;

				int id = 0;
				const bool valid_id = parse_int(key, id);
				item_info item{};
				paint_kit_info paint{};
				std::string name;
				std::array< std::uint8_t, 4 > color{ 255, 255, 255, 255 };
				bool color_present = false;
				bool color_valid = true;
				for (;;)
				{
					const auto field = tokens.next();
					if (field.empty() || field == "}")
						break;
					const auto value = tokens.next();
					if (value.empty())
						return;
					if (value == "{")
					{
						skip_block(tokens);
						continue;
					}
					if (field == "name")
						name = value;
					else if (!paints && field == "item_name")
						item.label = value;
					else if (!paints && field == "prefab")
						item.prefab = value;
					else if (!paints && field == "model_player")
						item.model_player = value;
					else if (!paints && field == "model_world")
						item.model_world = value;
					else if (paints && field == "color0")
					{
						color_present = true;
						color_valid = parse_color(value, color);
					}
				}

				if (!valid_id)
					continue;
				if (paints)
				{
					auto found = data.paints.find(id);
					if (found == data.paints.end())
					{
						// A repeated section may contain only a subset of the
						// original fields. Never replace a complete entry with an
						// empty one, and never invent a color for a bad value.
						if (name.empty() || (color_present && !color_valid))
							continue;
						paint.id = id;
						paint.name = name;
						paint.color = color;
						data.paints.emplace(id, std::move(paint));
					}
					else
					{
						auto& current = found->second;
						if (!name.empty())
							current.name = name;
						if (color_present && color_valid)
							current.color = color;
					}
				}
				else
				{
					auto found = data.items.find(id);
					if (found == data.items.end())
					{
						if (name.empty())
							continue;
						item.id = id;
						item.name = name;
						data.items.emplace(id, std::move(item));
					}
					else
					{
						// items_game.txt is assembled from many sections. Merge
						// repeated IDs field-by-field instead of erasing model
						// paths or labels supplied by an earlier section.
						auto& current = found->second;
						if (!name.empty())
							current.name = name;
						if (!item.label.empty())
							current.label = std::move(item.label);
						if (!item.prefab.empty())
							current.prefab = std::move(item.prefab);
						if (!item.model_player.empty())
							current.model_player = std::move(item.model_player);
						if (!item.model_world.empty())
							current.model_world = std::move(item.model_world);
					}
				}
			}
		}

		std::string parse_icon_block(tokenizer& tokens)
		{
			std::string icon_path;
			int depth = 1;
			while (depth > 0)
			{
				const auto token = tokens.next();
				if (token.empty())
					return icon_path;
				if (token == "{")
				{
					++depth;
					continue;
				}
				if (token == "}")
				{
					--depth;
					continue;
				}
				if (depth != 1)
					continue;

				const auto value = tokens.next();
				if (value.empty())
					return icon_path;
				if (value == "{")
				{
					skip_block(tokens);
					continue;
				}
				if (token == "icon_path")
					icon_path = value;
			}
			return icon_path;
		}

		void parse_weapon_icons(tokenizer& tokens)
		{
			for (;;)
			{
				const auto key = tokens.next();
				if (key.empty() || key == "}")
					return;
				const auto value = tokens.next();
				if (value.empty())
					return;
				if (value == "{")
				{
					// Current CS:GO files store packed IDs as object keys and the
					// icon path in the value. Older dumps used scalar values instead.
					std::uint32_t packed = 0;
					const auto icon_path = parse_icon_block(tokens);
					if (parse_uint(key, packed))
						add_paint_mapping(packed, icon_path);
					continue;
				}

				std::uint32_t packed = 0;
				if (parse_uint(value, packed))
					add_paint_mapping(packed);
			}
		}

		void parse_document(tokenizer& tokens, int depth = 0)
		{
			for (;;)
			{
				const auto section = tokens.next();
				if (section.empty() || section == "}")
					return;
				if (section == "{")
				{
					parse_document(tokens, depth + 1);
					continue;
				}

				// Only the direct children of items_game are item/paint
				// catalogs. item_sets also has a section named "items", but
				// those are loot-list keys, not item definitions. weapon_icons
				// is the exception: it is nested below alternate_icons2 (and
				// older fixtures keep it at the same level as the catalogs).
				const bool named_catalog = depth == 1 && (section == "items" || section == "paint_kits");
				const bool icon_catalog = section == "weapon_icons" && (depth == 1 || depth == 2);
				const auto opening = tokens.next();
				if (opening.empty())
					return;
				if (opening != "{")
					continue;
				if (named_catalog || icon_catalog)
				{
					if (named_catalog)
						parse_named_section(tokens, section == "paint_kits");
					else
						parse_weapon_icons(tokens);
				}
				else
				{
					// Unrecognized containers must still be traversed so the
					// nested alternate_icons2/weapon_icons section is found.
					parse_document(tokens, depth + 1);
				}
			}
		}

		void parse(std::string_view source)
		{
			tokenizer tokens(source);
			parse_document(tokens);
		}

		// A catalog can be read while the game is still writing items_game.txt.
		// Check the container structure before committing any parsed data so a
		// truncated file cannot replace a previously usable catalog.
		bool has_balanced_structure(std::string_view source)
		{
			int depth = 0;
			bool in_string = false;
			bool escaped = false;
			bool line_comment = false;
			for (std::size_t i = 0; i < source.size(); ++i)
			{
				const char c = source[i];
				if (line_comment)
				{
					if (c == '\n')
						line_comment = false;
					continue;
				}
				if (in_string)
				{
					if (escaped)
						escaped = false;
					else if (c == '\\')
						escaped = true;
					else if (c == '"')
						in_string = false;
					continue;
				}
				if (c == '/' && i + 1 < source.size() && source[i + 1] == '/')
				{
					line_comment = true;
					++i;
					continue;
				}
				if (c == '"')
					in_string = true;
				else if (c == '{')
					++depth;
				else if (c == '}')
				{
					if (depth == 0)
						return false;
					--depth;
				}
			}
			return !in_string && !escaped && depth == 0;
		}
	}

	bool load(const std::string& items_game_path)
	{
		std::ifstream input(items_game_path, std::ios::binary);
		if (!input)
			return false;
		const std::string contents((std::istreambuf_iterator< char >(input)), std::istreambuf_iterator< char >());
		if (contents.empty() || !has_balanced_structure(contents))
			return false;

		auto previous = std::move(data);
		const bool previous_loaded = is_loaded;
		data = catalog_data{};
		is_loaded = false;
		parse(contents);
		// items_game.txt always contains both catalogs. Requiring them avoids
		// latching a partially written file that happens to contain one section.
		if (data.items.empty() || data.paints.empty())
		{
			data = std::move(previous);
			is_loaded = previous_loaded;
			return false;
		}
		is_loaded = true;
		return true;
	}

	bool loaded() noexcept
	{
		return is_loaded;
	}

	void clear()
	{
		data = catalog_data{};
		is_loaded = false;
	}

	std::vector< int > paint_kits_for_item(int item_definition)
	{
		const auto found = data.weapon_paints.find(item_definition);
		return found == data.weapon_paints.end() ? std::vector< int >{} : found->second;
	}

	std::vector< paint_kit_info > all_paint_kits()
	{
		std::vector< paint_kit_info > result;
		result.reserve(data.paints.size());
		for (const auto& entry : data.paints)
			result.push_back(entry.second);
		return result;
	}

	std::string item_name(int item_definition)
	{
		const auto found = data.items.find(item_definition);
		return found == data.items.end() ? std::string{} : found->second.name;
	}

	std::string item_label(int item_definition)
	{
		const auto found = data.items.find(item_definition);
		return found == data.items.end() ? std::string{} : found->second.label;
	}

	std::string item_model_path(int item_definition, bool world_model)
	{
		const auto found = data.items.find(item_definition);
		if (found == data.items.end())
			return {};
		return world_model ? found->second.model_world : found->second.model_player;
	}

	std::vector< item_info > glove_models()
	{
		std::vector< item_info > result;
		for (const auto& entry : data.items)
		{
			const auto& item = entry.second;
			if (item.prefab == "hands_paintable" && !item.model_player.empty() && !item.model_world.empty())
				result.push_back(item);
		}
		return result;
	}

	std::string paint_kit_name(int paint_kit)
	{
		const auto found = data.paints.find(paint_kit);
		return found == data.paints.end() ? std::string{} : found->second.name;
	}

	std::array< std::uint8_t, 4 > paint_kit_color(int paint_kit)
	{
		const auto found = data.paints.find(paint_kit);
		return found == data.paints.end() ? std::array< std::uint8_t, 4 >{ 255, 255, 255, 255 } : found->second.color;
	}

	std::vector< std::string > preview_paths(int item_definition, int paint_kit)
	{
		std::vector< std::string > result;
		auto append_icon = [&](const std::string& path)
		{
			if (!valid_icon_path(path))
				return;
			std::string full = "resource/flash/" + path;
			if (full.size() < 4 || full.compare(full.size() - 4, 4, ".png") != 0)
				full += ".png";
			if (std::find(result.begin(), result.end(), full) == result.end())
				result.push_back(std::move(full));
		};

		const auto item = item_name(item_definition);
		const auto paint = paint_kit_name(paint_kit);
		if (paint_kit > 0)
		{
			const auto icon = data.icons.find(std::make_pair(item_definition, paint_kit));
			if (icon != data.icons.end())
				append_icon(icon->second);

			if (valid_image_name(item) && valid_image_name(paint))
			{
				for (const char* suffix : { "_light_large.png", "_light.png", "_medium.png", "_large.png" })
					append_icon("econ/default_generated/" + item + "_" + paint + suffix);
			}
		}
		if (valid_image_name(item))
			append_icon("econ/weapons/base_weapons/" + item);
		return result;
	}
}
