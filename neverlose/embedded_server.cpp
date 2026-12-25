#include "embedded_server.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

extern "C"
{
    std::int32_t nl_server_start_loopback(const char* cloud_dir);
    std::uint32_t nl_server_last_error(char* buffer, std::uint32_t capacity);
    void nl_server_stop();
}

namespace embedded_server
{
    namespace
    {
        std::atomic<bool> g_start_attempted{ false };
        std::atomic<bool> g_server_started{ false };
        std::atomic<bool> g_stop_sent{ false };

        void set_win32_error(std::string& message, const char* operation)
        {
            char buffer[160]{};
            std::snprintf(buffer, sizeof(buffer), "%s (Win32 error %lu).",
                operation, static_cast<unsigned long>(GetLastError()));
            message = buffer;
        }

        bool pin_module(HMODULE module, std::string& error)
        {
            if (!module)
            {
                error = "The DLL module handle is null.";
                return false;
            }

            HMODULE pinned_module = nullptr;
            const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                | GET_MODULE_HANDLE_EX_FLAG_PIN;
            if (!GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(&pin_module), &pinned_module))
            {
                set_win32_error(error, "Could not pin the DLL for the process lifetime");
                return false;
            }
            return true;
        }

        std::wstring read_registry_string(HKEY root, const wchar_t* subkey, const wchar_t* value)
        {
            HKEY key = nullptr;
            if (RegOpenKeyExW(root, subkey, 0, KEY_READ | KEY_WOW64_32KEY, &key) != ERROR_SUCCESS)
                return {};

            std::wstring buffer(MAX_PATH * 2, L'\0');
            DWORD type = 0;
            DWORD size = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
            const LONG status = RegQueryValueExW(key, value, nullptr, &type,
                reinterpret_cast<LPBYTE>(buffer.data()), &size);
            RegCloseKey(key);
            if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
                return {};

            buffer.resize(size / sizeof(wchar_t));
            while (!buffer.empty() && buffer.back() == L'\0')
                buffer.pop_back();
            return buffer;
        }

        bool is_regular_file(const std::wstring& path)
        {
            const DWORD attributes = GetFileAttributesW(path.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES
                && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        }

        void push_unique(std::vector<std::wstring>& list, const std::wstring& value)
        {
            if (value.empty())
                return;
            for (const auto& existing : list)
            {
                if (_wcsicmp(existing.c_str(), value.c_str()) == 0)
                    return;
            }
            list.push_back(value);
        }

        // Collects every "path" value from <steam>\steamapps\libraryfolders.vdf.
        void append_library_folders(const std::wstring& steam_root, std::vector<std::wstring>& out)
        {
            const std::wstring vdf = steam_root + L"\\steamapps\\libraryfolders.vdf";
            HANDLE file = CreateFileW(vdf.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
                return;

            std::string text;
            char buffer[8192];
            DWORD read = 0;
            while (ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read != 0)
                text.append(buffer, read);
            CloseHandle(file);

            const std::string key = "\"path\"";
            size_t position = 0;
            while ((position = text.find(key, position)) != std::string::npos)
            {
                position += key.size();
                const size_t open = text.find('"', position);
                if (open == std::string::npos)
                    break;
                const size_t close = text.find('"', open + 1);
                if (close == std::string::npos)
                    break;

                std::string raw = text.substr(open + 1, close - open - 1);
                std::string unescaped;
                unescaped.reserve(raw.size());
                for (size_t i = 0; i < raw.size(); ++i)
                {
                    if (raw[i] == '\\' && i + 1 < raw.size())
                        unescaped.push_back(raw[++i]);
                    else
                        unescaped.push_back(raw[i]);
                }

                const int wide_length = MultiByteToWideChar(CP_UTF8, 0, unescaped.data(),
                    static_cast<int>(unescaped.size()), nullptr, 0);
                if (wide_length > 0)
                {
                    std::wstring wide(static_cast<size_t>(wide_length), L'\0');
                    MultiByteToWideChar(CP_UTF8, 0, unescaped.data(),
                        static_cast<int>(unescaped.size()), wide.data(), wide_length);
                    push_unique(out, wide);
                }
                position = close + 1;
            }
        }

        bool utf8_from_wide(const std::wstring& wide, std::string& out, std::string& error,
            const char* what)
        {
            const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(),
                static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
            if (length <= 0)
            {
                set_win32_error(error, what);
                return false;
            }
            out.resize(static_cast<size_t>(length));
            if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(),
                    static_cast<int>(wide.size()), out.data(), length, nullptr, nullptr) != length)
            {
                set_win32_error(error, what);
                out.clear();
                return false;
            }
            return true;
        }

        // <steam library>\steamapps\common\Counter-Strike Global Offensive\csgo.exe
        bool find_csgo_dir(std::wstring& game_dir, std::string& source)
        {
            wchar_t environment[MAX_PATH * 2]{};
            if (GetEnvironmentVariableW(L"NL_GAME_DIR", environment,
                    static_cast<DWORD>(std::size(environment))) > 0)
            {
                std::wstring candidate(environment);
                while (!candidate.empty() && (candidate.back() == L'\\' || candidate.back() == L'/'))
                    candidate.pop_back();
                if (is_regular_file(candidate + L"\\csgo.exe"))
                {
                    game_dir = candidate;
                    source = "NL_GAME_DIR";
                    return true;
                }
            }

            std::vector<std::wstring> roots;
            push_unique(roots, read_registry_string(HKEY_CURRENT_USER,
                L"Software\\Valve\\Steam", L"SteamPath"));
            push_unique(roots, read_registry_string(HKEY_LOCAL_MACHINE,
                L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath"));
            push_unique(roots, read_registry_string(HKEY_LOCAL_MACHINE,
                L"SOFTWARE\\Valve\\Steam", L"InstallPath"));
            push_unique(roots, L"C:\\Program Files (x86)\\Steam");

            const std::vector<std::wstring> steam_roots = roots;
            for (const auto& root : steam_roots)
                append_library_folders(root, roots);

            for (const auto& library : roots)
            {
                const std::wstring candidate =
                    library + L"\\steamapps\\common\\Counter-Strike Global Offensive";
                if (is_regular_file(candidate + L"\\csgo.exe"))
                {
                    game_dir = candidate;
                    std::string library_utf8;
                    std::string ignored;
                    if (utf8_from_wide(library, library_utf8, ignored, "library path"))
                        source = "steam library " + library_utf8;
                    return true;
                }
            }
            return false;
        }

        // Storage root: %TEMP%\nl, so state.json/settings.json/server.log never
        // land in the game folder. NL_CLOUD_PATH (the loader passes it) wins,
        // then the temp folder, then the DLL folder so a portable install still
        // starts instead of failing outright.
        bool make_cloud_path(HMODULE module, std::string& cloud_path, std::string& error)
        {
            wchar_t environment[MAX_PATH * 2]{};
            if (GetEnvironmentVariableW(L"NL_CLOUD_PATH", environment,
                    static_cast<DWORD>(std::size(environment))) > 0)
            {
                return utf8_from_wide(environment, cloud_path, error,
                    "Could not encode NL_CLOUD_PATH as UTF-8");
            }

            {
                std::wstring temp_path(MAX_PATH * 2, L'\0');
                const DWORD length = GetTempPathW(static_cast<DWORD>(temp_path.size()),
                    temp_path.data());
                if (length > 0 && length < temp_path.size())
                {
                    temp_path.resize(length);
                    if (!temp_path.empty() && temp_path.back() != L'\\') temp_path += L'\\';
                    temp_path += L"nl";

                    std::wstring game_dir;
                    std::string source;
                    if (find_csgo_dir(game_dir, source))
                    {
                        OutputDebugStringA("[Server] game folder found via ");
                        OutputDebugStringA(source.c_str());
                        OutputDebugStringA("; storage stays in temp\n");
                    }
                    OutputDebugStringA("[Server] cloud storage: %TEMP%\\nl\n");
                    return utf8_from_wide(temp_path, cloud_path, error,
                        "Could not encode the temp folder as UTF-8");
                }
            }

            if (!module)
            {
                error = "The DLL module handle is null.";
                return false;
            }

            // Windows extended paths can be up to 32,767 UTF-16 code units.
            std::wstring module_path(32768, L'\0');
            const DWORD length = GetModuleFileNameW(module, module_path.data(),
                static_cast<DWORD>(module_path.size()));
            if (length == 0 || length >= module_path.size())
            {
                set_win32_error(error, "Could not resolve the DLL directory");
                return false;
            }
            module_path.resize(length);

            const size_t separator = module_path.find_last_of(L"\\/");
            if (separator == std::wstring::npos)
            {
                error = "The loaded DLL path does not contain a directory.";
                return false;
            }

            module_path.resize(separator + 1);
            module_path += L"nl";
            OutputDebugStringA("[Server] no temp folder; falling back to <dll>\\nl\n");
            return utf8_from_wide(module_path, cloud_path, error,
                "Could not encode the cloud path as UTF-8");
        }

        void append_rust_error(std::string& error, std::int32_t result)
        {
            char buffer[768]{};
            const std::uint32_t written = nl_server_last_error(buffer,
                static_cast<std::uint32_t>(sizeof(buffer)));
            if (written != 0 && buffer[0] != '\0')
            {
                error.assign(buffer);
                return;
            }

            char fallback[160]{};
            std::snprintf(fallback, sizeof(fallback),
                "The embedded Rust server could not start (error %ld).",
                static_cast<long>(result));
            error = fallback;
        }
    }

    bool Start(HMODULE module, std::string& error)
    {
        error.clear();
        if (g_start_attempted.exchange(true, std::memory_order_acq_rel))
        {
            error = "The embedded server has already been started in this process.";
            return false;
        }

        if (!pin_module(module, error))
            return false;

        std::string cloud_path;
        if (!make_cloud_path(module, cloud_path, error))
            return false;

        const std::int32_t result = nl_server_start_loopback(cloud_path.c_str());
        if (result != 0)
        {
            append_rust_error(error, result);
            // A timeout can happen while Rust is still preparing storage. Ask
            // it to stop; the module is pinned, so a late shutdown is safe.
            nl_server_stop();
            g_stop_sent.store(true, std::memory_order_release);
            return false;
        }

        g_server_started.store(true, std::memory_order_release);
        return true;
    }

    void Stop() noexcept
    {
        if (g_server_started.exchange(false, std::memory_order_acq_rel)
            && !g_stop_sent.exchange(true, std::memory_order_acq_rel))
        {
            nl_server_stop();
        }
    }
}
