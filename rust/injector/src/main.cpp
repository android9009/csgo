// Инжектор: DLL встроена в exe (см. dll_payload.h — генерируется build.sh).
// Ищет процесс, распаковывает DLL во временный файл, грузит через
// CreateRemoteThread + LoadLibraryA. Без обхода защит — база под разработку.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "dll_payload.h"

namespace
{
    HWND g_status = nullptr;
    HWND g_button = nullptr;
    bool g_busy = false;
    char g_process[128] = "RustClient.exe";

    void set_status(const char* text)
    {
        if (!g_status)
            return;
        wchar_t w[256];
        MultiByteToWideChar(CP_UTF8, 0, text, -1, w, 256);
        SetWindowTextW(g_status, w);
    }

    DWORD find_pid(const char* name)
    {
        DWORD found = 0;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE)
            return 0;

        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe))
        {
            do
            {
                char wide[260];
                WideCharToMultiByte(CP_ACP, 0, pe.szExeFile, -1, wide, sizeof(wide), nullptr, nullptr);
                if (_stricmp(wide, name) == 0)
                {
                    found = pe.th32ProcessID;
                    break;
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
        return found;
    }

    // возвращает true при успехе; msg — деталь для статуса
    bool inject(DWORD pid, std::string& msg)
    {
        char temp[MAX_PATH]{};
        if (!GetTempPathA(MAX_PATH, temp))
        {
            msg = "GetTempPath failed";
            return false;
        }

        char dllPath[MAX_PATH]{};
        snprintf(dllPath, sizeof(dllPath), "%supd_%lu_%x.dll",
                 temp, static_cast<unsigned long>(pid),
                 static_cast<unsigned>(GetTickCount() & 0xFFFF));

        // 1. распаковать встроенный payload
        HANDLE hf = CreateFileA(dllPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (hf == INVALID_HANDLE_VALUE)
        {
            msg = "не удалось создать временный файл";
            return false;
        }
        DWORD written = 0;
        WriteFile(hf, kDll, static_cast<DWORD>(kDllLen), &written, nullptr);
        CloseHandle(hf);
        if (written != kDllLen)
        {
            msg = "запись DLL неполная";
            DeleteFileA(dllPath);
            return false;
        }

        // 2. открыть процесс
        HANDLE hp = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION
                                | PROCESS_VM_OPERATION | PROCESS_VM_WRITE
                                | PROCESS_VM_READ,
                                FALSE, pid);
        if (!hp)
        {
            const DWORD err = GetLastError();
            msg = (err == ERROR_ACCESS_DENIED)
                ? "OpenProcess: отказ (запусти инжектор от админа / защита игры)"
                : "OpenProcess failed";
            DeleteFileA(dllPath);
            return false;
        }

        // 3. путь в память процесса
        const size_t len = strlen(dllPath) + 1;
        void* remote = VirtualAllocEx(hp, nullptr, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!remote)
        {
            msg = "VirtualAllocEx failed";
            CloseHandle(hp);
            DeleteFileA(dllPath);
            return false;
        }
        WriteProcessMemory(hp, remote, dllPath, len, nullptr);

        auto load_lib = reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA"));
        if (!load_lib)
        {
            msg = "GetProcAddress(LoadLibraryA) failed";
            VirtualFreeEx(hp, remote, 0, MEM_RELEASE);
            CloseHandle(hp);
            DeleteFileA(dllPath);
            return false;
        }

        // 4. CreateRemoteThread → LoadLibraryA
        HANDLE th = CreateRemoteThread(hp, nullptr, 0, load_lib, remote, 0, nullptr);
        if (!th)
        {
            msg = "CreateRemoteThread заблокирован защитой процесса";
            VirtualFreeEx(hp, remote, 0, MEM_RELEASE);
            CloseHandle(hp);
            DeleteFileA(dllPath);
            return false;
        }

        WaitForSingleObject(th, 15000);
        DWORD code = 0;
        GetExitCodeThread(th, &code);
        CloseHandle(th);
        VirtualFreeEx(hp, remote, 0, MEM_RELEASE);
        CloseHandle(hp);

        const bool ok = code != 0;
        if (ok)
        {
            msg = "OK — DLL загружена (меню: INSERT)";
            // модуль уже загружен — временный файл больше не нужен
            DeleteFileA(dllPath);
        }
        else
        {
            msg = "LoadLibrary вернул NULL (нет модуля / защита)";
            DeleteFileA(dllPath);
        }
        return ok;
    }

    void do_inject()
    {
        if (g_busy)
            return;
        g_busy = true;
        EnableWindow(g_button, FALSE);
        set_status("идёт инжекция...");

        const DWORD pid = find_pid(g_process);
        if (!pid)
        {
            char buf[192];
            snprintf(buf, sizeof(buf), "процесс %s не найден — запусти игру", g_process);
            set_status(buf);
        }
        else
        {
            std::string msg;
            inject(pid, msg);
            set_status(msg.c_str());
        }

        EnableWindow(g_button, TRUE);
        g_busy = false;
    }

    LRESULT CALLBACK wnd(HWND h, UINT m, WPARAM w, LPARAM l)
    {
        switch (m)
        {
        case WM_COMMAND:
            if (LOWORD(w) == 1)
            {
                CreateThread(nullptr, 0, [](LPVOID) -> DWORD
                {
                    do_inject();
                    return 0;
                }, nullptr, 0, nullptr);
                return 0;
            }
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(h, m, w, l);
    }
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int)
{
    // необязательно: injector.exe [имя_процесса]
    if (__argc > 1 && __argv[1] && __argv[1][0])
        snprintf(g_process, sizeof(g_process), "%s", __argv[1]);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"inj_wnd";
    RegisterClassExW(&wc);

    HWND h = CreateWindowExW(0, wc.lpszClassName, L"Loader",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             CW_USEDEFAULT, CW_USEDEFAULT, 340, 150,
                             nullptr, nullptr, inst, nullptr);
    if (!h)
        return 1;

    CreateWindowExW(0, L"STATIC", L"Встроенная DLL → найденный процесс",
                    WS_CHILD | WS_VISIBLE, 14, 12, 300, 18, h, nullptr, inst, nullptr);

    wchar_t procLine[160];
    swprintf(procLine, 160, L"Цель: %hs", g_process);
    CreateWindowExW(0, L"STATIC", procLine,
                    WS_CHILD | WS_VISIBLE, 14, 34, 300, 18, h, nullptr, inst, nullptr);

    g_button = CreateWindowExW(0, L"BUTTON", L"INJECT",
                               WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                               14, 62, 130, 32, h, (HMENU)1, inst, nullptr);

    g_status = CreateWindowExW(0, L"STATIC", L"готов",
                               WS_CHILD | WS_VISIBLE | SS_SUNKEN,
                               152, 62, 172, 32, h, nullptr, inst, nullptr);

    ShowWindow(h, SW_SHOW);
    UpdateWindow(h);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
