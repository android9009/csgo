#ifndef NEVERLOSE_NL_IMGUI_H
#define NEVERLOSE_NL_IMGUI_H

#include <cstddef>
#include <cstdint>

// Minimal open-source SDK for Neverlose's internal Dear ImGui functions (nl.bin).
// All addresses are verified against the shipped nl.bin (base 0x412A0000).
namespace nl_imgui
{
    struct Vec2
    {
        float x;
        float y;
    };

    using TextFn              = void(__cdecl*)(const char* fmt, ...);
    using SeparatorFn         = void(__cdecl*)(int flags);
    using SameLineFn          = void(__cdecl*)(float offset_from_start_x, float spacing);
    using ButtonFn            = bool(__cdecl*)(const char* label, const Vec2* size, bool flag);
    using InputTextWithHintFn = bool(__cdecl*)(
        const char* label,
        const char* hint,
        char* buf,
        size_t buf_size,
        int flags,
        void* callback,
        void* user_data);
    using PushItemWidthFn     = void(__cdecl*)(float item_width);
    using PopItemWidthFn      = void(__cdecl*)();
    using EndChildFn          = void(__cdecl*)();
    using SetFloatFn          = void(__cdecl*)(float);
    using GetFloatFn          = float(__cdecl*)();
    using GetVec2OutFn        = Vec2*(__cdecl*)(Vec2* out);
    using GetPtrFn            = void*(__cdecl*)();
    using SetNextWinSizeFn    = void(__cdecl*)(const Vec2* size, int cond);
    using IsMouseClickedFn    = bool(__cdecl*)(int button, bool repeat);
    using AddRectFilledFn     = void(__thiscall*)(void* draw_list, const Vec2* p_min, const Vec2* p_max, uint32_t col, float rounding, int flags);
    using AddRectFn           = void(__thiscall*)(void* draw_list, const Vec2* p_min, const Vec2* p_max, uint32_t col, float rounding, int flags, float thickness);
    using AddLineFn           = void(__thiscall*)(void* draw_list, const Vec2* p1, const Vec2* p2, uint32_t col, float thickness);
    using AddTextFn           = void(__thiscall*)(void* draw_list, const Vec2* pos, uint32_t col, const char* text_begin, const char* text_end);

    inline constexpr uintptr_t ADDR_GIMGUI               = 0x4252194C;
    inline constexpr uintptr_t ADDR_TEXT                 = 0x41CA67C0;
    inline constexpr uintptr_t ADDR_SEPARATOR            = 0x41C96EB0;
    inline constexpr uintptr_t ADDR_SAME_LINE            = 0x41C67CF0;
    inline constexpr uintptr_t ADDR_BUTTON               = 0x41CA9440;
    inline constexpr uintptr_t ADDR_INPUT_TEXT_WITH_HINT = 0x41C98C50;
    inline constexpr uintptr_t ADDR_PUSH_ITEM_WIDTH      = 0x41C61720;
    inline constexpr uintptr_t ADDR_POP_ITEM_WIDTH       = 0x41C6CE60;
    inline constexpr uintptr_t ADDR_END_CHILD            = 0x41C5B080;
    inline constexpr uintptr_t ADDR_END                  = 0x41C78330;
    inline constexpr uintptr_t ADDR_POP_STYLE_VAR        = 0x41C6DAE0;
    inline constexpr uintptr_t ADDR_SET_CURSOR_POS_X     = 0x41C78530;
    inline constexpr uintptr_t ADDR_SET_CURSOR_POS_Y     = 0x41C77110;
    inline constexpr uintptr_t ADDR_GET_CURSOR_POS_Y     = 0x41C78E60;
    inline constexpr uintptr_t ADDR_GET_CONTENT_AVAIL    = 0x41C683B0;
    inline constexpr uintptr_t ADDR_GET_WINDOW_POS       = 0x41C696D0;
    inline constexpr uintptr_t ADDR_GET_WINDOW_SIZE      = 0x41C62CB0;
    inline constexpr uintptr_t ADDR_GET_WINDOW_DRAWLIST  = 0x41C69250;
    inline constexpr uintptr_t ADDR_GET_MOUSE_POS        = 0x41C62C60;
    inline constexpr uintptr_t ADDR_IS_MOUSE_CLICKED     = 0x41C6D9C0;
    inline constexpr uintptr_t ADDR_SET_NEXT_WIN_SIZE    = 0x41C6DAA0;
    inline constexpr uintptr_t ADDR_DRAW_ADD_RECT_FILLED = 0x41C54E50;
    inline constexpr uintptr_t ADDR_DRAW_ADD_RECT        = 0x41C4AF00;
    inline constexpr uintptr_t ADDR_DRAW_ADD_LINE        = 0x41C4A220;
    inline constexpr uintptr_t ADDR_DRAW_ADD_TEXT        = 0x41C4BD20;

    inline constexpr uint32_t Col32(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
    {
        return static_cast<uint32_t>(r) |
               (static_cast<uint32_t>(g) << 8) |
               (static_cast<uint32_t>(b) << 16) |
               (static_cast<uint32_t>(a) << 24);
    }

    inline void* GetContext()
    {
        return *reinterpret_cast<void**>(ADDR_GIMGUI);
    }

    inline void* GetCurrentWindow()
    {
        auto* ctx = static_cast<uint8_t*>(GetContext());
        return ctx ? *reinterpret_cast<void**>(ctx + 0x1E58) : nullptr;
    }

    inline float GetMouseDownDuration(int button)
    {
        auto* ctx = static_cast<uint8_t*>(GetContext());
        if (!ctx || button < 0 || button >= 5)
            return -1.0f;
        return *reinterpret_cast<float*>(ctx + 0x404 + button * 4);
    }

    inline bool IsMouseDown(int button)
    {
        return GetMouseDownDuration(button) >= 0.0f;
    }

    inline bool IsMouseClicked(int button, bool repeat = false)
    {
        return reinterpret_cast<IsMouseClickedFn>(ADDR_IS_MOUSE_CLICKED)(button, repeat);
    }

    inline Vec2 GetMousePos()
    {
        Vec2 out{ 0.0f, 0.0f };
        reinterpret_cast<GetVec2OutFn>(ADDR_GET_MOUSE_POS)(&out);
        return out;
    }

    inline Vec2 GetWindowPos()
    {
        Vec2 out{ 0.0f, 0.0f };
        reinterpret_cast<GetVec2OutFn>(ADDR_GET_WINDOW_POS)(&out);
        return out;
    }

    inline Vec2 GetWindowSize()
    {
        Vec2 out{ 0.0f, 0.0f };
        reinterpret_cast<GetVec2OutFn>(ADDR_GET_WINDOW_SIZE)(&out);
        return out;
    }

    inline Vec2 GetCursorScreenPos()
    {
        auto* win = static_cast<uint8_t*>(GetCurrentWindow());
        if (!win)
            return { 0.0f, 0.0f };
        return *reinterpret_cast<Vec2*>(win + 0xE0);
    }

    inline void* GetWindowDrawList()
    {
        return reinterpret_cast<GetPtrFn>(ADDR_GET_WINDOW_DRAWLIST)();
    }

    inline bool IsPointInRect(Vec2 p, Vec2 rmin, Vec2 rmax)
    {
        return p.x >= rmin.x && p.x <= rmax.x && p.y >= rmin.y && p.y <= rmax.y;
    }

    inline void Text(const char* text)
    {
        reinterpret_cast<TextFn>(ADDR_TEXT)("%s", text);
    }

    inline void Separator(int flags = 1)
    {
        reinterpret_cast<SeparatorFn>(ADDR_SEPARATOR)(flags);
    }

    inline void SameLine(float offset_from_start_x = 0.0f, float spacing = -1.0f)
    {
        reinterpret_cast<SameLineFn>(ADDR_SAME_LINE)(offset_from_start_x, spacing);
    }

    inline bool Button(const char* label, Vec2 size = { 0.0f, 0.0f })
    {
        return reinterpret_cast<ButtonFn>(ADDR_BUTTON)(label, &size, false);
    }

    inline bool InputText(const char* label, const char* hint, char* buf, size_t buf_size, int flags = 0)
    {
        return reinterpret_cast<InputTextWithHintFn>(ADDR_INPUT_TEXT_WITH_HINT)(
            label, hint, buf, buf_size, flags, nullptr, nullptr);
    }

    inline void PushItemWidth(float width)
    {
        reinterpret_cast<PushItemWidthFn>(ADDR_PUSH_ITEM_WIDTH)(width);
    }

    inline void PopItemWidth()
    {
        reinterpret_cast<PopItemWidthFn>(ADDR_POP_ITEM_WIDTH)();
    }

    inline void EndChild()
    {
        reinterpret_cast<EndChildFn>(ADDR_END_CHILD)();
    }

    inline void End()
    {
        reinterpret_cast<EndChildFn>(ADDR_END)();
    }

    inline void PopStyleVar(int count = 1)
    {
        reinterpret_cast<SeparatorFn>(ADDR_POP_STYLE_VAR)(count);
    }

    inline void SetCursorPosX(float x)
    {
        reinterpret_cast<SetFloatFn>(ADDR_SET_CURSOR_POS_X)(x);
    }

    inline void SetCursorPosY(float y)
    {
        reinterpret_cast<SetFloatFn>(ADDR_SET_CURSOR_POS_Y)(y);
    }

    inline float GetCursorPosY()
    {
        return reinterpret_cast<GetFloatFn>(ADDR_GET_CURSOR_POS_Y)();
    }

    inline Vec2 GetContentRegionAvail()
    {
        Vec2 out{ 0.0f, 0.0f };
        reinterpret_cast<GetVec2OutFn>(ADDR_GET_CONTENT_AVAIL)(&out);
        return out;
    }

    inline void SetNextWindowSize(Vec2 size, int cond = 0)
    {
        reinterpret_cast<SetNextWinSizeFn>(ADDR_SET_NEXT_WIN_SIZE)(&size, cond);
    }

    inline void DrawRectFilled(void* dl, Vec2 p_min, Vec2 p_max, uint32_t col, float rounding = 0.0f, int flags = 0x0F)
    {
        if (dl)
            reinterpret_cast<AddRectFilledFn>(ADDR_DRAW_ADD_RECT_FILLED)(dl, &p_min, &p_max, col, rounding, flags);
    }

    inline void DrawRect(void* dl, Vec2 p_min, Vec2 p_max, uint32_t col, float rounding = 0.0f, int flags = 0x0F, float thickness = 1.0f)
    {
        if (dl)
            reinterpret_cast<AddRectFn>(ADDR_DRAW_ADD_RECT)(dl, &p_min, &p_max, col, rounding, flags, thickness);
    }

    inline void DrawLine(void* dl, Vec2 p1, Vec2 p2, uint32_t col, float thickness = 1.0f)
    {
        if (dl)
            reinterpret_cast<AddLineFn>(ADDR_DRAW_ADD_LINE)(dl, &p1, &p2, col, thickness);
    }

    inline void DrawText(void* dl, Vec2 pos, uint32_t col, const char* text)
    {
        if (dl && text)
            reinterpret_cast<AddTextFn>(ADDR_DRAW_ADD_TEXT)(dl, &pos, col, text, nullptr);
    }
}

#endif // NEVERLOSE_NL_IMGUI_H
