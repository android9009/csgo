#define WIN32_NO_STATUS
#include <Windows.h>
#include <winhttp.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "HookFn.h"
#include "internal_fixes.h"
#include "femboylose_config.h"
#include "fbl_util.h"
#include "nl_imgui.h"

namespace
{
    struct BrandingSettings
    {
        std::string menu_title = FBL_MENU_TITLE;
        std::string about_title = FBL_ABOUT_TITLE;
        std::string watermark_logo = FBL_WATERMARK;
        std::string about_branch = "v2.0.0";
        std::string about_updated = "22.11.2026";
        std::string about_valid_until = "Lifetime";
        std::string profile_till_label = "Till";
        std::string profile_till_value = "Lifetime";
        bool hide_chat = false;
    };

    struct EditorBuffers
    {
        char menu_title[32]{};
        char about_title[32]{};
        char watermark_logo[32]{};
        char about_branch[64]{};
        char about_updated[64]{};
        char about_valid_until[64]{};
        char profile_till_label[64]{};
        char profile_till_value[64]{};
        bool initialized = false;
    };

    static BrandingSettings g_settings;
    static EditorBuffers g_editor;
    static uint8_t* g_patch_block = nullptr;
    static bool g_text_caves_installed = false;
    static bool g_panel_hooked = false;
    static void* g_localize_tramp = nullptr;

    // Background debounced save so typing live-updates immediately in memory
    // and persists cleanly to nl_cloud/settings.json without hitching the render thread.
    static SRWLOCK g_save_lock = SRWLOCK_INIT;
    static BrandingSettings g_pending_save;
    static std::atomic<bool> g_save_dirty{ false };
    static std::atomic<uint64_t> g_save_deadline_ms{ 0 };
    static std::atomic<bool> g_save_thread_started{ false };

    static void sync_editor_from_settings()
    {
        auto copy_str = [](char* dst, size_t cap, const std::string& src) {
            size_t n = src.size() < cap - 1 ? src.size() : cap - 1;
            memcpy(dst, src.data(), n);
            dst[n] = '\0';
        };
        copy_str(g_editor.menu_title, sizeof(g_editor.menu_title), g_settings.menu_title);
        copy_str(g_editor.about_title, sizeof(g_editor.about_title), g_settings.about_title);
        copy_str(g_editor.watermark_logo, sizeof(g_editor.watermark_logo), g_settings.watermark_logo);
        copy_str(g_editor.about_branch, sizeof(g_editor.about_branch), g_settings.about_branch);
        copy_str(g_editor.about_updated, sizeof(g_editor.about_updated), g_settings.about_updated);
        copy_str(g_editor.about_valid_until, sizeof(g_editor.about_valid_until), g_settings.about_valid_until);
        copy_str(g_editor.profile_till_label, sizeof(g_editor.profile_till_label), g_settings.profile_till_label);
        copy_str(g_editor.profile_till_value, sizeof(g_editor.profile_till_value), g_settings.profile_till_value);
        g_editor.initialized = true;
    }

    static void sync_settings_from_editor()
    {
        auto take = [](const char* buf, const char* fallback) -> std::string {
            return (buf && buf[0] != '\0') ? std::string(buf) : std::string(fallback);
        };
        g_settings.menu_title = take(g_editor.menu_title, FBL_MENU_TITLE);
        g_settings.about_title = take(g_editor.about_title, FBL_ABOUT_TITLE);
        g_settings.watermark_logo = take(g_editor.watermark_logo, FBL_WATERMARK);
        g_settings.about_branch = take(g_editor.about_branch, "v2.0.0");
        g_settings.about_updated = take(g_editor.about_updated, "22.11.2026");
        g_settings.about_valid_until = take(g_editor.about_valid_until, "Lifetime");
        g_settings.profile_till_label = take(g_editor.profile_till_label, "Till");
        g_settings.profile_till_value = take(g_editor.profile_till_value, "Lifetime");
    }

    static void write_bytes_protected(uintptr_t addr, const void* src, size_t len)
    {
        DWORD oldProt = 0;
        if (VirtualProtect(reinterpret_cast<void*>(addr), len, PAGE_EXECUTE_READWRITE, &oldProt))
        {
            memcpy(reinterpret_cast<void*>(addr), src, len);
            VirtualProtect(reinterpret_cast<void*>(addr), len, oldProt, &oldProt);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void*>(addr), len);
        }
    }

    static void write_u32(uintptr_t addr, uint32_t value)
    {
        write_bytes_protected(addr, &value, sizeof(value));
    }

    static uint32_t pack4_padded(const std::string& text, size_t offset, char pad)
    {
        uint8_t b[4] = {
            static_cast<uint8_t>(pad),
            static_cast<uint8_t>(pad),
            static_cast<uint8_t>(pad),
            static_cast<uint8_t>(pad),
        };
        for (size_t i = 0; i < 4; ++i)
        {
            if (offset + i < text.size())
                b[i] = static_cast<uint8_t>(text[offset + i]);
        }
        return static_cast<uint32_t>(b[0]) |
               (static_cast<uint32_t>(b[1]) << 8) |
               (static_cast<uint32_t>(b[2]) << 16) |
               (static_cast<uint32_t>(b[3]) << 24);
    }

    static void set_main_logo(const std::string& name)
    {
        constexpr size_t MAXLEN = 16;
        char buffer[MAXLEN] = {};
        size_t len = name.size() < MAXLEN ? name.size() : MAXLEN;
        memcpy(buffer, name.data(), len);
        auto* buff = reinterpret_cast<uint32_t*>(buffer);

        write_u32(0x4160555E, buff[0] ^ 0xD7E76FF9u);
        write_u32(0x41605558, buff[1] ^ 0xBA5A7287u);
        write_u32(0x41605576, buff[2] ^ 0x2D725D76u);
        write_u32(0x41605570, buff[3] ^ 0x4066CCAEu);
    }

    static void set_about_logo(const std::string& name)
    {
        std::string trimmed = name.substr(0, 12);
        write_u32(0x4151B301, pack4_padded(trimmed, 0, ' ') ^ 0x4EE22AB1u);
        write_u32(0x4151B2FA, pack4_padded(trimmed, 4, ' ') ^ 0x2DB6684Bu);
        write_u32(0x4151B31B, pack4_padded(trimmed, 8, ' ') ^ 0xF8009786u);
    }

    static void set_watermark_logo(const std::string& name)
    {
        constexpr size_t MAXLEN = 16;
        char buffer[MAXLEN] = {};
        size_t len = name.size() < MAXLEN ? name.size() : MAXLEN;
        memcpy(buffer, name.data(), len);
        auto* buff = reinterpret_cast<uint32_t*>(buffer);

        write_u32(0x41516C36, 0x3BFABFB6u);
        write_u32(0x41516C3D, 0xF8009786u);

        const uint32_t ep1 = buff[0] ^ 0x4EE22AB1u;
        const uint32_t ep2 = buff[1] ^ 0x2DB6684Bu;
        const uint32_t ep3 = buff[2] ^ 0xF8009786u;
        const uint32_t ep4 = buff[3] ^ 0x3BFABFB6u;

        write_u32(0x41516808, ep1 - 0x4EE22AB1u);
        write_u32(0x4151681E, ep2);
        write_u32(0x41516BEB, ep2);
        write_u32(0x41516850, ep3);
        write_u32(0x41516C2A, ep3);
        write_u32(0x41516845, ep4);
        write_u32(0x41516C1E, ep4);
        write_u32(0x4151E6E2, ep1 - 0x3C4Eu);
        write_u32(0x4151E6F3, ep2);
        write_u32(0x4151E713, ep3);
        write_u32(0x4151E70B, ep4);
    }

    static void emit_arg_cave(uint8_t* cave, const char* str_ptr, uintptr_t target_fn, uint8_t arg_offset)
    {
        // mov dword ptr [esp + arg_offset], str_ptr ; jmp target_fn
        cave[0] = 0xC7;
        cave[1] = 0x44;
        cave[2] = 0x24;
        cave[3] = arg_offset;
        *reinterpret_cast<uint32_t*>(cave + 4) = reinterpret_cast<uint32_t>(str_ptr);
        cave[8] = 0xE9;
        *reinterpret_cast<int32_t*>(cave + 9) =
            static_cast<int32_t>(target_fn - (reinterpret_cast<uintptr_t>(cave) + 13));
    }

    static void patch_call(uintptr_t site, uintptr_t target)
    {
        uint8_t bytes[5];
        bytes[0] = 0xE8;
        *reinterpret_cast<int32_t*>(bytes + 1) = static_cast<int32_t>(target - (site + 5));
        write_bytes_protected(site, bytes, sizeof(bytes));
    }

    static bool ensure_patch_block()
    {
        if (g_patch_block)
            return true;
        g_patch_block = static_cast<uint8_t*>(
            VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        return g_patch_block != nullptr;
    }

    static void write_cstr_slot(size_t offset, size_t cap, const std::string& val)
    {
        char* dst = reinterpret_cast<char*>(g_patch_block + offset);
        size_t n = val.size() < cap - 1 ? val.size() : cap - 1;
        memcpy(dst, val.data(), n);
        dst[n] = '\0';
    }

    static void update_text_overrides(const BrandingSettings& s)
    {
        if (!ensure_patch_block())
            return;

        write_cstr_slot(0x1000, 256, s.about_branch);
        write_cstr_slot(0x1100, 256, s.about_updated);
        write_cstr_slot(0x1200, 256, s.about_valid_until);
        write_cstr_slot(0x1300, 256, s.profile_till_label);
        write_cstr_slot(0x1400, 256, s.profile_till_value);

        uint8_t* cave_branch = g_patch_block + 0x000;
        uint8_t* cave_updated = g_patch_block + 0x020;
        uint8_t* cave_valid = g_patch_block + 0x040;
        uint8_t* cave_till_lbl = g_patch_block + 0x060;
        uint8_t* cave_till_val = g_patch_block + 0x080;

        if (!g_text_caves_installed)
        {
            constexpr uintptr_t ABOUT_TEXT_FN = 0x41CA67C0;
            constexpr uintptr_t PROFILE_TILL_VALUE_FN = 0x41CBCDF0;

            emit_arg_cave(cave_branch, reinterpret_cast<const char*>(g_patch_block + 0x1000), ABOUT_TEXT_FN, 0x08);
            emit_arg_cave(cave_updated, reinterpret_cast<const char*>(g_patch_block + 0x1100), ABOUT_TEXT_FN, 0x08);
            emit_arg_cave(cave_valid, reinterpret_cast<const char*>(g_patch_block + 0x1200), ABOUT_TEXT_FN, 0x08);
            emit_arg_cave(cave_till_lbl, reinterpret_cast<const char*>(g_patch_block + 0x1300), ABOUT_TEXT_FN, 0x08);
            emit_arg_cave(cave_till_val, reinterpret_cast<const char*>(g_patch_block + 0x1400), PROFILE_TILL_VALUE_FN, 0x08);

            FlushInstructionCache(GetCurrentProcess(), g_patch_block, 0x100);
            g_text_caves_installed = true;
        }

        // Always re-apply the 5 call patches so editing live in the Customizer wins
        // even if a Lua script (e.g. menu changer.lua) overwrote the call sites after boot.
        patch_call(0x4151B6F2, reinterpret_cast<uintptr_t>(cave_branch));
        patch_call(0x4151B915, reinterpret_cast<uintptr_t>(cave_updated));
        patch_call(0x4151BAAC, reinterpret_cast<uintptr_t>(cave_valid));
        patch_call(0x41606E7C, reinterpret_cast<uintptr_t>(cave_till_lbl));
        patch_call(0x41606F3C, reinterpret_cast<uintptr_t>(cave_till_val));
    }

    static std::string json_escape(const std::string& s)
    {
        std::string out;
        out.reserve(s.size() + 8);
        for (char c : s)
        {
            switch (c)
            {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) >= 0x20)
                    out.push_back(c);
                break;
            }
        }
        return out;
    }

    static bool post_settings_to_server(const BrandingSettings& s)
    {
        std::string json = "{";
        json += "\"menu_title\":\"" + json_escape(s.menu_title) + "\",";
        json += "\"about_title\":\"" + json_escape(s.about_title) + "\",";
        json += "\"watermark_logo\":\"" + json_escape(s.watermark_logo) + "\",";
        json += "\"about_branch\":\"" + json_escape(s.about_branch) + "\",";
        json += "\"about_updated\":\"" + json_escape(s.about_updated) + "\",";
        json += "\"about_valid_until\":\"" + json_escape(s.about_valid_until) + "\",";
        json += "\"profile_till_label\":\"" + json_escape(s.profile_till_label) + "\",";
        json += "\"profile_till_value\":\"" + json_escape(s.profile_till_value) + "\",";
        json += "\"hide_chat\":";
        json += s.hide_chat ? "true" : "false";
        json += "}";

        HINTERNET hSession = WinHttpOpen(
            L"NLR/2.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0);
        if (!hSession)
            return false;

        HINTERNET hConn = WinHttpConnect(hSession, L"127.0.0.1", 30031, 0);
        if (!hConn)
        {
            WinHttpCloseHandle(hSession);
            return false;
        }

        HINTERNET hReq = WinHttpOpenRequest(
            hConn,
            L"POST",
            L"/api/settings",
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            0);
        if (!hReq)
        {
            WinHttpCloseHandle(hConn);
            WinHttpCloseHandle(hSession);
            return false;
        }

        WinHttpSetTimeouts(hReq, 500, 500, 800, 800);
        const wchar_t* headers = L"Content-Type: application/json\r\n";
        bool ok = WinHttpSendRequest(
                      hReq,
                      headers,
                      static_cast<DWORD>(-1L),
                      const_cast<char*>(json.data()),
                      static_cast<DWORD>(json.size()),
                      static_cast<DWORD>(json.size()),
                      0) &&
                  WinHttpReceiveResponse(hReq, nullptr);

        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);
        WinHttpCloseHandle(hSession);
        return ok;
    }

    static DWORD WINAPI save_worker_thread(LPVOID)
    {
        for (;;)
        {
            Sleep(100);
            if (!g_save_dirty.load(std::memory_order_acquire))
                continue;
            const uint64_t now = GetTickCount64();
            if (now < g_save_deadline_ms.load(std::memory_order_acquire))
                continue;

            BrandingSettings snapshot;
            AcquireSRWLockExclusive(&g_save_lock);
            snapshot = g_pending_save;
            g_save_dirty.store(false, std::memory_order_release);
            ReleaseSRWLockExclusive(&g_save_lock);

            post_settings_to_server(snapshot);
        }
        return 0;
    }

    static void schedule_async_save()
    {
        if (!g_save_thread_started.exchange(true, std::memory_order_acq_rel))
        {
            HANDLE h = CreateThread(nullptr, 0, save_worker_thread, nullptr, 0, nullptr);
            if (h)
                CloseHandle(h);
        }

        AcquireSRWLockExclusive(&g_save_lock);
        g_pending_save = g_settings;
        ReleaseSRWLockExclusive(&g_save_lock);

        g_save_deadline_ms.store(GetTickCount64() + 500, std::memory_order_release);
        g_save_dirty.store(true, std::memory_order_release);
    }

    static bool fetch_settings_from_server(BrandingSettings& out)
    {
        HINTERNET hSession = WinHttpOpen(
            L"NLR/2.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0);
        if (!hSession)
            return false;

        HINTERNET hConn = WinHttpConnect(hSession, L"127.0.0.1", 30031, 0);
        if (!hConn)
        {
            WinHttpCloseHandle(hSession);
            return false;
        }

        HINTERNET hReq = WinHttpOpenRequest(
            hConn,
            L"GET",
            L"/api/settings.kv",
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            0);
        if (!hReq)
        {
            WinHttpCloseHandle(hConn);
            WinHttpCloseHandle(hSession);
            return false;
        }

        WinHttpSetTimeouts(hReq, 500, 500, 800, 800);

        std::string body;
        bool ok = false;
        if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hReq, nullptr))
        {
            DWORD status = 0;
            DWORD statusSize = sizeof(status);
            if (WinHttpQueryHeaders(
                    hReq,
                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX,
                    &status,
                    &statusSize,
                    WINHTTP_NO_HEADER_INDEX) &&
                status == 200)
            {
                DWORD avail = 0;
                do
                {
                    avail = 0;
                    if (!WinHttpQueryDataAvailable(hReq, &avail) || avail == 0)
                        break;
                    size_t prev = body.size();
                    body.resize(prev + avail);
                    DWORD read = 0;
                    if (!WinHttpReadData(hReq, &body[prev], avail, &read))
                    {
                        body.resize(prev);
                        break;
                    }
                    if (read < avail)
                        body.resize(prev + read);
                } while (avail > 0);
                ok = !body.empty();
            }
        }

        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);
        WinHttpCloseHandle(hSession);

        if (!ok)
            return false;

        size_t pos = 0;
        while (pos < body.size())
        {
            size_t eol = body.find('\n', pos);
            if (eol == std::string::npos)
                eol = body.size();
            std::string line = body.substr(pos, eol - pos);
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            pos = eol + 1;

            size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;
            std::string key = line.substr(0, eq);
            std::string val = line.substr(eq + 1);

            if (key == "menu_title" && !val.empty()) out.menu_title = val;
            else if (key == "about_title" && !val.empty()) out.about_title = val;
            else if (key == "watermark_logo" && !val.empty()) out.watermark_logo = val;
            else if (key == "about_branch" && !val.empty()) out.about_branch = val;
            else if (key == "about_updated" && !val.empty()) out.about_updated = val;
            else if (key == "about_valid_until" && !val.empty()) out.about_valid_until = val;
            else if (key == "profile_till_label" && !val.empty()) out.profile_till_label = val;
            else if (key == "profile_till_value" && !val.empty()) out.profile_till_value = val;
            else if (key == "hide_chat") out.hide_chat = (val == "1" || val == "true");
        }

        return true;
    }

    static void apply_current_settings()
    {
        // Пустая строка = оставить как в оригинальном Neverlose.
        if (!g_settings.menu_title.empty())
            set_main_logo(g_settings.menu_title);
        if (!g_settings.about_title.empty())
            set_about_logo(g_settings.about_title);
        if (!g_settings.watermark_logo.empty())
            set_watermark_logo(g_settings.watermark_logo);

        update_text_overrides(g_settings);
    }

    // Hook NL's localization resolver (0x41B969A0) so the Chat window title hash (0x7C952065)
    // and sidebar tooltip hash (0xEC727A19) cleanly resolve to "Customizer".
    using LocalizeFn = std::string*(__thiscall*)(void* self, std::string* out, uint32_t hash, int a3, int a4);

    static std::string* __fastcall hk_localize(void* self, void* edx, std::string* out, uint32_t hash, int a3, int a4)
    {
        (void)edx;
        if (hash == 0x7C952065u || hash == 0xEC727A19u)
        {
            new (out) std::string("Customizer");
            return out;
        }
        return reinterpret_cast<LocalizeFn>(g_localize_tramp)(self, out, hash, a3, a4);
    }

    // Draws a clean horizontal row matching Neverlose's "About Neverlose" panel:
    // label on the left, compact input box aligned to the right edge.
    static bool draw_setting_row(
        const char* label,
        const char* id,
        const char* hint,
        char* buf,
        size_t buf_size,
        float input_x,
        float input_w)
    {
        const float y = nl_imgui::GetCursorPosY();
        nl_imgui::SetCursorPosY(y + 4.0f);
        nl_imgui::Text(label);

        nl_imgui::SameLine();
        nl_imgui::SetCursorPosX(input_x);
        nl_imgui::SetCursorPosY(y);
        nl_imgui::PushItemWidth(input_w);
        const bool changed = nl_imgui::InputText(id, hint, buf, buf_size);
        nl_imgui::PopItemWidth();

        nl_imgui::SetCursorPosY(y + 30.0f);
        return changed;
    }

    static void render_customizer_panel_body()
    {
        if (!g_editor.initialized)
            sync_editor_from_settings();

        const nl_imgui::Vec2 avail = nl_imgui::GetContentRegionAvail();
        const float panel_w = avail.x > 200.0f ? avail.x : 270.0f;
        const float input_w = panel_w * 0.56f;
        const float input_x = panel_w - input_w + 10.0f;

        bool changed = false;

        changed |= draw_setting_row("Menu Title", "##fl_menu", "KALOLOSE",
            g_editor.menu_title, sizeof(g_editor.menu_title), input_x, input_w);
        changed |= draw_setting_row("About Title", "##fl_about", "KALOLOSE",
            g_editor.about_title, sizeof(g_editor.about_title), input_x, input_w);
        changed |= draw_setting_row("Watermark", "##fl_wm", "kalolose",
            g_editor.watermark_logo, sizeof(g_editor.watermark_logo), input_x, input_w);

        nl_imgui::SetCursorPosY(nl_imgui::GetCursorPosY() + 4.0f);
        nl_imgui::Separator(1);
        nl_imgui::SetCursorPosY(nl_imgui::GetCursorPosY() + 8.0f);

        changed |= draw_setting_row("Branch", "##fl_branch", "v2.0.0",
            g_editor.about_branch, sizeof(g_editor.about_branch), input_x, input_w);
        changed |= draw_setting_row("Updated", "##fl_upd", "22.11.2026",
            g_editor.about_updated, sizeof(g_editor.about_updated), input_x, input_w);
        changed |= draw_setting_row("Valid Until", "##fl_valid", "Lifetime",
            g_editor.about_valid_until, sizeof(g_editor.about_valid_until), input_x, input_w);

        nl_imgui::SetCursorPosY(nl_imgui::GetCursorPosY() + 4.0f);
        nl_imgui::Separator(1);
        nl_imgui::SetCursorPosY(nl_imgui::GetCursorPosY() + 8.0f);

        changed |= draw_setting_row("Profile Label", "##fl_plbl", "Till",
            g_editor.profile_till_label, sizeof(g_editor.profile_till_label), input_x, input_w);
        changed |= draw_setting_row("Profile Value", "##fl_pval", "Lifetime",
            g_editor.profile_till_value, sizeof(g_editor.profile_till_value), input_x, input_w);

        if (changed)
        {
            sync_settings_from_editor();
            apply_current_settings();
            schedule_async_save();
        }

        nl_imgui::SetCursorPosY(nl_imgui::GetCursorPosY() + 8.0f);
        nl_imgui::Separator(1);
        nl_imgui::SetCursorPosY(nl_imgui::GetCursorPosY() + 8.0f);

        const float btn_w = (panel_w - 8.0f) * 0.5f;
        if (nl_imgui::Button("Reset Defaults", { btn_w, 24.0f }))
        {
            g_settings = BrandingSettings{};
            sync_editor_from_settings();
            apply_current_settings();
            schedule_async_save();
        }
        nl_imgui::SameLine();
        if (nl_imgui::Button("Reload", { btn_w, 24.0f }))
        {
            BrandingSettings fresh;
            if (fetch_settings_from_server(fresh))
            {
                g_settings = fresh;
                sync_editor_from_settings();
                apply_current_settings();
            }
        }
    }

    static void __fastcall hk_render_customizer_panel(void* self, void* edx)
    {
        (void)self;
        (void)edx;
        render_customizer_panel_body();
    }



    constexpr bool kInGameEditor = (FBL_IN_GAME_EDITOR != 0);

    static void install_paintbrush_customizer()
    {
        // Переименование живёт в коде (FBL_MENU_TITLE / FBL_ABOUT_TITLE / FBL_WATERMARK).
        // Панель в меню и подмена иконки чата не нужны -> не вешаем вообще.
        if constexpr (!kInGameEditor)
            return;

        if (g_panel_hooked || !ensure_patch_block())
            return;

        // 1. Replace the sidebar chat icon U+F086 (0x42176AFA) AND the window title-bar
        //    chat icon U+F086 (0x42072634) with FontAwesome paintbrush U+F1FC (EF 87 BC).
        const uint8_t fa_paintbrush[4] = { 0xEF, 0x87, 0xBC, 0x00 };
        write_bytes_protected(0x42176AFA, fa_paintbrush, sizeof(fa_paintbrush));
        write_bytes_protected(0x42072634, fa_paintbrush, sizeof(fa_paintbrush));

        // 2. Size the Customizer window tightly (width=320, height=346) so there is no
        //    dead empty space under the Reset / Reload buttons.
        const float win_w = 320.0f;
        const float win_h = 346.0f;
        write_bytes_protected(0x413E0519, &win_w, sizeof(win_w)); // 0x413E0516: C7 40 50 <float>
        write_bytes_protected(0x413E0520, &win_h, sizeof(win_h)); // 0x413E051D: C7 40 54 <float>
        const uint8_t no_resize = 0;
        write_bytes_protected(0x413E0527, &no_resize, 1);         // 0x413E0524: C6 40 58 00

        // 3. Hook NL's localization function (0x41B969A0) so both the title bar (0x7C952065)
        //    and sidebar tooltip (0xEC727A19) cleanly say "Customizer" instead of "Chat".
        HookFn(reinterpret_cast<PVOID>(0x41B969A0), hk_localize, 0, &g_localize_tramp);

        // 4. Replace the chat side-panel's render vfunc in its vtable at 0x42073C64
        //    (vtable[0], originally 0x415252C0).
        const uint32_t fn_addr = reinterpret_cast<uint32_t>(&hk_render_customizer_panel);
        write_u32(0x42073C64, fn_addr);

        g_panel_hooked = true;
    }
}

void fbl_apply_menu_title(const char* title)
{
    if (!title || !title[0])
        return;

    g_settings.menu_title = title;
    set_main_logo(g_settings.menu_title);
    update_text_overrides(g_settings);
    g_editor.menu_title[0] = 0;
}

void apply_branding_settings()
{
    // Редактор выключен -> серверные настройки не подтягиваем, иначе старое
    // имя из nl_cloud/settings.json перебило бы константы из femboylose_config.h.
    if constexpr (kInGameEditor)
    {
        BrandingSettings loaded;
        if (fetch_settings_from_server(loaded))
            g_settings = loaded;

        sync_editor_from_settings();
    }

    apply_current_settings();
    install_paintbrush_customizer();
}

// ---------------------------------------------------------------------------
//  Серверная часть кастомайзера (встроенный local_server).
//
//  Раньше эти данные отдавал Rust-сервер из nl_cloud/settings.json. Теперь
//  то же самое живёт в самой DLL: GET /api/settings.kv берёт kv отсюда,
//  POST /api/settings применяет JSON через fbl_branding_apply_json.
//
//  Важно: apply ничего не постит назад — иначе POST -> apply -> POST и так
//  по кругу.
// ---------------------------------------------------------------------------
namespace
{
    std::string kv_line(const char* key, const std::string& value)
    {
        std::string out(key);
        out += '=';

        for (char c : value)
            out.push_back((c == '\r' || c == '\n') ? ' ' : c);

        out += '\n';
        return out;
    }

    // Плоский JSON: значение по ключу (строка с раскодированием \" \\ \n \t,
    // либо true/false/число как текст).
    bool json_value(const std::string& json, const char* key, std::string& out)
    {
        out.clear();

        const std::string needle = std::string("\"") + key + "\"";
        size_t pos = json.find(needle);

        while (pos != std::string::npos)
        {
            size_t p = pos + needle.size();

            while (p < json.size() && (json[p] == ' ' || json[p] == '\t' ||
                                       json[p] == '\r' || json[p] == '\n'))
                ++p;

            if (p < json.size() && json[p] == ':')
            {
                ++p;

                while (p < json.size() && (json[p] == ' ' || json[p] == '\t' ||
                                           json[p] == '\r' || json[p] == '\n'))
                    ++p;

                if (p >= json.size())
                    return false;

                if (json[p] == '"')
                {
                    ++p;

                    while (p < json.size() && json[p] != '"')
                    {
                        char c = json[p];

                        if (c == '\\' && p + 1 < json.size())
                        {
                            ++p;
                            switch (json[p])
                            {
                            case 'n': out.push_back('\n'); break;
                            case 'r': out.push_back('\r'); break;
                            case 't': out.push_back('\t'); break;
                            case 'u':
                                // \uXXXX: символы вне ASCII в наших полях не встречаются
                                p += (p + 4 < json.size()) ? 4 : 0;
                                break;
                            default: out.push_back(json[p]); break;
                            }
                        }
                        else
                        {
                            out.push_back(c);
                        }

                        ++p;
                    }

                    return true;
                }

                const size_t start = p;
                while (p < json.size() && json[p] != ',' && json[p] != '}' &&
                       json[p] != ' ' && json[p] != '\r' && json[p] != '\n')
                    ++p;

                out = json.substr(start, p - start);
                return !out.empty();
            }

            pos = json.find(needle, pos + 1);
        }

        return false;
    }
}

std::string fbl_branding_kv()
{
    std::string kv;
    kv += kv_line("menu_title", g_settings.menu_title);
    kv += kv_line("about_title", g_settings.about_title);
    kv += kv_line("watermark_logo", g_settings.watermark_logo);
    kv += kv_line("about_branch", g_settings.about_branch);
    kv += kv_line("about_updated", g_settings.about_updated);
    kv += kv_line("about_valid_until", g_settings.about_valid_until);
    kv += kv_line("profile_till_label", g_settings.profile_till_label);
    kv += kv_line("profile_till_value", g_settings.profile_till_value);
    kv += kv_line("hide_chat", g_settings.hide_chat ? "1" : "0");
    return kv;
}

std::string fbl_branding_json()
{
    std::string json = "{";
    json += "\"menu_title\":\"" + json_escape(g_settings.menu_title) + "\",";
    json += "\"about_title\":\"" + json_escape(g_settings.about_title) + "\",";
    json += "\"watermark_logo\":\"" + json_escape(g_settings.watermark_logo) + "\",";
    json += "\"about_branch\":\"" + json_escape(g_settings.about_branch) + "\",";
    json += "\"about_updated\":\"" + json_escape(g_settings.about_updated) + "\",";
    json += "\"about_valid_until\":\"" + json_escape(g_settings.about_valid_until) + "\",";
    json += "\"profile_till_label\":\"" + json_escape(g_settings.profile_till_label) + "\",";
    json += "\"profile_till_value\":\"" + json_escape(g_settings.profile_till_value) + "\",";
    json += "\"hide_chat\":";
    json += g_settings.hide_chat ? "true" : "false";
    json += "}";
    return json;
}

bool fbl_branding_apply_json(const std::string& json)
{
    if (json.empty())
        return false;

    std::string value;
    bool changed = false;

    const auto set_text = [&](const char* key, std::string& dst)
    {
        if (json_value(json, key, value) && !value.empty() && value != dst)
        {
            dst = value;
            changed = true;
        }
    };

    set_text("menu_title", g_settings.menu_title);
    set_text("about_title", g_settings.about_title);
    set_text("watermark_logo", g_settings.watermark_logo);
    set_text("about_branch", g_settings.about_branch);
    set_text("about_updated", g_settings.about_updated);
    set_text("about_valid_until", g_settings.about_valid_until);
    set_text("profile_till_label", g_settings.profile_till_label);
    set_text("profile_till_value", g_settings.profile_till_value);

    if (json_value(json, "hide_chat", value))
    {
        const bool enabled = (value == "true" || value == "1");
        if (enabled != g_settings.hide_chat)
        {
            g_settings.hide_chat = enabled;
            changed = true;
        }
    }

    if (changed)
    {
        sync_editor_from_settings();
        apply_current_settings();
        fbl::logf("[brand] settings applied from server (%u bytes)\n",
                  static_cast<unsigned>(json.size()));
    }

    return true;
}
