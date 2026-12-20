// Память для интернала: прямое чтение своего процесса (без драйвера/хэндлов).
// Реализует интерфейс process_memory из rust/base/src/core/memory.h.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstring>

#include "memory.h"

process_memory mem;

namespace
{
    bool prot_ok(DWORD protect, bool write)
    {
        const DWORD p = protect & 0xFF;
        switch (p)
        {
        case PAGE_READONLY:
            return !write;
        case PAGE_READWRITE:
        case PAGE_WRITECOPY:
            return true;
        case PAGE_EXECUTE_READ:
            return !write;
        case PAGE_EXECUTE_READWRITE:
        case PAGE_EXECUTE_WRITECOPY:
            return true;
        default:
            return false;
        }
    }

    bool region_ok(const void* p, std::size_t size, bool write)
    {
        if (!p || !size)
            return false;
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(p, &mbi, sizeof(mbi)))
            return false;
        if (mbi.State != MEM_COMMIT)
            return false;
        if (!prot_ok(mbi.Protect, write))
            return false;
        const auto start = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const auto end = start + mbi.RegionSize;
        const auto a = reinterpret_cast<std::uintptr_t>(p);
        return a >= start && a + size <= end;
    }
}

bool process_memory::attach(const wchar_t*)
{
    const HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
    if (!ga)
        return false;
    base_ = reinterpret_cast<std::uint64_t>(ga);
    pid_ = GetCurrentProcessId();
    handle_ = GetCurrentProcess(); // псевдо-хэндл: attached() == true
    return true;
}

void process_memory::detach()
{
    handle_ = nullptr;
    base_ = 0;
    pid_ = 0;
}

bool process_memory::read_raw(std::uint64_t address, void* dst, std::size_t size) const
{
    if (!handle_ || !dst || !size || !valid_addr(address))
        return false;
    const void* src = reinterpret_cast<const void*>(address);
    if (!region_ok(src, size, false))
        return false;
    std::memcpy(dst, src, size);
    return true;
}

bool process_memory::write_raw(std::uint64_t address, const void* src, std::size_t size) const
{
    if (!handle_ || !src || !size || !valid_addr(address))
        return false;
    void* dst = reinterpret_cast<void*>(address);
    if (!region_ok(dst, size, true))
        return false;
    DWORD old = 0;
    if (!VirtualProtect(dst, size, PAGE_EXECUTE_READWRITE, &old))
        return false;
    std::memcpy(dst, src, size);
    VirtualProtect(dst, size, old, &old);
    return true;
}
