#define NOMINMAX
#include <Windows.h>

#include "HookFn.h"
#include "internal_fixes.h"
#include "shared_esp.h"
#include "nl_menu.h"
#include "nl_ui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <span>

namespace
{
    using nl_imgui::Vec2;
    using nl_ui::Rect;

    constexpr uintptr_t SetNextWindowSizeAddress = 0x41C6DAA0;
    constexpr uintptr_t ButtonBehaviorAddress = 0x41CAEF40;
    constexpr uintptr_t PushClipRectAddress = 0x41C6BE30;
    constexpr uintptr_t PopClipRectAddress = 0x41C730C0;
    constexpr uintptr_t WindowMinSizeOffset = 0x14;
    constexpr uintptr_t DeltaTimeOffset = 0x24;
    constexpr uintptr_t ActiveIdMouseButtonOffset = 0x1EC8;
    constexpr int DragMouseButton = 0;
    constexpr int ResetMouseButton = 1;
    constexpr int PressedOnClick = 1 << 4;
    constexpr int FlattenChildren = 1 << 11;
    constexpr int NoNavFocus = 1 << 18;
    constexpr float CompactSidebarWidth = 128.0f;
    // Locked layout: the menu opens at this logical size (the measured
    // 780 x 583 px from the screenshot, plus the requested 50 px of width) and
    // only resizes while "Unlock menu layout" is on.
    constexpr float DefaultMenuWidth = 830.0f;
    constexpr float DefaultMenuHeight = 583.0f;
    // Interface / About & Settings / "Settings". This constructor builds the
    // native card (Auto Save, Language, Menu Scale, ESP Scale, Animation Speed,
    // Style): ecx is the card node and the rows are created as its children.
    constexpr uintptr_t SettingsCardCtorAddress = 0x412B4E40;
    constexpr uint32_t SettingsCardHash = 0x7C9A7F6A;
    constexpr uint32_t AutoSaveLabelHash = 0xD2979A80;
    constexpr unsigned char SettingsCardCtorGuard[]{
        0x55, 0x89, 0xE5, 0x53, 0x57, 0x56, 0x83, 0xE4, 0xF0, 0x81, 0xEC};
    constexpr uint32_t UnlockRowHash = nl_menu::Hash("govnolose_menu_unlock");
    constexpr uint32_t ResetRowHash = nl_menu::Hash("govnolose_menu_reset");
    constexpr float ResetDuration = 0.22f;
    constexpr double MaxLayoutDimension = 65536.0;
    constexpr uintptr_t FindJsonKeyAddress = 0x41301510;
    constexpr uintptr_t InsertJsonKeyAddress = 0x412A6790;
    constexpr uintptr_t IndexJsonArrayAddress = 0x4130F3D0;
    constexpr uintptr_t DestroyJsonDataAddress = 0x4130ED20;
    constexpr uintptr_t MakeNativeKeyAddress = 0x412BC730;
    constexpr uintptr_t EncodeType7Address = 0x4153E390;
    constexpr uintptr_t QueueType7SaveAddress = 0x4157D520;
    constexpr uintptr_t Type7ReadCall = 0x416129D6;
    constexpr uintptr_t Type7WriteCall = 0x41615BCF;

    bool PositiveSize(Vec2 size)
    {
        return std::isfinite(size.x) && std::isfinite(size.y) && size.x > 0.0f && size.y > 0.0f;
    }

    struct LayoutSizes
    {
        Vec2 menu{};
        float sidebar = 0.0f;
        bool unlocked = false;
    };

    SRWLOCK g_layout_lock = SRWLOCK_INIT;
    LayoutSizes g_layout;
    bool g_layout_dirty = false;
    bool g_layout_persistence = false;

    float LayoutDimension(double value)
    {
        return value > 0.0 && value <= MaxLayoutDimension ? static_cast<float>(value) : 0.0f;
    }

    Vec2 DefaultMenuSize()
    {
        return {DefaultMenuWidth, DefaultMenuHeight};
    }

    bool LayoutUnlocked()
    {
        AcquireSRWLockShared(&g_layout_lock);
        const bool unlocked = g_layout.unlocked;
        ReleaseSRWLockShared(&g_layout_lock);
        return unlocked;
    }

    LayoutSizes LayoutSnapshot()
    {
        AcquireSRWLockShared(&g_layout_lock);
        const auto layout = g_layout;
        ReleaseSRWLockShared(&g_layout_lock);
        return layout;
    }

    void SetMenuOverride(Vec2 size)
    {
        size = {LayoutDimension(size.x), LayoutDimension(size.y)};
        if (!PositiveSize(size))
            size = {};
        AcquireSRWLockExclusive(&g_layout_lock);
        g_layout_dirty |= g_layout.menu.x != size.x || g_layout.menu.y != size.y;
        g_layout.menu = size;
        ReleaseSRWLockExclusive(&g_layout_lock);
    }

    void SetSidebarOverride(float width)
    {
        width = LayoutDimension(width);
        AcquireSRWLockExclusive(&g_layout_lock);
        g_layout_dirty |= g_layout.sidebar != width;
        g_layout.sidebar = width;
        ReleaseSRWLockExclusive(&g_layout_lock);
    }

    void SetLayoutUnlocked(bool unlocked)
    {
        AcquireSRWLockExclusive(&g_layout_lock);
        g_layout_dirty |= g_layout.unlocked != unlocked;
        g_layout.unlocked = unlocked;
        ReleaseSRWLockExclusive(&g_layout_lock);
    }

    void KickMenuResetAnimation();

    // Clears both overrides, so the menu animates back to its default size.
    void ResetMenuLayout()
    {
        AcquireSRWLockExclusive(&g_layout_lock);
        g_layout_dirty |= PositiveSize(g_layout.menu) || g_layout.sidebar > 0.0f;
        g_layout.menu = {};
        g_layout.sidebar = 0.0f;
        ReleaseSRWLockExclusive(&g_layout_lock);
        KickMenuResetAnimation();
    }

    enum class JsonType : uint8_t { Null, Object, Array, Integer = 5, Unsigned, Float };

    struct NativeJson
    {
        JsonType type;
        union alignas(8)
        {
            void* pointer;
            int64_t integer;
            uint64_t unsigned_integer;
            double number;
        } data;
    };

    struct NativeJsonArray
    {
        const NativeJson* first;
        const NativeJson* last;
    };

    struct NativeLayoutKey
    {
        char text[16] = "fml_layout_v1";
        uint32_t size = sizeof("fml_layout_v1") - 1;
        uint32_t capacity = sizeof(text) - 1;
    };

    static_assert(offsetof(NativeJson, data) == 8 && sizeof(NativeJson) == 16);
    static_assert(sizeof(NativeLayoutKey) == 24);
    constexpr ptrdiff_t JsonMapNodeValueOffset = 0x28;

    float ReadLayoutDimension(const NativeJson& value)
    {
        switch (value.type)
        {
        case JsonType::Integer: return LayoutDimension(static_cast<double>(value.data.integer));
        case JsonType::Unsigned: return LayoutDimension(static_cast<double>(value.data.unsigned_integer));
        case JsonType::Float: return LayoutDimension(value.data.number);
        default: return 0.0f;
        }
    }

    LayoutSizes ReadLayout(const NativeJson& root)
    {
        if (root.type != JsonType::Object || !root.data.pointer)
            return {};

        const NativeLayoutKey key;
        using FindKey = const char*(__thiscall*)(const void*, const NativeLayoutKey*);
        const auto node = reinterpret_cast<FindKey>(FindJsonKeyAddress)(root.data.pointer, &key);
        if (node == *static_cast<const char* const*>(root.data.pointer))
            return {};

        const auto& field = *reinterpret_cast<const NativeJson*>(node + JsonMapNodeValueOffset);
        if (field.type != JsonType::Array || !field.data.pointer)
            return {};

        const auto& array = *static_cast<const NativeJsonArray*>(field.data.pointer);
        if (!array.first || array.last - array.first < 3 || array.last - array.first > 4)
            return {};

        // A three-value layout predates the locked menu, so its stored size is
        // dropped and the menu opens at the default size; the sidebar width is
        // still the user's own.
        const bool legacy = array.last - array.first == 3;
        const Vec2 menu = legacy ? Vec2{}
            : Vec2{ReadLayoutDimension(array.first[0]), ReadLayoutDimension(array.first[1])};
        const bool unlocked = !legacy && ReadLayoutDimension(array.first[3]) >= 0.5f;
        return {PositiveSize(menu) ? menu : Vec2{}, ReadLayoutDimension(array.first[2]), unlocked};
    }

    void __cdecl LoadType7Layout(const NativeJson* root)
    {
        const auto layout = ReadLayout(*root);
        AcquireSRWLockExclusive(&g_layout_lock);
        g_layout = layout;
        g_layout_dirty = false;
        ReleaseSRWLockExclusive(&g_layout_lock);
    }

    void __declspec(naked) LoadType7LayoutAndMakeNativeKey()
    {
        __asm
        {
            lea eax, [esi + 10h]
            push eax
            call LoadType7Layout
            add esp, 4
            mov eax, MakeNativeKeyAddress
            jmp eax
        }
    }

    void* __cdecl WriteType7Layout(void* output, NativeJson* root)
    {
        if (root->type == JsonType::Object)
        {
            NativeLayoutKey key;
            using InsertKey = NativeJson*(__thiscall*)(NativeJson*, NativeLayoutKey*);
            auto* field = reinterpret_cast<InsertKey>(InsertJsonKeyAddress)(root, &key);
            if (field->type != JsonType::Null)
            {
                using DestroyData = void(__thiscall*)(void*, JsonType);
                reinterpret_cast<DestroyData>(DestroyJsonDataAddress)(&field->data, field->type);
                *field = {};
            }

            constexpr size_t ValueCount = 4;
            using IndexArray = NativeJson*(__thiscall*)(NativeJson*, size_t);
            auto* values = reinterpret_cast<IndexArray>(IndexJsonArrayAddress)(field, ValueCount - 1)
                - (ValueCount - 1);
            AcquireSRWLockExclusive(&g_layout_lock);
            const auto layout = g_layout;
            g_layout_dirty = false;
            ReleaseSRWLockExclusive(&g_layout_lock);

            const std::array sizes{layout.menu.x, layout.menu.y, layout.sidebar,
                layout.unlocked ? 1.0f : 0.0f};
            for (size_t index = 0; index < sizes.size(); ++index)
            {
                values[index].type = JsonType::Float;
                values[index].data.number = sizes[index];
            }
        }

        using Encode = void*(__cdecl*)(void*, const NativeJson*);
        return reinterpret_cast<Encode>(EncodeType7Address)(output, root);
    }

    Vec2 DisplaySize()
    {
        const auto context = nl_imgui::GetContext();
        const Vec2 size = context ? *reinterpret_cast<const Vec2*>(context + 0x10) : Vec2{};
        return PositiveSize(size) ? size : Vec2{FLT_MAX, FLT_MAX};
    }

    Rect CurrentWindowRect()
    {
        const auto origin = nl_imgui::GetWindowPos();
        const auto size = nl_imgui::GetWindowSize();
        return {origin, {origin.x + size.x, origin.y + size.y}};
    }

    float Fit(float value, float minimum, float maximum)
    {
        return std::clamp(value, minimum, std::max(minimum, maximum));
    }

    float FrameDeltaTime()
    {
        const auto context = nl_imgui::GetContext();
        return context ? *reinterpret_cast<const float*>(context + DeltaTimeOffset) : 0.0f;
    }

    Rect CornerBounds(const Rect& menu, float scale)
    {
        return {{std::max(menu.min.x, menu.max.x - 20.0f * scale),
            std::max(menu.min.y, menu.max.y - 20.0f * scale)}, menu.max};
    }

    Rect DividerBounds(const Rect& menu, float seam, float scale)
    {
        if (seam < menu.min.x)
            return {};
        return {{seam, menu.min.y + 7.0f * scale},
            {std::min(seam + 9.0f * scale, menu.max.x), menu.max.y - 7.0f * scale}};
    }

    enum class GripAction { None, Resize, Reset };

    struct ResetAnimation
    {
        Vec2 start_size{};
        float elapsed = ResetDuration;

        bool Active() const { return elapsed < ResetDuration; }
        void Finish() { elapsed = ResetDuration; }

        bool ReanchorForInput(GripAction action, bool dragging, bool customized, Vec2 current_size)
        {
            if (Active())
            {
                if (!dragging)
                    return false;
                Finish();
                return true;
            }
            if (action != GripAction::Reset || !customized)
                return false;
            start_size = current_size;
            elapsed = 0.0f;
            return true;
        }

        float Advance(float delta)
        {
            if (!std::isfinite(delta) || delta <= 0.0f)
                delta = 1.0f / 60.0f;
            elapsed = std::min(elapsed + std::min(delta, 0.05f), ResetDuration);
            const float progress = elapsed / ResetDuration;
            return progress * progress * (3.0f - 2.0f * progress);
        }
    };

    struct Grip
    {
        Vec2 start_mouse{}, start_size{}, requested{};
        float highlight = 0.0f;
        bool dragging = false, moved = false;

        GripAction Update(const char* name, const Rect& bounds, Vec2 mouse, Vec2 size)
        {
            bool pressed = false, hovered = false, held = false;
            if (nl_ui::Valid(bounds))
            {
                using ButtonBehavior = bool(__cdecl*)(const Rect*, uint32_t, bool*, bool*, int);
                pressed = reinterpret_cast<ButtonBehavior>(ButtonBehaviorAddress)(&bounds, nl_ui::ItemID(name),
                    &hovered, &held, (1 << DragMouseButton) | (1 << ResetMouseButton)
                        | PressedOnClick | FlattenChildren | NoNavFocus);
            }

            const auto context = nl_imgui::GetContext();
            const int button = (pressed || held) && context
                ? *reinterpret_cast<const int*>(context + ActiveIdMouseButtonOffset) : -1;
            const bool down = held && (button == DragMouseButton || button == ResetMouseButton)
                && nl_imgui::IsMouseDown(button);
            nl_imgui::AnimFloat(&highlight, down ? 1.0f : hovered ? 0.65f : 0.0f, 16.0f, true);

            const bool drag_held = down && button == DragMouseButton && std::isfinite(mouse.x)
                && std::isfinite(mouse.y) && mouse.x > -FLT_MAX && mouse.y > -FLT_MAX;
            const bool resized = TrackDrag(mouse, size, drag_held, pressed && button == DragMouseButton);
            if (pressed && button == ResetMouseButton)
                return GripAction::Reset;
            return resized ? GripAction::Resize : GripAction::None;
        }

        bool TrackDrag(Vec2 mouse, Vec2 size, bool held, bool pressed)
        {
            if (!held)
            {
                dragging = false;
                return false;
            }

            if (!dragging || pressed)
            {
                start_mouse = mouse;
                start_size = size;
                moved = false;
            }

            dragging = true;
            const Vec2 delta{mouse.x - start_mouse.x, start_size.y > 0.0f ? mouse.y - start_mouse.y : 0.0f};
            requested = {start_size.x + delta.x, start_size.y + delta.y};
            moved = moved || std::abs(delta.x) >= 0.5f || std::abs(delta.y) >= 0.5f;
            return moved;
        }
    };

    struct MenuResize
    {
        uintptr_t context = 0;
        Vec2 native_size{}, minimum_menu_size{};
        Grip corner, divider;
        ResetAnimation menu_reset, sidebar_reset;
        Rect visible_menu{};
        float divider_x = 0.0f;
    } g_resize;

    void KickMenuResetAnimation()
    {
        const float scale = nl_imgui::GetUIScale();
        const auto& menu = g_resize.visible_menu;
        if (!std::isfinite(scale) || scale <= 0.0f || !nl_ui::Valid(menu))
            return;
        const Vec2 current{menu.max.x - menu.min.x, menu.max.y - menu.min.y};
        if (!PositiveSize(current))
            return;
        g_resize.menu_reset.start_size = {current.x / scale, current.y / scale};
        g_resize.menu_reset.elapsed = 0.0f;
    }

    void __cdecl SetMenuSize(const Vec2* native_size, int condition)
    {
        using Setter = void(__cdecl*)(const Vec2*, int);
        const auto set_size = reinterpret_cast<Setter>(SetNextWindowSizeAddress);
        const auto context = nl_imgui::GetContext();
        if (g_resize.context != context)
        {
            g_resize = {};
            g_resize.context = context;
        }

        g_resize.visible_menu = {};
        g_resize.native_size = *native_size;
        const float scale = nl_imgui::GetUIScale();
        if (!context || !PositiveSize(*native_size) || !std::isfinite(scale) || scale <= 0.0f)
        {
            set_size(native_size, condition);
            return;
        }

        auto& main_window_style_minimum = *reinterpret_cast<Vec2*>(
            reinterpret_cast<uintptr_t>(nl_imgui::GetStyle()) + WindowMinSizeOffset);
        g_resize.minimum_menu_size = {native_size->x * 0.82f,
            std::max(240.0f * scale, main_window_style_minimum.y)};
        const auto display = DisplaySize();
        const auto minimum = g_resize.minimum_menu_size;
        // The menu is locked to this size while the layout is not unlocked.
        const auto clamp_size = [&](const Vec2& logical) {
            return Vec2{Fit(logical.x * scale, minimum.x, display.x),
                Fit(logical.y * scale, minimum.y, display.y)};
        };

        const auto menu_size = LayoutSnapshot().menu;
        auto& reset = g_resize.menu_reset;
        if (PositiveSize(menu_size))
            reset.Finish();
        else if (!reset.Active())
        {
            const auto locked = clamp_size(DefaultMenuSize());
            if (locked.x < main_window_style_minimum.x)
                main_window_style_minimum.x = locked.x;
            set_size(&locked, condition);
            return;
        }

        Vec2 size;
        if (reset.Active())
        {
            const float blend = reset.Advance(FrameDeltaTime());
            const auto locked = clamp_size(DefaultMenuSize());
            if (!reset.Active())
            {
                if (locked.x < main_window_style_minimum.x)
                    main_window_style_minimum.x = locked.x;
                set_size(&locked, condition);
                return;
            }
            size = {std::lerp(reset.start_size.x * scale, locked.x, blend),
                std::lerp(reset.start_size.y * scale, locked.y, blend)};
        }
        else
            size = clamp_size(menu_size);
        if (size.x < main_window_style_minimum.x)
            main_window_style_minimum.x = size.x;
        set_size(&size, condition);
    }

    bool __cdecl BeginSidebar(const char* name, const Vec2* native_size, bool border, int flags)
    {
        const auto begin = reinterpret_cast<nl_imgui::BeginChildFn>(nl_imgui::ADDR_BEGIN_CHILD);
        const float scale = nl_imgui::GetUIScale();
        if (!nl_ui::CanDraw() || !PositiveSize(g_resize.native_size) || !std::isfinite(scale)
            || scale <= 0.0f || !std::isfinite(native_size->x) || native_size->x <= 0.0f)
            return begin(name, native_size, border, flags);

        const auto menu = CurrentWindowRect();
        const auto display = DisplaySize();
        const Rect visible{{std::max(0.0f, menu.min.x), std::max(0.0f, menu.min.y)},
            {std::min(display.x, menu.max.x), std::min(display.y, menu.max.y)}};
        if (!nl_ui::Valid(visible))
            return begin(name, native_size, border, flags);

        const auto mouse = nl_imgui::GetMousePos();
        const Vec2 current_size{menu.max.x - menu.min.x, menu.max.y - menu.min.y};
        const auto layout = LayoutSnapshot();
        auto& menu_reset = g_resize.menu_reset;
        // Locked layout: no grip is drawn and no drag can resize the menu.
        const bool unlocked = layout.unlocked;
        const auto corner = CornerBounds(visible, scale);
        const auto corner_action = unlocked
            ? g_resize.corner.Update("##menu_resize_corner", corner, mouse, current_size)
            : GripAction::None;
        if (!unlocked)
            g_resize.corner.highlight = 0.0f;
        const Vec2 logical_size{current_size.x / scale, current_size.y / scale};
        const bool menu_reanchored = menu_reset.ReanchorForInput(corner_action, g_resize.corner.dragging,
            PositiveSize(layout.menu), logical_size);
        if (corner_action == GripAction::Resize)
        {
            const auto minimum = g_resize.minimum_menu_size;
            SetMenuOverride({Fit(g_resize.corner.requested.x, minimum.x, display.x - menu.min.x) / scale,
                Fit(g_resize.corner.requested.y, minimum.y, display.y - menu.min.y) / scale});
        }
        else if (menu_reanchored)
            SetMenuOverride(menu_reset.Active() ? Vec2{} : logical_size);

        const float sidebar_left = nl_imgui::GetCursorScreenPos().x;
        const float available = menu.max.x - sidebar_left;
        const float minimum_sidebar = std::min(native_size->x, CompactSidebarWidth * scale);
        const float maximum_sidebar = std::min(available * 0.45f, available - g_resize.native_size.x * 0.56f);
        auto& sidebar_reset = g_resize.sidebar_reset;
        float width = native_size->x;
        if (layout.sidebar > 0.0f)
        {
            sidebar_reset.Finish();
            width = Fit(layout.sidebar * scale, minimum_sidebar, maximum_sidebar);
        }
        else if (sidebar_reset.Active())
            width = std::lerp(sidebar_reset.start_size.x * scale, native_size->x, sidebar_reset.Advance(FrameDeltaTime()));

        const float rounded_width = std::round(width);
        const auto divider = DividerBounds(visible, sidebar_left + rounded_width, scale);
        const auto divider_action = unlocked
            ? g_resize.divider.Update("##menu_resize_sidebar", divider, mouse, {rounded_width, 0.0f})
            : GripAction::None;
        if (!unlocked)
            g_resize.divider.highlight = 0.0f;
        const float logical_width = rounded_width / scale;
        const bool sidebar_reanchored = sidebar_reset.ReanchorForInput(divider_action, g_resize.divider.dragging,
            layout.sidebar > 0.0f, {logical_width, 0.0f});
        if (divider_action == GripAction::Resize)
        {
            width = Fit(g_resize.divider.requested.x, minimum_sidebar, maximum_sidebar);
            SetSidebarOverride(width / scale);
        }
        else if (sidebar_reanchored)
            SetSidebarOverride(sidebar_reset.Active() ? 0.0f : logical_width);

        g_resize.visible_menu = visible;
        const Vec2 size{width, native_size->y};
        const bool visible_sidebar = begin(name, &size, border, flags);
        g_resize.divider_x = visible_sidebar ? CurrentWindowRect().max.x : sidebar_left + std::round(width);
        return visible_sidebar;
    }

    void DrawResizeGrips()
    {
        if (!LayoutUnlocked())
            return;
        const auto& menu = g_resize.visible_menu;
        const float scale = nl_imgui::GetUIScale();
        if (!nl_ui::CanDraw() || !nl_ui::Valid(menu) || menu.max.x - menu.min.x < 24.0f * scale
            || menu.max.y - menu.min.y < 32.0f * scale)
            return;

        using PushClipRect = void(__cdecl*)(const Vec2*, const Vec2*, bool);
        reinterpret_cast<PushClipRect>(PushClipRectAddress)(&menu.min, &menu.max, false);
        const float thickness = std::max(1.0f, 1.4f * scale);
        const auto divider = DividerBounds(menu, g_resize.divider_x, scale);
        if (divider.max.x - divider.min.x >= 5.0f * scale)
        {
            const float seam = divider.min.x + 3.0f * scale;
            const float center = (divider.min.y + divider.max.y) * 0.5f;
            nl_ui::Line({seam, divider.min.y}, {seam, divider.max.y},
                nl_ui::ActiveLink, 0.20f * g_resize.divider.highlight, scale);
            nl_ui::Line({seam, center - 10.0f * scale}, {seam, center + 10.0f * scale},
                nl_ui::ActiveLink, 0.34f + 0.54f * g_resize.divider.highlight, thickness);
        }

        const Vec2 corner{menu.max.x - 5.0f * scale, menu.max.y - 5.0f * scale};
        for (const float length : {5.0f * scale, 10.0f * scale})
            nl_ui::Line({corner.x - length, corner.y}, {corner.x, corner.y - length},
                nl_ui::ActiveLink, 0.34f + 0.54f * g_resize.corner.highlight, thickness);
        reinterpret_cast<nl_imgui::VoidFn>(PopClipRectAddress)();
    }

    bool __fastcall RenderUnlockRow(nl_menu::Node*, void*)
    {
        __try
        {
            bool unlocked = LayoutUnlocked();
            if (nl_imgui::Checkbox("Unlock menu layout", &unlocked))
                SetLayoutUnlocked(unlocked);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { }
        return false;
    }

    // The native button keeps the row layout and the input state; the accent
    // fill and the centred label are painted over it in the same frame, so the
    // button itself is blue instead of only its text.
    bool __fastcall RenderResetRow(nl_menu::Node*, void*)
    {
        __try
        {
            constexpr const char* label = "Reset";
            const auto available = nl_imgui::GetContentRegionAvail();
            const nl_imgui::Vec2 size{std::max(available.x, 0.0f), nl_imgui::GetFrameHeight()};
            const bool pressed = nl_imgui::Button("##menu_layout_reset", size);
            const auto area = nl_ui::LastItemRect();
            if (!nl_ui::Valid(area))
                return false;

            const auto mouse = nl_imgui::GetMousePos();
            const bool hovered = mouse.x >= area.min.x && mouse.x <= area.max.x
                && mouse.y >= area.min.y && mouse.y <= area.max.y;
            const float rounding = nl_imgui::GetFrameRounding();
            nl_ui::Fill(area, nl_ui::ActiveLink, 1.0f, rounding);
            if (pressed)
                nl_ui::Fill(area, nl_ui::Shadow, 0.28f, rounding);
            else if (hovered)
                nl_ui::Fill(area, nl_ui::Text, 0.14f, rounding);

            const auto text = nl_imgui::CalcTextSize(label);
            nl_ui::DrawText({area.min.x + (area.max.x - area.min.x - text.x) * 0.5f,
                area.min.y + (area.max.y - area.min.y - text.y) * 0.5f},
                label, nl_ui::Text, 1.0f);
            if (pressed)
                ResetMenuLayout();
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { }
        return false;
    }

    bool g_layout_rows = false;

    // The card is identified by its own group hash and, should the native code
    // hash it differently, by the "Auto Save" row it always constructs.
    bool IsSettingsCard(nl_menu::Node* node)
    {
        if (!node)
            return false;
        if (node->hash == SettingsCardHash)
            return true;
        const size_t count = nl_menu::ChildCount(node);
        for (size_t index = 0; index < count; ++index)
            if (node->children_begin[index] && node->children_begin[index]->hash == AutoSaveLabelHash)
                return true;
        return false;
    }

    void AddLayoutRows(nl_menu::Node* card)
    {
        if (!IsSettingsCard(card))
            return;
        // CreateCallbackRow is idempotent per hash, so a rebuilt card simply
        // gets the same two rows again.
        if (nl_menu::CreateCallbackRow(card, UnlockRowHash, RenderUnlockRow)
            && nl_menu::CreateCallbackRow(card, ResetRowHash, RenderResetRow))
            g_layout_rows = true;
        nl_menu::CreateCallbackRow(card, shared_esp::SettingsRowHash, shared_esp::RenderSettingsRow);
    }

    nl_menu::Node* FindNodeByHash(nl_menu::Node* node, uint32_t hash, int depth)
    {
        if (!node || depth > 8)
            return nullptr;
        const size_t count = nl_menu::ChildCount(node);
        for (size_t index = 0; index < count; ++index)
        {
            auto* child = node->children_begin[index];
            if (!child)
                continue;
            if (child->hash == hash)
                return child;
            if (auto* found = FindNodeByHash(child, hash, depth + 1))
                return found;
        }
        return nullptr;
    }

    void* g_settings_card_trampoline = nullptr;
    using SettingsCardCtorFn = void* (__fastcall*)(void*, void*);

    // The card constructor is the only place that hands out the node our rows
    // have to live in; appending them here keeps them in the native card.
    void* __fastcall SettingsCardCtor(void* card, void* owner)
    {
        const auto construct = reinterpret_cast<SettingsCardCtorFn>(g_settings_card_trampoline);
        if (!construct)
            return nullptr;
        void* result = construct(card, owner);
        __try
        {
            AddLayoutRows(static_cast<nl_menu::Node*>(card));
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { }
        return result;
    }

    bool InstallSettingsCardHook()
    {
        if (g_settings_card_trampoline)
            return true;
        if (std::memcmp(reinterpret_cast<const void*>(SettingsCardCtorAddress),
                SettingsCardCtorGuard, sizeof(SettingsCardCtorGuard)) != 0)
            return false;
        return HookFn(reinterpret_cast<void*>(SettingsCardCtorAddress),
            reinterpret_cast<void*>(&SettingsCardCtor), 0, &g_settings_card_trampoline) >= 0;
    }

    // The card is normally reached through its constructor, but a tree that was
    // built before the hook needs the lookup as well.
    int g_layout_row_attempts = 0;
    void EnsureSettingsCard()
    {
        if (g_layout_rows || ++g_layout_row_attempts % 30 != 0)
            return;
        __try
        {
            auto* card = FindNodeByHash(nl_menu::SidebarRoot(), SettingsCardHash, 0);
            if (!card)
                card = FindNodeByHash(nl_menu::SidebarRoot(), AutoSaveLabelHash, 0);
            // A row anchor means the card is the row's parent.
            if (card && card->hash == AutoSaveLabelHash)
                card = card->parent;
            AddLayoutRows(card);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { }
    }

    void __cdecl EndMenuContent()
    {
        hide_legitbot_tab();
        EnsureSettingsCard();
        DrawResizeGrips();
        reinterpret_cast<nl_imgui::EndChildFn>(nl_imgui::ADDR_END_CHILD)();
    }

    struct CallPatch
    {
        uintptr_t site, original, replacement;
        DWORD old_protect = 0;
    };

    bool IsExpectedCall(const CallPatch& patch)
    {
        const auto code = reinterpret_cast<const unsigned char*>(patch.site);
        uint32_t displacement;
        std::memcpy(&displacement, code + 1, sizeof(displacement));
        return code[0] == 0xE8 && patch.site + 5 + displacement == patch.original;
    }
    bool ApplyCallPatches(std::span<CallPatch> patches)
    {
        if (!std::all_of(patches.begin(), patches.end(), IsExpectedCall))
            return false;

        size_t writable = 0;
        for (auto& patch : patches)
        {
            if (!VirtualProtect(reinterpret_cast<void*>(patch.site), 5, PAGE_EXECUTE_READWRITE, &patch.old_protect))
                break;
            ++writable;
        }

        const bool ready = writable == patches.size();
        if (ready)
        {
            for (const auto& patch : patches)
            {
                const uint32_t displacement = patch.replacement - patch.site - 5;
                std::memcpy(reinterpret_cast<void*>(patch.site + 1), &displacement, sizeof(displacement));
                FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void*>(patch.site), 5);
            }
        }

        while (writable)
        {
            const auto& patch = patches[--writable];
            DWORD ignored;
            VirtualProtect(reinterpret_cast<void*>(patch.site), 5, patch.old_protect, &ignored);
        }
        return ready;
    }

    bool ApplyLayoutPersistence()
    {
        constexpr unsigned char read_context[]{0x8D, 0x56, 0x10, 0x52, 0xFF, 0xD0, 0x8D, 0x46,
            0x40, 0x68, 0x70, 0xCA, 0xFE, 0xC8, 0x50};
        if (std::memcmp(reinterpret_cast<const void*>(Type7ReadCall - sizeof(read_context)),
                read_context, sizeof(read_context)) != 0
            || !IsExpectedCall({0x41571974, QueueType7SaveAddress, 0}))
            return false;

        std::array patches{
            CallPatch{Type7ReadCall, MakeNativeKeyAddress, reinterpret_cast<uintptr_t>(LoadType7LayoutAndMakeNativeKey)},
            CallPatch{Type7WriteCall, EncodeType7Address, reinterpret_cast<uintptr_t>(WriteType7Layout)},
        };
        return ApplyCallPatches(patches);
    }
}

bool apply_menu_resize()
{
    std::array patches{
        CallPatch{0x4160D1E6, SetNextWindowSizeAddress, reinterpret_cast<uintptr_t>(SetMenuSize)},
        CallPatch{0x41605842, nl_imgui::ADDR_BEGIN_CHILD, reinterpret_cast<uintptr_t>(BeginSidebar)},
        CallPatch{0x41609B8F, nl_imgui::ADDR_END_CHILD, reinterpret_cast<uintptr_t>(EndMenuContent)},
    };
    if (!ApplyCallPatches(patches))
        return false;

    if (!InstallSettingsCardHook())
        OutputDebugStringA("[Menu] Settings card hook was not applied; \"Unlock menu layout\" is missing.\n");

    g_layout_persistence = ApplyLayoutPersistence();
    if (!g_layout_persistence)
        OutputDebugStringA("[Menu] Native layout persistence hooks were not applied.\n");
    return true;
}

void save_menu_layout_if_dirty()
{
    if (!g_layout_persistence)
        return;

    AcquireSRWLockShared(&g_layout_lock);
    const bool dirty = g_layout_dirty;
    ReleaseSRWLockShared(&g_layout_lock);
    if (dirty)
        reinterpret_cast<void(__cdecl*)()>(QueueType7SaveAddress)();
}
