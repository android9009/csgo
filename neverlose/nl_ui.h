#ifndef NEVERLOSE_NL_UI_H
#define NEVERLOSE_NL_UI_H

#include "nl_imgui.h"
#include <cmath>
#include <cstring>

// Small, audited native interaction/drawing helpers. These never use a second
// palette: indices always resolve against the currently selected .style.
namespace nl_ui
{
    using nl_imgui::Vec2;
    struct Rect { Vec2 min, max; };
    static_assert(sizeof(Rect) == 16);

    inline constexpr int Text = 0, ActiveText = 2, SmallText = 3, Logo = 5;
    inline constexpr int Popup = 8, Border = 11, Frame = 12, Preview = 14, WindowTitle = 15;
    inline constexpr int Link = 31, ActiveLink = 32, Selection = 34, Shadow = 39;

    inline bool CanDraw()
    {
        const uintptr_t window = nl_imgui::GetCurrentWindow();
        return window && *reinterpret_cast<const unsigned char*>(window + 0x91) == 0;
    }

    inline Rect LastItemRect()
    {
        return *reinterpret_cast<const Rect*>(nl_imgui::GetCurrentWindow() + 0x12C);
    }

    inline bool Valid(const Rect& r)
    {
        return std::isfinite(r.min.x) && std::isfinite(r.min.y)
            && std::isfinite(r.max.x) && std::isfinite(r.max.y)
            && r.max.x > r.min.x && r.max.y > r.min.y;
    }

    struct Hit { bool pressed = false, hovered = false, held = false; };

    inline uint32_t ItemID(const char* name)
    {
        using Fn = uint32_t(__thiscall*)(void*, const char*, const char*);
        return reinterpret_cast<Fn>(0x41C6C250)(
            reinterpret_cast<void*>(nl_imgui::GetCurrentWindow()), name, nullptr);
    }

    // The native ButtonBehavior enforces popup occlusion, active-window ownership,
    // click/release semantics and keyboard navigation. ItemSize is intentionally
    // omitted: this attaches an interaction to an already laid-out native item.
    inline Hit OverlayHit(const char* name, const Rect& rect)
    {
        Hit hit;
        if (!CanDraw() || !name || !Valid(rect))
            return hit;
        using BehaviorFn = bool(__cdecl*)(const Rect*, uint32_t, bool*, bool*, int);
        const uint32_t id = ItemID(name);
        if (reinterpret_cast<nl_imgui::ItemAddFn>(nl_imgui::ADDR_ITEM_ADD)(
            reinterpret_cast<const nl_imgui::Vec4*>(&rect), id, nullptr))
            hit.pressed = reinterpret_cast<BehaviorFn>(0x41CAEF40)(
                &rect, id, &hit.hovered, &hit.held, 0);
        return hit;
    }

    struct InlineEditResult
    {
        bool changed = false;
        bool active = false;
        bool committed = false;
        bool cancelled = false;
    };

    inline uint32_t TextHash(const char* text)
    {
        uint32_t hash = 2166136261u;
        while (*text)
            hash = (hash ^ static_cast<unsigned char>(*text++)) * 16777619u;
        return hash;
    }

    // Overlay a real native input without disturbing the item that reserved its
    // space. InputTextEx -> ItemSize touches window+0xE0..0x11C; ItemAdd owns the
    // ID/status/rectangle at +0x124..0x13C. Preserve those exact DC ranges only,
    // leaving native focus, text-input state and navigation registration intact.
    // Caller owns draft storage and performs its save once committed is true.
    inline InlineEditResult InlineInput(const char* id, const Rect& rect,
        char* buffer, size_t capacity, bool focus = false)
    {
        InlineEditResult result;
        if (!CanDraw() || !id || !buffer || capacity < 2 || !Valid(rect))
            return result;
        // InputTextEx calls strlen: keep even an externally supplied draft safe.
        buffer[capacity - 1] = '\0';
        const uintptr_t window = nl_imgui::GetCurrentWindow();
        const uintptr_t ctx = nl_imgui::GetContext();
        const uint32_t control = ItemID(id);
        const uint32_t before = TextHash(buffer);
        const bool was_active = *reinterpret_cast<const uint32_t*>(ctx + 7824) == control;
        const bool cancel = was_active && nl_imgui::IsTextKeyPressed(nl_imgui::TextKey::Escape);
        const bool accept = was_active && (nl_imgui::IsTextKeyPressed(nl_imgui::TextKey::Enter)
            || nl_imgui::IsTextKeyPressed(nl_imgui::TextKey::KeypadEnter));
        unsigned char layout[0x40], last_item[0x18];
        std::memcpy(layout, reinterpret_cast<const void*>(window + 0xE0), sizeof(layout));
        std::memcpy(last_item, reinterpret_cast<const void*>(window + 0x124), sizeof(last_item));
        const uint32_t next_item_flags = *reinterpret_cast<const uint32_t*>(ctx + 8000);
        auto& activate_input = *reinterpret_cast<uint32_t*>(ctx + 8104);
        const uint32_t saved_activation = activate_input;
        bool enter = false, faulted = false;
        // A native control fault must not escape through caller style/font RAII:
        // the production project disables C++ exception unwinding. The inner
        // finally restores POD state even for SEH; the outer handler contains it
        // so the caller can discard its draft and run its ordinary destructors.
        __try
        {
            __try
            {
                // Native NavActivateInputId initializes edit state and focuses
                // the window. It is set only for the first editing frame.
                if (focus)
                    activate_input = control;
                *reinterpret_cast<Vec2*>(window + 0xE0) = rect.min;
                // 0x10 selects existing text; 0x20 returns true on Enter.
                enter = nl_imgui::InputTextSized(id, buffer, capacity,
                    { rect.max.x - rect.min.x, rect.max.y - rect.min.y }, 0x10 | 0x20);
            }
            __finally
            {
                std::memcpy(reinterpret_cast<void*>(window + 0xE0), layout, sizeof(layout));
                std::memcpy(reinterpret_cast<void*>(window + 0x124), last_item, sizeof(last_item));
                *reinterpret_cast<uint32_t*>(ctx + 8000) = next_item_flags;
                activate_input = saved_activation;
            }
        }
        __except (1)
        {
            faulted = true;
        }
        if (faulted)
        {
            if (*reinterpret_cast<const uint32_t*>(ctx + 7824) == control)
                reinterpret_cast<nl_imgui::VoidFn>(0x41C76E90)();
            result.cancelled = true;
            return result;
        }
        result.changed = before != TextHash(buffer);
        result.active = *reinterpret_cast<const uint32_t*>(ctx + 7824) == control;
        result.cancelled = cancel;
        result.committed = !cancel && (enter || accept || (!focus && !result.active));
        // Normally InputTextEx already clears itself for Enter/Escape. Retain
        // explicit completion semantics if its early native branch skips that.
        if ((result.committed || result.cancelled) && result.active)
        {
            reinterpret_cast<nl_imgui::VoidFn>(0x41C76E90)();
            result.active = false;
        }
        return result;
    }

    inline void ClearInlineFocus(const char* id)
    {
        const uintptr_t ctx = nl_imgui::GetContext();
        if (CanDraw() && id && *reinterpret_cast<const uint32_t*>(ctx + 7824) == ItemID(id))
            reinterpret_cast<nl_imgui::VoidFn>(0x41C76E90)();
    }

    inline void Fill(const Rect& rect, int color, float alpha = 1.0f, float rounding = 0.0f)
    {
        if (!CanDraw() || !Valid(rect) || alpha <= 0.0f)
            return;
        const auto list = *reinterpret_cast<void**>(nl_imgui::GetCurrentWindow() + 0x2E4);
        using Fn = void(__thiscall*)(void*, const Vec2*, const Vec2*, uint32_t, float, int);
        reinterpret_cast<Fn>(0x41C54E50)(list, &rect.min, &rect.max,
            nl_imgui::GetColorU32(color, alpha, true), rounding, 0xF);
    }

    inline void DrawText(Vec2 position, const char* text, int color, float alpha = 1.0f)
    {
        using Fn = void(__cdecl*)(float, float, const char*, const char*, bool, int);
        const nl_imgui::ScopedStyleColor tint(nl_imgui::COL_TEXT,
            nl_imgui::GetColorU32(color, alpha, false));
        reinterpret_cast<Fn>(0x41C68030)(position.x, position.y, text, nullptr, false, 0);
    }

    inline uint32_t BlendColor(int from, int to, float amount)
    {
        // Blend all four native AARRGGBB channels, including custom style alpha.
        // Leave the global fade to the widget/draw helper that uses the color.
        const uint32_t first = nl_imgui::GetColorU32(from, 1.0f, false);
        const uint32_t last = nl_imgui::GetColorU32(to, 1.0f, false);
        amount = fminf(fmaxf(amount, 0.0f), 1.0f);
        uint32_t color = 0;
        for (unsigned shift = 0; shift < 32; shift += 8)
        {
            const float a = static_cast<float>((first >> shift) & 0xFFu);
            const float b = static_cast<float>((last >> shift) & 0xFFu);
            color |= static_cast<uint32_t>(a + (b - a) * amount + 0.5f) << shift;
        }
        return color;
    }

    inline void Line(Vec2 a, Vec2 b, int color, float alpha, float thickness)
    {
        if (!CanDraw() || alpha <= 0.0f)
            return;
        const auto list = *reinterpret_cast<void**>(nl_imgui::GetCurrentWindow() + 0x2E4);
        using Fn = void(__thiscall*)(void*, const Vec2*, const Vec2*, uint32_t, float);
        reinterpret_cast<Fn>(0x41C5A610)(list, &a, &b,
            nl_imgui::GetColorU32(color, alpha, true), thickness);
    }

    inline void Pencil(Vec2 p, float size, int color, float alpha)
    {
        // Vector strokes keep the affordance crisp at each menu scale and do not
        // rely on a particular icon glyph existing in a font/language pack.
        const float stroke = fmaxf(size * 0.105f, 1.0f);
        Line({ p.x + size * 0.14f, p.y + size * 0.69f },
            { p.x + size * 0.72f, p.y + size * 0.11f }, color, alpha, stroke);
        Line({ p.x + size * 0.34f, p.y + size * 0.89f },
            { p.x + size * 0.92f, p.y + size * 0.31f }, color, alpha, stroke);
        Line({ p.x + size * 0.72f, p.y + size * 0.11f },
            { p.x + size * 0.92f, p.y + size * 0.31f }, color, alpha, stroke);
        Line({ p.x + size * 0.14f, p.y + size * 0.69f },
            { p.x + size * 0.09f, p.y + size * 0.94f }, color, alpha, stroke);
        Line({ p.x + size * 0.09f, p.y + size * 0.94f },
            { p.x + size * 0.34f, p.y + size * 0.89f }, color, alpha, stroke);
    }

    inline void Camera(Vec2 p, float size, int color, float alpha)
    {
        // A camera silhouette with a raised shoulder and a circular lens;
        // vector geometry avoids ambiguous/missing font-icon glyphs.
        const float stroke = fmaxf(size * 0.075f, 1.0f);
        const Vec2 body[] = {
            { 0.09f, 0.30f }, { 0.29f, 0.30f }, { 0.37f, 0.17f },
            { 0.63f, 0.17f }, { 0.71f, 0.30f }, { 0.91f, 0.30f },
            { 0.91f, 0.83f }, { 0.09f, 0.83f }, { 0.09f, 0.30f }
        };
        for (size_t i = 1; i < sizeof(body) / sizeof(body[0]); ++i)
            Line({ p.x + body[i - 1].x * size, p.y + body[i - 1].y * size },
                { p.x + body[i].x * size, p.y + body[i].y * size }, color, alpha, stroke);
        constexpr int segments = 20;
        constexpr float turn = 6.28318530718f;
        for (int i = 0; i < segments; ++i)
        {
            const float a = turn * static_cast<float>(i) / segments;
            const float b = turn * static_cast<float>(i + 1) / segments;
            Line({ p.x + (0.50f + cosf(a) * 0.165f) * size,
                   p.y + (0.555f + sinf(a) * 0.165f) * size },
                { p.x + (0.50f + cosf(b) * 0.165f) * size,
                  p.y + (0.555f + sinf(b) * 0.165f) * size }, color, alpha, stroke);
        }
    }

    inline void AvatarHover(const Rect& rect, float animation)
    {
        if (!Valid(rect))
            return;
        animation = fminf(fmaxf(animation, 0.0f), 1.0f);
        if (animation <= 0.0f)
            return;
        Fill(rect, WindowTitle, 0.28f * animation, 2.0f * nl_imgui::GetUIScale());
        const float icon = 16.0f * nl_imgui::GetUIScale();
        const float lift = (1.0f - animation) * 2.0f * nl_imgui::GetUIScale();
        Camera({ (rect.min.x + rect.max.x - icon) * 0.5f,
            (rect.min.y + rect.max.y - icon) * 0.5f + lift }, icon, ActiveLink, animation);
    }

    inline void Outline(const Rect& r, int color, float alpha, float thickness)
    {
        Fill({ r.min, { r.max.x, r.min.y + thickness } }, color, alpha);
        Fill({ { r.min.x, r.max.y - thickness }, r.max }, color, alpha);
        Fill({ r.min, { r.min.x + thickness, r.max.y } }, color, alpha);
        Fill({ { r.max.x - thickness, r.min.y }, r.max }, color, alpha);
    }

    inline void ClosePopup()
    {
        reinterpret_cast<nl_imgui::VoidFn>(0x41C5CDC0)();
    }
}
#endif
