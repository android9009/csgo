// fatality injector — в стиле Fast-Injector (slipptech-tech/Fast-Injector):
// выбор процесса, выбор dll, кнопка Inject. Без зависимостей, чистый Win32.
//
// Ядро (как у Fast): OpenProcess → VirtualAllocEx → WriteProcessMemory(путь)
// → CreateRemoteThread(LoadLibraryW) → WaitForSingleObject → отчёт.
// Дополнительно: SeDebugPrivilege, проверка разрядности dll/процесса,
// лог в injector.log, авто-обновление списка процессов.

#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <commdlg.h>
#include <tlhelp32.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "comdlg32")
#pragma comment(lib, "advapi32")

namespace {

// ------------------------------------------------------------- элементы --
HWND g_list = nullptr;
HWND g_edit = nullptr;
HWND g_btnInject = nullptr;
HWND g_btnBrowse = nullptr;
HWND g_btnRefresh = nullptr;
HWND g_status = nullptr;

std::vector<DWORD> g_pids;
std::wstring g_dllPath;

// ---------------------------------------------------------------- лог ----
// UTF-8 строка → append в injector.log рядом с exe (без CRT-локалей).
void log_line(const wchar_t* text) {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = nullptr;
    for (wchar_t* p = path; *p; ++p)
        if (*p == L'\\' || *p == L'/') slash = p;
    const size_t n = slash ? static_cast<size_t>(slash - path + 1) : 0;
    swprintf(path + n, MAX_PATH - n, L"%s", L"injector.log");

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t line[640];
    const int len = swprintf(line, 640, L"[%02u:%02u:%02u.%03u] [INJ] %s\r\n",
                             st.wHour, st.wMinute, st.wSecond,
                             st.wMilliseconds, text);
    if (len <= 0) return;

    char utf8[1920]{};
    const int nb = WideCharToMultiByte(CP_UTF8, 0, line, len, utf8,
                                       sizeof(utf8) - 1, nullptr, nullptr);
    if (nb <= 0) return;

    HANDLE f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                           OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    SetFilePointer(f, 0, nullptr, FILE_END);
    DWORD wr = 0;
    WriteFile(f, utf8, static_cast<DWORD>(nb), &wr, nullptr);
    CloseHandle(f);
}

void status(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    vswprintf(buf, 512, fmt, ap);
    va_end(ap);
    SetWindowTextW(g_status, buf);
    log_line(buf);
}

std::wstring err_text(DWORD e) {
    wchar_t* msg = nullptr;
    const DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, e, 0, reinterpret_cast<LPWSTR>(&msg), 0, nullptr);
    std::wstring s = n && msg ? std::wstring(msg, n) : L"?";
    if (msg) LocalFree(msg);
    while (!s.empty() && (s.back() == L'\r' || s.back() == L'\n'))
        s.pop_back();
    wchar_t code[16];
    swprintf(code, 16, L" (ошибка %lu)", e);
    return s + code;
}

// ------------------------------------------------------- список процессов --
void refresh_processes() {
    const DWORD prev =
        static_cast<DWORD>(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
    const DWORD prev_pid = prev < g_pids.size() ? g_pids[prev] : 0;

    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    g_pids.clear();

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        status(L"снимок процессов не создался: %s", err_text(GetLastError()).c_str());
        return;
    }
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    int select = -1;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == GetCurrentProcessId()) continue;
            wchar_t line[300];
            swprintf(line, 300, L"%s  (pid %lu)", pe.szExeFile,
                     pe.th32ProcessID);
            const int idx = static_cast<int>(
                SendMessageW(g_list, LB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(line)));
            g_pids.push_back(pe.th32ProcessID);
            if (pe.th32ProcessID == prev_pid) select = idx;
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    if (select >= 0)
        SendMessageW(g_list, LB_SETCURSEL, select, 0);
    SetWindowTextW(g_status,
                   select >= 0 ? L"список обновлён (выбор сохранён)"
                               : L"список процессов обновлён");
}

// ------------------------------------------------------- разрядность/PE ----
// машинный код dll:0x8664 = x64,0x14c = x86;0 = не прочитал
WORD dll_machine(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0;
    BYTE buf[0x1000]{};
    DWORD rd = 0;
    const BOOL ok = ReadFile(h, buf, sizeof(buf), &rd, nullptr);
    CloseHandle(h);
    if (!ok || rd < 0x40 || buf[0] != 'M' || buf[1] != 'Z') return 0;
    const DWORD e = *reinterpret_cast<DWORD*>(buf + 0x3C);
    if (e + 6 > rd || *reinterpret_cast<DWORD*>(buf + e) != 0x00004550)
        return 0;
    return *reinterpret_cast<WORD*>(buf + e + 4);
}

// true = целевой процесс32-битный (под x64-ОС)
bool target_is_wow64(HANDLE proc) {
    BOOL wow = FALSE;
    return IsWow64Process(proc, &wow) && wow;
}

// ------------------------------------------------------------ привилегия --
void enable_debug_privilege() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(),
                          TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok))
        return;
    TOKEN_PRIVILEGES tp{};
    tp.PrivilegeCount = 1;
    if (LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &tp.Privileges[0].Luid)) {
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(tok, FALSE, &tp, 0, nullptr, nullptr);
    }
    CloseHandle(tok);
}

// -------------------------------------------------------------- инжект ----
void do_inject() {
    const int sel = static_cast<int>(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_pids.size())) {
        status(L"выбери процесс в списке");
        return;
    }
    const DWORD pid = g_pids[sel];

    wchar_t dll[MAX_PATH]{};
    GetWindowTextW(g_edit, dll, MAX_PATH);
    if (!dll[0]) {
        status(L"укажи путь к dll (Browse)");
        return;
    }
    wchar_t full[MAX_PATH]{};
    if (!GetFullPathNameW(dll, MAX_PATH, full, nullptr)) {
        status(L"битый путь: %s", err_text(GetLastError()).c_str());
        return;
    }
    if (GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) {
        status(L"файл не найден: %s", full);
        return;
    }

    const WORD machine = dll_machine(full);
    if (machine == 0) {
        status(L"не читается PE-заголовок dll");
        return;
    }

    HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION |
                                  PROCESS_VM_WRITE | PROCESS_VM_READ |
                                  PROCESS_QUERY_INFORMATION,
                              FALSE, pid);
    if (!proc) {
        const DWORD e = GetLastError();
        status(L"OpenProcess: %s%s", err_text(e).c_str(),
               e == ERROR_ACCESS_DENIED ? L" — запусти инжектор от админа"
                                        : L"");
        return;
    }

    // архитектуры должны совпадать: x64 dll ↔ x64 процесс, x86 ↔ x86
    const bool proc32 = target_is_wow64(proc);
    const bool dll64 = machine == 0x8664;
    if ((dll64 && proc32) || (!dll64 && !proc32)) {
        status(L"разрядность не совпадает: dll %s, процесс %s",
               dll64 ? L"x64" : L"x86", proc32 ? L"x86" : L"x64");
        CloseHandle(proc);
        return;
    }

    enable_debug_privilege();

    // путь в память целевого процесса
    const size_t bytes = (wcslen(full) + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(proc, nullptr, bytes,
                                  MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        status(L"VirtualAllocEx: %s", err_text(GetLastError()).c_str());
        CloseHandle(proc);
        return;
    }
    SIZE_T written = 0;
    if (!WriteProcessMemory(proc, remote, full, bytes, &written) ||
        written != bytes) {
        status(L"WriteProcessMemory: %s", err_text(GetLastError()).c_str());
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        return;
    }

    // LoadLibraryW лежит в kernel32 одинаково для всех процессов (ASLR на boot)
    auto load_library = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
    if (!load_library) {
        status(L"GetProcAddress(LoadLibraryW) не найден");
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        return;
    }

    HANDLE th = CreateRemoteThread(proc, nullptr, 0, load_library, remote, 0,
                                   nullptr);
    if (!th) {
        status(L"CreateRemoteThread: %s", err_text(GetLastError()).c_str());
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        return;
    }

    const DWORD wait = WaitForSingleObject(th, 15000);
    DWORD code = 0;
    GetExitCodeThread(th, &code);
    CloseHandle(th);
    VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    CloseHandle(proc);

    if (wait != WAIT_OBJECT_0) {
        status(L"ждём поток дольше15с — LoadLibrary завис (timeout)");
        return;
    }
    if (code == 0) {
        status(L"LoadLibrary вернул NULL — dll не загрузилась "
               L"(deps/архитектура/антивирус?)");
        return;
    }
    status(L"OK: dll загружена в pid %lu (модуль %p)", pid,
           reinterpret_cast<void*>(static_cast<uintptr_t>(code)));
}

// ------------------------------------------------------------ диалог dll ----
void browse_dll() {
    wchar_t file[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = L"DLL (*.dll)\0*.dll\0Все файлы (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"dll";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        SetWindowTextW(g_edit, file);
        status(L"dll выбрана: %s", file);
    }
}

// ---------------------------------------------------------------- окно ----
constexpr int IDC_LIST = 101;
constexpr int IDC_EDIT = 102;
constexpr int IDC_BROWSE = 103;
constexpr int IDC_INJECT = 104;
constexpr int IDC_REFRESH = 105;
constexpr int IDC_STATUS = 106;

LRESULT CALLBACK wnd_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_list = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY, 10, 10, 640,
                280, wnd, reinterpret_cast<HMENU>(IDC_LIST), nullptr, nullptr);
            g_edit = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 10, 300,
                520, 26, wnd, reinterpret_cast<HMENU>(IDC_EDIT), nullptr,
                nullptr);
            g_btnBrowse = CreateWindowExW(
                0, L"BUTTON", L"Browse…", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                540, 299, 110, 28, wnd, reinterpret_cast<HMENU>(IDC_BROWSE),
                nullptr, nullptr);
            g_btnInject = CreateWindowExW(
                0, L"BUTTON", L"Inject", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                              BS_DEFPUSHBUTTON,
                10, 336, 130, 32, wnd, reinterpret_cast<HMENU>(IDC_INJECT),
                nullptr, nullptr);
            g_btnRefresh = CreateWindowExW(
                0, L"BUTTON", L"Обновить", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                150, 336, 130, 32, wnd, reinterpret_cast<HMENU>(IDC_REFRESH),
                nullptr, nullptr);
            g_status = CreateWindowExW(
                0, L"STATIC", L"готов: выбери процесс и dll, затем Inject",
                WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, 10, 378, 640, 24,
                wnd, reinterpret_cast<HMENU>(IDC_STATUS), nullptr, nullptr);

            HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
            for (HWND c : {g_list, g_edit, g_btnBrowse, g_btnInject,
                           g_btnRefresh, g_status})
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font),
                             TRUE);

            refresh_processes();
            SetTimer(wnd, 1, 3000, nullptr);
            return 0;
        }
        case WM_TIMER:
            refresh_processes();
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (id == IDC_INJECT && HIWORD(wp) == BN_CLICKED) {
                do_inject();
                return 0;
            }
            if (id == IDC_BROWSE && HIWORD(wp) == BN_CLICKED) {
                browse_dll();
                return 0;
            }
            if (id == IDC_REFRESH && HIWORD(wp) == BN_CLICKED) {
                refresh_processes();
                return 0;
            }
            if (id == IDC_LIST && HIWORD(wp) == LBN_DBLCLK) {
                do_inject();
                return 0;
            }
            return 0;
        }
        case WM_SIZE: {
            // список тянется по ширине
            RECT rc;
            GetClientRect(wnd, &rc);
            SetWindowPos(g_list, nullptr, 0, 0, rc.right - 20, rc.bottom - 130,
                         SWP_NOMOVE | SWP_NOZORDER);
            SetWindowPos(g_edit, nullptr, 0, 0, rc.right - 130, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
            return 0;
        }
        case WM_DESTROY:
            KillTimer(wnd, 1);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

}  // namespace

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int show) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"FatalityInjectorClass";
    RegisterClassW(&wc);

    HWND wnd = CreateWindowExW(
        0, wc.lpszClassName, L"fatality injector (Fast-style)",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 690, 460, nullptr,
        nullptr, inst, nullptr);
    if (!wnd) return 1;
    ShowWindow(wnd, show);
    UpdateWindow(wnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
