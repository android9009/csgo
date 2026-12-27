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
	list->PushClipRect(window_pos, ImVec2(window_pos.x + 620, window_pos.y + 520));

	// push rect for window
	ImGui::PushClipRect(window_pos, ImVec2(window_pos.x + 620, window_pos.y + 520), false);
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
    const auto bounds_max = origin + ImVec2(620.f, 520.f);
    const auto header_max = origin + ImVec2(620.f, 47.f);

    // Blur only the header back buffer. No filled rectangle is drawn over it,
    // so the blur reaches both side edges.
    imgui_blur::create_blur(list, origin, header_max,
        c_color(255, 255, 255, window_alpha).as_imcolor(), 6.f, ImDrawCornerFlags_Top);
    // Only the area above the separator is blurred. The body remains a
    // separate filled surface below that line.
    // header tint over the blur (reference header #1b202d)
    list->AddRectFilled(origin, header_max, c_color(27, 32, 45, 31.f * alpha).as_imcolor(), 10.f, ImDrawCornerFlags_Top);

    // body: vertical gradient rgb(16,20,30) 98% -> rgb(10,13,20) 97%
    auto body_grad = ImDrawPaint().SetLinearGradient(origin + ImVec2(0.f, 47.f), bounds_max,
        c_color(16, 20, 30, 250.f * alpha).as_imvec4(), c_color(10, 13, 20, 247.f * alpha).as_imvec4());
    list->AddRectFilledMultiColor(origin + ImVec2(0.f, 47.f), bounds_max, body_grad, 10.f, ImDrawCornerFlags_Bot);

    // separator: horizontal gradient transparent -> accent 35% -> slate 35% -> transparent
    for (int i = 0; i < 40; ++i)
    {
        const float tm = (i + 0.5f) / 40.f;
        float r = 0.f, g = 0.f, b = 0.f, a = 0.f;
        if (tm < 0.33f)
        {
            const float k = tm / 0.33f;
            r = 168.f * k; g = 168.f * k; b = 255.f * k; a = 89.f * k;
        }
        else if (tm < 0.66f)
        {
            const float k = (tm - 0.33f) / 0.33f;
            r = 168.f + (100.f - 168.f) * k; g = 168.f + (115.f - 168.f) * k; b = 255.f + (145.f - 255.f) * k; a = 89.f;
        }
        else
        {
            const float k = (tm - 0.66f) / 0.34f;
            r = 100.f * (1.f - k); g = 115.f * (1.f - k); b = 145.f * (1.f - k); a = 89.f * (1.f - k);
        }
        list->AddLine(origin + ImVec2(620.f * i / 40.f, 46.f), origin + ImVec2(620.f * (i + 1) / 40.f, 46.f),
            IM_COL32(static_cast<int>(r), static_cast<int>(g), static_cast<int>(b), static_cast<int>(a * alpha)));
    }

    list->AddRect(origin, bounds_max,
        c_color(130, 145, 175, 97.f * alpha).as_imcolor(), 10.f);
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
        const float title_x = (620.f - title_width) * 0.5f;
        if (logo_texture)
            list->AddImage(reinterpret_cast<void*>(logo_texture), origin + ImVec2(title_x, 7.f),
                origin + ImVec2(title_x + 16.f, 23.f), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f),
                with_alpha(IM_COL32(240, 244, 252, 255), alpha));
        list->AddText(font, title_font_size, origin + ImVec2(title_x + 24.f, 6.f),
            with_alpha(IM_COL32(240, 244, 252, 255), alpha), "airflow");
    }

    ImGui::PushFont(RENDER->fonts.main11.get());

    std::vector< float > widths(count, 0.f);
    float raw_width = 0.f;
    for (int i = 0; i < count; ++i)
    {
        // Icon, icon/text gap, horizontal padding and the 1 px border.
        widths[i] = ImGui::CalcTextSize(tabs[i].c_str()).x + 34.f;
        raw_width += widths[i];
    }
    const float available_width = 588.f - gap * (count - 1);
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
        if (selected)
        {
            // glow + vertical gradient accent 26% -> 12% (reference .tab.selected)
            list->AddRectFilled(button_min - ImVec2(3.f, 3.f), button_max + ImVec2(3.f, 3.f), with_alpha(accent, 0.16f * info.alpha * alpha), 7.f);
            const auto accent4 = ImColor(accent).Value;
            auto tab_grad = ImDrawPaint().SetLinearGradient(button_min, button_max,
                ImVec4(accent4.x, accent4.y, accent4.z, 0.26f * info.alpha * alpha),
                ImVec4(accent4.x, accent4.y, accent4.z, 0.12f * info.alpha * alpha));
            list->AddRectFilledMultiColor(button_min, button_max, tab_grad, 4.f);
            list->AddLine(button_min + ImVec2(1.f, 1.f), ImVec2(button_max.x - 1.f, button_min.y + 1.f), with_alpha(IM_COL32(255, 255, 255, 255), 0.14f * info.alpha * alpha));
        }
        else
        {
            list->AddRectFilled(button_min, button_max, with_alpha(IM_COL32(255, 255, 255, 255), (hovered ? 0.075f : 0.025f) * alpha), 4.f);
        }
        list->AddRect(button_min, button_max,
            with_alpha(selected ? accent : IM_COL32(83, 94, 115, 255),
                (selected ? 0.72f * info.alpha : 0.25f + 0.20f * info.hovered_alpha) * alpha), 4.f);

        ImU32 muted = IM_COL32(151, 163, 184, 255);
        if (!selected && info.hovered_alpha > 0.f)
        {
            const float h = info.hovered_alpha;
            muted = IM_COL32(static_cast<ImU32>(151.f + 81.f * h), static_cast<ImU32>(163.f + 75.f * h), static_cast<ImU32>(184.f + 68.f * h), 255);
        }
        const ImU32 text_color = with_alpha(selected ? IM_COL32(244, 248, 255, 255) : muted,
            (selected ? 1.f : 0.70f + 0.30f * info.hovered_alpha) * alpha);

        if (icon_textures[i])
            list->AddImage(reinterpret_cast<void*>(icon_textures[i]), button_min + ImVec2(10.f, 5.f),
                button_min + ImVec2(20.f, 15.f), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f),
                with_alpha(IM_COL32(255, 255, 255, 255), 0.85f * alpha));
        const float text_y = (button_height - ImGui::GetFontSize()) * 0.5f;
        list->AddText(ImGui::GetFont(), ImGui::GetFontSize(), button_min + ImVec2(24.f, text_y),
            text_color, tabs[i].c_str());
        x += widths[i] + gap;
    }

    ImGui::PopStyleColor(5);
    ImGui::PopFont();
    ImGui::SetCursorPos(previous_cursor);
}

// Baked from menu_preview.html SUBTAB_ICONS (24x24 space; weapons = filled triangles).
struct svg_polyline { const ImVec2* pts; int count; bool closed; };
static const ImVec2 ICON_ENEMY_0[] = { { 8.00f, 7.00f }, { 8.20f, 8.24f }, { 8.76f, 9.35f }, { 9.65f, 10.24f }, { 10.76f, 10.80f }, { 12.00f, 11.00f }, { 13.24f, 10.80f }, { 14.35f, 10.24f }, { 15.24f, 9.35f }, { 15.80f, 8.24f }, { 16.00f, 7.00f }, { 15.80f, 5.76f }, { 15.24f, 4.65f }, { 14.35f, 3.76f }, { 13.24f, 3.20f }, { 12.00f, 3.00f }, { 10.76f, 3.20f }, { 9.65f, 3.76f }, { 8.76f, 4.65f }, { 8.20f, 5.76f }, { 8.00f, 7.00f } };
static const ImVec2 ICON_ENEMY_1[] = { { 6.00f, 21.00f }, { 6.00f, 19.00f }, { 6.20f, 17.76f }, { 6.76f, 16.65f }, { 7.65f, 15.76f }, { 8.76f, 15.20f }, { 10.00f, 15.00f }, { 13.50f, 15.00f } };
static const ImVec2 ICON_ENEMY_2[] = { { 22.00f, 22.00f }, { 17.00f, 17.00f } };
static const ImVec2 ICON_ENEMY_3[] = { { 17.00f, 22.00f }, { 22.00f, 17.00f } };
static const svg_polyline ICON_ENEMY[] = {
	{ ICON_ENEMY_0, 21, true },
	{ ICON_ENEMY_1, 8, false },
	{ ICON_ENEMY_2, 2, false },
	{ ICON_ENEMY_3, 2, false },
};
static const ImVec2 ICON_TEAMMATES_0[] = { { 8.00f, 7.00f }, { 8.20f, 8.24f }, { 8.76f, 9.35f }, { 9.65f, 10.24f }, { 10.76f, 10.80f }, { 12.00f, 11.00f }, { 13.24f, 10.80f }, { 14.35f, 10.24f }, { 15.24f, 9.35f }, { 15.80f, 8.24f }, { 16.00f, 7.00f }, { 15.80f, 5.76f }, { 15.24f, 4.65f }, { 14.35f, 3.76f }, { 13.24f, 3.20f }, { 12.00f, 3.00f }, { 10.76f, 3.20f }, { 9.65f, 3.76f }, { 8.76f, 4.65f }, { 8.20f, 5.76f }, { 8.00f, 7.00f } };
static const ImVec2 ICON_TEAMMATES_1[] = { { 16.00f, 19.00f }, { 22.00f, 19.00f } };
static const ImVec2 ICON_TEAMMATES_2[] = { { 19.00f, 16.00f }, { 19.00f, 22.00f } };
static const ImVec2 ICON_TEAMMATES_3[] = { { 6.00f, 21.00f }, { 6.00f, 19.00f }, { 6.20f, 17.76f }, { 6.76f, 16.65f }, { 7.65f, 15.76f }, { 8.76f, 15.20f }, { 10.00f, 15.00f }, { 14.00f, 15.00f } };
static const svg_polyline ICON_TEAMMATES[] = {
	{ ICON_TEAMMATES_0, 21, true },
	{ ICON_TEAMMATES_1, 2, false },
	{ ICON_TEAMMATES_2, 2, false },
	{ ICON_TEAMMATES_3, 8, false },
};
static const ImVec2 ICON_LOCAL_0[] = { { 3.00f, 12.00f }, { 3.44f, 14.78f }, { 4.72f, 17.29f }, { 6.71f, 19.28f }, { 9.22f, 20.56f }, { 12.00f, 21.00f }, { 14.78f, 20.56f }, { 17.29f, 19.28f }, { 19.28f, 17.29f }, { 20.56f, 14.78f }, { 21.00f, 12.00f }, { 20.56f, 9.22f }, { 19.28f, 6.71f }, { 17.29f, 4.72f }, { 14.78f, 3.44f }, { 12.00f, 3.00f }, { 9.22f, 3.44f }, { 6.71f, 4.72f }, { 4.72f, 6.71f }, { 3.44f, 9.22f }, { 3.00f, 12.00f } };
static const ImVec2 ICON_LOCAL_1[] = { { 9.00f, 10.00f }, { 9.15f, 10.93f }, { 9.57f, 11.76f }, { 10.24f, 12.43f }, { 11.07f, 12.85f }, { 12.00f, 13.00f }, { 12.93f, 12.85f }, { 13.76f, 12.43f }, { 14.43f, 11.76f }, { 14.85f, 10.93f }, { 15.00f, 10.00f }, { 14.85f, 9.07f }, { 14.43f, 8.24f }, { 13.76f, 7.57f }, { 12.93f, 7.15f }, { 12.00f, 7.00f }, { 11.07f, 7.15f }, { 10.24f, 7.57f }, { 9.57f, 8.24f }, { 9.15f, 9.07f }, { 9.00f, 10.00f } };
static const ImVec2 ICON_LOCAL_2[] = { { 6.17f, 18.85f }, { 6.72f, 17.70f }, { 7.61f, 16.79f }, { 8.74f, 16.20f }, { 10.00f, 16.00f }, { 14.00f, 16.00f }, { 15.26f, 16.20f }, { 16.39f, 16.79f }, { 17.28f, 17.71f }, { 17.83f, 18.86f } };
static const svg_polyline ICON_LOCAL[] = {
	{ ICON_LOCAL_0, 21, true },
	{ ICON_LOCAL_1, 21, true },
	{ ICON_LOCAL_2, 10, false },
};
static const ImVec2 ICON_MODULATE_0[] = { { 3.00f, 12.00f }, { 3.44f, 14.78f }, { 4.72f, 17.29f }, { 6.71f, 19.28f }, { 9.22f, 20.56f }, { 12.00f, 21.00f }, { 14.78f, 20.56f }, { 17.29f, 19.28f }, { 19.28f, 17.29f }, { 20.56f, 14.78f }, { 21.00f, 12.00f }, { 20.56f, 9.22f }, { 19.28f, 6.71f }, { 17.29f, 4.72f }, { 14.78f, 3.44f }, { 12.00f, 3.00f }, { 9.22f, 3.44f }, { 6.71f, 4.72f }, { 4.72f, 6.71f }, { 3.44f, 9.22f }, { 3.00f, 12.00f } };
static const ImVec2 ICON_MODULATE_1[] = { { 3.60f, 9.00f }, { 20.40f, 9.00f } };
static const ImVec2 ICON_MODULATE_2[] = { { 3.60f, 15.00f }, { 20.40f, 15.00f } };
static const ImVec2 ICON_MODULATE_3[] = { { 11.50f, 3.00f }, { 9.22f, 8.86f }, { 9.22f, 15.14f }, { 11.50f, 21.00f } };
static const ImVec2 ICON_MODULATE_4[] = { { 12.50f, 3.00f }, { 14.78f, 8.86f }, { 14.78f, 15.14f }, { 12.50f, 21.00f } };
static const svg_polyline ICON_MODULATE[] = {
	{ ICON_MODULATE_0, 21, true },
	{ ICON_MODULATE_1, 2, false },
	{ ICON_MODULATE_2, 2, false },
	{ ICON_MODULATE_3, 4, false },
	{ ICON_MODULATE_4, 4, false },
};
static const ImVec2 ICON_CAMERA_0[] = { { 15.50f, 10.80f }, { 21.00f, 8.00f }, { 21.00f, 16.00f }, { 15.50f, 13.20f } };
static const ImVec2 ICON_CAMERA_1[] = { { 5.00f, 7.00f }, { 13.50f, 7.00f }, { 14.27f, 7.15f }, { 14.91f, 7.59f }, { 15.35f, 8.23f }, { 15.50f, 9.00f }, { 15.50f, 15.00f }, { 15.35f, 15.77f }, { 14.91f, 16.41f }, { 14.27f, 16.85f }, { 13.50f, 17.00f }, { 5.00f, 17.00f }, { 4.23f, 16.85f }, { 3.59f, 16.41f }, { 3.15f, 15.77f }, { 3.00f, 15.00f }, { 3.00f, 9.00f }, { 3.15f, 8.23f }, { 3.59f, 7.59f }, { 4.23f, 7.15f }, { 5.00f, 7.00f } };
static const svg_polyline ICON_CAMERA[] = {
	{ ICON_CAMERA_0, 4, false },
	{ ICON_CAMERA_1, 21, true },
};
static const ImVec2 ICON_MOVEMENT_0[] = { { 3.00f, 8.00f }, { 12.40f, 8.00f }, { 13.14f, 7.88f }, { 13.81f, 7.54f }, { 14.34f, 7.00f }, { 14.68f, 6.33f }, { 14.80f, 5.58f }, { 14.67f, 4.84f }, { 14.32f, 4.17f }, { 13.78f, 3.64f }, { 13.11f, 3.31f }, { 12.36f, 3.20f }, { 11.62f, 3.33f }, { 10.95f, 3.68f }, { 10.43f, 4.22f }, { 10.10f, 4.90f } };
static const ImVec2 ICON_MOVEMENT_1[] = { { 2.50f, 12.20f }, { 15.80f, 12.20f }, { 16.54f, 12.32f }, { 17.21f, 12.66f }, { 17.74f, 13.20f }, { 18.08f, 13.87f }, { 18.20f, 14.62f }, { 18.07f, 15.36f }, { 17.72f, 16.03f }, { 17.18f, 16.56f }, { 16.51f, 16.89f }, { 15.76f, 17.00f }, { 15.02f, 16.87f }, { 14.35f, 16.52f }, { 13.83f, 15.98f }, { 13.50f, 15.30f } };
static const ImVec2 ICON_MOVEMENT_2[] = { { 3.50f, 16.40f }, { 9.30f, 16.40f } };
static const svg_polyline ICON_MOVEMENT[] = {
	{ ICON_MOVEMENT_0, 16, false },
	{ ICON_MOVEMENT_1, 16, false },
	{ ICON_MOVEMENT_2, 2, false },
};
static const ImVec2 ICON_EVENTS_0[] = { { 3.50f, 10.00f }, { 20.50f, 10.00f } };
static const ImVec2 ICON_EVENTS_1[] = { { 8.00f, 3.00f }, { 8.00f, 7.00f } };
static const ImVec2 ICON_EVENTS_2[] = { { 16.00f, 3.00f }, { 16.00f, 7.00f } };
static const ImVec2 ICON_EVENTS_3[] = { { 5.50f, 5.00f }, { 18.50f, 5.00f }, { 19.27f, 5.15f }, { 19.91f, 5.59f }, { 20.35f, 6.23f }, { 20.50f, 7.00f }, { 20.50f, 18.50f }, { 20.35f, 19.27f }, { 19.91f, 19.91f }, { 19.27f, 20.35f }, { 18.50f, 20.50f }, { 5.50f, 20.50f }, { 4.73f, 20.35f }, { 4.09f, 19.91f }, { 3.65f, 19.27f }, { 3.50f, 18.50f }, { 3.50f, 7.00f }, { 3.65f, 6.23f }, { 4.09f, 5.59f }, { 4.73f, 5.15f }, { 5.50f, 5.00f } };
static const svg_polyline ICON_EVENTS[] = {
	{ ICON_EVENTS_0, 2, false },
	{ ICON_EVENTS_1, 2, false },
	{ ICON_EVENTS_2, 2, false },
	{ ICON_EVENTS_3, 21, true },
};
static const ImVec2 ICON_OTHER_0[] = { { 5.60f, 4.00f }, { 8.90f, 4.00f }, { 9.51f, 4.12f }, { 10.03f, 4.47f }, { 10.38f, 4.99f }, { 10.50f, 5.60f }, { 10.50f, 8.90f }, { 10.38f, 9.51f }, { 10.03f, 10.03f }, { 9.51f, 10.38f }, { 8.90f, 10.50f }, { 5.60f, 10.50f }, { 4.99f, 10.38f }, { 4.47f, 10.03f }, { 4.12f, 9.51f }, { 4.00f, 8.90f }, { 4.00f, 5.60f }, { 4.12f, 4.99f }, { 4.47f, 4.47f }, { 4.99f, 4.12f }, { 5.60f, 4.00f } };
static const ImVec2 ICON_OTHER_1[] = { { 15.10f, 4.00f }, { 18.40f, 4.00f }, { 19.01f, 4.12f }, { 19.53f, 4.47f }, { 19.88f, 4.99f }, { 20.00f, 5.60f }, { 20.00f, 8.90f }, { 19.88f, 9.51f }, { 19.53f, 10.03f }, { 19.01f, 10.38f }, { 18.40f, 10.50f }, { 15.10f, 10.50f }, { 14.49f, 10.38f }, { 13.97f, 10.03f }, { 13.62f, 9.51f }, { 13.50f, 8.90f }, { 13.50f, 5.60f }, { 13.62f, 4.99f }, { 13.97f, 4.47f }, { 14.49f, 4.12f }, { 15.10f, 4.00f } };
static const ImVec2 ICON_OTHER_2[] = { { 5.60f, 13.50f }, { 8.90f, 13.50f }, { 9.51f, 13.62f }, { 10.03f, 13.97f }, { 10.38f, 14.49f }, { 10.50f, 15.10f }, { 10.50f, 18.40f }, { 10.38f, 19.01f }, { 10.03f, 19.53f }, { 9.51f, 19.88f }, { 8.90f, 20.00f }, { 5.60f, 20.00f }, { 4.99f, 19.88f }, { 4.47f, 19.53f }, { 4.12f, 19.01f }, { 4.00f, 18.40f }, { 4.00f, 15.10f }, { 4.12f, 14.49f }, { 4.47f, 13.97f }, { 4.99f, 13.62f }, { 5.60f, 13.50f } };
static const ImVec2 ICON_OTHER_3[] = { { 15.10f, 13.50f }, { 18.40f, 13.50f }, { 19.01f, 13.62f }, { 19.53f, 13.97f }, { 19.88f, 14.49f }, { 20.00f, 15.10f }, { 20.00f, 18.40f }, { 19.88f, 19.01f }, { 19.53f, 19.53f }, { 19.01f, 19.88f }, { 18.40f, 20.00f }, { 15.10f, 20.00f }, { 14.49f, 19.88f }, { 13.97f, 19.53f }, { 13.62f, 19.01f }, { 13.50f, 18.40f }, { 13.50f, 15.10f }, { 13.62f, 14.49f }, { 13.97f, 13.97f }, { 14.49f, 13.62f }, { 15.10f, 13.50f } };
static const svg_polyline ICON_OTHER[] = {
	{ ICON_OTHER_0, 21, true },
	{ ICON_OTHER_1, 21, true },
	{ ICON_OTHER_2, 21, true },
	{ ICON_OTHER_3, 21, true },
};
static const ImVec2 ICON_ANTI_AIM_0[] = { { 12.00f, 2.50f }, { 12.00f, 6.00f } };
static const ImVec2 ICON_ANTI_AIM_1[] = { { 12.00f, 18.00f }, { 12.00f, 21.50f } };
static const ImVec2 ICON_ANTI_AIM_2[] = { { 2.50f, 12.00f }, { 6.00f, 12.00f } };
static const ImVec2 ICON_ANTI_AIM_3[] = { { 18.00f, 12.00f }, { 21.50f, 12.00f } };
static const ImVec2 ICON_ANTI_AIM_4[] = { { 5.20f, 5.20f }, { 18.80f, 18.80f } };
static const ImVec2 ICON_ANTI_AIM_5[] = { { 20.00f, 12.00f }, { 19.73f, 14.07f }, { 18.93f, 16.00f }, { 17.66f, 17.66f }, { 16.00f, 18.93f }, { 14.07f, 19.73f }, { 12.00f, 20.00f }, { 9.93f, 19.73f }, { 8.00f, 18.93f }, { 6.34f, 17.66f }, { 5.07f, 16.00f }, { 4.27f, 14.07f }, { 4.00f, 12.00f }, { 4.27f, 9.93f }, { 5.07f, 8.00f }, { 6.34f, 6.34f }, { 8.00f, 5.07f }, { 9.93f, 4.27f }, { 12.00f, 4.00f }, { 14.07f, 4.27f }, { 16.00f, 5.07f }, { 17.66f, 6.34f }, { 18.93f, 8.00f }, { 19.73f, 9.93f } };
static const svg_polyline ICON_ANTI_AIM[] = {
	{ ICON_ANTI_AIM_0, 2, false },
	{ ICON_ANTI_AIM_1, 2, false },
	{ ICON_ANTI_AIM_2, 2, false },
	{ ICON_ANTI_AIM_3, 2, false },
	{ ICON_ANTI_AIM_4, 2, false },
	{ ICON_ANTI_AIM_5, 24, true },
};
static const ImVec2 ICON_DEFENSIVE_0[] = { { 12.00f, 3.00f }, { 19.00f, 5.80f }, { 19.00f, 11.90f }, { 18.94f, 12.97f }, { 18.76f, 13.98f }, { 18.47f, 14.94f }, { 18.07f, 15.84f }, { 17.58f, 16.68f }, { 17.00f, 17.46f }, { 16.33f, 18.19f }, { 15.59f, 18.86f }, { 14.78f, 19.48f }, { 13.91f, 20.04f }, { 12.98f, 20.55f }, { 12.00f, 21.00f }, { 11.02f, 20.55f }, { 10.09f, 20.04f }, { 9.22f, 19.48f }, { 8.41f, 18.86f }, { 7.67f, 18.19f }, { 7.00f, 17.46f }, { 6.42f, 16.68f }, { 5.93f, 15.84f }, { 5.53f, 14.94f }, { 5.24f, 13.98f }, { 5.06f, 12.97f }, { 5.00f, 11.90f }, { 5.00f, 5.80f }, { 12.00f, 3.00f }, { 12.00f, 3.00f } };
static const ImVec2 ICON_DEFENSIVE_1[] = { { 9.20f, 11.90f }, { 11.20f, 13.90f }, { 15.20f, 9.80f } };
static const svg_polyline ICON_DEFENSIVE[] = {
	{ ICON_DEFENSIVE_0, 30, true },
	{ ICON_DEFENSIVE_1, 3, false },
};
static const ImVec2 ICON_OPTIONS_0[] = { { 4.00f, 7.00f }, { 11.00f, 7.00f } };
static const ImVec2 ICON_OPTIONS_1[] = { { 15.50f, 7.00f }, { 20.00f, 7.00f } };
static const ImVec2 ICON_OPTIONS_2[] = { { 4.00f, 12.00f }, { 6.50f, 12.00f } };
static const ImVec2 ICON_OPTIONS_3[] = { { 10.50f, 12.00f }, { 20.00f, 12.00f } };
static const ImVec2 ICON_OPTIONS_4[] = { { 4.00f, 17.00f }, { 14.00f, 17.00f } };
static const ImVec2 ICON_OPTIONS_5[] = { { 18.00f, 17.00f }, { 20.00f, 17.00f } };
static const ImVec2 ICON_OPTIONS_6[] = { { 15.30f, 7.00f }, { 15.23f, 7.54f }, { 15.02f, 8.05f }, { 14.68f, 8.48f }, { 14.25f, 8.82f }, { 13.74f, 9.03f }, { 13.20f, 9.10f }, { 12.66f, 9.03f }, { 12.15f, 8.82f }, { 11.72f, 8.48f }, { 11.38f, 8.05f }, { 11.17f, 7.54f }, { 11.10f, 7.00f }, { 11.17f, 6.46f }, { 11.38f, 5.95f }, { 11.72f, 5.52f }, { 12.15f, 5.18f }, { 12.66f, 4.97f }, { 13.20f, 4.90f }, { 13.74f, 4.97f }, { 14.25f, 5.18f }, { 14.68f, 5.52f }, { 15.02f, 5.95f }, { 15.23f, 6.46f } };
static const ImVec2 ICON_OPTIONS_7[] = { { 10.30f, 12.00f }, { 10.23f, 12.54f }, { 10.02f, 13.05f }, { 9.68f, 13.48f }, { 9.25f, 13.82f }, { 8.74f, 14.03f }, { 8.20f, 14.10f }, { 7.66f, 14.03f }, { 7.15f, 13.82f }, { 6.72f, 13.48f }, { 6.38f, 13.05f }, { 6.17f, 12.54f }, { 6.10f, 12.00f }, { 6.17f, 11.46f }, { 6.38f, 10.95f }, { 6.72f, 10.52f }, { 7.15f, 10.18f }, { 7.66f, 9.97f }, { 8.20f, 9.90f }, { 8.74f, 9.97f }, { 9.25f, 10.18f }, { 9.68f, 10.52f }, { 10.02f, 10.95f }, { 10.23f, 11.46f } };
static const ImVec2 ICON_OPTIONS_8[] = { { 18.10f, 17.00f }, { 18.03f, 17.54f }, { 17.82f, 18.05f }, { 17.48f, 18.48f }, { 17.05f, 18.82f }, { 16.54f, 19.03f }, { 16.00f, 19.10f }, { 15.46f, 19.03f }, { 14.95f, 18.82f }, { 14.52f, 18.48f }, { 14.18f, 18.05f }, { 13.97f, 17.54f }, { 13.90f, 17.00f }, { 13.97f, 16.46f }, { 14.18f, 15.95f }, { 14.52f, 15.52f }, { 14.95f, 15.18f }, { 15.46f, 14.97f }, { 16.00f, 14.90f }, { 16.54f, 14.97f }, { 17.05f, 15.18f }, { 17.48f, 15.52f }, { 17.82f, 15.95f }, { 18.03f, 16.46f } };
static const svg_polyline ICON_OPTIONS[] = {
	{ ICON_OPTIONS_0, 2, false },
	{ ICON_OPTIONS_1, 2, false },
	{ ICON_OPTIONS_2, 2, false },
	{ ICON_OPTIONS_3, 2, false },
	{ ICON_OPTIONS_4, 2, false },
	{ ICON_OPTIONS_5, 2, false },
	{ ICON_OPTIONS_6, 24, true },
	{ ICON_OPTIONS_7, 24, true },
	{ ICON_OPTIONS_8, 24, true },
};
static const ImVec2 ICON_WEAPONS_TRIS[] = {
	{ 2.38f, 8.61f }, { 3.71f, 5.43f }, { 3.71f, 5.43f },
	{ 2.38f, 8.61f }, { 3.71f, 5.43f }, { 5.33f, 5.43f },
	{ 2.38f, 8.61f }, { 5.33f, 5.43f }, { 5.33f, 8.03f },
	{ 2.38f, 8.61f }, { 5.33f, 8.03f }, { 6.03f, 8.03f },
	{ 6.03f, 8.03f }, { 6.03f, 5.43f }, { 6.85f, 5.43f },
	{ 6.03f, 8.03f }, { 6.85f, 5.43f }, { 6.85f, 8.03f },
	{ 7.55f, 8.03f }, { 7.55f, 5.43f }, { 8.33f, 5.43f },
	{ 7.55f, 8.03f }, { 8.33f, 5.43f }, { 8.33f, 8.03f },
	{ 9.04f, 8.03f }, { 9.04f, 5.43f }, { 21.40f, 5.43f },
	{ 9.04f, 8.03f }, { 21.40f, 5.43f }, { 21.42f, 8.61f },
	{ 9.04f, 8.03f }, { 21.42f, 8.61f }, { 2.38f, 8.61f },
	{ 2.38f, 8.61f }, { 6.03f, 8.03f }, { 6.85f, 8.03f },
	{ 2.38f, 8.61f }, { 6.85f, 8.03f }, { 7.55f, 8.03f },
	{ 2.38f, 8.61f }, { 7.55f, 8.03f }, { 8.33f, 8.03f },
	{ 2.38f, 8.61f }, { 8.33f, 8.03f }, { 9.04f, 8.03f },
	{ 21.89f, 6.17f }, { 22.77f, 6.17f }, { 22.77f, 8.08f },
	{ 21.89f, 6.17f }, { 22.77f, 8.08f }, { 21.89f, 8.08f },
	{ 11.83f, 13.92f }, { 12.35f, 11.06f }, { 12.35f, 11.06f },
	{ 9.13f, 11.86f }, { 9.08f, 13.44f }, { 8.41f, 12.80f },
	{ 9.13f, 11.86f }, { 8.41f, 12.80f }, { 8.52f, 11.14f },
	{ 7.93f, 11.15f }, { 7.32f, 13.92f }, { 1.35f, 19.05f },
	{ 7.93f, 11.15f }, { 1.35f, 19.05f }, { 3.63f, 10.81f },
	{ 7.93f, 11.15f }, { 3.63f, 10.81f }, { 2.66f, 9.31f },
	{ 2.66f, 9.31f }, { 21.42f, 9.31f }, { 21.43f, 10.85f },
	{ 2.66f, 9.31f }, { 21.43f, 10.85f }, { 13.24f, 11.04f },
	{ 7.13f, 14.80f }, { 6.12f, 19.39f }, { 1.35f, 19.05f },
	{ 7.13f, 14.80f }, { 1.35f, 19.05f }, { 7.32f, 13.92f },
	{ 7.13f, 14.80f }, { 7.32f, 13.92f }, { 11.83f, 13.92f },
	{ 10.29f, 11.10f }, { 9.13f, 11.86f }, { 8.52f, 11.14f },
	{ 10.29f, 11.10f }, { 8.52f, 11.14f }, { 7.93f, 11.15f },
	{ 10.29f, 11.10f }, { 7.93f, 11.15f }, { 2.66f, 9.31f },
	{ 12.56f, 14.80f }, { 7.13f, 14.80f }, { 11.83f, 13.92f },
	{ 12.56f, 14.80f }, { 11.83f, 13.92f }, { 12.35f, 11.06f },
	{ 12.35f, 11.06f }, { 10.29f, 11.10f }, { 2.66f, 9.31f },
	{ 13.24f, 11.04f }, { 12.56f, 14.80f }, { 12.35f, 11.06f },
	{ 13.24f, 11.04f }, { 12.35f, 11.06f }, { 2.66f, 9.31f },
};
static const svg_polyline* const ICON_SETS[] = { ICON_ENEMY, ICON_TEAMMATES, ICON_LOCAL, nullptr, ICON_MODULATE, ICON_CAMERA, ICON_MOVEMENT, ICON_EVENTS, ICON_OTHER, ICON_ANTI_AIM, ICON_DEFENSIVE, ICON_OPTIONS };
static const int ICON_SET_COUNTS[] = { 4, 4, 3, 0, 5, 2, 3, 4, 4, 6, 2, 9 };
static void draw_subtab_icon(ImDrawList* list, const ImVec2& c, int kind, ImU32 col, float thick)
{
	// baked SVG paths from the HTML reference, drawn in a 17 px box
	const float scale = 17.f / 24.f;
	auto map_pt = [&](const ImVec2& pt) { return ImVec2(c.x + (pt.x - 12.f) * scale, c.y + (pt.y - 12.f) * scale); };

	if (kind == 3)
	{
		for (int i = 0; i + 2 < IM_ARRAYSIZE(ICON_WEAPONS_TRIS); i += 3)
			list->AddTriangleFilled(map_pt(ICON_WEAPONS_TRIS[i]), map_pt(ICON_WEAPONS_TRIS[i + 1]), map_pt(ICON_WEAPONS_TRIS[i + 2]), col);
		return;
	}

	if (kind < 0 || kind > 11 || !ICON_SETS[kind])
		return;

	for (int p = 0; p < ICON_SET_COUNTS[kind]; ++p)
	{
		const auto& poly = ICON_SETS[kind][p];
		for (int i = 0; i < poly.count; ++i)
			list->PathLineTo(map_pt(poly.pts[i]));
		list->PathStroke(col, poly.closed, thick);
	}
}

void c_menu::draw_sub_tabs(int& selector, const std::vector< std::string >& tabs)
{
	control_width = 254.f;
	control_height = 48.f;
	auto* list = get_draw_list();
	if (!list || tabs.empty())
		return;

	const auto origin = get_window_pos();
	const float alpha = get_alpha();
	const int count = static_cast<int>(tabs.size());

	// 48 px icon rail at (16,92)-(64,...); the tab name is the tooltip only.
	const float rail_h = 12.f + 40.f * static_cast<float>(count);
	list->AddRectFilled(origin + ImVec2(16.f, 92.f), origin + ImVec2(64.f, 92.f + rail_h),
		c_color(217, 217, 217, 20.f * alpha).as_imcolor(), 4.f);

	auto icon_kind_for = [](const std::string& name) {
		if (name == "Enemy") return 0;
		if (name == "Teammates") return 1;
		if (name == "Local") return 2;
		if (name == "Weapons") return 3;
		if (name == "Modulate") return 4;
		if (name == "Camera") return 5;
		if (name == "Movement") return 6;
		if (name == "Events") return 7;
		if (name == "Anti Aim") return 9;
		if (name == "Defensive") return 10;
		if (name == "Options") return 11;
		return 8;
	};

	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.f, 0.f, 0.f, 0.f));
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, alpha));
	const auto accent = g_cfg.misc.ui_color.base();
	for (int i = 0; i < count; ++i)
	{
		auto& info = subtab_info[tabs[0]][i];
		const auto tab_min = origin + ImVec2(22.f, 98.f + 40.f * i);
		const auto tab_size = ImVec2(36.f, 36.f);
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
			list->AddRect(tab_min, tab_max, accent.new_alpha(56.f * alpha * info.alpha).as_imcolor(), 4.f);
			list->AddRectFilled(tab_min, tab_min + ImVec2(2.f, tab_size.y), accent.new_alpha(255.f * alpha * info.alpha).as_imcolor(), 1.f);
		}
		else if (info.hovered)
			list->AddRectFilled(tab_min, tab_max, c_color(255, 255, 255, 13.f * alpha).as_imcolor(), 4.f);

		if (info.hovered)
			ImGui::SetTooltip("%s", tabs[i].c_str());

		const float icon_alpha = (selected ? 1.f : 0.58f + 0.42f * info.hovered_alpha) * alpha;
		draw_subtab_icon(list, tab_min + ImVec2(18.f, 18.f), icon_kind_for(tabs[i]),
			ImColor(255, 255, 255, static_cast<int>(255.f * icon_alpha)), 1.4f);
	}
	ImGui::PopStyleColor(4);

	// The caller creates a 526 px child here; its two 254 px columns plus
	// the 18 px gap match the reference layout without overlapping the rail.
	ImGui::SetCursorScreenPos(origin + ImVec2(78.f, 92.f));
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