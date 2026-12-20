#include <Windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include "internal_fixes.h"

namespace voice_codec_patch
{
    // Community CELT fix by ivg, kinija, mad and wizardballs.
    // The Windows patch changes signed JGE to unsigned JAE after CMP version,4,
    // so only versions 0..3 reach the codec table. No decoder data is changed.
    constexpr DWORD BuildTimestamp = 0x63DC11CD;
    constexpr DWORD ImageSize = 0x30000;
    constexpr size_t InitRva = 0x1A20;
    constexpr size_t BranchOffset = 13;
    constexpr size_t RejectRva = 0x1AC9;
    constexpr unsigned char InitBytes[] = {
        0x55,0x8B,0xEC,0x8B,0x45,0x08,0x56,0x8B,0xF1,
        0x83,0xF8,0x04,0x0F,0x8D,0x97,0x00,0x00,0x00,
        0x89,0x46,0x10,0x8D,0x04,0x40
    };
    constexpr unsigned char RejectBytes[] = {0x32,0xC0,0x5E,0x5D,0xC2,0x0C,0x00};
    enum class State { NeedsPatch, Protected, Unsupported };
    enum class Result { Patched, AlreadyProtected, Unsupported, ProtectFailed, RestoreFailed, FlushFailed };

    static State Inspect(HMODULE module)
    {
        if (!module) return State::Unsupported;
        __try
        {
            const auto* base = reinterpret_cast<const unsigned char*>(module);
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || static_cast<size_t>(dos->e_lfanew) < sizeof(IMAGE_DOS_HEADER)
                || static_cast<size_t>(dos->e_lfanew) > 0x1000 - sizeof(IMAGE_NT_HEADERS32)) return State::Unsupported;
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386
                || nt->FileHeader.TimeDateStamp != BuildTimestamp || nt->FileHeader.NumberOfSections != 6
                || nt->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER32)
                || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC
                || nt->OptionalHeader.SizeOfImage != ImageSize) return State::Unsupported;
            const auto* init = base + InitRva;
            for (size_t i = 0; i < sizeof(InitBytes); ++i)
                if (i != BranchOffset && init[i] != InitBytes[i]) return State::Unsupported;
            if (std::memcmp(base + RejectRva, RejectBytes, sizeof(RejectBytes)) != 0) return State::Unsupported;
            if (init[BranchOffset] == 0x83) return State::Protected;
            return init[BranchOffset] == 0x8D ? State::NeedsPatch : State::Unsupported;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return State::Unsupported; }
    }

    static Result Apply(HMODULE module)
    {
        const auto state = Inspect(module);
        if (state == State::Unsupported) return Result::Unsupported;
        if (state == State::Protected) return Result::AlreadyProtected;
        auto* opcode = reinterpret_cast<volatile unsigned char*>(module) + InitRva + BranchOffset;
        DWORD protection = 0;
        if (!VirtualProtect(const_cast<unsigned char*>(opcode), 1, PAGE_EXECUTE_READWRITE, &protection))
            return Result::ProtectFailed;
        // One byte of an existing instruction; no trampoline or callbacks remain.
        *opcode = 0x83;
        DWORD ignored = 0;
        const BOOL restored = VirtualProtect(const_cast<unsigned char*>(opcode), 1, protection, &ignored);
        const DWORD restore_error = restored ? ERROR_SUCCESS : GetLastError();
        const BOOL flushed = FlushInstructionCache(GetCurrentProcess(), const_cast<unsigned char*>(opcode), 1);
        if (!restored)
        {
            SetLastError(restore_error);
            return Result::RestoreFailed;
        }
        return flushed ? Result::Patched : Result::FlushFailed;
    }

    static void Report(const char* message, DWORD error = ERROR_SUCCESS)
    {
        const DWORD saved_error = GetLastError();
        char line[512]{};
        _snprintf_s(line, sizeof(line), _TRUNCATE, "[CELT pid=%lu] %s (error=%lu)\r\n",
            GetCurrentProcessId(), message, error);
        OutputDebugStringA(line);
        HMODULE self = nullptr;
        wchar_t path[MAX_PATH]{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&Report), &self))
        {
            const DWORD length = GetModuleFileNameW(self, path, MAX_PATH);
            if (length && length < MAX_PATH)
            {
                if (auto* slash = std::wcsrchr(path, L'\\'))
                {
                    constexpr wchar_t filename[] = L"security-status.log";
                    const size_t prefix = slash - path + 1;
                    if (prefix + sizeof(filename) / sizeof(wchar_t) <= MAX_PATH)
                    {
                        std::memcpy(path + prefix, filename, sizeof(filename));
                        HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                        if (file != INVALID_HANDLE_VALUE)
                        {
                            DWORD written = 0;
                            WriteFile(file, line, static_cast<DWORD>(std::strlen(line)), &written, nullptr);
                            CloseHandle(file);
                        }
                    }
                }
            }
        }
        SetLastError(saved_error);
    }
}

void apply_voice_codec_patch()
{
    using namespace voice_codec_patch;
    // MainThread runs outside DllMain's loader lock. Use the exact game path,
    // which also takes a reference to an already-loaded copy of this file.
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH)
    {
        Report("Cannot resolve game directory; voice codec protection unavailable",
            length ? ERROR_INSUFFICIENT_BUFFER : GetLastError());
        return;
    }
    auto* slash = std::wcsrchr(path, L'\\');
    if (!slash)
    {
        Report("Cannot resolve game directory; voice codec protection unavailable", ERROR_BAD_PATHNAME);
        return;
    }
    constexpr wchar_t filename[] = L"bin\\vaudio_celt.dll";
    const size_t prefix = slash - path + 1;
    if (prefix + sizeof(filename) / sizeof(wchar_t) > MAX_PATH)
    {
        Report("Game path too long; voice codec protection unavailable", ERROR_INSUFFICIENT_BUFFER);
        return;
    }
    std::memcpy(path + prefix, filename, sizeof(filename));
    HMODULE codec = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!codec)
    {
        Report("Cannot load game voice codec; protection unavailable", GetLastError());
        return;
    }
    // Keep a successfully protected module resident for the process lifetime;
    // the engine may release its own reference between voice sessions.
    switch (Apply(codec))
    {
    case Result::Patched: Report("Voice codec version bounds check protected"); break;
    case Result::AlreadyProtected: Report("Voice codec version bounds check already protected"); break;
    case Result::Unsupported:
        Report("Unsupported voice codec build; no bytes changed");
        FreeLibrary(codec);
        break;
    case Result::ProtectFailed:
        Report("Voice codec patch could not make code writable", GetLastError());
        FreeLibrary(codec);
        break;
    case Result::RestoreFailed: Report("Voice codec patched but page protection restore failed", GetLastError()); break;
    case Result::FlushFailed: Report("Voice codec patched but instruction cache flush failed", GetLastError()); break;
    }
}
