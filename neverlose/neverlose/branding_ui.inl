// Included inside branding.cpp. Native items keep their own layout and fonts.
struct InlineValueEdit { bool editing = false; float hover = 0; char draft[48]{}; };
static InlineValueEdit g_about_title_edit, g_username_edit, g_validity_edit;
static bool has_inline_edit()
{
    return g_about_title_edit.editing || g_username_edit.editing || g_validity_edit.editing;
}
static void prepare_editor()
{
    // Do not replace drafts with a background reload while typing.
    if (!has_inline_edit()) consume_settings_reload();
    if (!g_editor.initialized) sync_editor_from_settings();
    // Native account refreshes can replace this string after an earlier write.
    // Matching values take the existing read/compare fast path.
    g_username_applied = apply_live_username(g_settings.username);
}
static void commit_editor_edit()
{
    sync_settings_from_editor(); apply_current_settings(); schedule_async_save();
}
static void commit_inline_value(std::string& destination, const char* draft)
{
    const char* first = draft;
    while (*first == ' ' || *first == '\t' || *first == '\r' || *first == '\n') ++first;
    const char* last = first + strlen(first);
    while (last > first && (last[-1] == ' ' || last[-1] == '\t' || last[-1] == '\r' || last[-1] == '\n')) --last;
    if (last == first) return;
    const std::string value(first, last);
    if (value == destination) return;
    destination = value;
    sync_editor_from_settings(); apply_current_settings(); schedule_async_save();
}
static void finish_inline_edits()
{
    InlineValueEdit* states[]{&g_about_title_edit, &g_username_edit, &g_validity_edit};
    std::string* values[]{&g_settings.brand_title, &g_settings.username, &g_settings.valid_until};
    for (size_t i = 0; i < 3; ++i)
        if (states[i]->editing)
        {
            commit_inline_value(*values[i], states[i]->draft);
            states[i]->editing = false;
            states[i]->hover = 0;
        }
}
static float inline_right_edge()
{
    return nl_imgui::GetCursorScreenPos().x + nl_imgui::GetContentRegionAvail().x;
}
static void draw_inline_value(const char* target, const char* input,
    InlineValueEdit& state, std::string& value, size_t capacity,
    const nl_ui::Rect& text_rect, float right, int text_color, const char* idle_text = nullptr)
{
    if (!nl_ui::CanDraw() || !nl_ui::Valid(text_rect)) return;
    const float scale = nl_imgui::GetUIScale();
    const auto padding = nl_imgui::GetFramePadding();
    const auto spacing = nl_imgui::GetItemInnerSpacing();
    const float pen_size = 9.0f * scale;
    right = fmaxf(text_rect.min.x + 16.0f * scale, right);
    const float pen_x = fminf(text_rect.max.x + spacing.x, right - pen_size);
    const nl_ui::Rect target_rect{ text_rect.min,
        { fminf(fmaxf(text_rect.max.x, pen_x + pen_size), right), text_rect.max.y } };
    bool focus = false;
    if (!state.editing)
    {
        const auto hit = nl_ui::OverlayHit(target, target_rect);
        if (idle_text)
        {
            nl_imgui::AnimFloat(&state.hover, hit.held ? 1.0f : hit.hovered ? 0.5f : 0.0f, 10.0f, true);
            const nl_imgui::ScopedStyleColor color(nl_imgui::COL_TEXT,
                nl_ui::BlendColor(text_color, nl_ui::ActiveLink, state.hover));
            nl_ui::DrawText(text_rect.min, idle_text, nl_imgui::COL_TEXT);
        }
        else nl_imgui::AnimBool(&state.hover, hit.hovered || hit.held, 12.0f, true);
        nl_ui::Pencil({pen_x, (text_rect.min.y + text_rect.max.y - pen_size) * 0.5f},
            pen_size, nl_ui::ActiveLink, idle_text ? fminf(state.hover * 2.0f, 1.0f) : state.hover);
        if (!hit.pressed) return;
        finish_inline_edits();
        strncpy_s(state.draft, capacity, value.c_str(), _TRUNCATE);
        state.editing = true; focus = true;
    }
    // Native padding puts the edit baseline on the original text anchor.
    const nl_ui::Rect frame{{text_rect.min.x - padding.x, text_rect.min.y - padding.y},
        {right, text_rect.max.y + padding.y}};
    const nl_imgui::ScopedStyleColor text(nl_imgui::COL_TEXT,
        nl_imgui::GetColorU32(idle_text ? nl_ui::ActiveLink : text_color, 1.0f, false));
    // InputTextEx uses the theme's Preview role for its contents. Leave that
    // native text/selection pairing intact: accent text can disappear against
    // the same accent in the theme's selection highlight.
    const auto result = nl_ui::InlineInput(input, frame, state.draft, capacity, focus);
    if (result.cancelled || result.committed || (!focus && !result.active))
    {
        if (!result.cancelled) commit_inline_value(value, state.draft);
        state.editing = false; state.hover = 0;
    }
}
static const char* fit_value_text(const std::string& value, float available, char (&buffer)[64])
{
    if (nl_imgui::CalcTextSize(value.c_str()).x <= available) return value.c_str();
    size_t length = value.size() < 60 ? value.size() : 60;
    while (length && (static_cast<unsigned char>(value[length]) & 0xC0) == 0x80) --length;
    memcpy(buffer, value.data(), length);
    for (;;)
    {
        memcpy(buffer + length, "...", 4);
        if (!length || nl_imgui::CalcTextSize(buffer).x <= available) return buffer;
        --length;
        while (length && (static_cast<unsigned char>(buffer[length]) & 0xC0) == 0x80) --length;
    }
}
static int draw_logo_item(const char* text, InlineValueEdit& state, const char* target, const char* input)
{
    using Fn = int(__cdecl*)(const char*);
    if (!nl_ui::CanDraw()) return reinterpret_cast<Fn>(0x41CB0090)(text);
    prepare_editor();
    const float right = inline_right_edge();
    int result;
    if (state.editing)
    {
        // Invisible native rendering preserves ItemSize, ItemAdd and LastItem.
        const nl_imgui::ScopedStyleColor front(5, 0), fringe(44, 0);
        result = reinterpret_cast<Fn>(0x41CB0090)(text);
    }
    else result = reinterpret_cast<Fn>(0x41CB0090)(text);
    const auto area = nl_ui::LastItemRect();
    draw_inline_value(target, input, state, g_settings.brand_title,
        sizeof(g_editor.brand_title), area, right, nl_ui::Logo);
    return result;
}
static int __cdecl about_title_item(const char* text)
{
    __try { return draw_logo_item(text, g_about_title_edit, "##edit_about_title", "##about_title_input"); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void draw_profile_name()
{
    prepare_editor();
    const float right = inline_right_edge();
    char display[64]{};
    const char* shown = fit_value_text(g_settings.username,
        fmaxf(nl_imgui::GetContentRegionAvail().x - 13.0f * nl_imgui::GetUIScale(), 0.0f), display);
    {
        // Keep native text layout; draw its color after this frame's hit test.
        const nl_imgui::ScopedStyleColor color(nl_imgui::COL_TEXT, 0);
        nl_imgui::Text(shown);
    }
    const auto area = nl_ui::LastItemRect();
    draw_inline_value("##edit_profile_name", "##profile_name_input", g_username_edit,
        g_settings.username, sizeof(g_editor.username), area, right, nl_ui::ActiveText, shown);
}
static void __cdecl profile_name_item(const char*, const char*)
{
    __try { draw_profile_name(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}
using NativeImageFn = int(__cdecl*)(void*, const nl_imgui::Vec2*, const nl_imgui::Vec2*,
    const nl_imgui::Vec2*, const nl_imgui::Vec4*, const nl_imgui::Vec4*, float, uint32_t);
static void draw_avatar_edit()
{
    if (!nl_ui::CanDraw()) return;
    const auto area = nl_ui::LastItemRect();
    const auto hit = nl_ui::OverlayHit("##edit_profile_picture", area);
    static float hover = 0;
    nl_imgui::AnimBool(&hover, hit.hovered || hit.held, 12.0f, true);
    nl_ui::AvatarHover(area, hover);
    if (hit.pressed && !profile_avatar::IsBusy()) profile_avatar::RequestChoose(GetForegroundWindow());
}
static int __cdecl profile_avatar_item(void* image, const nl_imgui::Vec2* size,
    const nl_imgui::Vec2* uv0, const nl_imgui::Vec2* uv1,
    const nl_imgui::Vec4* tint, const nl_imgui::Vec4* border, float rounding, uint32_t id)
{
    profile_avatar::ApplyOnRenderThread();
    const int result = reinterpret_cast<NativeImageFn>(0x41CAAAE0)(image, size, uv0, uv1, tint, border, rounding, id);
    __try { draw_avatar_edit(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
    return result;
}
static void __cdecl profile_footer_end() { nl_imgui::EndChild(); }
static void draw_about_validity()
{
    prepare_editor();
    const float right = inline_right_edge();
    char display[64]{};
    {
        const nl_imgui::ScopedStyleColor color(nl_imgui::COL_TEXT,
            g_validity_edit.editing ? 0 : nl_imgui::GetColorU32(nl_ui::ActiveLink, 1.0f, false));
        nl_imgui::Text(fit_value_text(g_settings.valid_until,
            fmaxf(nl_imgui::GetContentRegionAvail().x - 13.0f * nl_imgui::GetUIScale(), 0.0f), display));
    }
    const auto area = nl_ui::LastItemRect();
    draw_inline_value("##edit_valid_until", "##valid_until_input", g_validity_edit,
        g_settings.valid_until, sizeof(g_editor.valid_until), area, right, nl_ui::ActiveLink);
}
static void __cdecl about_validity_item(const char*, const char*)
{
    __try { draw_about_validity(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}
static int __cdecl profile_validity_item(const nl_imgui::Vec4* color, const char*, ...)
{
    using Fn = int(__cdecl*)(const nl_imgui::Vec4*, const char*, ...);
    char display[64]{};
    return reinterpret_cast<Fn>(0x41CBCDF0)(color, "%s", fit_value_text(g_settings.valid_until,
        fmaxf(nl_imgui::GetContentRegionAvail().x - nl_imgui::GetFramePadding().x, 0.0f), display));
}
static void draw_watermark_name_field()
{
    prepare_editor();
    const nl_imgui::ScopedID id("watermark_name");
    const nl_imgui::ScopedItemWidth width(nl_imgui::GetContentRegionAvail().x);
    if (nl_imgui::InputText("Name", g_editor.watermark_logo, sizeof(g_editor.watermark_logo)) && g_editor.watermark_logo[0])
        commit_inline_value(g_settings.watermark_logo, g_editor.watermark_logo);
    // Following native rows supply their own leading separator.
}
static bool __fastcall render_watermark_name_field(nl_menu::Node*, void*)
{
    __try { draw_watermark_name_field(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
    return false;
}
static std::atomic<const bool*> g_menu_open_state{nullptr};
static bool menu_is_open()
{
    __try { const bool* state = g_menu_open_state.load(std::memory_order_acquire); return state && *state; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool install_watermark_hook(uintptr_t target, void* replacement, void** trampoline)
{
    return HookFn(reinterpret_cast<void*>(target), replacement, 0, trampoline) >= 0;
}
static bool is_native_call(uintptr_t site, uintptr_t expected)
{
    const auto code = reinterpret_cast<const uint8_t*>(site);
    return code[0] == 0xE8 && site + 5 + *reinterpret_cast<const int32_t*>(code + 1) == expected;
}
// Navigation width stays independent of the editable title.
static const char g_sidebar_layout_title[] = "FEMBOYLOSE";
static __declspec(naked) nl_imgui::Vec2* __cdecl sidebar_title_size(nl_imgui::Vec2*, const char*, const char*, bool, float, int)
{
    __asm { mov dword ptr [esp + 8], offset g_sidebar_layout_title
        mov eax, 041C5AB60h
        jmp eax }
}
static void install_integrated_ui_hooks()
{
    if (g_hooks_installed) return;
    if (!is_native_call(0x41606FAF, 0x41C5B080) || !is_native_call(0x41606D28, 0x41CAAAE0)
        || !is_native_call(0x41606DE6, 0x41CA67C0) || !is_native_call(0x41606F3C, 0x41CBCDF0)
        || !is_native_call(0x4151B37E, 0x41CB0090) || !is_native_call(0x4151BAAC, 0x41CA67C0)
        || !is_native_call(0x4160576D, 0x41C5AB60) || !is_native_call(0x41605A4D, 0x41CB0090)) return;
    HMODULE lifetime = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&profile_footer_end), &lifetime)) return;
    patch_call(0x41606FAF, reinterpret_cast<uintptr_t>(profile_footer_end));
    patch_call(0x41606D28, reinterpret_cast<uintptr_t>(profile_avatar_item));
    patch_call(0x41606DE6, reinterpret_cast<uintptr_t>(profile_name_item));
    patch_call(0x41606F3C, reinterpret_cast<uintptr_t>(profile_validity_item));
    patch_call(0x4151B37E, reinterpret_cast<uintptr_t>(about_title_item));
    patch_call(0x4151BAAC, reinterpret_cast<uintptr_t>(about_validity_item));
    patch_call(0x4160576D, reinterpret_cast<uintptr_t>(sidebar_title_size));
    watermark_editor::Configure({ []() { return g_settings.watermark_logo.c_str(); },
        &g_settings.watermark_branding_visible, &g_settings.watermark_branding_position,
        []() { schedule_async_save(); }, render_watermark_name_field, menu_is_open,
        []() { return g_settings.username.c_str(); } });
    watermark_editor::Install(install_watermark_hook);
    g_hooks_installed = true;
}
