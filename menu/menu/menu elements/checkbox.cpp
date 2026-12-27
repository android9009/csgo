#include "../menu.h"
#include "../../config_vars.h"

using namespace ImGui;

bool c_menu::checkbox(const char* label, bool* v)
{
	float alpha = this->get_alpha();
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.58f * alpha));

	ImGuiWindow* window = GetCurrentWindow();
	if (window->SkipItems)
		return false;

	ImGuiContext& g = *GImGui;
	const ImGuiStyle& style = g.Style;
	const ImGuiID id = window->GetID(label);
	const ImVec2 label_size = CalcTextSize(label, NULL, true);

	const bool compact = tab_selector == 3;
	const float row_h = compact ? 30.f : 36.f;
	const float bg_h = compact ? 26.f : 32.f;

	const ImVec2 pos = window->DC.CursorPos;
	const ImRect total_bb(pos, pos + ImVec2(control_width, row_h));
	ItemSize(total_bb, style.FramePadding.y);
	if (!ItemAdd(total_bb, id))
		return false;

	auto& mod = item_animations[CONST_HASH(label)];

	bool hovered, held;
	bool pressed = ButtonBehavior(total_bb, id, &hovered, &held);

	if (pressed)
	{
		*v = !(*v);
		MarkItemEdited(id);
	}

	this->create_animation(mod.hovered_alpha, hovered, 1.f, lerp_animation);
	this->create_animation(mod.alpha, *v, 0.4f, lerp_animation);

	auto back_size = ImVec2(control_width, bg_h);

	// background
	auto back_alpha = (20 + 8 * mod.hovered_alpha) * alpha;
	c_color back_clr = c_color(217, 217, 217).new_alpha(back_alpha);
	draw_list->AddRectFilled(pos, pos + back_size, back_clr.as_imcolor(), 4.f);
	draw_list->AddRect(pos, pos + back_size, c_color(255, 255, 255, (13 + 12 * mod.hovered_alpha) * alpha).as_imcolor(), 4.f);

	// switch toggle: 28x14 track, 8px knob (reference .reference-toggle)
	auto body_size = ImVec2(28, 14);
	auto body_min = pos + ImVec2(control_width - 44.f, (bg_h - 14.f) * 0.5f);
	auto body_max = body_min + body_size;

	auto clr = g_cfg.misc.ui_color.base();

	if (mod.alpha > 0.01f)
	{
		// accent glow behind the track while on (reference: 0 0 10px accent 35%)
		draw_list->AddRectFilled(body_min - ImVec2(5.f, 5.f), body_max + ImVec2(5.f, 5.f), clr.new_alpha(35.f * mod.alpha * alpha).as_imcolor(), 12.f);
		draw_list->AddRectFilled(body_min - ImVec2(2.f, 2.f), body_max + ImVec2(2.f, 2.f), clr.new_alpha(45.f * mod.alpha * alpha).as_imcolor(), 10.f);
	}

	// track: black 31% -> accent 62%
	{
		const int track_r = static_cast<int>(clr.r() * mod.alpha);
		const int track_g = static_cast<int>(clr.g() * mod.alpha);
		const int track_b = static_cast<int>(clr.b() * mod.alpha);
		const int track_a = static_cast<int>((79.f + 79.f * mod.alpha) * alpha);
		draw_list->AddRectFilled(body_min, body_max, IM_COL32(track_r, track_g, track_b, track_a), 8.f);
	}

	// knob: 8px white circle, 40% alpha off -> full white on
	{
		const auto knob_center = body_min + ImVec2(7.f + 14.f * mod.alpha, 7.f);
		const int knob_a = static_cast<int>((102.f + 153.f * mod.alpha) * alpha);
		draw_list->AddCircleFilled(knob_center, 4.f, IM_COL32(255, 255, 255, knob_a));
	}

	if (label_size.x > 0.0f)
		RenderText(ImVec2(pos.x + 12, pos.y + (compact ? 7.f : 10.f)), ellipsize_text(label, 190.f).c_str());

	ImGui::PopStyleColor();

	IMGUI_TEST_ENGINE_ITEM_INFO(id, label, window->DC.ItemFlags | ImGuiItemStatusFlags_Checkable | (*v ? ImGuiItemStatusFlags_Checked : 0));
	return pressed;
}

bool c_menu::checkbox_columns(const char* label, unsigned int& v, const std::vector< std::string >& conditions)
{
	float alpha = this->get_alpha();
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.85f * alpha));

	ImGuiWindow* window = GetCurrentWindow();
	if (window->SkipItems)
		return false;

	ImGuiContext& g = *GImGui;
	const ImGuiStyle& style = g.Style;
	const ImGuiID id = window->GetID(label);
	const ImVec2 label_size = CalcTextSize(label, NULL, true);

	int cond_size = conditions.size();
	auto back_size = ImVec2(control_width, (43.75f * cond_size) + 13.f);
	const ImVec2 pos = window->DC.CursorPos;
	const ImRect total_bb(pos, pos + back_size);
	ItemSize(total_bb, style.FramePadding.y);
	if (!ItemAdd(total_bb, id))
		return false;

	auto& mod = item_animations[CONST_HASH(label)];

	// background
	c_color back_clr = c_color(217, 217, 217).new_alpha(20 * alpha);
	draw_list->AddRectFilled(pos, pos + back_size, back_clr.as_imcolor(), 4.f);

	PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 1.f * alpha));
	if (label_size.x > 0.0f)
		RenderText(ImVec2(pos.x + 12, pos.y + 8), label);
	PopStyleColor();

	auto square_sz = 16.f;
	const float pad = ImMax(1.0f, IM_FLOOR(square_sz / 6.0f));

	auto clr = g_cfg.misc.ui_color.base();

	// separator
	auto separator_pos = pos + ImVec2(0, 31);
	draw_list->AddLine(separator_pos, separator_pos + ImVec2(control_width, 0), c_color(0, 0, 0, 80 * alpha).as_imcolor());

	// checkboxes for changing condition
	auto checkboxes_pos = separator_pos + ImVec2(0, 17);
	for (int i = 0; i < cond_size; ++i)
	{
		// checkbox name
		RenderText(ImVec2(checkboxes_pos.x + 12, checkboxes_pos.y + 32 * i), conditions[i].c_str());

		// get checkbox bounds for render, etc.
		auto checkbox_bounds = [&](int idx)
		{
			ImVec2 checkbox_size = ImVec2(16, 16);
			ImVec2 checkbox_base = checkboxes_pos + ImVec2(control_width - 56.f + (24 * idx), (checkbox_size.y * i) * 2);
			ImRect checkbox_bounds = ImRect(checkbox_base, checkbox_base + checkbox_size);

			return checkbox_bounds;
		};

		// hover and press logic
		auto checkbox_active = [&](int idx) -> std::pair< bool, bool >
		{
			const auto id_str = conditions[i] + std::to_string(idx);
			const ImGuiID check_id = window->GetID(id_str.c_str());

			bool hovered, held;
			bool pressed = ButtonBehavior(checkbox_bounds(idx), check_id, &hovered, &held);

			return std::make_pair(pressed, hovered);
		};

		auto render_checkbox = [&](float hovered, float active, int idx)
		{
			auto bounds = checkbox_bounds(idx);

			// background
			auto checkbox_alpha = (80 + (30 * hovered)) * alpha;
			c_color checkbox_back_clr = c_color(0, 0, 0).increase(50 * hovered).new_alpha(checkbox_alpha);

			draw_list->AddRectFilled(bounds.Min, bounds.Max, checkbox_back_clr.as_imcolor(), 3.f);

			// active body
			auto checkbox_active_clr = c_color().multiply(clr, active).new_alpha(255 * alpha * active);
			draw_list->AddRectFilled(bounds.Min, bounds.Max, checkbox_active_clr.as_imcolor(), 3.f);

			// checkmark
			auto checkmark_clr = c_color().new_alpha(255 * alpha * active);
			draw_list->AddLine(ImVec2(bounds.Min.x + 3.f, bounds.Min.y + 8.f), ImVec2(bounds.Min.x + 6.f, bounds.Min.y + 11.f), checkmark_clr.as_imcolor(), 1.5f);

			draw_list->AddLine(ImVec2(bounds.Min.x + 6.f, bounds.Min.y + 11.f), ImVec2(bounds.Min.x + 12.f, bounds.Min.y + 4.f), checkmark_clr.as_imcolor(), 1.5f);
		};

		auto left_active = checkbox_active(0);
		auto& left_mod = item_animations[CONST_HASH(std::string(conditions[i] + XOR("0")).c_str())];

		auto right_active = checkbox_active(1);
		auto& right_mod = item_animations[CONST_HASH(std::string(conditions[i] + XOR("1")).c_str())];

		// states saves from right to left
		// like 1 << (0 << 2) will be here:
		// 0000 0001
		// and 1 << (1 << 2) + 1 will be here
		// 0000 0010
		// credits: ekzi for explaining about it

		int left_flag = 1 << (i << 2);
		int right_flag = 1 << ((i << 2) + 1);

		if (left_active.first)
		{
			if (!(v & left_flag))
				v |= left_flag;
			else
				v &= ~left_flag;

			v &= ~right_flag;
		}
		else if (right_active.first)
		{
			if (!(v & right_flag))
				v |= right_flag;
			else
				v &= ~right_flag;

			v &= ~left_flag;
		}

		// checkbox left
		{
			this->create_animation(left_mod.hovered_alpha, left_active.second, 1.f, lerp_animation);
			this->create_animation(left_mod.alpha, v & left_flag, 0.8f, lerp_animation);
			render_checkbox(left_mod.hovered_alpha, left_mod.alpha, 0);
		}

		// checkbox right
		{
			this->create_animation(right_mod.hovered_alpha, right_active.second, 1.f, lerp_animation);
			this->create_animation(right_mod.alpha, v & right_flag, 0.8f, lerp_animation);
			render_checkbox(right_mod.hovered_alpha, right_mod.alpha, 1);
		}
	}
	return true;
}