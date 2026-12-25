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
    const float window_alpha = 255.f * alpha;
    const auto origin = get_window_pos();
    const auto bounds_max = origin + ImVec2(720.f, 520.f);
    const auto header_max = origin + ImVec2(720.f, 47.f);

    // Blur only the header back buffer. No filled rectangle is drawn over it,
    // so the blur reaches both side edges.
    imgui_blur::create_blur(list, origin, header_max,
        c_color(255, 255, 255, window_alpha).as_imcolor(), 6.f, ImDrawCornerFlags_Top);
    // Only the area above the separator is blurred. The body remains a
    // separate filled surface below that line.
    list->AddRectFilled(origin + ImVec2(0.f, 47.f), bounds_max,
        c_color(12, 15, 23, 230.f * alpha).as_imcolor(), 6.f, ImDrawCornerFlags_Bot);

    list->AddLine(origin + ImVec2(0.f, 46.f), origin + ImVec2(720.f, 46.f),
        c_color(255, 255, 255, 12.75f * alpha).as_imcolor());
    list->AddRect(origin, bounds_max,
        c_color(100, 100, 100, 100.f * alpha).as_imcolor(), 6.f);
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
    const float button_height = 20.f;
    const float gap = 5.f;
    const float nav_start = 16.f;
    const ImU32 accent = g_cfg.misc.ui_color.base().as_imcolor();

    auto with_alpha = [](ImU32 color, float a)
    {
        const auto alpha8 = static_cast<ImU32>(std::clamp(a, 0.f, 1.f) * 255.f);
        return (color & 0x00FFFFFFU) | (alpha8 << 24);
    };

    // The brand is centered above the compact, left-aligned tab strip.
    auto* font = ImGui::GetFont();
    const float title_font_size = 18.f;
    if (font)
    {
        const auto title_size = font->CalcTextSizeA(title_font_size, FLT_MAX, 0.f, "airflow");
        const float title_width = 16.f + 8.f + title_size.x;
        const float title_x = (720.f - title_width) * 0.5f;
        if (logo_texture)
            list->AddImage(reinterpret_cast<void*>(logo_texture), origin + ImVec2(title_x, 7.f),
                origin + ImVec2(title_x + 16.f, 23.f), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f),
                with_alpha(IM_COL32(240, 244, 252, 255), alpha));
        list->AddText(font, title_font_size, origin + ImVec2(title_x + 24.f, 6.f),
            with_alpha(IM_COL32(240, 244, 252, 255), alpha), "airflow");
    }

    std::vector< float > widths(count, 0.f);
    float raw_width = 0.f;
    for (int i = 0; i < count; ++i)
    {
        // Icon, icon/text gap, horizontal padding and the 1 px border.
        widths[i] = ImGui::CalcTextSize(tabs[i].c_str()).x + 34.f;
        raw_width += widths[i];
    }
    const float available_width = 688.f - gap * (count - 1);
    if (raw_width > available_width && raw_width > 0.f)
        for (auto& width : widths)
            width *= available_width / raw_width;

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.f, 0.f, 0.f, 0.f));

    float x = nav_start;
    for (int i = 0; i < count; ++i)
    {
        auto& info = tab_info[i];
        const auto button_min = origin + ImVec2(x, 52.f);
        const auto button_max = button_min + ImVec2(widths[i], button_height);
        const auto id = "##airflow_top_tab_" + std::to_string(i);

        ImGui::SetCursorScreenPos(button_min);
        bool hovered = false;
        const bool pressed = ImGui::ButtonEx(id.c_str(), ImVec2(widths[i], button_height), 0, &hovered);
        if (pressed)
            tab_selector = i;
        info.hovered = hovered;

        create_animation(info.hovered_alpha, hovered, 1.f, lerp_animation);
        create_animation(info.alpha, tab_selector == i, 0.8f, skip_disable | lerp_animation);

        const bool selected = tab_selector == i;
        info.selected = selected;
        const ImU32 background = selected ? accent : IM_COL32(255, 255, 255, 255);
        const float background_alpha = selected
            ? (0.10f + 0.08f * info.alpha) * alpha
            : (hovered ? 0.075f : 0.025f) * alpha;
        list->AddRectFilled(button_min, button_max, with_alpha(background, background_alpha), 4.f);
        list->AddRect(button_min, button_max,
            with_alpha(selected ? accent : IM_COL32(83, 94, 115, 255), (selected ? 0.65f : 0.25f) * alpha), 4.f);

        const ImU32 text_color = with_alpha(selected
            ? IM_COL32(244, 248, 255, 255)
            : IM_COL32(151, 163, 184, 255), (selected ? 1.f : 0.70f + 0.30f * info.hovered_alpha) * alpha);

        if (icon_textures[i])
            list->AddImage(reinterpret_cast<void*>(icon_textures[i]), button_min + ImVec2(6.f, 5.f),
                button_min + ImVec2(16.f, 15.f), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f),
                with_alpha(IM_COL32(255, 255, 255, 255), 0.85f * alpha));
        const float text_y = (button_height - ImGui::GetFontSize()) * 0.5f;
        list->AddText(ImGui::GetFont(), ImGui::GetFontSize(), button_min + ImVec2(20.f, text_y),
            text_color, tabs[i].c_str());
        x += widths[i] + gap;
    }

    ImGui::PopStyleColor(5);
    ImGui::SetCursorPos(previous_cursor);
}

void c_menu::draw_sub_tabs(int& selector, const std::vector< std::string >& tabs)
{
	control_width = 255.f;
	control_height = 48.f;
	auto* list = get_draw_list();
	if (!list || tabs.empty())
		return;

	const auto origin = get_window_pos();
	const float alpha = get_alpha();

	// Category sidebar used by the reference layout. The main tab navigation
	// stays at the top; only these secondary categories occupy the left rail.
	list->AddRectFilled(origin + ImVec2(16.f, 120.f), origin + ImVec2(158.f, 128.f + 34.f * static_cast<float>(tabs.size())),
		c_color(217, 217, 217, 20.f * alpha).as_imcolor(), 4.f);
	ImGui::SetCursorScreenPos(origin + ImVec2(20.f, 92.f));
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.62f * alpha));
	ImGui::TextUnformatted("Category");
	ImGui::PopStyleColor();

	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.f, 0.f, 0.f, 0.f));
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, alpha));
	const auto accent = g_cfg.misc.ui_color.base();
	for (int i = 0; i < static_cast<int>(tabs.size()); ++i)
	{
		auto& info = subtab_info[tabs[0]][i];
		const auto tab_min = origin + ImVec2(22.f, 126.f + 34.f * i);
		const auto tab_size = ImVec2(130.f, 30.f);
		const auto tab_max = tab_min + tab_size;
		ImGui::SetCursorScreenPos(tab_min);
		const auto id = CXOR("##sub_tab_") + tabs[i];
		info.selected = ImGui::ButtonEx(id.c_str(), tab_size, 0, &info.hovered);
		if (info.selected)
			selector = i;
		create_animation(info.hovered_alpha, info.hovered, 1.f, lerp_animation);
		create_animation(info.alpha, selector == i, 0.8f, skip_disable | lerp_animation);

		const bool selected = selector == i;
		if (selected)
		{
			list->AddRectFilled(tab_min, tab_max, accent.new_alpha(46.f * alpha * info.alpha).as_imcolor(), 4.f);
			list->AddRectFilled(tab_min, tab_min + ImVec2(2.f, tab_size.y), accent.new_alpha(255.f * alpha * info.alpha).as_imcolor(), 1.f);
		}
		else if (info.hovered)
			list->AddRectFilled(tab_min, tab_max, c_color(217, 217, 217, 20.f * alpha).as_imcolor(), 4.f);

		const float text_alpha = (selected ? 1.f : 0.58f + 0.42f * info.hovered_alpha) * alpha;
		list->AddText(ImGui::GetFont(), ImGui::GetFontSize(), tab_min + ImVec2(9.f, 7.f),
			ImColor(255, 255, 255, static_cast<int>(255.f * text_alpha)), tabs[i].c_str());
	}
	ImGui::PopStyleColor(4);

	// The caller creates a 528 px child here; its two 255 px columns plus
	// the 18 px gap match the preview layout without overlapping the sidebar.
	ImGui::SetCursorScreenPos(origin + ImVec2(176.f, 92.f));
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