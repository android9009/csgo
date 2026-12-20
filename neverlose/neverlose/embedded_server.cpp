#include "embedded_server.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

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

        bool make_cloud_path(HMODULE module, std::string& cloud_path, std::string& error)
        {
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
            module_path += L"nl_cloud";

            const int utf8_length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                module_path.data(), static_cast<int>(module_path.size()), nullptr, 0,
                nullptr, nullptr);
            if (utf8_length <= 0)
            {
                set_win32_error(error, "Could not encode the DLL directory as UTF-8");
                return false;
            }

            cloud_path.resize(static_cast<size_t>(utf8_length));
            if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                    module_path.data(), static_cast<int>(module_path.size()),
                    cloud_path.data(), utf8_length, nullptr, nullptr) != utf8_length)
            {
                set_win32_error(error, "Could not encode the cloud path as UTF-8");
                cloud_path.clear();
                return false;
            }
            return true;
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
