#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Items-game metadata used by the native skin browser. This file deliberately
// has no game or Windows dependencies so the parser can be tested independently.
namespace skin_catalog
{
	struct paint_kit_info
	{
		int id{};
		std::string name{};
		std::array<std::uint8_t, 4> color{ 255, 255, 255, 255 };
	};

	struct item_info
	{
		int id{};
		std::string name{};
		std::string label{};
		std::string prefab{};
		std::string model_player{};
		std::string model_world{};
	};

	bool load(const std::string& items_game_path);
	bool loaded() noexcept;
	void clear();

	std::vector< int > paint_kits_for_item(int item_definition);
	std::vector< paint_kit_info > all_paint_kits();
	std::string item_name(int item_definition);
	std::string item_label(int item_definition);
	std::string item_model_path(int item_definition, bool world_model);
	std::vector< item_info > glove_models();
	std::string paint_kit_name(int paint_kit);
	std::array< std::uint8_t, 4 > paint_kit_color(int paint_kit);

	// Econ textures are supplied by the installed game. Try the exact icon
	// path from weapon_icons first, then generated variants and the base weapon.
	std::vector< std::string > preview_paths(int item_definition, int paint_kit);
}
