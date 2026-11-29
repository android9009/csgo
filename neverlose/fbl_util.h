#ifndef FBL_UTIL_H
#define FBL_UTIL_H

// Общие примитивы для патч-модулей: скан по сигнатуре, проверка региона,
// запись байт с сохранением защиты, лог рядом с DLL (фолбэк — %TEMP%).

#include <Windows.h>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#define FBL_WILD 0xCC

#if defined(_MSC_VER)
#define FBL_CDECL    __cdecl
#define FBL_THISCALL __thiscall
#define FBL_FASTCALL __fastcall
#define FBL_STDCALL  __stdcall
#define FBL_NOINLINE __declspec(noinline)
#else
#define FBL_CDECL
#define FBL_THISCALL
#define FBL_FASTCALL
#define FBL_STDCALL
#define FBL_NOINLINE __attribute__((noinline))
#endif

namespace fbl
{
    // Каталог, из которого загружена наша DLL (с завершающим слэшем).
    inline bool own_dir(char* out, size_t size)
    {
        if (!out || size < 2)
            return false;

        out[0] = 0;

        HMODULE self = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCSTR>(&own_dir), &self))
            return false;

        char path[MAX_PATH] = { 0 };
        if (!GetModuleFileNameA(self, path, MAX_PATH))
            return false;

        char* slash = strrchr(path, '\\');
        if (!slash)
            return false;

        slash[1] = 0;
        lstrcpynA(out, path, static_cast<int>(size));
        return out[0] != 0;
    }

    inline FILE*& log_stream()
    {
        static FILE* handle = nullptr;
        static bool  failed = false;

        if (!handle && !failed)
        {
            char path[MAX_PATH] = { 0 };

            // Лог лежит рядом с DLL: собрал в Release — там же и лог.
            char dir[MAX_PATH] = { 0 };
            if (own_dir(dir, sizeof(dir)))
            {
                _snprintf_s(path, sizeof(path), _TRUNCATE, "%sneverlose.log", dir);

                if (fopen_s(&handle, path, "a") == 0)
                    return handle;
            }

            // Каталог DLL недоступен на запись (например папка игры) — %TEMP%.
            char tmp[MAX_PATH] = { 0 };
            if (!GetTempPathA(MAX_PATH, tmp))
            {
                failed = true;
                return handle;
            }

            _snprintf_s(path, sizeof(path), _TRUNCATE, "%skalolose_lag_record.log", tmp);

            if (fopen_s(&handle, path, "a") != 0)
                failed = true;
        }

        return handle;
    }

    inline void logf(const char* fmt, ...)
    {
        FILE* out = log_stream();
        if (!out)
            return;

        va_list va;
        va_start(va, fmt);
        vfprintf(out, fmt, va);
        va_end(va);
        fflush(out);
    }

    inline void log_close()
    {
        FILE*& out = log_stream();

        if (out)
        {
            fclose(out);
            out = nullptr;
        }
    }

    // Скан с wildcard-байтом; 0 = не найдено.
    inline uintptr_t scan(uintptr_t base, size_t size, const uint8_t* pattern,
                          size_t len, uint8_t wild = FBL_WILD)
    {
        if (!base || !len || size < len)
            return 0;

        const uint8_t* begin = reinterpret_cast<const uint8_t*>(base);
        const uint8_t* end   = begin + size;

        for (const uint8_t* p = begin; p + len <= end; ++p)
        {
            size_t i = 0;
            for (; i < len; ++i)
            {
                if (pattern[i] != wild && p[i] != pattern[i])
                    break;
            }

            if (i == len)
                return reinterpret_cast<uintptr_t>(p);
        }

        return 0;
    }

    // Сигнатура должна встречаться ровно один раз, иначе сайт неоднозначен.
    inline uintptr_t scan_unique(uintptr_t base, size_t size, const uint8_t* pattern,
                                 size_t len, uint8_t wild = FBL_WILD)
    {
        const uintptr_t first = scan(base, size, pattern, len, wild);
        if (!first)
            return 0;

        const uintptr_t probe = first + 1;
        const size_t    left  = (base + size > probe) ? static_cast<size_t>(base + size - probe) : 0;

        if (left >= len && scan(probe, left, pattern, len, wild))
            return 0;   // второй матч -> не трогаем

        return first;
    }

    inline bool readable(const void* ptr, size_t size)
    {
        if (!ptr)
            return false;

        MEMORY_BASIC_INFORMATION mbi = { 0 };
        if (!VirtualQuery(ptr, &mbi, sizeof(mbi)))
            return false;

        if (mbi.State != MEM_COMMIT)
            return false;

        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
            return false;

        const uintptr_t start = reinterpret_cast<uintptr_t>(ptr);
        const uintptr_t end   = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        return start + size <= end;
    }

    inline bool write_bytes(uintptr_t address, const void* data, size_t size)
    {
        if (!address || !data || !size)
            return false;

        void* target = reinterpret_cast<void*>(address);

        DWORD old = 0;
        if (!VirtualProtect(target, size, PAGE_EXECUTE_READWRITE, &old))
            return false;

        memcpy(target, data, size);

        DWORD ignored = 0;
        VirtualProtect(target, size, old, &ignored);
        FlushInstructionCache(GetCurrentProcess(), target, size);
        return true;
    }

    // Относительный jmp/call: E9/E8 + rel32. false = цель вне ±2 ГБ.
    inline bool make_rel32(uint8_t* out, uint8_t opcode, uintptr_t from, uintptr_t to)
    {
        const int64_t delta = static_cast<int64_t>(to) - static_cast<int64_t>(from + 5);

        if (delta > 0x7FFFFFFFLL || delta < -0x7FFFFFFFLL)
            return false;

        const int32_t rel = static_cast<int32_t>(delta);
        out[0] = opcode;
        memcpy(out + 1, &rel, sizeof(rel));
        return true;
    }
}

#endif // FBL_UTIL_H
