#pragma once
#include <Windows.h>
#include <cstdio>
#include <cwchar>

// Bounded, best-effort diagnostic file next to the DLL; never blocks startup.
inline void startup_log(HMODULE module, const char* stage)
{
    wchar_t path[32768]{};
    const DWORD length = GetModuleFileNameW(module, path, static_cast<DWORD>(sizeof(path) / sizeof(path[0])));
    if (!length || length >= sizeof(path) / sizeof(path[0])) return;
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash) return;
    const size_t prefix = static_cast<size_t>(slash - path + 1);
    constexpr wchar_t file[] = L"neverlose-startup.log";
    if (prefix + sizeof(file) / sizeof(file[0]) > sizeof(path) / sizeof(path[0])) return;
    std::wmemcpy(path + prefix, file, sizeof(file) / sizeof(file[0]));
    HANDLE out = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char text[512]{};
    const int length_written = std::snprintf(text, sizeof(text),
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [STARTUP] pid=%lu tid=%lu %s\r\n",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
        now.wMilliseconds, GetCurrentProcessId(), GetCurrentThreadId(), stage);
    DWORD written = 0;
    if (length_written > 0)
        WriteFile(out, text, static_cast<DWORD>(length_written < sizeof(text) ? length_written : sizeof(text) - 1), &written, nullptr);
    CloseHandle(out);
}
