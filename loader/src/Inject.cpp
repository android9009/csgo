#include "Inject.h"
#include "Game.h"
#include "Log.h"
#include "Net.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <TlHelp32.h>
#endif

#include <cstdint>
#include <cstring>

namespace nl::inject {

#ifdef _WIN32
namespace {

constexpr DWORD kAccess = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                          PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ;

constexpr DWORD kRemoteThreadTimeoutMs = 30'000;

struct ProcessHandle {
    HANDLE handle = nullptr;
    explicit ProcessHandle(HANDLE h) : handle(h) {}
    ~ProcessHandle() {
        if (handle) CloseHandle(handle);
    }
    ProcessHandle(const ProcessHandle&) = delete;
    ProcessHandle& operator=(const ProcessHandle&) = delete;
    [[nodiscard]] explicit operator bool() const { return handle != nullptr; }
};

void* ModuleBase(unsigned long pid, const wchar_t* moduleName) {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return nullptr;

    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    void* base = nullptr;
    for (BOOL ok = Module32FirstW(snapshot, &entry); ok; ok = Module32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szModule, moduleName) == 0) {
            base = entry.modBaseAddr;
            break;
        }
    }
    CloseHandle(snapshot);
    return base;
}

// Copies the first bytes of a clean ntdll export into the target so a hooked or
// patched NtOpenFile cannot deny the subsequent LoadLibraryW.
void RestoreNtOpenFile(HANDLE process, unsigned long pid) {
    const HMODULE local = GetModuleHandleW(L"ntdll.dll");
    if (!local) return;
    void* localFunction = reinterpret_cast<void*>(GetProcAddress(local, "NtOpenFile"));
    if (!localFunction) return;

    void* remoteModule = ModuleBase(pid, L"ntdll.dll");
    if (!remoteModule) return;

    auto* target = reinterpret_cast<std::uint8_t*>(remoteModule) +
                   (reinterpret_cast<std::uint8_t*>(localFunction) -
                    reinterpret_cast<std::uint8_t*>(local));

    std::uint8_t original[5]{};
    wchar_t systemDirectory[MAX_PATH]{};
    if (GetSystemDirectoryW(systemDirectory, MAX_PATH) == 0) return;
    std::wstring cleanPath = std::wstring(systemDirectory) + L"\\ntdll.dll";

    const HMODULE clean =
        LoadLibraryExW(cleanPath.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!clean) return;
    if (void* cleanFunction = reinterpret_cast<void*>(GetProcAddress(clean, "NtOpenFile")))
        std::memcpy(original, cleanFunction, sizeof(original));
    FreeLibrary(clean);

    if (*reinterpret_cast<DWORD*>(original) == 0) return;

    DWORD oldProtect = 0;
    if (!VirtualProtectEx(process, target, sizeof(original), PAGE_EXECUTE_READWRITE, &oldProtect))
        return;
    WriteProcessMemory(process, target, original, sizeof(original), nullptr);
    VirtualProtectEx(process, target, sizeof(original), oldProtect, &oldProtect);
    Log("Restored ntdll!NtOpenFile in the target before injecting");
}

} // namespace
#endif // _WIN32

Result IntoProcess(unsigned long pid, const std::filesystem::path& dllPath) {
    Result result;
#ifdef _WIN32
    if (pid == 0) {
        result.error = "the game process id is 0";
        return result;
    }
    if (dllPath.empty()) {
        result.error = "the DLL path is empty";
        return result;
    }

    const ProcessHandle process(OpenProcess(kAccess, FALSE, pid));
    if (!process) {
        const DWORD error = GetLastError();
        result.error = error == ERROR_ACCESS_DENIED
                           ? "access denied opening the game (run the loader and the game as the "
                             "same user, without elevation)"
                           : "OpenProcess failed: " + nl::net::ErrorText(error);
        return result;
    }

    RestoreNtOpenFile(process.handle, pid);

    const std::wstring widePath = dllPath.wstring();
    const std::size_t pathBytes = (widePath.size() + 1) * sizeof(wchar_t);

    void* remotePath = VirtualAllocEx(process.handle, nullptr, pathBytes,
                                      MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!remotePath) {
        result.error = "VirtualAllocEx failed: " + nl::net::ErrorText(GetLastError());
        return result;
    }

    const auto releaseRemote = [&]() { VirtualFreeEx(process.handle, remotePath, 0, MEM_RELEASE); };

    if (!WriteProcessMemory(process.handle, remotePath, widePath.c_str(), pathBytes, nullptr)) {
        result.error = "WriteProcessMemory failed: " + nl::net::ErrorText(GetLastError());
        releaseRemote();
        return result;
    }

    const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    auto* loadLibrary = kernel32
                            ? reinterpret_cast<LPTHREAD_START_ROUTINE>(
                                  GetProcAddress(kernel32, "LoadLibraryW"))
                            : nullptr;
    if (!loadLibrary) {
        result.error = "could not resolve LoadLibraryW";
        releaseRemote();
        return result;
    }

    const HANDLE thread =
        CreateRemoteThread(process.handle, nullptr, 0, loadLibrary, remotePath, 0, nullptr);
    if (!thread) {
        result.error = "CreateRemoteThread failed: " + nl::net::ErrorText(GetLastError());
        releaseRemote();
        return result;
    }

    const DWORD wait = WaitForSingleObject(thread, kRemoteThreadTimeoutMs);
    DWORD exitCode = 0;
    GetExitCodeThread(thread, &exitCode);
    CloseHandle(thread);
    releaseRemote();

    if (wait != WAIT_OBJECT_0) {
        result.error = "the remote LoadLibraryW call did not return within 30 seconds";
        return result;
    }
    if (exitCode == 0) {
        result.error = "LoadLibraryW returned 0 inside the game (bitness or path problem)";
        return result;
    }

    result.ok = true;
    return result;
#else
    (void)pid;
    (void)dllPath;
    result.error = "injection is only implemented for Windows";
    return result;
#endif
}

} // namespace nl::inject
