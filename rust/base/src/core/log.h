#pragma once
// Файловый лог для отладки в игре: rust_internal.log рядом с DLL.
// Одно событие = одна строка с таймкодом; без инициализации (внешний
// чит) — молчит. Буферизация отключена, чтобы лог переживал краш.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <mutex>

namespace log
{
    inline FILE* g_file = nullptr;
    inline std::mutex g_mtx;
    inline bool g_inited = false;

    inline void init(HMODULE mod)
    {
        std::lock_guard lk(g_mtx);
        if (g_inited)
            return;
        g_inited = true;

        wchar_t path[MAX_PATH]{};
        if (mod)
            GetModuleFileNameW(mod, path, MAX_PATH);
        wchar_t* slash = nullptr;
        for (wchar_t* p = path; *p; ++p)
            if (*p == L'\\' || *p == L'/')
                slash = p;
        if (slash)
            *(slash + 1) = 0;
        else
            path[0] = 0;
        wcscat_s(path, L"rust_internal.log");

        _wfopen_s(&g_file, path, L"w");
        if (g_file)
            setvbuf(g_file, nullptr, _IONBF, 0);
    }

    inline void f(const char* tag, const char* fmt, ...)
    {
        if (!g_file)
            return;
        std::lock_guard lk(g_mtx);
        SYSTEMTIME st;
        GetLocalTime(&st);
        std::fprintf(g_file, "[%02u:%02u:%02u.%03u] [%s] ",
                     st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, tag);
        va_list ap;
        va_start(ap, fmt);
        std::vfprintf(g_file, fmt, ap);
        va_end(ap);
        std::fputc('\n', g_file);
        std::fflush(g_file);
    }
}
