#pragma once

#include <cmath>
#include <string>
#include "../../menu/imgui/imgui.h"
#include "../../menu/resources/font.h"

namespace visuals::text
{
    inline ImFont* font()
    {
        // вместо pixel7 — нормальный UI-шрифт (Verdana, есть кириллица)
        return g_uiFont ? g_uiFont : (g_pixelFonts[1] ? g_pixelFonts[1] : nullptr);
    }

    inline float size()
    {
        return g_uiFont ? 13.0f : 10.0f;
    }

    inline void outlined(ImDrawList* dl, float x, float y, const char* str, ImU32 col)
    {
        if (!dl || !str || !*str)
            return;

        ImFont* f = font();
        if (!f)
            return;

        const float fs = size();
        static const ImVec2 offsets[8] = {
            ImVec2(-1.0f, -1.0f), ImVec2(0.0f, -1.0f), ImVec2(1.0f, -1.0f),
            ImVec2(-1.0f,  0.0f),                      ImVec2(1.0f,  0.0f),
            ImVec2(-1.0f,  1.0f), ImVec2(0.0f,  1.0f), ImVec2(1.0f,  1.0f)
        };

        for (int i = 0; i < 8; ++i)
            dl->AddText(f, fs, ImVec2(x + offsets[i].x, y + offsets[i].y), IM_COL32(0, 0, 0, 255), str);

        dl->AddText(f, fs, ImVec2(x, y), col, str);
    }

    inline void above(ImDrawList* dl, float x0, float y0, float x1, const std::string& str, ImU32 col)
    {
        ImFont* f = font();
        if (!dl || !f || str.empty())
            return;

        const float fs = size();
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, str.c_str());
        const float tx = std::floor(x0 + (x1 - x0) * 0.5f - ts.x * 0.5f);
        const float ty = std::floor(y0 - ts.y - 3.0f);

        outlined(dl, tx, ty, str.c_str(), col);
    }

    inline void below(ImDrawList* dl, float x0, float y1, float x1, const std::string& str, ImU32 col)
    {
        ImFont* f = font();
        if (!dl || !f || str.empty())
            return;

        const float fs = size();
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, str.c_str());
        const float tx = std::floor(x0 + (x1 - x0) * 0.5f - ts.x * 0.5f);
        const float ty = std::floor(y1 + 3.0f);

        outlined(dl, tx, ty, str.c_str(), col);
    }
}
