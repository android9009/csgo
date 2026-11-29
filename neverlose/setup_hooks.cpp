#define WIN32_NO_STATUS
#include <winsock2.h>
#include <Windows.h>

#undef WIN32_NO_STATUS
#include <ntstatus.h>

#include "neverlose.h"
#include "clantag_fix.h"
#include "HookFn.h"
#include "neverlosesdk.hpp"
#include "internal_fixes.h"
#include "lag_record.h"
#include "defensive_fix.h"
#include "fbl_settings.h"
#include "local_server.h"
#include "native_bt.h"
#include "patch_tab.h"
#include <cstdlib>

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
    // Detach Detours hooks installed into engine.dll / client.dll before DLLs unload
    // so CS:GO's shutdown doesn't jump into torn-down nl.bin code or deadlock.
    patch_tab_stop();
    local_server_stop();
    native_bt_revert();
    lag_record_shutdown();
    defensive_fix_uninstall();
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

    if (!menu.IsOpen)
    {
        auto config_entry =
            reinterpret_cast<PDWORD>(*reinterpret_cast<DWORD*>(0x425006F0));

        if (config_entry)
        {
            if (config_entry[39] == static_cast<DWORD>(-1))
                config_entry[39] = config_entry[38];

            reinterpret_cast<void(__thiscall*)(PDWORD)>(0x4153DFD0)(config_entry);
        }
    }
}

void neverlose::setup_hooks()
{
    atexit(on_process_exit);

    // Настройки из таба "Patch" (kalolose_patch.cfg) грузим до инициализации
    // модулей, чтобы патчи сразу вставали в нужном положении.
    fbl::settings_load();

    // Встроенный сервер: branding ниже тянет настройки с 127.0.0.1:30031,
    // поэтому поднимаем раньше. Порт занят -> работает внешний сервер.
    if (FBL_LOCAL_SERVER)
    {
        if (local_server_start())
        {
            g_neverlose.logman.section() << "[srv] local server 127.0.0.1:"
                                         << local_server_port() << "\n";
        }
        else
        {
            g_neverlose.logman.section() << "[srv] off: " << local_server_error() << "\n";
        }
    }

    apply_branding_settings();
    install_clantag_fix();   // поток всегда: тег включается из таба "Patch"

    // Свой движок лагрекорда: резолв таблицы рингов по сигнатуре,
    // собственные патчи (preserve valid records / skip break distance).
    if (!lag_record_init(g_neverlose.base()))
    {
        // Патчи при этом уже стоят; выключен только разбор рингов.
        g_neverlose.logman.section() << "[lag] selection engine off: ring table not resolved\n";
    }

    // Нативная часть бэктрека NL: окно лагкомпа, экстраполяция, фейкдак.
    // Если привязка адресов не подтвердится — не пишем ничего.
    if (!native_bt_install(reinterpret_cast<uintptr_t>(g_neverlose.base())))
    {
        g_neverlose.logman.section() << "[bt] native patches off: addresses not verified ("
                                     << native_bt_verified() << "/12)\n";
    }

    // Дефенсив: включается и на бэктрак-выстрелах + на тик раньше.
    defensive_fix_install(g_neverlose.base());

    // Применение настроек модулей. Таб "Patch" в C++ выключен по умолчанию
    // (FBL_PATCH_TAB): меню патчей теперь в Lua — libraries/patches/kalolose_panel.lua.
    fbl::settings_subscribe(lag_record_apply_settings);
    fbl::settings_subscribe(native_bt_apply_settings);
    fbl::settings_subscribe(defensive_fix_apply_settings);

#if FBL_PATCH_TAB
    fbl::settings_subscribe(patch_tab_apply_presets);
#endif

    fbl::settings_apply_all();

#if FBL_PATCH_TAB
    patch_tab_start();
#endif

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
}