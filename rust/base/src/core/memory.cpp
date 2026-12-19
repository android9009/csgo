#include "memory.h"

#include <cstring>
#include <vector>
#include <TlHelp32.h>

#include "../../../driver/ioctl_shared.h"

extern "C" void Rax_SetSsns(unsigned long read_ssn, unsigned long write_ssn);
extern "C" long Rax_ReadVirtualMemory(void* process, void* base, void* buffer, std::size_t size, std::size_t* read);
extern "C" long Rax_WriteVirtualMemory(void* process, void* base, const void* buffer, std::size_t size, std::size_t* written);

namespace
{
    /* MyRustDrv (rust/driver): если служба запущаена — read/write и база
       идут через драйвер, БЕЗ хэндла процесса с PROCESS_VM_READ. */
    HANDLE driver_device()
    {
        static const HANDLE h = []
        {
            HANDLE x = CreateFileW(L"\\\\.\\MyRustDrv", GENERIC_READ | GENERIC_WRITE,
                                   0, nullptr, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
            return x == INVALID_HANDLE_VALUE ? nullptr : x;
        }();
        return h;
    }

    bool driver_read(HANDLE drv, std::uint32_t pid, std::uint64_t address,
                     void* dst, std::uint32_t size)
    {
        MYRUST_RW_REQ req{ address, pid, size };
        DWORD got = 0;
        return DeviceIoControl(drv, MYRUST_IOCTL_READ, &req, sizeof(req),
                               dst, size, &got, nullptr)
            && got == size;
    }

    bool driver_write(HANDLE drv, std::uint32_t pid, std::uint64_t address,
                      const void* src, std::uint32_t size)
    {
        std::vector<unsigned char> buf(sizeof(MYRUST_RW_REQ) + size);
        const MYRUST_RW_REQ req{ address, pid, size };
        std::memcpy(buf.data(), &req, sizeof(req));
        std::memcpy(buf.data() + sizeof(req), src, size);
        DWORD got = 0;
        return DeviceIoControl(drv, MYRUST_IOCTL_WRITE, buf.data(),
                               static_cast<DWORD>(buf.size()), nullptr, 0,
                               &got, nullptr) != 0;
    }

    bool driver_module_base(HANDLE drv, std::uint32_t pid, std::uint64_t& base)
    {
        MYRUST_BASE_REQ br{};
        br.Pid = pid;
        br.NameLen = 17; /* L"GameAssembly.dll" */
        for (int i = 0; i < 17; ++i)
            br.Name[i] = static_cast<unsigned short>(L"GameAssembly.dll"[i]);
        DWORD got = 0;
        if (!DeviceIoControl(drv, MYRUST_IOCTL_BASE, &br, sizeof(br),
                             &br, sizeof(br), &got, nullptr))
            return false;
        base = br.Address;
        return base != 0;
    }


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

    // база: сначала драйвер (PEB-обход, без handle на процесс),
    // при неудаче — обычный модульный снапшот
    std::uint64_t base = 0;
    const HANDLE drv = driver_device();
    if (drv)
        driver_module_base(drv, found_pid, base);

    if (!base)
    {
        HANDLE mods = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, found_pid);
        if (mods != INVALID_HANDLE_VALUE)
        {
            MODULEENTRY32W me{};
            me.dwSize = sizeof(me);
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
        }
    }

    if (!base)
        return false;

    // драйверный режим: read/write только через MyRustDrv, хэндл не открываем
    if (drv)
    {
        via_driver_ = true;
        pid_ = found_pid;
        base_ = base;
        return true;
    }

    // классика: хэндл процесса с PROCESS_VM_READ/WRITE
    HANDLE handle = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION
                                | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, found_pid);
    if (!handle)
        return false;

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
    via_driver_ = false;
    pid_ = 0;
    base_ = 0;
}

bool process_memory::read_raw(std::uint64_t address, void* dst, std::size_t size) const
{
    if (!valid_addr(address) || !size)
        return false;
    if (size > MYRUST_MAX_RW)
        return false;

    if (via_driver_)
    {
        const HANDLE drv = driver_device();
        return drv && driver_read(drv, pid_, address, dst,
                                  static_cast<std::uint32_t>(size));
    }

    if (!handle_)
        return false;

    if (ensure_ssns())
        return Rax_ReadVirtualMemory(handle_, reinterpret_cast<void*>(address), dst, size, nullptr) == 0;

    SIZE_T got = 0;
    return ReadProcessMemory(handle_, reinterpret_cast<LPCVOID>(address), dst, size, &got) && got == size;
}

bool process_memory::write_raw(std::uint64_t address, const void* src, std::size_t size) const
{
    if (!valid_addr(address) || !size)
        return false;
    if (size > MYRUST_MAX_RW)
        return false;

    if (via_driver_)
    {
        const HANDLE drv = driver_device();
        return drv && driver_write(drv, pid_, address, src,
                                   static_cast<std::uint32_t>(size));
    }

    if (!handle_)
        return false;

    if (ensure_ssns())
        return Rax_WriteVirtualMemory(handle_, reinterpret_cast<void*>(address), const_cast<void*>(src), size, nullptr) == 0;

    SIZE_T written = 0;
    return WriteProcessMemory(handle_, reinterpret_cast<LPVOID>(address), src, size, &written) && written == size;
}
