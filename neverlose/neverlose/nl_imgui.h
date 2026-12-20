#ifndef NEVERLOSE_NL_IMGUI_H
#define NEVERLOSE_NL_IMGUI_H

#include <cstddef>
#include <cstdint>

// Bindings for the internal Dear ImGui fork in the shipped x86 nl.bin.
// These are build-specific addresses, not the ABI of stock Dear ImGui. Call
// rendering functions only from NL's UI thread, inside an active window.
// Verified against nl_handoff/out/nl_decomp.c and nl_listing.asm, 2026-12-07.
static_assert(sizeof(void*) == 4, "nl_imgui requires the 32-bit NL image");
namespace nl_imgui
{
    struct Vec2
    {
        float x;
        float y;
    };

    struct Vec4
    {
        float x;
        float y;
        float z;
        float w;
    };

    static_assert(sizeof(Vec2) == 8 && sizeof(Vec4) == 16, "NL vector ABI mismatch");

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
    using InputTextFn         = bool(__cdecl*)(const char* label, char* buf, size_t buf_size,
        int flags, void* callback, void* user_data);
    using InputTextSizedFn    = bool(__cdecl*)(const char* label, const char* hint,
        char* buf, size_t buf_size, const Vec2* size, int flags, void* callback, void* user_data);
    using PushItemWidthFn     = void(__cdecl*)(float item_width);
    using PopItemWidthFn      = void(__cdecl*)();
    using EndChildFn          = void(__cdecl*)();
    using BeginChildFn        = bool(__cdecl*)(const char* id, const Vec2* size, bool border, int flags);
    using EndPopupFn          = void(__cdecl*)();
    using SetFloatFn          = void(__cdecl*)(float);
    using GetFloatFn          = float(__cdecl*)();
    using GetVec2OutFn        = Vec2*(__cdecl*)(Vec2* out);
    using GetColorU32Fn       = uint32_t(__cdecl*)(int idx, float alpha_mul, bool use_alpha);
    using PushStyleColorFn    = void(__cdecl*)(int idx, uint32_t col);
    using PopStyleColorFn     = void(__cdecl*)(int count);
    using PushStyleFloatFn    = void(__cdecl*)(int idx, float value, bool scale_by_ui);
    using PushStyleVec2Fn     = void(__cdecl*)(int idx, float x, float y, bool scale_by_ui);
    using PushFontFn          = void(__cdecl*)(void* font);
    using PopFontFn           = void(__cdecl*)();
    using GetIOFn             = void*(__cdecl*)();
    using IsMouseDownFn       = bool(__cdecl*)(int button);
    using IsKeyPressedFn      = bool(__cdecl*)(int key, bool repeat);
    using CalcTextSizeFn      = Vec2*(__cdecl*)(Vec2* out, const char* text, const char* text_end, bool hide_after_double_hash, float wrap_width, int text_flags);
    using GetStyleFn          = void*(__cdecl*)();
    using VoidFn              = void(__cdecl*)();
    using ItemSizeFn          = void(__cdecl*)(const Vec2* size, float baseline_y);
    using ItemAddFn           = bool(__cdecl*)(const Vec4* bounds, uint32_t id, const Vec4* navigation_bounds);
    using PushIDStrFn         = void(__cdecl*)(const char* str_id);
    using PushIDIntFn         = void(__cdecl*)(int int_id);
    using PopIDFn             = void(__cdecl*)();
    using SliderIntFn         = bool(__cdecl*)(const char* label, int* value, int minimum, int maximum, const char* format, int flags);
    using SliderFloatFn       = bool(__cdecl*)(const char* label, float* value, float minimum, float maximum, const char* format, int flags, float step);
    using BeginComboFn        = bool(__cdecl*)(const char* label, const char* preview, int flags);
    using SelectableFn        = bool(__cdecl*)(const char* label, bool selected, int flags, const Vec2* size,
        const char* icon, uint32_t id, bool* hovered, const float* text_y, const char* right_icon, bool* right_clicked);
    using CheckboxFn          = bool(__cdecl*)(const char* label, bool* value);
    using ColorEditFn         = bool(__cdecl*)(const char* label, float* rgba, int flags);
    using ColorPickerFn       = bool(__cdecl*)(const char* label, float* rgba, int flags, const float* reference_rgba);
    using SwitchFn            = bool(__cdecl*)(float x_pos, bool value);
    using AnimBoolFn          = float*(__cdecl*)(float* anim, bool target, float speed, bool use_speed_factor);
    using AnimFloatFn         = float*(__cdecl*)(float* anim, float target, float speed,
        float minimum, float maximum, float epsilon, bool use_speed_factor);
    using OpenPopupFn         = void(__cdecl*)(const char* id, int flags);
    using BeginPopupFn        = bool(__cdecl*)(const char* id, int flags);
    using IsPopupOpenFn       = bool(__cdecl*)(const char* id, int flags);

    inline constexpr uintptr_t ADDR_IMGUI_CONTEXT        = 0x4252194C;
    inline constexpr uintptr_t ADDR_TEXT                 = 0x41CA67C0;
    inline constexpr uintptr_t ADDR_SEPARATOR            = 0x41C96EB0;
    inline constexpr uintptr_t ADDR_SAME_LINE            = 0x41C67CF0;
    inline constexpr uintptr_t ADDR_BUTTON               = 0x41CA9440;
    inline constexpr uintptr_t ADDR_INPUT_TEXT_WITH_HINT = 0x41C98C50;
    inline constexpr uintptr_t ADDR_INPUT_TEXT           = 0x41C9F110;
    inline constexpr uintptr_t ADDR_INPUT_TEXT_SIZED     = 0x41CBCE90;
    inline constexpr uintptr_t ADDR_PUSH_ITEM_WIDTH      = 0x41C61720;
    inline constexpr uintptr_t ADDR_POP_ITEM_WIDTH       = 0x41C6CE60;
    inline constexpr uintptr_t ADDR_END_CHILD            = 0x41C5B080;
    inline constexpr uintptr_t ADDR_BEGIN_CHILD          = 0x41C6DFC0;
    inline constexpr uintptr_t ADDR_END_POPUP            = 0x41C5CB90;
    inline constexpr uintptr_t ADDR_POP_STYLE_VAR        = 0x41C6DAE0;
    inline constexpr uintptr_t ADDR_PUSH_STYLE_FLOAT     = 0x41C60670;
    inline constexpr uintptr_t ADDR_PUSH_STYLE_VEC2      = 0x41C6DE20;
    inline constexpr uintptr_t ADDR_SET_CURSOR_POS_X     = 0x41C78530;
    inline constexpr uintptr_t ADDR_SET_CURSOR_POS_Y     = 0x41C77110;
    inline constexpr uintptr_t ADDR_GET_CURSOR_POS_Y     = 0x41C78E60;
    // 0x41C683B0 is GetContentRegionMax: it does NOT subtract the cursor.
    inline constexpr uintptr_t ADDR_GET_CONTENT_AVAIL    = 0x41C5DEA0;
    inline constexpr uintptr_t ADDR_GET_CONTENT_MAX      = 0x41C683B0;
    inline constexpr uintptr_t ADDR_GET_WINDOW_POS       = 0x41C696D0;
    inline constexpr uintptr_t ADDR_GET_WINDOW_SIZE      = 0x41C62CB0;
    inline constexpr uintptr_t ADDR_GET_MOUSE_POS        = 0x41C62C60;
    inline constexpr uintptr_t ADDR_IS_MOUSE_DOWN        = 0x41C78CB0;
    inline constexpr uintptr_t ADDR_IS_KEY_PRESSED       = 0x41C60160;
    inline constexpr uintptr_t ADDR_GET_COLOR_U32        = 0x41C60FA0;
    inline constexpr uintptr_t ADDR_PUSH_STYLE_COLOR     = 0x41C76F90;
    inline constexpr uintptr_t ADDR_POP_STYLE_COLOR      = 0x41C6DB90;
    inline constexpr uintptr_t ADDR_PUSH_FONT            = 0x41C67E80;
    inline constexpr uintptr_t ADDR_POP_FONT             = 0x41C61BC0;
    inline constexpr uintptr_t ADDR_GET_IO               = 0x41C61070;
    inline constexpr uintptr_t ADDR_CALC_TEXT_SIZE       = 0x41C5AB60;
    inline constexpr uintptr_t ADDR_GET_STYLE            = 0x41C73110;
    inline constexpr uintptr_t ADDR_GET_FONT_SIZE        = 0x41C62BD0;
    inline constexpr uintptr_t ADDR_GET_FRAME_HEIGHT     = 0x41C5AC50;
    inline constexpr uintptr_t ADDR_GET_TEXT_LINE_HEIGHT_WITH_SPACING = 0x41C60320;
    inline constexpr uintptr_t ADDR_SPACING              = 0x41CC5220;
    inline constexpr uintptr_t ADDR_ITEM_SIZE            = 0x41C78E90;
    inline constexpr uintptr_t ADDR_ITEM_ADD             = 0x41C5B9A0;
    inline constexpr uintptr_t ADDR_SLIDER_INT           = 0x41CA8BA0;
    inline constexpr uintptr_t ADDR_SLIDER_FLOAT         = 0x41CA3F20;
    inline constexpr uintptr_t ADDR_BEGIN_COMBO          = 0x41CB6F80;
    inline constexpr uintptr_t ADDR_SELECTABLE           = 0x41C99E20;
    inline constexpr uintptr_t ADDR_COLOR_EDIT           = 0x41CB1DA0;
    inline constexpr uintptr_t ADDR_COLOR_PICKER         = 0x41CA1260;
    inline constexpr uintptr_t ADDR_CHECKBOX             = 0x41CABA30;
    inline constexpr uintptr_t ADDR_SET_ITEM_DEFAULT_FOCUS = 0x41C692A0;
    inline constexpr uintptr_t ADDR_BEGIN_GROUP          = 0x41C5FD50;
    inline constexpr uintptr_t ADDR_END_GROUP            = 0x41C6CF30;

    // Verified in nl.bin (base 0x412A0000), 2026-11-29:
    //  * 0x41C60580 = PushID(const char*): hashes the string through 0x41C68D00
    //    with the window's seed at the top of the ID stack, pushes the result.
    //    This is the exact call NL's native toggle-row renderer (sub_4152EB50)
    //    makes at 0x4152EF11 with the row label right before NL_Switch, and it
    //    is balanced by PopID at 0x4152EFBF / 0x4152F302.
    //  * 0x41C69430 = PushID(int): CRC32-hashes the 32-bit value in edx/arg and
    //    pushes it (called at 0x4152F0F1, 0x4152550C, ...).
    //  * 0x41C637C0 = PopID(): `dec dword [window + 0xD0]`, void, no args.
    //  * 0x41C9B8B0 = Switch(float x_pos, bool value): NL's animated purple/blue
    //    pill toggle. Sole caller is sub_4152EB50 at 0x4152EFAD; it computes
    //    x_pos = *(font + 0x54) + *(font + 0x58) with font = **(io + 0x98),
    //    pushes bool value as arg2, reads x_pos from [ebp+8], and the caller
    //    flips the backing bool byte when AL != 0.
    //  * 0x41C61A20 = AnimBool(float* anim, bool target, float speed,
    //    bool use_speed_factor): args at [esp+4/8/0xC/0x10]. Delta-time is
    //    always applied; the fourth arg additionally uses ctx+0x4930's factor.
    //  * 0x41C68340 = OpenPopup(id, flags): forwards (id, 0, seed) to 0x41C68D00.
    //  * 0x41C6A5F0 = BeginPopup(id, flags): ORs flags with 0x141 internally,
    //    returns nonzero AL when the popup contents should be rendered.
    //  * 0x41C5CB90 = EndPopup(): void, no args.
    //  * 0x41C67BC0 = IsPopupOpen(id, flags): flags checked in ebx
    //    (sign bit + 0x100 mask), returns AL.
    inline constexpr uintptr_t ADDR_PUSH_ID_STR          = 0x41C60580;
    inline constexpr uintptr_t ADDR_PUSH_ID_INT          = 0x41C69430;
    inline constexpr uintptr_t ADDR_POP_ID               = 0x41C637C0;
    inline constexpr uintptr_t ADDR_SWITCH               = 0x41C9B8B0;
    inline constexpr uintptr_t ADDR_ANIM_BOOL            = 0x41C61A20;
    inline constexpr uintptr_t ADDR_ANIM_FLOAT           = 0x41C62000;
    inline constexpr uintptr_t ADDR_OPEN_POPUP           = 0x41C68340;
    inline constexpr uintptr_t ADDR_BEGIN_POPUP          = 0x41C6A5F0;
    inline constexpr uintptr_t ADDR_IS_POPUP_OPEN        = 0x41C67BC0;
    // ADDR_END_POPUP already declared above (0x41C5CB90).

    // Color indices into NL's internal ImGuiStyle palette
    inline constexpr int COL_TEXT   = 0x00;
    inline constexpr int COL_ACCENT = 0x20;
    inline constexpr int STYLE_ALPHA = 0;
    inline constexpr int STYLE_FRAME_PADDING = 10;
    inline constexpr int STYLE_ITEM_SPACING = 13;

    // FontAwesome UTF-8 icon glyphs verified present in nl.bin's embedded icon font
    inline constexpr const char* ICON_PEN   = "\xEF\x8C\x84"; // U+F304 fa-pen
    inline constexpr const char* ICON_CHECK = "\xEF\x80\x8C"; // U+F00C fa-check

    inline uintptr_t GetContext()
    {
        return *reinterpret_cast<const uintptr_t*>(ADDR_IMGUI_CONTEXT);
    }

    inline uintptr_t GetCurrentWindow()
    {
        const uintptr_t ctx = GetContext();
        return ctx ? *reinterpret_cast<const uintptr_t*>(ctx + 0x1E58) : 0;
    }

    inline Vec2 GetCursorScreenPos()
    {
        const uintptr_t win = GetCurrentWindow();
        if (!win)
            return { 0.0f, 0.0f };
        return *reinterpret_cast<const Vec2*>(win + 0xE0);
    }

    // Cursor setters/getters use window-local coordinates INCLUDING scroll.
    // Screen = window position + local cursor - window scroll.
    inline Vec2 GetCursorPos()
    {
        const uintptr_t win = GetCurrentWindow();
        if (!win)
            return { 0.0f, 0.0f };
        const Vec2 screen = *reinterpret_cast<const Vec2*>(win + 0xE0);
        const Vec2 origin = *reinterpret_cast<const Vec2*>(win + 0x0C);
        const Vec2 scroll = *reinterpret_cast<const Vec2*>(win + 0x58);
        return { screen.x - origin.x + scroll.x, screen.y - origin.y + scroll.y };
    }

    inline float GetCursorPosX()
    {
        return GetCursorPos().x;
    }

    inline void* GetStyle()
    {
        return reinterpret_cast<GetStyleFn>(ADDR_GET_STYLE)();
    }

    inline float GetFontSize()
    {
        return reinterpret_cast<GetFloatFn>(ADDR_GET_FONT_SIZE)();
    }

    inline float GetTextLineHeight()
    {
        return GetFontSize();
    }

    inline float GetFrameHeight()
    {
        return reinterpret_cast<GetFloatFn>(ADDR_GET_FRAME_HEIGHT)();
    }

    inline float GetTextLineHeightWithSpacing()
    {
        return reinterpret_cast<GetFloatFn>(ADDR_GET_TEXT_LINE_HEIGHT_WITH_SPACING)();
    }

    // Only expose verified members; NL's complete style layout differs from
    // upstream ImGuiStyle. Both values are already in physical UI pixels.
    inline Vec2 GetFramePadding()
    {
        return *reinterpret_cast<const Vec2*>(reinterpret_cast<uintptr_t>(GetStyle()) + 0x38);
    }

    inline Vec2 GetItemSpacing()
    {
        return *reinterpret_cast<const Vec2*>(reinterpret_cast<uintptr_t>(GetStyle()) + 0x48);
    }

    inline Vec2 GetItemInnerSpacing()
    {
        return *reinterpret_cast<const Vec2*>(reinterpret_cast<uintptr_t>(GetStyle()) + 0x50);
    }

    inline float GetFrameRounding()
    {
        return *reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(GetStyle()) + 0x40);
    }

    inline float GetFrameHeightWithSpacing()
    {
        return GetFrameHeight() + GetItemSpacing().y;
    }

    inline float GetUIScale()
    {
        const uintptr_t ctx = GetContext();
        return ctx ? *reinterpret_cast<const float*>(ctx + 0x1BCC) : 1.0f;
    }

    inline void* GetFontByOffset(size_t offset)
    {
        if (!GetContext())
            return nullptr;
        const uintptr_t io = reinterpret_cast<uintptr_t>(reinterpret_cast<GetIOFn>(ADDR_GET_IO)());
        if (!io)
            return nullptr;
        const uintptr_t fonts = *reinterpret_cast<const uintptr_t*>(io + 0x98);
        if (!fonts)
            return nullptr;
        return *reinterpret_cast<void* const*>(fonts + offset);
    }

    inline void* GetIconFont()
    {
        return GetFontByOffset(0x0C);
    }

    inline void PushFont(void* font)
    {
        // Native PushFont(nullptr) selects and PUSHES the default font. Do
        // not suppress it: callers still need a matching PopFont().
        reinterpret_cast<PushFontFn>(ADDR_PUSH_FONT)(font);
    }

    inline void PopFont()
    {
        reinterpret_cast<PopFontFn>(ADDR_POP_FONT)();
    }

    inline uint32_t GetColorU32(int idx, float alpha_mul = 1.0f, bool use_style_alpha = true)
    {
        // Use false when feeding this color back to PushStyleColor: native
        // widget rendering will apply the global style alpha on its own.
        return reinterpret_cast<GetColorU32Fn>(ADDR_GET_COLOR_U32)(idx, alpha_mul, use_style_alpha);
    }

    inline void PushStyleColor(int idx, uint32_t col)
    {
        reinterpret_cast<PushStyleColorFn>(ADDR_PUSH_STYLE_COLOR)(idx, col);
    }

    inline void PopStyleColor(int count = 1)
    {
        reinterpret_cast<PopStyleColorFn>(ADDR_POP_STYLE_COLOR)(count);
    }

    inline void Text(const char* text)
    {
        reinterpret_cast<TextFn>(ADDR_TEXT)("%s", text ? text : "");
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

    // The ordinary text control used by NL's native text-node renderer at
    // 0x41BAE5C0. Let the fork place its label and field within the current row.
    inline bool InputText(const char* label, char* buf, size_t buf_size, int flags = 0)
    {
        return reinterpret_cast<InputTextFn>(ADDR_INPUT_TEXT)(label, buf, buf_size, flags, nullptr, nullptr);
    }

    // InputTextEx is the shared native implementation behind both adapters.
    // A hidden label ("##id") uses the supplied rectangle width without adding
    // NL's ordinary visible-label row. Flags 0x10/0x20 are audited below.
    inline bool InputTextSized(const char* label, char* buf, size_t buf_size,
        Vec2 size, int flags = 0)
    {
        return reinterpret_cast<InputTextSizedFn>(ADDR_INPUT_TEXT_SIZED)(
            label, nullptr, buf, buf_size, &size, flags, nullptr, nullptr);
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

    // EndChild is required even when BeginChild returns false. Size is in
    // physical pixels; negative components reserve space from the far edge.
    inline bool BeginChild(const char* id, Vec2 size = { 0.0f, 0.0f }, bool border = false, int flags = 0)
    {
        return reinterpret_cast<BeginChildFn>(ADDR_BEGIN_CHILD)(id, &size, border, flags);
    }

    inline void EndPopup()
    {
        reinterpret_cast<EndPopupFn>(ADDR_END_POPUP)();
    }

    inline void PopStyleVar(int count = 1)
    {
        reinterpret_cast<SeparatorFn>(ADDR_POP_STYLE_VAR)(count);
    }

    // NL silently ignores an index passed to the wrong overload. Report that
    // result so scoped callers never pop a value that was not pushed.
    inline bool PushStyleVar(int idx, float value, bool scale_by_ui = false)
    {
        constexpr uint32_t scalar_mask = 0x039F9BCDu;
        if (idx < 0 || idx >= 26 || !(scalar_mask & (uint32_t(1) << idx)))
            return false;
        reinterpret_cast<PushStyleFloatFn>(ADDR_PUSH_STYLE_FLOAT)(idx, value, scale_by_ui);
        return true;
    }

    inline bool PushStyleVar(int idx, Vec2 value, bool scale_by_ui = false)
    {
        constexpr uint32_t vector_mask = 0x00606432u;
        if (idx < 0 || idx >= 26 || !(vector_mask & (uint32_t(1) << idx)))
            return false;
        reinterpret_cast<PushStyleVec2Fn>(ADDR_PUSH_STYLE_VEC2)(idx, value.x, value.y, scale_by_ui);
        return true;
    }

    inline void SetCursorPosX(float x)
    {
        reinterpret_cast<SetFloatFn>(ADDR_SET_CURSOR_POS_X)(x);
    }

    inline void SetCursorPosY(float y)
    {
        reinterpret_cast<SetFloatFn>(ADDR_SET_CURSOR_POS_Y)(y);
    }

    inline void SetCursorPos(Vec2 pos)
    {
        SetCursorPosX(pos.x);
        SetCursorPosY(pos.y);
    }

    inline void Spacing()
    {
        reinterpret_cast<VoidFn>(ADDR_SPACING)();
    }

    // Reserve an item in physical pixels, including the native item-spacing
    // advance. Match 0x41CA8AC0's ItemSize/ItemAdd sequence while keeping its
    // separate UI-scale flag from scaling the bounds a second time.
    inline void Dummy(Vec2 size)
    {
        const uintptr_t win = GetCurrentWindow();
        if (!win)
            return;
        *reinterpret_cast<uint8_t*>(win + 0x8E) = 1;
        if (*reinterpret_cast<const uint8_t*>(win + 0x91))
            return;
        size.x = size.x > 0.0f ? size.x : 0.0f;
        size.y = size.y > 0.0f ? size.y : 0.0f;
        const Vec2 cursor = GetCursorScreenPos();
        const Vec4 bounds{ cursor.x, cursor.y, cursor.x + size.x, cursor.y + size.y };
        reinterpret_cast<ItemSizeFn>(ADDR_ITEM_SIZE)(&size, -1.0f);
        reinterpret_cast<ItemAddFn>(ADDR_ITEM_ADD)(&bounds, 0, nullptr);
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

    inline Vec2 GetContentRegionMax()
    {
        Vec2 out{ 0.0f, 0.0f };
        reinterpret_cast<GetVec2OutFn>(ADDR_GET_CONTENT_MAX)(&out);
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

    inline Vec2 GetMousePos()
    {
        Vec2 out{ 0.0f, 0.0f };
        reinterpret_cast<GetVec2OutFn>(ADDR_GET_MOUSE_POS)(&out);
        return out;
    }

    inline bool IsMouseDown(int button)
    {
        return reinterpret_cast<IsMouseDownFn>(ADDR_IS_MOUSE_DOWN)(button);
    }

    inline bool IsKeyPressed(int key, bool repeat = false)
    {
        return reinterpret_cast<IsKeyPressedFn>(ADDR_IS_KEY_PRESSED)(key, repeat);
    }

    // Native InputTextEx reads these entries from IO.KeyMap, then calls the
    // key-duration API above. Do not pass a Win32 VK or a stock modern ImGuiKey.
    enum class TextKey : int { Enter = 13, Escape = 14, KeypadEnter = 15 };

    inline bool IsTextKeyPressed(TextKey key)
    {
        const uintptr_t ctx = GetContext();
        if (!ctx)
            return false;
        const int mapped = *reinterpret_cast<const int*>(ctx + 60 + 4 * static_cast<int>(key));
        return mapped >= 0 && mapped < 512 && IsKeyPressed(mapped, false);
    }

    inline Vec2 CalcTextSize(const char* text, const char* text_end = nullptr,
                            bool hide_after_double_hash = false, float wrap_width = -1.0f,
                            int text_flags = 0)
    {
        Vec2 out{ 0.0f, 0.0f };
        // NL has an additional sixth argument (text case/processing flags).
        // Omitting it reads arbitrary stack contents in sub_41C5AB60.
        reinterpret_cast<CalcTextSizeFn>(ADDR_CALC_TEXT_SIZE)(
            &out, text ? text : "", text_end, hide_after_double_hash, wrap_width, text_flags);
        return out;
    }

    // Pushes a string ID exactly like NL's native rows do (sub_4152EB50 calls
    // this at 0x4152EF11 with the row label right before NL_Switch).
    inline void PushID(const char* str_id)
    {
        reinterpret_cast<PushIDStrFn>(ADDR_PUSH_ID_STR)(str_id);
    }

    inline void PushID(int int_id)
    {
        reinterpret_cast<PushIDIntFn>(ADDR_PUSH_ID_INT)(int_id);
    }

    inline void PopID()
    {
        reinterpret_cast<PopIDFn>(ADDR_POP_ID)();
    }

    // NL's real animated purple/blue pill toggle. x_pos is the widget's box
    // size in pixels — NL's row renderer passes GetSwitchXPos() (font height
    // based). Returns true on click; the CALLER must flip the backing bool
    // (verified: sub_4152EB50 XORs the value byte when AL != 0).
    inline bool Switch(float x_pos, bool value)
    {
        return reinterpret_cast<SwitchFn>(ADDR_SWITCH)(x_pos, value);
    }

    // The x_pos NL's native toggle rows pass to Switch: *(font+0x54)+*(font+0x58)
    // where font = **(io+0x98) — verified at 0x4152EEFC..0x4152EF0B.
    inline float GetSwitchXPos()
    {
        void* font = GetFontByOffset(0);
        if (!font)
            return 14.0f;
        const float a = *reinterpret_cast<const float*>(
            reinterpret_cast<uintptr_t>(font) + 0x54);
        const float b = *reinterpret_cast<const float*>(
            reinterpret_cast<uintptr_t>(font) + 0x58);
        return a + b;
    }

    // Native boolean animation: delta-time is always applied. The last arg
    // enables NL's additional animation-speed factor, as in its own rows.
    inline void AnimBool(float* anim, bool target, float speed, bool use_speed_factor)
    {
        reinterpret_cast<AnimBoolFn>(ADDR_ANIM_BOOL)(anim, target, speed, use_speed_factor);
    }

    // Same bounded float animation used by native input/combo labels. Their
    // targets are 0 at rest, 0.5 on hover and 1 while active.
    inline void AnimFloat(float* anim, float target, float speed, bool use_speed_factor)
    {
        reinterpret_cast<AnimFloatFn>(ADDR_ANIM_FLOAT)(anim, target, speed,
            0.0f, 1.0f, 0.01f, use_speed_factor);
    }

    inline void OpenPopup(const char* id, int flags = 0)
    {
        reinterpret_cast<OpenPopupFn>(ADDR_OPEN_POPUP)(id, flags);
    }

    inline bool BeginPopup(const char* id, int flags = 0x20000104)
    {
        return reinterpret_cast<BeginPopupFn>(ADDR_BEGIN_POPUP)(id, flags);
    }

    inline bool IsPopupOpen(const char* id, int flags = 0)
    {
        return reinterpret_cast<IsPopupOpenFn>(ADDR_IS_POPUP_OPEN)(id, static_cast<int>(flags));
    }

    // Full native setting row: label, animated switch, and inherited item
    // metadata. This updates the value itself, unlike the small Switch glyph.
    inline bool Checkbox(const char* label, bool* value)
    {
        return value && reinterpret_cast<CheckboxFn>(ADDR_CHECKBOX)(label, value);
    }

    // These overloads are the fork's actual scalar adapters, not widget-object
    // constructors. SliderFloat has a seventh float argument forwarded to the
    // scalar editor as its keyboard/wheel step. Zero uses the native default.
    inline bool SliderInt(const char* label, int* value, int minimum, int maximum,
        const char* format = "%d", int flags = 0)
    {
        return value && reinterpret_cast<SliderIntFn>(ADDR_SLIDER_INT)(label, value, minimum, maximum, format, flags);
    }

    inline bool SliderFloat(const char* label, float* value, float minimum, float maximum,
        const char* format = "%.3f", int flags = 0, float step = 0.0f)
    {
        return value && reinterpret_cast<SliderFloatFn>(ADDR_SLIDER_FLOAT)(label, value, minimum, maximum, format, flags, step);
    }

    inline bool Selectable(const char* label, bool selected = false, int flags = 0,
        Vec2 size = { 0.0f, 0.0f }, const char* icon = nullptr)
    {
        return reinterpret_cast<SelectableFn>(ADDR_SELECTABLE)(
            label, selected, flags, &size, icon, 0, nullptr, nullptr, nullptr, nullptr);
    }

    inline bool BeginCombo(const char* label, const char* preview, int flags = 0)
    {
        return reinterpret_cast<BeginComboFn>(ADDR_BEGIN_COMBO)(label, preview, flags);
    }

    // Unlike stock ImGui, this fork leaves one style variable pushed after a
    // successful BeginCombo. Its native callers end the popup, then pop it.
    // Call only when BeginCombo returned true.
    inline void EndCombo()
    {
        EndPopup();
        PopStyleVar();
    }

    inline void SetItemDefaultFocus()
    {
        reinterpret_cast<VoidFn>(ADDR_SET_ITEM_DEFAULT_FOCUS)();
    }

    // Native colors here are four normalized floats, independent of the packed
    // AARRGGBB format used by PushStyleColor. Flags use this binary's masks.
    // The apparent xmm5 argument in the decompilation is not a call argument:
    // real callers pass 3/4 stack arguments and clean 0xC/0x10 bytes.
    inline bool ColorEdit4(const char* label, float* rgba, int flags = 0)
    {
        return rgba && reinterpret_cast<ColorEditFn>(ADDR_COLOR_EDIT)(label, rgba, flags);
    }

    inline bool ColorPicker4(const char* label, float* rgba, int flags = 0, const float* reference_rgba = nullptr)
    {
        return rgba && reinterpret_cast<ColorPickerFn>(ADDR_COLOR_PICKER)(label, rgba, flags, reference_rgba);
    }

    inline void BeginGroup()
    {
        reinterpret_cast<VoidFn>(ADDR_BEGIN_GROUP)();
    }

    inline void EndGroup()
    {
        reinterpret_cast<VoidFn>(ADDR_END_GROUP)();
    }

    // NL packs colors as AARRGGBB (unlike stock ImGui's default AABBGGRR).
    inline constexpr uint32_t Color32(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
    {
        return (uint32_t(a) << 24) | (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
    }

    // Keep these scopes inside the window/popup they were created in. They
    // deliberately cannot be copied or moved, so each push has one pop.
    class ScopedID
    {
    public:
        explicit ScopedID(const char* id) { PushID(id ? id : ""); }
        explicit ScopedID(int id) { PushID(id); }
        ~ScopedID() { PopID(); }
        ScopedID(const ScopedID&) = delete;
        ScopedID& operator=(const ScopedID&) = delete;
    };

    class ScopedItemWidth
    {
    public:
        explicit ScopedItemWidth(float width) { PushItemWidth(width); }
        ~ScopedItemWidth() { PopItemWidth(); }
        ScopedItemWidth(const ScopedItemWidth&) = delete;
        ScopedItemWidth& operator=(const ScopedItemWidth&) = delete;
    };

    class ScopedStyleColor
    {
    public:
        ScopedStyleColor(int idx, uint32_t color) { PushStyleColor(idx, color); }
        ~ScopedStyleColor() { PopStyleColor(); }
        ScopedStyleColor(const ScopedStyleColor&) = delete;
        ScopedStyleColor& operator=(const ScopedStyleColor&) = delete;
    };

    class ScopedFont
    {
    public:
        explicit ScopedFont(void* font) { PushFont(font); }
        ~ScopedFont() { PopFont(); }
        ScopedFont(const ScopedFont&) = delete;
        ScopedFont& operator=(const ScopedFont&) = delete;
    };

    class ScopedStyleVar
    {
        bool pushed_;
    public:
        ScopedStyleVar(int idx, float value, bool scale_by_ui = false)
            : pushed_(PushStyleVar(idx, value, scale_by_ui)) {}
        ScopedStyleVar(int idx, Vec2 value, bool scale_by_ui = false)
            : pushed_(PushStyleVar(idx, value, scale_by_ui)) {}
        ~ScopedStyleVar() { if (pushed_) PopStyleVar(); }
        explicit operator bool() const { return pushed_; }
        ScopedStyleVar(const ScopedStyleVar&) = delete;
        ScopedStyleVar& operator=(const ScopedStyleVar&) = delete;
    };

    class ScopedChild
    {
        bool visible_;
    public:
        explicit ScopedChild(const char* id, Vec2 size = { 0.0f, 0.0f }, bool border = false, int flags = 0)
            : visible_(BeginChild(id, size, border, flags)) {}
        ~ScopedChild() { EndChild(); }
        explicit operator bool() const { return visible_; }
        ScopedChild(const ScopedChild&) = delete;
        ScopedChild& operator=(const ScopedChild&) = delete;
    };

    class ScopedPopup
    {
        bool visible_;
    public:
        explicit ScopedPopup(const char* id, int flags = 0x20000104)
            : visible_(BeginPopup(id, flags)) {}
        ~ScopedPopup() { if (visible_) EndPopup(); }
        explicit operator bool() const { return visible_; }
        ScopedPopup(const ScopedPopup&) = delete;
        ScopedPopup& operator=(const ScopedPopup&) = delete;
    };

    class ScopedCombo
    {
        bool visible_;
    public:
        ScopedCombo(const char* label, const char* preview, int flags = 0)
            : visible_(BeginCombo(label, preview, flags)) {}
        ~ScopedCombo() { if (visible_) EndCombo(); }
        explicit operator bool() const { return visible_; }
        ScopedCombo(const ScopedCombo&) = delete;
        ScopedCombo& operator=(const ScopedCombo&) = delete;
    };

    class ScopedGroup
    {
    public:
        ScopedGroup() { BeginGroup(); }
        ~ScopedGroup() { EndGroup(); }
        ScopedGroup(const ScopedGroup&) = delete;
        ScopedGroup& operator=(const ScopedGroup&) = delete;
    };

    // Match the native switch-row pattern in 0x4152EB50: give the Switch its
    // own ID, vertically align its font-derived square, and flip on click.
    // The label is literal text; only the switch is the interactive target.
    inline bool Toggle(const char* label, bool* value)
    {
        if (!value)
            return false;
        ScopedID id(label);
        const float y = GetCursorPosY();
        const float side = GetSwitchXPos();
        const float offset = (GetFontSize() - side) * 0.5f;
        SetCursorPosY(y + (offset > 0.0f ? offset : 0.0f));
        const bool changed = Switch(side, *value);
        if (changed)
            *value = !*value;
        SameLine();
        SetCursorPosY(y);
        Text(label);
        return changed;
    }
}

#endif // NEVERLOSE_NL_IMGUI_H
