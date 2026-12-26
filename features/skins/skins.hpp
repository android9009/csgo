#pragma once
#include <map>
#include <unordered_map>
#include <string>
#include <vector>

namespace skin_changer
{
	inline std::vector< std::pair< std::string, int > > paint_kits{};

	extern void init_parser();
	extern int knife_definition(int model_index);
	extern int glove_definition();
	extern int glove_paint_kit();
	extern void select_glove_model(int item_definition);
	extern void select_glove_paint(int paint_kit);
	extern const std::string& agent_model_path(int model_index);
	extern int correct_sequence(const short& index, const int seq);
	extern void on_postdataupdate_start(int stage);
	extern void on_game_events(c_game_event* event);
	extern void on_frame_render_end(int stage);
}