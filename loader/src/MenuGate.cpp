#include "MenuGate.h"

#include "Log.h"

#ifdef _WIN32
#include <Windows.h>
#include <TlHelp32.h>

#include <cstring>
#include <functional>
#include <string>
#include <vector>
#endif

namespace nl::menu {

const char* PendingReason(const Sample& s) {
    if (!s.processAlive) return "csgo.exe is not running";
    if (!s.requiredModules) return "waiting for the panorama modules";
    if (!s.visibleWindow) return "waiting for the game window";
    if (!s.signonRead) return "waiting for the engine state";
    if (!s.imageVerified) return "checking the game build";
    if (s.processAgeMs < kProcessAgeMs) return "waiting for the game to settle";
    if (s.signon == 6) return "already connected to a server";
    if (!s.mainMenuState) return "waiting for the main menu";
    if (s.panel == 0) return "waiting for the main menu";
    return "waiting for the menu to settle";
}

#ifdef _WIN32
namespace {

std::uintptr_t ModuleBase(DWORD pid, const wchar_t* name) {
    const HANDLE snapshot =
        CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;

    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    std::uintptr_t found = 0;
    for (BOOL ok = Module32FirstW(snapshot, &entry); ok; ok = Module32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szModule, name) != 0) continue;
        found = reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
        break;
    }
    CloseHandle(snapshot);
    return found;
}

template <typename T>
bool ReadRemote(HANDLE process, std::uintptr_t address, T& value) {
    SIZE_T read = 0;
    return ReadProcessMemory(process, reinterpret_cast<const void*>(address), &value,
                             sizeof(value), &read) &&
           read == sizeof(value);
}

bool ReadRemoteBytes(HANDLE process, std::uintptr_t address, void* buffer, std::size_t size) {
    SIZE_T read = 0;
    return ReadProcessMemory(process, reinterpret_cast<const void*>(address), buffer, size,
                             &read) &&
           read == size;
}

struct WindowSearch {
    DWORD pid = 0;
    bool found = false;
};

BOOL CALLBACK FindGameWindow(HWND window, LPARAM data) {
    auto* search = reinterpret_cast<WindowSearch*>(data);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != search->pid || !IsWindowVisible(window) || IsIconic(window)) return TRUE;

    wchar_t className[64]{};
    RECT area{};
    if (!GetClassNameW(window, className, 64) || _wcsicmp(className, L"Valve001") != 0)
        return TRUE;
    if (!GetClientRect(window, &area) || area.right <= 0 || area.bottom <= 0) return TRUE;

    search->found = true;
    return FALSE; // stop enumerating
}

bool VisibleGameWindow(DWORD pid) {
    WindowSearch search;
    search.pid = pid;
    EnumWindows(FindGameWindow, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

std::uint64_t ProcessAgeMs(HANDLE process) {
    FILETIME created{}, exited{}, kernel{}, user{}, now{};
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) return 0;
    GetSystemTimeAsFileTime(&now);

    ULARGE_INTEGER then{}, current{};
    then.LowPart = created.dwLowDateTime;
    then.HighPart = created.dwHighDateTime;
    current.LowPart = now.dwLowDateTime;
    current.HighPart = now.dwHighDateTime;
    return current.QuadPart >= then.QuadPart ? (current.QuadPart - then.QuadPart) / 10000 : 0;
}

enum class Check { Loading, Verified, Unsupported };

// engine.dll: verify the build, then follow the client-state pointer it actually
// uses and read the signon state at +0x108 (FULL == 6).
Check EngineSignon(HANDLE process, DWORD pid, Sample& sample) {
    const std::uintptr_t base = ModuleBase(pid, L"engine.dll");
    if (!base) return Check::Loading;

    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!ReadRemote(process, base, dos)) return Check::Loading;
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew != 0x150) return Check::Unsupported;
    if (!ReadRemote(process, base + dos.e_lfanew, nt)) return Check::Loading;
    if (nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        nt.FileHeader.TimeDateStamp != 0x64EE7E86 ||
        nt.OptionalHeader.SizeOfImage != 0x39C0000 || nt.OptionalHeader.CheckSum != 0x64174E) {
        return Check::Unsupported;
    }

    // 57 8B 3D <clientstate> 83 BF 08 01 00 00 06 — mov edi,[..]; cmp [edi+0x108],6
    unsigned char code[14]{};
    if (!ReadRemoteBytes(process, base + 0xE20F0, code, sizeof(code))) return Check::Loading;
    std::uint32_t operand = 0;
    std::memcpy(&operand, code + 3, sizeof(operand));
    if (code[0] != 0x57 || code[1] != 0x8B || code[2] != 0x3D || code[7] != 0x83 ||
        code[8] != 0xBF || code[9] != 0x08 || code[10] != 0x01 || code[11] != 0x00 ||
        code[12] != 0x00 || code[13] != 0x06 || operand != base + 0x59F19C) {
        return Check::Unsupported;
    }

    std::uint32_t state = 0;
    if (!ReadRemote(process, base + 0x59F19C, state) || !state || (state & 3) ||
        state > UINT32_MAX - 0x108 || !ReadRemote(process, state + 0x108, sample.signon)) {
        return Check::Loading;
    }
    return Check::Verified;
}

// client.dll: the menu is up when the UI state is MAINMENU (3) and the panorama
// root panel reports its known vtable with an initialised child.
Check ClientMainMenu(HANDLE process, DWORD pid, Sample& sample) {
    const std::uintptr_t base = ModuleBase(pid, L"client.dll");
    if (!base) return Check::Loading;

    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!ReadRemote(process, base, dos)) return Check::Loading;
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew != 0x150) return Check::Unsupported;
    if (!ReadRemote(process, base + dos.e_lfanew, nt)) return Check::Loading;
    if (nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        nt.FileHeader.TimeDateStamp != 0x65272025 ||
        nt.OptionalHeader.SizeOfImage != 0x5509000 || nt.OptionalHeader.CheckSum != 0xFA635F) {
        return Check::Unsupported;
    }

    // 55 8B EC A1 <ui_state> — push ebp; mov ebp,esp; mov eax,[..]
    unsigned char code[8]{};
    if (!ReadRemoteBytes(process, base + 0x5ABFA0, code, sizeof(code))) return Check::Loading;
    std::uint32_t operand = 0;
    std::memcpy(&operand, code + 4, sizeof(operand));
    if (code[0] != 0x55 || code[1] != 0x8B || code[2] != 0xEC || code[3] != 0xA1 ||
        operand != base + 0x5264784) {
        return Check::Unsupported;
    }

    std::int32_t uiState = -1;
    std::uint32_t panel = 0;
    if (!ReadRemote(process, base + 0x5264784, uiState) ||
        !ReadRemote(process, base + 0x53454C8, panel)) {
        return Check::Loading;
    }
    sample.uiState = uiState;
    if (uiState != 3 || panel == 0 || (panel & 3) || panel > UINT32_MAX - 0x38) {
        return Check::Verified; // not the main menu (yet)
    }

    std::uint32_t vtable = 0;
    std::uint32_t panoramaPanel = 0;
    std::uint8_t initialized = 0;
    if (!ReadRemote(process, panel, vtable) || !ReadRemote(process, panel + 4, panoramaPanel) ||
        !ReadRemote(process, panel + 0x38, initialized)) {
        return Check::Loading;
    }
    if (vtable == base + 0xC4B888 && panoramaPanel != 0 && initialized == 1) {
        sample.mainMenuState = true;
        sample.panel = panel;
    }
    return Check::Verified;
}

Check SampleGame(HANDLE process, DWORD pid, Sample& sample) {
    sample = {};
    sample.processAlive = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    if (!sample.processAlive) return Check::Loading;

    sample.processAgeMs = ProcessAgeMs(process);
    sample.visibleWindow = VisibleGameWindow(pid);
    sample.requiredModules =
        ModuleBase(pid, L"panorama.dll") != 0 && ModuleBase(pid, L"panoramauiclient.dll") != 0;

    const Check engine = EngineSignon(process, pid, sample);
    const Check client = ClientMainMenu(process, pid, sample);
    if (engine == Check::Unsupported || client == Check::Unsupported) return Check::Unsupported;
    if (engine != Check::Verified || client != Check::Verified) return Check::Loading;

    sample.imageVerified = true;
    sample.signonRead = true;
    return Check::Verified;
}

} // namespace

bool StillReady(std::uint32_t pid, const Sample& accepted) {
    const HANDLE process =
        OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) return false;

    Sample sample{};
    const bool sampled = SampleGame(process, pid, sample) == Check::Verified;
    CloseHandle(process);
    if (!sampled) return false;
    // The accepted sample decides which rule applies: a relaxed accept only needs
    // the same signon state, a strict one needs the same panel too.
    if (Eligible(accepted)) return SameTarget(sample, accepted);
    return RelaxedEligible(sample) && sample.signon == accepted.signon;
}

WaitResult WaitForMainMenu(std::uint32_t pid, std::uint32_t timeoutMs,
                           const StatusSink& onStatus) {
    WaitResult result;
    result.pid = pid;

    const HANDLE process =
        OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) {
        result.error = "cannot open csgo.exe to watch its state (" +
                       std::to_string(GetLastError()) + ")";
        Log("Menu gate: {}", result.error);
        return result;
    }

    Log("Menu gate: waiting up to {} s for the CS:GO main menu", timeoutMs / 1000);
    Gate gate;
    // The strict state (panorama panel or a live game) is preferred. A client
    // build the panel offsets do not describe keeps the gate closed forever, so
    // after kStrictOnlyMs a settled, fully loaded menu is accepted too.
    std::uint64_t relaxedSince = 0;
    int relaxedSignon = -1;
    bool relaxedPending = false;
    const ULONGLONG started = GetTickCount64();
    std::string lastReason;
    ULONGLONG lastDetail = 0;
    while (GetTickCount64() - started < timeoutMs) {
        Sample sample{};
        const Check check = SampleGame(process, pid, sample);
        if (check == Check::Unsupported) {
            result.error =
                "the running csgo.exe is not a build the main-menu gate knows, so nothing was "
                "injected";
            Log("Menu gate: {}", result.error);
            CloseHandle(process);
            return result;
        }

        const std::string reason = PendingReason(sample);
        if (onStatus && reason != lastReason) {
            onStatus(reason);
            lastReason = reason;
        }

        if (!sample.processAlive) {
            result.error = "csgo.exe exited before the main menu appeared";
            Log("Menu gate: {}", result.error);
            CloseHandle(process);
            return result;
        }

        const ULONGLONG now = GetTickCount64();
        if (now - lastDetail >= 2000) {
            Log("Menu gate: signon={} ui_state={} panel={:#x} menu={} age={}ms", sample.signon,
                sample.uiState, static_cast<unsigned>(sample.panel), sample.mainMenuState,
                sample.processAgeMs);
            lastDetail = now;
        }

        if (gate.Update(sample, now)) {
            result.ready = true;
            result.connected = sample.signon == 6;
            result.accepted = sample;
            Log("Menu gate: {} reached, injecting", result.connected ? "a live game" : "the main menu");
            CloseHandle(process);
            return result;
        }

        if (now - started >= kStrictOnlyMs) {
            if (!RelaxedEligible(sample)) {
                relaxedPending = false;
            } else if (!relaxedPending || now < relaxedSince || sample.signon != relaxedSignon) {
                relaxedSince = now;
                relaxedSignon = sample.signon;
                relaxedPending = true;
            } else if (now - relaxedSince >= kStableMs) {
                result.ready = true;
                result.connected = sample.signon == 6;
                result.relaxed = true;
                result.accepted = sample;
                Log("Menu gate: the menu panel is not visible to this client build; the game is "
                    "settled (signon={}), injecting anyway",
                    sample.signon);
                CloseHandle(process);
                return result;
            }
        }
        Sleep(kSampleIntervalMs);
    }

    result.error = "the CS:GO main menu did not appear within " + std::to_string(timeoutMs / 1000) +
                   " s, so nothing was injected";
    Log("Menu gate: {}", result.error);
    CloseHandle(process);
    return result;
}

#else

bool StillReady(std::uint32_t, const Sample&) { return false; }

WaitResult WaitForMainMenu(std::uint32_t pid, std::uint32_t, const StatusSink&) {
    WaitResult result;
    result.pid = pid;
    result.error = "the main-menu gate is a Windows feature";
    return result;
}

#endif

} // namespace nl::menu
