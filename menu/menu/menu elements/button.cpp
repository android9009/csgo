#include "../menu.h"
using namespace ImGui;

bool c_menu::button_wrapper(const char* label, const ImVec2& size_arg, ImGuiButtonFlags flags, bool* hovered_ptr, int button_flags)
{
	bool wait = button_flags & button_wait;
	bool danger = !(button_flags & button_danger);

	float alpha = this->get_alpha();
	float alpha_add = 0.72f * (wait ? 0.35f : 1.f);

	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f * danger, 1.f * danger, alpha_add * alpha));

	ImGuiWindow* window = GetCurrentWindow();
	if (window->SkipItems)
	{
		ImGui::PopStyleColor();
		return false;
	}

	ImGuiContext& g = *GImGui;
	const ImGuiStyle& style = g.Style;
	const ImGuiID id = window->GetID(label);
	const ImVec2 label_size = CalcTextSize(label, NULL, true);

	ImVec2 pos = window->DC.CursorPos;
	ImVec2 size = size_arg;

	const ImRect bb(pos, pos + size + ImVec2(0.f, 4.f));
	ItemSize(bb, style.FramePadding.y);
	if (!ItemAdd(bb, id))
	{
		ImGui::PopStyleColor();
		return false;
	}

	ImRect button_rect = ImRect(pos, pos + size_arg);

	bool hovered, held;
	bool pressed = ButtonBehavior(button_rect, id, &hovered, &held, flags);
	(void)held;

	auto& mod = item_animations[CONST_HASH(label)];
	this->create_animation(mod.hovered_alpha, hovered, 1.f, lerp_animation);

	// background (reference .reference-button: alpha 8% -> 11% hover, ring,
	// accent ghost glow on hover; disabled dims the whole button to 35%)
	const float hover_eff = (!wait && hovered) ? mod.hovered_alpha : 0.f;
	const float dim = wait ? 0.35f : 1.f;
	if (hover_eff > 0.01f)
	{
		auto glow_clr = g_cfg.misc.ui_color.base();
		draw_list->AddRectFilled(button_rect.Min - ImVec2(4.f, 4.f), button_rect.Max + ImVec2(4.f, 4.f), glow_clr.new_alpha(41.f * hover_eff * alpha).as_imcolor(), 8.f);
	}
	auto back_alpha = (20 + 8 * hover_eff) * alpha * dim;
	c_color back_clr = c_color(217, 217, 217).new_alpha(back_alpha);
	draw_list->AddRectFilled(button_rect.Min, button_rect.Max, back_clr.as_imcolor(), 4.f);
	draw_list->AddRect(button_rect.Min, button_rect.Max, c_color(255, 255, 255, (13 + 12 * hover_eff) * alpha * dim).as_imcolor(), 4.f);

	// button name
	RenderTextClipped(button_rect.Min, button_rect.Max, label, NULL, &label_size, style.ButtonTextAlign, &bb);

	if (hovered_ptr)
		*hovered_ptr = hovered;

	IMGUI_TEST_ENGINE_ITEM_INFO(id, label, window->DC.LastItemStatusFlags);

	ImGui::PopStyleColor();
	return pressed;
}

void c_menu::button(const char* label, void (*callback)(), int flags)
{
	auto button_ = this->button_wrapper(label, ImVec2(control_width, 32), 0, nullptr, flags);
	if (button_ && !(flags & button_wait))
		std::thread(callback).detach();
}