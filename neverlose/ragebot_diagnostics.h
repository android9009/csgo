#ifndef FEMBOYLOSE_RAGEBOT_DIAGNOSTICS_H
#define FEMBOYLOSE_RAGEBOT_DIAGNOSTICS_H

#include <Windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>

// Startup/registration only. Never called from a target scan or draw callback.
namespace ragebot_diagnostics
{
    inline SRWLOCK log_lock = SRWLOCK_INIT;

    inline void Log(const char* format, ...)
    {
        const DWORD saved_error = GetLastError();
        char message[1024]{};
        va_list arguments;
        va_start(arguments, format);
        vsnprintf_s(message, sizeof(message), _TRUNCATE, format, arguments);
        va_end(arguments);

        char line[1152]{};
        _snprintf_s(line, sizeof(line), _TRUNCATE, "[Ragebot pid=%lu tid=%lu] %s\r\n",
            GetCurrentProcessId(), GetCurrentThreadId(), message);
        OutputDebugStringA(line);

        wchar_t path[MAX_PATH]{};
        HMODULE module = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&Log), &module))
        {
            const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
            if (length && length < MAX_PATH)
            {
                if (auto* slash = std::wcsrchr(path, L'\\')) slash[1] = L'\0';
                else path[0] = L'\0';
            }
            else path[0] = L'\0';
        }
        if ((!path[0] && !GetTempPathW(MAX_PATH, path)) || wcscat_s(path, L"ragebot-status.log"))
        {
            SetLastError(saved_error);
            return;
        }

        AcquireSRWLockExclusive(&log_lock);
        HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            WriteFile(file, line, static_cast<DWORD>(std::strlen(line)), &written, nullptr);
            CloseHandle(file);
        }
        ReleaseSRWLockExclusive(&log_lock);
        SetLastError(saved_error);
    }
}

#endif
