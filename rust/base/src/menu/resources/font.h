#pragma once

#include "../imgui/imgui.h"
#include "../imgui/imgui_impl_dx11.h"
#include "heading.h"
#include "fa_icons.h"
#include "pixel7.h"
#include <fstream>
#include <string>

inline ImFont* g_titleFont = nullptr;
inline ImFont* g_uiFont = nullptr;
inline ImFont* g_hdrFont = nullptr;
inline ImFont* g_iconFont = nullptr;

inline constexpr int kPixelSizeCount = 4;
inline constexpr float kPixelSizes[kPixelSizeCount] = { 7.0f, 10.0f, 14.0f, 21.0f };
inline ImFont* g_pixelFonts[kPixelSizeCount] = { nullptr, nullptr, nullptr, nullptr };

inline constexpr float kTitleSize = 44.0f;

inline void LoadVisualFonts()
{
    ImGuiIO& io = ImGui::GetIO();
    static const ImWchar ascii[] = { 0x20, 0x7E, 0 };
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    g_titleFont = io.Fonts->AddFontFromMemoryTTF((void*)HEADING_TTF, (int)HEADING_TTF_SIZE, kTitleSize, &cfg, ascii);
    ImFontConfig ui;
    ui.FontDataOwnedByAtlas = false;
    ui.OversampleH = 2;
    ui.OversampleV = 2;

    const char* verdana = "C:\\Windows\\Fonts\\verdana.ttf";
    std::ifstream probe(verdana, std::ios::binary);
    if (probe.good())
    {
        probe.close();
        ImFontConfig v1;
        v1.OversampleH = 2;
        v1.OversampleV = 2;
        g_uiFont = io.Fonts->AddFontFromFileTTF(verdana, 15.0f, &v1);
        ImFontConfig v2;
        v2.OversampleH = 2;
        v2.OversampleV = 2;
        g_hdrFont = io.Fonts->AddFontFromFileTTF(verdana, 12.0f, &v2);
    }
    else
    {
        g_uiFont = io.Fonts->AddFontFromMemoryTTF((void*)HEADING_TTF, (int)HEADING_TTF_SIZE, 14.0f, &ui, ascii);
        g_hdrFont = g_uiFont;
    }
    ImFontConfig ic;
    ic.FontDataOwnedByAtlas = false;
    ic.OversampleH = 2;
    ic.OversampleV = 2;
    static const ImWchar fa[] = { 0xF000, 0xF8FF, 0 };
    g_iconFont = io.Fonts->AddFontFromMemoryTTF((void*)FA_ICONS_TTF, (int)FA_ICONS_TTF_SIZE, 15.0f, &ic, fa);

    for (int i = 0; i < kPixelSizeCount; ++i)
    {
        ImFontConfig p;
        p.FontDataOwnedByAtlas = false;
        p.OversampleH = 1;
        p.OversampleV = 1;
        p.PixelSnapH = true;
        g_pixelFonts[i] = io.Fonts->AddFontFromMemoryTTF((void*)PIXEL7_TTF, PIXEL7_TTF_SIZE, kPixelSizes[i], &p, ascii);
    }
    io.Fonts->Build();
    io.FontDefault = g_uiFont ? g_uiFont : io.Fonts->Fonts[0];
    ImGui_ImplDX11_InvalidateDeviceObjects();
    ImGui_ImplDX11_CreateDeviceObjects();
}
