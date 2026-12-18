#include "memory.h"

#include <cstring>
#include <TlHelp32.h>

extern "C" void Rax_SetSsns(unsigned long read_ssn, unsigned long write_ssn);
extern "C" long Rax_ReadVirtualMemory(void* process, void* base, void* buffer, std::size_t size, std::size_t* read);
extern "C" long Rax_WriteVirtualMemory(void* process, void* base, const void* buffer, std::size_t size, std::size_t* written);

namespace
{

    std::uint32_t resolve_ssn(const char* name)
    {
        static const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll)
            return 0;

        const auto* p = reinterpret_cast<const unsigned char*>(GetProcAddress(ntdll, name));
        if (!p || p[0] != 0x4C || p[1] != 0x8B || p[2] != 0xD1 || p[3] != 0xB8)
            return 0;

        std::uint32_t ssn = 0;
        std::memcpy(&ssn, p + 4, sizeof(ssn));
        return ssn;
    }

    bool ensure_ssns()
    {
        static const bool ready = []
        {
            const std::uint32_t rd = resolve_ssn("NtReadVirtualMemory");
            const std::uint32_t wr = resolve_ssn("NtWriteVirtualMemory");
            if (!rd || !wr)
                return false;

            Rax_SetSsns(rd, wr);
            return true;
        }();

        return ready;
    }
}

process_memory mem;

bool process_memory::attach(const wchar_t* process_name)
{
    detach();

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);

    std::uint32_t found_pid = 0;
    if (Process32FirstW(snap, &pe))
    {
        do
        {
            if (lstrcmpiW(pe.szExeFile, process_name) == 0)
            {
                found_pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    if (!found_pid)
        return false;

    HANDLE handle = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION
                                | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, found_pid);
    if (!handle)
        return false;

    HANDLE mods = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, found_pid);
    if (mods == INVALID_HANDLE_VALUE)
    {
        CloseHandle(handle);
        return false;
    }

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);

    std::uint64_t base = 0;
    if (Module32FirstW(mods, &me))
    {
        do
        {
            if (lstrcmpiW(me.szModule, L"GameAssembly.dll") == 0)
            {
                base = reinterpret_cast<std::uint64_t>(me.modBaseAddr);
                break;
            }
        } while (Module32NextW(mods, &me));
    }
    CloseHandle(mods);

    if (!base)
    {
        CloseHandle(handle);
        return false;
    }

    handle_ = handle;
    pid_ = found_pid;
    base_ = base;
    return true;
}

void process_memory::detach()
{
    if (handle_)
        CloseHandle(handle_);
    handle_ = nullptr;
    pid_ = 0;
    base_ = 0;
}

bool process_memory::read_raw(std::uint64_t address, void* dst, std::size_t size) const
{
    if (!handle_ || !valid_addr(address) || !size)
        return false;

    if (ensure_ssns())
        return Rax_ReadVirtualMemory(handle_, reinterpret_cast<void*>(address), dst, size, nullptr) == 0;

    SIZE_T got = 0;
    return ReadProcessMemory(handle_, reinterpret_cast<LPCVOID>(address), dst, size, &got) && got == size;
}

bool process_memory::write_raw(std::uint64_t address, const void* src, std::size_t size) const
{
    if (!handle_ || !valid_addr(address) || !size)
        return false;

    if (ensure_ssns())
        return Rax_WriteVirtualMemory(handle_, reinterpret_cast<void*>(address), const_cast<void*>(src), size, nullptr) == 0;

    SIZE_T written = 0;
    return WriteProcessMemory(handle_, reinterpret_cast<LPVOID>(address), src, size, &written) && written == size;
}
