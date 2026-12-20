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
#include "nl_imgui.h"
#include "nl_ui.h"
#include "profile_avatar.h"
#include "watermark_editor.h"

namespace
{
    struct BrandingSettings
    {
        std::string brand_title       = "FEMBOYLOSE"; // Linked: Main Menu + About Panel title
        std::string watermark_logo    = "femboylose";
        std::string username          = "astolfo";    // Synced to nl_cloud/state.json + live UI
        std::string about_branch      = "v2.0.0";
        std::string about_updated     = "08.12.2026";
        std::string valid_until       = "Lifetime";   // Linked: About "Valid Until" + Profile value
        std::string profile_label     = "Valid until";
        bool watermark_visible        = true;         // Server-side setting round-trip only
        bool hide_chat                = true;         // Preserve the server preference when editing branding
        bool watermark_branding_visible = true;
        int watermark_branding_position = 0;
    };

    // Contextual editors. Titles/watermark/username are
    // capped at 15 chars because that is the inline capacity of NL's UI strings.
    struct EditorBuffers
    {
        char brand_title[16]{};
        char watermark_logo[16]{};
        char username[16]{};
        char valid_until[48]{};
        bool initialized = false;
    };

    static BrandingSettings g_settings;
    static EditorBuffers g_editor;
    static uint8_t* g_patch_block = nullptr;
    static bool g_text_caves_installed = false;
    static bool g_hooks_installed = false;

    static void sync_editor_from_settings()
    {
        auto copy_str = [](char* dst, size_t cap, const std::string& src) {
            size_t n = src.size() < cap - 1 ? src.size() : cap - 1;
            memcpy(dst, src.data(), n);
            dst[n] = '\0';
        };
        copy_str(g_editor.brand_title, sizeof(g_editor.brand_title), g_settings.brand_title);
        copy_str(g_editor.watermark_logo, sizeof(g_editor.watermark_logo), g_settings.watermark_logo);
        copy_str(g_editor.username, sizeof(g_editor.username), g_settings.username);
        copy_str(g_editor.valid_until, sizeof(g_editor.valid_until), g_settings.valid_until);
        g_editor.initialized = true;
    }

    static void sync_settings_from_editor()
    {
        auto take = [](const char* buf, const char* fallback) -> std::string {
            return (buf && buf[0] != '\0') ? std::string(buf) : std::string(fallback);
        };
        g_settings.brand_title    = take(g_editor.brand_title, "FEMBOYLOSE");
        g_settings.watermark_logo = take(g_editor.watermark_logo, "femboylose");
        g_settings.username       = take(g_editor.username, "astolfo");
        g_settings.valid_until    = take(g_editor.valid_until, "Lifetime");
    }

    enum class SettingsSyncStatus
    {
        Idle, Pending, Saving, Saved, SaveFailed, Reloading, Reloaded, ReloadFailed
    };

    // A single worker serializes saves and reloads. Only the render thread owns
    // g_settings/g_editor and applies patches; worker results cross this lock.
    static SRWLOCK g_save_lock = SRWLOCK_INIT;
    static BrandingSettings g_pending_save;
    static BrandingSettings g_reload_result;
    static bool g_save_dirty = false;
    static uint64_t g_save_deadline_ms = 0;
    static uint64_t g_edit_revision = 0;
    static uint64_t g_reload_revision = 0;
    static bool g_reload_requested = false;
    static bool g_reload_inflight = false;
    static bool g_reload_ready = false;
    static std::atomic<bool> g_save_thread_started{ false };
    static std::atomic<SettingsSyncStatus> g_sync_status{ SettingsSyncStatus::Idle };

    static bool fetch_settings_from_server(BrandingSettings& out);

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

    static uint32_t pack4_zero(const std::string& text, size_t offset)
    {
        uint8_t b[4] = { 0, 0, 0, 0 };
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

    // Updates BOTH Main Menu title AND About Panel title (auto-centered via CalcTextSize!).
    static void set_linked_brand_title(const std::string& name)
    {
        // 1. Main Menu title (max 15 chars + NUL)
        std::string main_name = name.substr(0, 15);
        write_u32(0x4160555E, pack4_zero(main_name, 0)  ^ 0xD7E76FF9u);
        write_u32(0x41605558, pack4_zero(main_name, 4)  ^ 0xBA5A7287u);
        write_u32(0x41605576, pack4_zero(main_name, 8)  ^ 0x2D725D76u);
        write_u32(0x41605570, pack4_zero(main_name, 12) ^ 0x4066CCAEu);

        // 2. About Panel title — update BOTH the CalcTextSize block (0x4151B226/21F/240/239)
        //    AND the Draw block (0x4151B301/2FA/31B/314), NUL-padded so CalcTextSize
        //    measures the exact string width and centers it automatically!
        std::string about_name = name.substr(0, 15);
        const uint32_t d0 = pack4_zero(about_name, 0)  ^ 0x4EE22AB1u;
        const uint32_t d1 = pack4_zero(about_name, 4)  ^ 0x2DB6684Bu;
        const uint32_t d2 = pack4_zero(about_name, 8)  ^ 0xF8009786u;
        const uint32_t d3 = pack4_zero(about_name, 12) ^ 0x3BFABFB6u;

        write_u32(0x4151B226, d0);
        write_u32(0x4151B21F, d1);
        write_u32(0x4151B240, d2);
        write_u32(0x4151B239, d3);

        write_u32(0x4151B301, d0);
        write_u32(0x4151B2FA, d1);
        write_u32(0x4151B31B, d2);
        write_u32(0x4151B314, d3);
    }

    // Updates NL's live username std::string at [0x4250064C] + 0x64 so About, Profile,
    // Watermark, and Config Author all reflect username edits immediately.
    // Returns true once the write actually landed (user manager must exist first).
    static bool apply_live_username(const std::string& uname)
    {
        if (uname.empty())
            return false;
        __try
        {
            const uintptr_t user_mgr = *reinterpret_cast<const uintptr_t*>(0x4250064C);
            if (!user_mgr)
                return false;

            auto* s = reinterpret_cast<uint8_t*>(user_mgr + 0x64);
            const uint32_t cap = *reinterpret_cast<const uint32_t*>(s + 0x14);

            // Sanity-check: this must look like a real MSVC std::string. SSO capacity
            // is exactly 15; heap strings have cap >= 16. Anything else means the
            // object layout isn't what we expect — bail rather than corrupt memory.
            if (cap < 15 || cap > 0x1000)
                return false;

            // MSVC capacity excludes the terminator: inline capacity 15 has
            // sixteen storage bytes, with _Mysize beginning at offset 0x10.
            const uint32_t max_len = cap;
            const size_t n = uname.size() < max_len ? uname.size() : static_cast<size_t>(max_len);
            char* dst = (cap > 15) ? *reinterpret_cast<char**>(s) : reinterpret_cast<char*>(s);
            if (!dst || n == 0)
                return false;

            // Skip the rewrite when the string already matches — avoids tearing the
            // watermark render on every unrelated customizer keystroke.
            const uint32_t cur_len = *reinterpret_cast<const uint32_t*>(s + 0x10);
            if (cur_len == n && memcmp(dst, uname.data(), n) == 0)
                return true;

            // Wipe the tail first so no stale bytes from a longer previous value
            // survive past the new terminator.
            memset(dst, 0, static_cast<size_t>(max_len) + 1);
            memcpy(dst, uname.data(), n);
            *reinterpret_cast<uint32_t*>(s + 0x10) = static_cast<uint32_t>(n);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    static void emit_arg_cave(uint8_t* cave, const char* str_ptr, uintptr_t target_fn, uint8_t arg_offset)
    {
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

    static void patch_jmp(uintptr_t site, uintptr_t target)
    {
        uint8_t bytes[5];
        bytes[0] = 0xE9;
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
        write_cstr_slot(0x1200, 256, s.valid_until);
        write_cstr_slot(0x1400, 256, s.username);

        uint8_t* cave_branch    = g_patch_block + 0x000;
        uint8_t* cave_updated   = g_patch_block + 0x020;
        uint8_t* cave_about_usr = g_patch_block + 0x0A0;

        if (!g_text_caves_installed)
        {
            constexpr uintptr_t ABOUT_TEXT_FN = 0x41CA67C0;

            emit_arg_cave(cave_branch,    reinterpret_cast<const char*>(g_patch_block + 0x1000), ABOUT_TEXT_FN, 0x08);
            emit_arg_cave(cave_updated,   reinterpret_cast<const char*>(g_patch_block + 0x1100), ABOUT_TEXT_FN, 0x08);
            emit_arg_cave(cave_about_usr, reinterpret_cast<const char*>(g_patch_block + 0x1400), ABOUT_TEXT_FN, 0x08);

            FlushInstructionCache(GetCurrentProcess(), g_patch_block, 0x100);
            g_text_caves_installed = true;
        }

        patch_call(0x4151B6F2, reinterpret_cast<uintptr_t>(cave_branch));
        patch_call(0x4151B915, reinterpret_cast<uintptr_t>(cave_updated));
        patch_call(0x4151B53B, reinterpret_cast<uintptr_t>(cave_about_usr));
        // The footer username call belongs to the contextual inline editor.
        // Never replace that hook during initialization or subsequent saves.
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

    static bool post_raw_to_server(const wchar_t* route, const wchar_t* content_type, const void* data, size_t len)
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
            L"POST",
            route,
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

        WinHttpSetTimeouts(hReq, 800, 800, 1500, 1500);
        bool ok = WinHttpSendRequest(
                      hReq,
                      content_type,
                      static_cast<DWORD>(-1L),
                      const_cast<void*>(data),
                      static_cast<DWORD>(len),
                      static_cast<DWORD>(len),
                      0) &&
                  WinHttpReceiveResponse(hReq, nullptr);

        if (ok)
        {
            DWORD status = 0;
            DWORD status_size = sizeof(status);
            ok = WinHttpQueryHeaders(hReq,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                WINHTTP_NO_HEADER_INDEX) && status >= 200 && status < 300;
        }

        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);
        WinHttpCloseHandle(hSession);
        return ok;
    }

    static bool post_settings_to_server(const BrandingSettings& s)
    {
        std::string json = "{";
        json += "\"menu_title\":\"" + json_escape(s.brand_title) + "\",";
        json += "\"about_title\":\"" + json_escape(s.brand_title) + "\",";
        json += "\"watermark_logo\":\"" + json_escape(s.watermark_logo) + "\",";
        json += "\"about_branch\":\"" + json_escape(s.about_branch) + "\",";
        json += "\"about_updated\":\"" + json_escape(s.about_updated) + "\",";
        json += "\"about_valid_until\":\"" + json_escape(s.valid_until) + "\",";
        json += "\"profile_till_label\":\"" + json_escape(s.profile_label) + "\",";
        json += "\"profile_till_value\":\"" + json_escape(s.valid_until) + "\",";
        json += "\"username\":\"" + json_escape(s.username) + "\",";
        json += "\"watermark_visible\":";
        json += s.watermark_visible ? "true," : "false,";
        json += "\"watermark_branding_visible\":";
        json += s.watermark_branding_visible ? "true," : "false,";
        json += "\"watermark_branding_position\":" + std::to_string(s.watermark_branding_position) + ",";
        json += "\"hide_chat\":";
        json += s.hide_chat ? "true" : "false";
        json += "}";

        return post_raw_to_server(
            L"/api/settings",
            L"Content-Type: application/json\r\n",
            json.data(),
            json.size());
    }

    static DWORD WINAPI save_worker_thread(LPVOID)
    {
        for (;;)
        {
            Sleep(100);
            BrandingSettings snapshot;
            uint64_t revision = 0;
            bool save = false;
            bool reload = false;
            AcquireSRWLockExclusive(&g_save_lock);
            if (g_save_dirty && (g_reload_requested || GetTickCount64() >= g_save_deadline_ms))
            {
                snapshot = g_pending_save;
                revision = g_edit_revision;
                g_save_dirty = false;
                save = true;
                g_sync_status.store(SettingsSyncStatus::Saving, std::memory_order_release);
            }
            else if (g_reload_requested && !g_save_dirty)
            {
                revision = g_edit_revision;
                g_reload_requested = false;
                g_reload_inflight = true;
                reload = true;
                g_sync_status.store(SettingsSyncStatus::Reloading, std::memory_order_release);
            }
            ReleaseSRWLockExclusive(&g_save_lock);

            if (save)
            {
                const bool ok = post_settings_to_server(snapshot);
                AcquireSRWLockExclusive(&g_save_lock);
                if (!ok && revision == g_edit_revision)
                {
                    // Keep the unsaved snapshot. A new edit or Reload retries;
                    // a failed flush must never be followed by a stale reload.
                    g_save_dirty = true;
                    g_save_deadline_ms = ~uint64_t{ 0 };
                    g_sync_status.store(g_reload_requested ? SettingsSyncStatus::ReloadFailed
                        : SettingsSyncStatus::SaveFailed, std::memory_order_release);
                    g_reload_requested = false;
                }
                else if (g_save_dirty)
                    g_sync_status.store(SettingsSyncStatus::Pending, std::memory_order_release);
                else
                    g_sync_status.store(g_reload_requested ? SettingsSyncStatus::Reloading
                        : SettingsSyncStatus::Saved, std::memory_order_release);
                ReleaseSRWLockExclusive(&g_save_lock);
            }
            else if (reload)
            {
                const bool ok = fetch_settings_from_server(snapshot);
                AcquireSRWLockExclusive(&g_save_lock);
                g_reload_inflight = false;
                if (revision != g_edit_revision || g_save_dirty)
                {
                    // Typing during a request wins over its older response.
                    g_sync_status.store(SettingsSyncStatus::Pending, std::memory_order_release);
                }
                else if (ok)
                {
                    g_reload_result = snapshot;
                    g_reload_revision = revision;
                    g_reload_ready = true;
                }
                else
                    g_sync_status.store(SettingsSyncStatus::ReloadFailed, std::memory_order_release);
                ReleaseSRWLockExclusive(&g_save_lock);
            }
        }
        return 0;
    }

    static bool ensure_settings_worker()
    {
        if (!g_save_thread_started.exchange(true, std::memory_order_acq_rel))
        {
            HANDLE h = CreateThread(nullptr, 0, save_worker_thread, nullptr, 0, nullptr);
            if (!h)
            {
                g_save_thread_started.store(false, std::memory_order_release);
                return false;
            }
            CloseHandle(h);
        }
        return true;
    }

    static void schedule_async_save()
    {
        AcquireSRWLockExclusive(&g_save_lock);
        g_pending_save = g_settings;
        ++g_edit_revision;
        g_reload_ready = false;
        g_save_deadline_ms = GetTickCount64() + 500;
        g_save_dirty = true;
        g_sync_status.store(SettingsSyncStatus::Pending, std::memory_order_release);
        ReleaseSRWLockExclusive(&g_save_lock);

        if (!ensure_settings_worker())
            g_sync_status.store(SettingsSyncStatus::SaveFailed, std::memory_order_release);
    }

    static SettingsSyncStatus get_settings_sync_status()
    {
        return g_sync_status.load(std::memory_order_acquire);
    }

    static bool request_settings_reload()
    {
        if (!ensure_settings_worker())
        {
            g_sync_status.store(SettingsSyncStatus::ReloadFailed, std::memory_order_release);
            return false;
        }
        AcquireSRWLockExclusive(&g_save_lock);
        const bool accepted = !g_reload_requested && !g_reload_inflight && !g_reload_ready;
        if (accepted)
        {
            g_reload_requested = true;
            // The worker flushes any pending edit before reading settings.
            g_save_deadline_ms = 0;
            g_sync_status.store(SettingsSyncStatus::Reloading, std::memory_order_release);
        }
        ReleaseSRWLockExclusive(&g_save_lock);
        return accepted;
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
                bool complete = false;
                for (;;)
                {
                    DWORD avail = 0;
                    if (!WinHttpQueryDataAvailable(hReq, &avail))
                        break;
                    if (avail == 0)
                    {
                        complete = true;
                        break;
                    }
                    if (avail > 65536 || body.size() + avail > 65536)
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
                }
                ok = complete && !body.empty();
            }
        }

        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);
        WinHttpCloseHandle(hSession);

        if (!ok)
            return false;

        bool saw_menu_title = false;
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

            if (key == "menu_title" && !val.empty())
            {
                out.brand_title = val;
                saw_menu_title = true;
            }
            else if (key == "watermark_logo" && !val.empty()) out.watermark_logo = val;
            else if (key == "username" && !val.empty()) out.username = val;
            else if (key == "about_branch" && !val.empty()) out.about_branch = val;
            else if (key == "about_updated" && !val.empty()) out.about_updated = val;
            else if (key == "about_valid_until" && !val.empty()) out.valid_until = val;
            else if (key == "profile_till_label" && !val.empty()) out.profile_label = val;
            else if (key == "watermark_visible" && !val.empty()) out.watermark_visible = (val != "0");
            else if (key == "watermark_branding_visible" && !val.empty()) out.watermark_branding_visible = (val != "0");
            else if (key == "watermark_branding_position" && val.size() == 1 && val[0] >= '0' && val[0] <= '6')
                out.watermark_branding_position = val[0] - '0';
            else if (key == "hide_chat" && !val.empty()) out.hide_chat = (val != "0");
        }

        // A successful HTTP response containing an error page is not settings.
        return saw_menu_title;
    }

    // Username writes must wait until NL's user-manager object actually exists;
    // at injection time it usually doesn't yet, so we retry lazily from the
    // contextual profile/footer callbacks while the menu is open.
    static bool g_username_applied = false;

    static void apply_current_settings()
    {
        set_linked_brand_title(g_settings.brand_title);
        g_username_applied = apply_live_username(g_settings.username);
        update_text_overrides(g_settings);
        watermark_editor::SyncFromSettings();
    }

    static void consume_settings_reload()
    {
        BrandingSettings fresh;
        bool ready = false;
        AcquireSRWLockExclusive(&g_save_lock);
        if (g_reload_ready)
        {
            ready = g_reload_revision == g_edit_revision && !g_save_dirty;
            if (ready)
                fresh = g_reload_result;
            g_reload_ready = false;
        }
        ReleaseSRWLockExclusive(&g_save_lock);
        if (ready)
        {
            g_settings = fresh;
            sync_editor_from_settings();
            apply_current_settings();
            g_sync_status.store(SettingsSyncStatus::Reloaded, std::memory_order_release);
        }
    }

    #include "branding_ui.inl"

}

void apply_branding_settings()
{
    BrandingSettings loaded;
    if (fetch_settings_from_server(loaded))
        g_settings = loaded;

    sync_editor_from_settings();
    apply_current_settings();
    install_integrated_ui_hooks();
}

void branding_set_menu_state(const bool* state)
{
    g_menu_open_state.store(state, std::memory_order_release);
    if (state && !*state)
        finish_inline_edits();
}
