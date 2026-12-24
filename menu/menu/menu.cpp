#include "../../globals.hpp"
#include "menu.h"
#include "snow.h"

#include "../config_system.h"
#include "../config_vars.h"

#include <ShlObj.h>
#include <algorithm>
#include <map>
#include <cstring>
#include <type_traits>
#include <utility>
#include <d3d9.h>
// stb_image (vendored at lib/image.h) decodes the embedded PNG icons.
// menu.cpp is the single translation unit that instantiates the loader.
#define STB_IMAGE_IMPLEMENTATION
#include "../../lib/image.h"

// Icons, logo and the blur sprites are stored as embedded PNGs (menu/bytesarray.cpp).
// They are decoded once with the stb_image vendored in lib/image.h and uploaded
// through ImGui_ImplDX9_* so every texture in the menu follows the exact same
// D3D9 path as the ImGui font atlas (D3DUSAGE_DYNAMIC + D3DPOOL_DEFAULT, and the
// same LockRect/UnlockRect shape the dx9 backend compiles against).
// This is also what keeps them from turning into "empty squares": a texture that
// fails to upload still renders as a quad filled with the current draw colour.

// Diagnostics (debug builds only): which step of load_texture() failed last.
#ifndef _DEBUG
#define LOAD_TEX_FAIL(step) ((void)0)
#else
static int g_icon_fail_step = 0;
#define LOAD_TEX_FAIL(step) do { if (!g_icon_fail_step) g_icon_fail_step = (step); } while (0)

static const char* icon_fail_text()
{
	switch (g_icon_fail_step)
	{
		case 1: return "icons: invalid args";
		case 2: return "icons: png decode";
		case 3: return "icons: create texture";
		case 4: return "icons: lock rect";
		case 5: return "icons: pixel upload";
		default: return nullptr;
	}
}
#endif

// Decode an embedded PNG and upload it as a D3D9 texture.
// The device is taken from the renderer, which is only valid inside a frame
// (g_menu::draw() runs from end_scene, right after RENDER->begin()), so the
// textures are created on the same path as the ImGui font atlas.
// `out` receives nullptr on failure, so callers can keep retrying next frame.
static bool load_texture(IDirect3DDevice9* device, const void* data, size_t size, LPDIRECT3DTEXTURE9* out)
{
	if (!out)
		return false;

	*out = nullptr;

	if (!device || !data || size == 0)
	{
		LOAD_TEX_FAIL(1);
		return false;
	}

	int width = 0, height = 0, channels = 0;
	unsigned char* rgba = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(data), static_cast<int>(size), &width, &height, &channels, 4);
	if (!rgba || width <= 0 || height <= 0)
	{
		stbi_image_free(rgba);
		LOAD_TEX_FAIL(2);
		return false;
	}

	// stb gives RGBA rows, D3DFMT_A8R8G8B8 expects BGRA in memory.
	for (int i = 0; i < width * height; ++i)
		std::swap(rgba[i * 4 + 0], rgba[i * 4 + 2]);

	LPDIRECT3DTEXTURE9 texture = nullptr;
	if (FAILED(device->CreateTexture(width, height, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture, nullptr)) || !texture)
	{
		stbi_image_free(rgba);
		LOAD_TEX_FAIL(3);
		return false;
	}

	D3DLOCKED_RECT locked = {};
	if (FAILED(texture->LockRect(0, &locked, nullptr, D3DLOCK_DISCARD)) || !locked.pBits)
	{
		stbi_image_free(rgba);
		texture->Release();
		LOAD_TEX_FAIL(4);
		return false;
	}

	for (int y = 0; y < height; ++y)
		std::memcpy(reinterpret_cast<unsigned char*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch,
			rgba + static_cast<size_t>(y) * width * 4u, static_cast<size_t>(width) * 4u);

	texture->UnlockRect(0);
	stbi_image_free(rgba);

	*out = texture;

#ifdef _DEBUG
	g_icon_fail_step = 0;
#endif
	return true;
}

std::vector< std::string > key_strings = { XOR("None"), XOR("M1"), XOR("M2"), XOR("Ctrl+brk"), XOR("M3"), XOR("M4"), XOR("M5"), XOR(" "), XOR("Back"), XOR("Tab"),
  XOR(" "), XOR(" "), XOR(" "), XOR("Enter"), XOR(" "), XOR(" "), XOR("Shift"), XOR("Ctrl"), XOR("Alt"), XOR("Pause"), XOR("Caps"), XOR(" "), XOR(" "),
  XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR("Esc"), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR("Spacebar"), XOR("Pgup"), XOR("Pgdwn"), XOR("End"),
  XOR("Home"), XOR("Left"), XOR("Up"), XOR("Right"), XOR("Down"), XOR(" "), XOR("Print"), XOR(" "), XOR("Prtsc"), XOR("Insert"), XOR("Delete"), XOR(" "),
  XOR("0"), XOR("1"), XOR("2"), XOR("3"), XOR("4"), XOR("5"), XOR("6"), XOR("7"), XOR("8"), XOR("9"), XOR(" "), XOR(" "), XOR(" "), XOR(" "),
  XOR(" "), XOR(" "), XOR(" "), XOR("A"), XOR("B"), XOR("C"), XOR("D"), XOR("E"), XOR("F"), XOR("G"), XOR("H"), XOR("I"), XOR("J"), XOR("K"),
  XOR("L"), XOR("M"), XOR("N"), XOR("O"), XOR("P"), XOR("Q"), XOR("R"), XOR("S"), XOR("T"), XOR("U"), XOR("V"), XOR("W"), XOR("X"), XOR("Y"),
  XOR("Z"), XOR("Lw"), XOR("Rw"), XOR(" "), XOR(" "), XOR(" "), XOR("Num 0"), XOR("Num 1"), XOR("Num 2"), XOR("Num 3"), XOR("Num 4"), XOR("Num 5"),
  XOR("Num 6"), XOR("Num 7"), XOR("Num 8"), XOR("Num 9"), XOR("*"), XOR("+"), XOR("_"), XOR("-"), XOR("."), XOR("/"), XOR("F1"), XOR("F2"), XOR("F3"),
  XOR("F4"), XOR("F5"), XOR("F6"), XOR("F7"), XOR("F8"), XOR("F9"), XOR("F10"), XOR("F11"), XOR("F12"), XOR("F13"), XOR("F14"), XOR("F15"), XOR("F16"),
  XOR("F17"), XOR("F18"), XOR("F19"), XOR("F20"), XOR("F21"), XOR("F22"), XOR("F23"), XOR("F24"), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "),
  XOR(" "), XOR(" "), XOR(" "), XOR("Num lock"), XOR("Scroll lock"), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "),
  XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR("Lshift"), XOR("Rshift"), XOR("Lcontrol"), XOR("Rcontrol"), XOR("Lmenu"), XOR("Rmenu"),
  XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR("Next track"), XOR("Previous track"),
  XOR("Stop"), XOR("Play/pause"), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(";"), XOR("+"), XOR("),"), XOR("-"), XOR("."),
  XOR("/?"), XOR("~"), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "),
  XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "),
  XOR("[{"), XOR("\\|"), XOR("}]"), XOR("'\""), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "),
  XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "),
  XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" "), XOR(" ") };

std::array< std::string, max_tabs > tabs = { XOR("Rage"), XOR("Legit"), XOR("Anti-hit"), XOR("Visuals"), XOR("Misc"), XOR("Skins"), XOR("Configs") };

void c_menu::create_animation(float& mod, bool cond, float speed_multiplier, unsigned int animation_flags)
{
	float time = (RENDER->get_animation_speed() * 5.f) * speed_multiplier;

	if ((animation_flags & skip_enable) && cond)
		mod = 1.f;
	else if ((animation_flags & skip_disable) && !cond)
		mod = 0.f;

	if (animation_flags & lerp_animation)
		mod = std::lerp(mod, (float)cond, time);
	else
	{
		if (cond && mod <= 1.f)
			mod += time;
		else if (!cond && mod >= 0.f)
			mod -= time;
	}

	mod = std::clamp(mod, 0.f, 1.f);
}

void c_menu::update_alpha()
{
	this->create_animation(alpha, g_cfg.misc.menu, 0.3f);
}

float c_menu::get_alpha()
{
	return alpha;
}

void c_menu::set_window_pos(const ImVec2& pos)
{
	window_pos = pos;
}

ImVec2 c_menu::get_window_pos()
{
	return window_pos + ImVec2(45, 15);
}

void c_menu::init_textures()
{
	// Only called from draw(), i.e. inside the frame where the device is alive.
	auto device = RENDER->get_device();
	auto load = [device](const void* data, size_t size, LPDIRECT3DTEXTURE9& texture)
	{
		if (!texture)
			load_texture(device, data, size, &texture);
	};

	load(cheatLogo, sizeof(cheatLogo), logo_texture);
	load(keyboard_icon, sizeof(keyboard_icon), keyboard_texture);
	load(warning_icon, sizeof(warning_icon), warning_texture);
	load(spectators_icon, sizeof(spectators_icon), spectator_texture);
	load(bomb_indicator, sizeof(bomb_indicator), bomb_texture);

	load(rage_icon, sizeof(rage_icon), icon_textures[0]);
	load(legit_icon, sizeof(legit_icon), icon_textures[1]);
	load(antihit_icon, sizeof(antihit_icon), icon_textures[2]);
	load(visuals_icon, sizeof(visuals_icon), icon_textures[3]);
	load(misc_icon, sizeof(misc_icon), icon_textures[4]);
	load(skins_icon, sizeof(skins_icon), icon_textures[5]);
	load(cfg_icon, sizeof(cfg_icon), icon_textures[6]);

	if (!HACKS->cheat_info.user_avatar.empty())
		load(HACKS->cheat_info.user_avatar.data(), HACKS->cheat_info.user_avatar.size(), avatar);
}

void c_menu::invalidate_textures()
{
	if (logo_texture)
	{
		logo_texture->Release();
		logo_texture = nullptr;
	}
	if (keyboard_texture)
	{
		keyboard_texture->Release();
		keyboard_texture = nullptr;
	}
	if (bomb_texture)
	{
		bomb_texture->Release();
		bomb_texture = nullptr;
	}
	if (warning_texture)
	{
		warning_texture->Release();
		warning_texture = nullptr;
	}
	if (spectator_texture)
	{
		spectator_texture->Release();
		spectator_texture = nullptr;
	}
	for (auto& t : icon_textures)
	{
		if (t)
		{
			t->Release();
			t = nullptr;
		}
	}
	if (avatar)
	{
		avatar->Release();
		avatar = nullptr;
	}
}

void c_menu::set_draw_list(ImDrawList* list)
{
	if (draw_list)
		return;

	draw_list = list;
}

ImDrawList* c_menu::get_draw_list()
{
	return draw_list;
}

void c_menu::window_begin()
{
	ImGui::GetMousePos();

	static auto opened = true;

	const auto window_size = ImVec2(800, 550.f);
	ImGui::SetNextWindowPos(ImVec2((RENDER->screen.x / 2.f - window_size.x / 2.f), RENDER->screen.y / 2.f - window_size.y / 2.f), ImGuiCond_Once);

	ImGui::SetNextWindowSize(window_size, ImGuiCond_Once);
	ImGui::PushFont(RENDER->fonts.main.get());
	ImGui::SetNextWindowBgAlpha(0.f);
	ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.f, 0.f, 0.f, 0.f));
	ImGui::Begin(CXOR("##base_window"), &opened, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);

	ImGui::PushItemWidth(256);

	this->set_draw_list(ImGui::GetWindowDrawList());
	this->set_window_pos(ImGui::GetWindowPos());

	auto list = this->get_draw_list();
	list->Flags |= ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AntiAliasedLines;

	auto window_pos = this->get_window_pos();

	// push rect for render
	list->PushClipRect(window_pos, ImVec2(window_pos.x + 720, window_pos.y + 520));

	// push rect for window
	ImGui::PushClipRect(window_pos, ImVec2(window_pos.x + 720, window_pos.y + 520), false);
}

void c_menu::window_end()
{
	auto list = this->get_draw_list();
	list->Flags &= ~(ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AntiAliasedLines);
	list->PopClipRect();
	ImGui::PopClipRect();

	ImGui::PopItemWidth();

	ImGui::End(false);
	ImGui::PopStyleColor();
	ImGui::PopFont();
}

void c_menu::draw_ui_background()
{
    auto* list = get_draw_list();
    if (!list)
        return;

    const float alpha = get_alpha();
    const auto origin = get_window_pos();
    const auto bounds_max = origin + ImVec2(720.f, 520.f);
    const auto header_max = origin + ImVec2(720.f, 64.f);

    auto color = [](int r, int g, int b, float a)
    {
        return ImColor(r, g, b, static_cast<int>(std::clamp(a, 0.f, 1.f) * 255.f));
    };

    // Soft shadow and a dark glass body keep the preview readable over the game.
    list->AddRectFilled(origin + ImVec2(0.f, 5.f), bounds_max + ImVec2(0.f, 5.f),
        color(0, 0, 0, 0.35f * alpha), 12.f);
    imgui_blur::create_blur(list, origin, bounds_max, color(12, 15, 23, 0.96f * alpha), 12.f);
    list->AddRectFilled(origin, bounds_max, color(12, 15, 23, 0.90f * alpha), 12.f);

    // The old airflow title is replaced by the top-level group navigation.
    imgui_blur::create_blur(list, origin, header_max, color(27, 32, 45, 0.95f * alpha), 12.f, ImDrawCornerFlags_Top);
    list->AddRectFilled(origin, header_max, color(27, 32, 45, 0.88f * alpha), 12.f, ImDrawCornerFlags_Top);
    list->AddRectFilledMultiColor(origin, origin + ImVec2(720.f, 3.f),
        color(75, 215, 255, alpha), color(177, 112, 255, alpha),
        color(177, 112, 255, alpha), color(75, 215, 255, alpha));
    list->AddLine(origin + ImVec2(0.f, 64.f), origin + ImVec2(720.f, 64.f),
        color(100, 115, 145, 0.35f * alpha), 1.f);

    // Very subtle columns give the empty preview pages some depth without
    // adding any gameplay controls.
    for (int column = 1; column < 4; ++column)
    {
        const float x = column * 180.f;
        list->AddLine(origin + ImVec2(x, 64.f), origin + ImVec2(x, 520.f),
            color(255, 255, 255, 0.018f * alpha), 1.f);
    }

    list->AddRect(origin, bounds_max, color(100, 115, 145, 0.55f * alpha), 12.f);

#ifdef _DEBUG
    if (const char* fail = icon_fail_text())
        list->AddText(origin + ImVec2(8.f, 500.f), ImColor(255, 215, 0, 255), fail);
#endif
}

void c_menu::draw_tabs()
{
    auto* list = get_draw_list();
    if (!list)
        return;

    const auto previous_cursor = ImGui::GetCursorPos();
    const auto origin = get_window_pos();
    const float alpha = get_alpha();
    const int count = static_cast<int>(tabs.size());
    const float margin = 12.f;
    const float gap = 6.f;
    const float button_width = (720.f - margin * 2.f - gap * (count - 1)) / count;
    const ImU32 accent = g_cfg.misc.ui_color.base().as_imcolor();

    auto with_alpha = [](ImU32 color, float a)
    {
        const auto alpha8 = static_cast<ImU32>(std::clamp(a, 0.f, 1.f) * 255.f);
        return (color & 0x00FFFFFFU) | (alpha8 << 24);
    };

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.f, 0.f, 0.f, 0.f));

    for (int i = 0; i < count; ++i)
    {
        auto& info = tab_info[i];
        const auto button_min = origin + ImVec2(margin + i * (button_width + gap), 15.f);
        const auto button_max = button_min + ImVec2(button_width, 36.f);
        const auto id = "##airflow_top_tab_" + std::to_string(i);

        ImGui::SetCursorScreenPos(button_min);
        bool hovered = false;
        const bool pressed = ImGui::ButtonEx(id.c_str(), ImVec2(button_width, 36.f), 0, &hovered);
        if (pressed)
            tab_selector = i;
        info.selected = pressed;
        info.hovered = hovered;

        create_animation(info.hovered_alpha, hovered, 1.f, lerp_animation);
        create_animation(info.alpha, tab_selector == i, 0.8f, skip_disable | lerp_animation);

        const bool selected = tab_selector == i;
        const ImU32 background = selected ? accent : IM_COL32(255, 255, 255, 255);
        const float background_alpha = selected
            ? (0.10f + 0.10f * info.alpha) * alpha
            : (hovered ? 0.075f : 0.025f) * alpha;
        list->AddRectFilled(button_min, button_max, with_alpha(background, background_alpha), 7.f);
        list->AddRect(button_min, button_max,
            with_alpha(selected ? accent : IM_COL32(83, 94, 115, 255), (selected ? 0.65f : 0.25f) * alpha), 7.f);

        const ImU32 text_color = with_alpha(selected
            ? IM_COL32(244, 248, 255, 255)
            : IM_COL32(151, 163, 184, 255), (selected ? 1.f : 0.75f + 0.25f * info.hovered_alpha) * alpha);

        float text_x = button_min.x + 10.f;
        if (icon_textures[i])
        {
            list->AddImage(reinterpret_cast<void*>(icon_textures[i]), button_min + ImVec2(8.f, 10.f),
                button_min + ImVec2(23.f, 25.f), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), text_color);
            text_x = button_min.x + 30.f;
        }
        list->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(text_x, button_min.y + 10.f),
            text_color, tabs[i].c_str());

        if (selected)
        {
            list->AddRectFilled(ImVec2(button_min.x + 12.f, button_max.y - 3.f),
                ImVec2(button_max.x - 12.f, button_max.y - 1.f), with_alpha(accent, alpha * info.alpha), 1.f);
        }
    }

    ImGui::PopStyleColor(5);
    ImGui::SetCursorPos(previous_cursor);
}

void c_menu::draw_sub_tabs(int& selector, const std::vector< std::string >& tabs)
{
	auto& style = ImGui::GetStyle();
	auto alpha = this->get_alpha();
	auto window_alpha = 255.f * alpha;
	auto child_pos = this->get_window_pos() + ImVec2(178, 62);
	auto prev_pos = ImGui::GetCursorPos();

	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0, 0, 0, 0));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, this->get_alpha()));

	draw_list->AddRectFilled(child_pos, child_pos + ImVec2(528, 58), c_color(217, 217, 217, 20 * alpha).as_imcolor(), 4.f);

	auto clr = g_cfg.misc.ui_color.base();

	for (int i = 0; i < tabs.size(); ++i)
	{
		auto& info = subtab_info[tabs[0]][i];

		const auto cursor_pos = ImVec2(27 + 80 * i, 14);
		ImGui::SetCursorPos(cursor_pos);

		const auto tab_size = ImVec2(70.f, 32.f);

		auto tab_str = CXOR("##sub_tab_") + tabs[i];
		info.selected = ImGui::ButtonEx(tab_str.c_str(), tab_size, 0, &info.hovered);

		if (info.selected)
			selector = i;

		this->create_animation(info.hovered_alpha, info.hovered, 1.f, lerp_animation);
		this->create_animation(info.alpha, selector == i, 0.8f, skip_disable | lerp_animation);

		// idk why but base pos offsets by 8 pixels
		// so move to 8 pixels left for correct pos
		const auto tab_min = child_pos + cursor_pos - ImVec2(8, 0);
		const auto tab_max = tab_min + tab_size;
		const auto tab_bb = ImRect(tab_min, tab_max);

		if (selector == i)
		{
			draw_list->AddRectFilled(tab_bb.Min, tab_bb.Max, c_color(217, 217, 217, 20 * alpha * info.alpha).as_imcolor(), 4.f);

			// i can't draw rounded rect for 2 pixels
			// so i decided to limit render range and draw rect for 4 pixels
			draw_list->PushClipRect(ImVec2(tab_bb.Min.x + 15.f, tab_bb.Max.y - 2.f), ImVec2(tab_bb.Max.x - 15.f, tab_bb.Max.y));
			draw_list->AddRectFilled(ImVec2(tab_bb.Min.x + 15.f, tab_bb.Max.y - 2.f), ImVec2(tab_bb.Max.x - 15.f, tab_bb.Max.y + 4.f), clr.new_alpha(info.alpha * window_alpha).as_imcolor(), 2.f, ImDrawCornerFlags_Top);
			draw_list->PopClipRect();
		}

		float rgb_val = selector == i ? 255 : 150 + 105 * info.hovered_alpha;
		c_color text_clr = c_color(rgb_val, rgb_val, rgb_val, rgb_val * this->get_alpha());

		const ImVec2 label_size = ImGui::CalcTextSize(tabs[i].c_str(), NULL, true);

		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(text_clr.r() / 255.f, text_clr.g() / 255.f, text_clr.b() / 255.f, text_clr.a() / 255.f));
		ImGui::RenderTextClipped(tab_bb.Min, tab_bb.Max, tabs[i].c_str(), NULL, &label_size, style.ButtonTextAlign, &tab_bb);
		ImGui::PopStyleColor();
	}

	ImGui::PopStyleColor();

	ImGui::SetCursorPos(prev_pos);

	// spacing for tab elements
	ImGui::ItemSize(ImVec2(0, 62));

	ImGui::PushClipRect(child_pos + ImVec2(0.f, 62.f), child_pos + ImVec2(540, 457), false);
	draw_list->PushClipRect(child_pos + ImVec2(0.f, 62.f), child_pos + ImVec2(540, 457));
}

std::vector< Snowflake::Snowflake > snow;

void c_menu::draw_snow()
{
	
}

void c_menu::draw()
{
	this->init_textures();

	if (RENDER->screen.x <= 0.f || RENDER->screen.y <= 0.f)
	{
		g_cfg.misc.watermark_position.x = 0.f;
		g_cfg.misc.watermark_position.y = 0.f;

		g_cfg.misc.keybind_position.x = 0.f;
		g_cfg.misc.keybind_position.y = 0.f;

		g_cfg.misc.bomb_position.x = 0.f;
		g_cfg.misc.bomb_position.y = 0.f;

		g_cfg.misc.spectators_position.x = 0.f;
		g_cfg.misc.spectators_position.y = 0.f;
		return;
	}

	this->update_alpha();
	this->draw_binds();
	this->draw_bomb_indicator();
	this->draw_watermark();
	this->draw_spectators();

	static auto reset = false;
	static auto set_ui_focus = false;

	if (!g_cfg.misc.menu && alpha <= 0.f)
	{
		if (reset)
		{
			for (auto& a : item_animations)
			{
				a.second.reset();
				tab_alpha = 0.f;
				subtab_alpha = 0.f;
				subtab_alpha2 = 0.f;
			}
			reset = false;
		}

		HACKS->loading_config = false;
		set_ui_focus = false;
		return;
	}

	reset = true;

	if (!set_ui_focus)
	{
		ImGui::SetNextWindowFocus();
		set_ui_focus = true;
	}

	ImGui::SetColorEditOptions(ImGuiColorEditFlags_PickerHueBar | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_DisplayRGB);

	//this->draw_snow( );
	this->window_begin();
	this->draw_ui_background();
	this->draw_tabs();
	this->draw_ui_items();

	// bind dropdown / settings flyouts are drawn outside the tab child so they can
	// follow the menu window without being clipped by it
	this->draw_menu_popups();

	this->window_end();

	HACKS->loading_config = false;
}