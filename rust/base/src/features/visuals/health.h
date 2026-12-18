#pragma once

#include <algorithm>
#include <cmath>
#include "../../menu/imgui/imgui.h"

namespace visuals::health
{
    inline void draw_bar(ImDrawList* dl, float bx0, float bx1, float by0, float by1,
        float frac, bool outline = true, ImU32 outlineCol = IM_COL32(0, 0, 0, 255),
        bool gradient = true, ImU32 barCol = 0)
    {
        if (!dl)
            return;

        (void)bx1;
        if (by1 < by0)
            std::swap(by0, by1);

        if (std::isfinite(bx0))
            bx0 = std::floor(bx0 + 0.5f);
        const float wid = 2.0f;

        by0 = std::floor(by0 + 0.5f);
        by1 = std::floor(by1 + 0.5f);

        float h = by1 - by0;
        if (h < 4.0f)
        {
            h = 4.0f;
            by1 = by0 + h;
        }

        frac = frac < 0.0f ? 0.0f : (frac > 1.0f ? 1.0f : frac);

        dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + wid, by1), IM_COL32(0, 0, 0, 200));

        float fillTop = by1 - h * frac;
        if (fillTop < by0)
            fillTop = by0;

        if (frac > 0.001f)
        {
            if (gradient)
            {
                const ImU32 topCol = IM_COL32(255, 0, 0, 255);
                const ImU32 midCol = IM_COL32(255, 255, 0, 255);
                const ImU32 botCol = IM_COL32(0, 255, 0, 255);
                const float midY = by0 + h * 0.5f;

                dl->AddRectFilledMultiColor(ImVec2(bx0, by0), ImVec2(bx0 + wid, midY), topCol, topCol, midCol, midCol);
                dl->AddRectFilledMultiColor(ImVec2(bx0, midY), ImVec2(bx0 + wid, by1), midCol, midCol, botCol, botCol);

                if (fillTop > by0)
                    dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + wid, fillTop), IM_COL32(0, 0, 0, 200));
            }
            else
            {
                const ImU32 c = barCol ? barCol : IM_COL32((int)(255 * (1.0f - frac)), (int)(255 * frac), 0, 255);
                dl->AddRectFilled(ImVec2(bx0, fillTop), ImVec2(bx0 + wid, by1), c);
            }
        }

        if (outline)
        {
            const ImU32 ob = outlineCol ? outlineCol : IM_COL32(0, 0, 0, 255);
            dl->AddRectFilled(ImVec2(bx0 - 1.0f, by0 - 1.0f), ImVec2(bx0 + wid + 1.0f, by0), ob);
            dl->AddRectFilled(ImVec2(bx0 - 1.0f, by1), ImVec2(bx0 + wid + 1.0f, by1 + 1.0f), ob);
            dl->AddRectFilled(ImVec2(bx0 - 1.0f, by0), ImVec2(bx0, by1), ob);
            dl->AddRectFilled(ImVec2(bx0 + wid, by0), ImVec2(bx0 + wid + 1.0f, by1), ob);
        }
    }

    inline void draw(ImDrawList* dl, float x0, float y0, float x1, float y1,
        float hp, float maxHp, bool outline = true, ImU32 outlineCol = IM_COL32(0, 0, 0, 255),
        bool gradient = true, bool boxOutline = true, float gap = 1.0f, ImU32 barCol = 0)
    {
        if (!dl)
            return;

        float f = (maxHp > 0.01f) ? (hp / maxHp) : 1.0f;
        if (!std::isfinite(f))
            f = 1.0f;
        f = std::clamp(f, 0.0f, 1.0f);

        (void)x1;
        const float boxLeft = x0 - (boxOutline ? 1.0f : 0.0f);
        const float barRight = boxLeft - gap - (outline ? 1.0f : 0.0f);
        const float bx1 = std::floor(barRight);
        const float bx0 = bx1 - 2.0f;

        draw_bar(dl, bx0, bx1, y0, y1, f, outline, outlineCol, gradient, barCol);
    }
}
