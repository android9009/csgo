#define WIN32_NO_STATUS
#include <winsock2.h>
#include <Windows.h>

#undef WIN32_NO_STATUS
#include <ntstatus.h>

#include "neverlose.h"
#include "HookFn.h"
#include "neverlosesdk.hpp"
#include "internal_fixes.h"
#include "ragebot_controls.h"
#include "ragebot_shots.h"
#include "ragebot_misses.h"
#include "ragebot_diagnostics.h"
#include "dormant_aimbot.h"
#include "shared_esp.h"
#include "embedded_server.h"
#include <cstdlib>

namespace
{
    bool install_ragebot_hook(uintptr_t address, void* replacement,
        void** trampoline, size_t nop_bytes)
    {
        const auto status = HookFn(reinterpret_cast<void*>(address), replacement,
            nop_bytes, trampoline);
        ragebot_diagnostics::Log("hook 0x%08lX status=0x%08lX trampoline=%p",
            static_cast<unsigned long>(address), static_cast<unsigned long>(status),
            trampoline ? *trampoline : nullptr);
        return NT_SUCCESS(status);
    }
}

HMODULE WaitForSingleModule(const char* module_name)
{
    HMODULE mod = nullptr;

    while (!mod)
    {
        mod = GetModuleHandleA(module_name);
        Sleep(0);
    }

    return mod;
}

void WSAAPI ProceedGetAddrInfo(
    PVOID retaddr,
    PCSTR* ppNodeName,
    PCSTR* ppServiceName)
{
    PVOID pBase = nullptr;

    if (RtlPcToFileHeader(retaddr, &pBase) == reinterpret_cast<PVOID>(0x412A0000))
    {
        // Only redirect websocketpp's getaddrinfo call (0x41BDF608) to the local WSS server.
        // Leave libcurl's getaddrinfo calls (0x41E728BA / 0x41E728EF) untouched so Lua scripts
        // can download external assets/fonts/images via HTTP/HTTPS without getting hijacked
        // onto 127.0.0.1:30030 and hanging.
        const uintptr_t ret = reinterpret_cast<uintptr_t>(retaddr);
        if (ret >= 0x41BDF600 && ret <= 0x41BDF610)
        {
            *ppNodeName = "127.0.0.1";
            *ppServiceName = "30030";
        }
    }
}

void* getaddr_tram = nullptr;

INT __declspec(naked) WSAAPI hkgetaddrinfo(
    PCSTR pNodeName,
    PCSTR pServiceName,
    const ADDRINFOA* pHints,
    PADDRINFOA* ppResult)
{
    __asm
    {
        push ebp
        mov ebp, esp

        lea eax, [ebp + 12]
        push eax

        lea eax, [ebp + 8]
        push eax

        push[ebp + 4]
        call ProceedGetAddrInfo

        mov esp, ebp
        pop ebp

        push ebp
        mov ebp, esp
        jmp getaddr_tram
    }
}

void* term_tramp = nullptr;

NTSTATUS NTAPI hkterm(HANDLE hProc, NTSTATUS st)
{
    PVOID pBase = nullptr;

    if (hProc == NtCurrentProcess() &&
        RtlPcToFileHeader(_ReturnAddress(), &pBase) == reinterpret_cast<PVOID>(0x412A0000))
    {
        return STATUS_SUCCESS;
    }

    return reinterpret_cast<decltype(&NtTerminateProcess)>(term_tramp)(hProc, st);
}

static bool g_exiting = false;

static void __cdecl on_process_exit()
{
    if (g_exiting)
        return;
    g_exiting = true;
    // Signal the in-DLL Rust backend first (it only flags the runtime; it does
    // not block), then detach the hooks.
    embedded_server::Stop();
    // Detach Detours hooks installed into engine.dll / client.dll before DLLs unload
    // so CS:GO's shutdown doesn't jump into torn-down nl.bin code or deadlock.
    erase_all_hooks();
    g_neverlose.remove_veh();
}

void hkexit(int)
{
    return;
}

void __fastcall performmenu(neverlosesdk::gui::Menu& menu)
{
    menu.IsOpen = !menu.IsOpen;
    branding_set_menu_state(&menu.IsOpen);

    if (!menu.IsOpen)
    {
        constexpr DWORD NoConfig = static_cast<DWORD>(-1);
        auto config_entry =
            reinterpret_cast<PDWORD>(*reinterpret_cast<DWORD*>(0x425006F0));

        bool config_save_includes_layout = false;
        if (config_entry)
        {
            if (config_entry[39] == NoConfig)
                config_entry[39] = config_entry[38];

            config_save_includes_layout = config_entry[39] != NoConfig && config_entry[39] == config_entry[38];
            reinterpret_cast<void(__thiscall*)(PDWORD)>(0x4153DFD0)(config_entry);
        }
        if (!config_save_includes_layout)
            save_menu_layout_if_dirty();
    }
}

void neverlose::setup_hooks()
{
    atexit(on_process_exit);
    apply_branding_settings();
    if (!apply_menu_resize())
        OutputDebugStringA("[Menu] Native resize hooks were not applied.\n");
    // Inbound voice hook: collects the shared ESP other cheats broadcast.
    if (!shared_esp::Install(install_ragebot_hook))
        ragebot_diagnostics::Log("shared ESP voice hook was not installed");
    // Replaces the native dormant aimbot with the loader's own row and logic.
    if (!dormant_aimbot::Install(install_ragebot_hook))
        ragebot_diagnostics::Log("dormant aimbot module was not installed");
    // Both the initial scalar range and its recurring native update must agree.
    // Apply before entry() constructs any native sidebar/configuration trees.
    if (!apply_fake_latency_limit())
        OutputDebugStringA("[Menu] Fake Latency range patch was not applied.\n");

    HMODULE module = nullptr;
    char module_path[MAX_PATH]{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&install_ragebot_hook), &module))
        GetModuleFileNameA(module, module_path, MAX_PATH);
    ragebot_diagnostics::Log("initializing build=%s %s module=%s", __DATE__, __TIME__, module_path);

    // Install gameplay first; native controls are registered by their original
    // constructors later in entry(), only after their behavior is available.
    if (!ragebot_shots::Install(install_ragebot_hook))
        ragebot_diagnostics::Log("native gameplay hook installation failed; controls disabled");
    else if (!ragebot_misses::Install(install_ragebot_hook))
        ragebot_diagnostics::Log("native miss classification hook installation failed; controls disabled");
    else if (!ragebot_controls::Install(install_ragebot_hook))
        ragebot_diagnostics::Log("native control installation failed");

    HMODULE ws2 = WaitForSingleModule("ws2_32.dll");
    FARPROC getaddrinfo = GetProcAddress(ws2, "getaddrinfo");
    if (getaddrinfo)
    {
        getaddr_tram = reinterpret_cast<PBYTE>(getaddrinfo) + 5;
        HookFn(getaddrinfo, hkgetaddrinfo, 0);
    }

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    FARPROC ntterm = ntdll ? GetProcAddress(ntdll, "NtTerminateProcess") : nullptr;
    if (ntterm)
    {
        HookFn(ntterm, hkterm, 0, &term_tramp);
    }
    HookFn(reinterpret_cast<PVOID>(0x42026080), hkexit, 0);

    HookFn(reinterpret_cast<PVOID>(0x415E9086), performmenu, 0);
    HookFn(reinterpret_cast<PVOID>(0x41609C80), performmenu, 0);

    HMODULE cl = GetModuleHandleA("client.dll");
    if (cl)
    {
        apply_client_patches(cl);
    }

    HMODULE mat = GetModuleHandleA("materialsystem.dll");
    if (mat)
    {
        apply_materialsystem_patches(mat);
    }
}
