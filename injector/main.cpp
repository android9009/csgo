#include <Windows.h>
#include <TlHelp32.h>
#include <urlmon.h>

#include "nl_server.h"

#pragma comment(lib, "urlmon.lib")
#include <cstdio>
#include <cstring>

namespace
{
    constexpr const char* kDllName = "neverlose.dll";

    // ---------------------------------------------------------------------
    //  Rust-сервер в комплекте: раньше его запускали отдельно, теперь он
    //  поднимается отсюда, до инжекта — к моменту, когда чит загрузился,
    //  облако на 127.0.0.1:30030/30031 уже отвечает. Логика сервера при этом
    //  та же самая, что была (server/rust-server), ничего не переписано.
    // ---------------------------------------------------------------------
    void own_exe_dir(char* out, size_t out_size)
    {
        out[0] = 0;
        char path[MAX_PATH] = { 0 };
        if (!GetModuleFileNameA(nullptr, path, MAX_PATH))
            return;

        if (char* slash = strrchr(path, '\\'))
            *slash = 0;
        else
            return;

        lstrcpynA(out, path, static_cast<int>(out_size));
    }

    // Сервер лежит в релизе репозитория, поэтому инжектору не нужен комплект
    // рядом: скачали один exe — он сам принесёт nl_server.exe и запустит скрыто.
    constexpr const char* kServerUrl =
        "https://github.com/android9009/csgo/releases/latest/download/nl_server.exe";

    // DLL тоже качается из того же релиза, если её нет рядом с инжектором.
    constexpr const char* kDllUrl =
        "https://github.com/android9009/csgo/releases/latest/download/neverlose.dll";

    // Меньше этого — значит вместо файла скачалась страница ошибки/404.
    constexpr DWORD kServerMinSize = 200 * 1024;
    constexpr DWORD kDllMinSize = 50 * 1024;

    // ---------------------------------------------------------------------
    //  Лог инжектора лежит рядом с ним самим (Release\injector.log), чтобы
    //  после запуска в папке сборки было всё: injector.log, neverlose.log
    //  (пишет DLL) и nl_server.log (пишет сервер).
    // ---------------------------------------------------------------------
    FILE* g_log = nullptr;

    void log_open()
    {
        char dir[MAX_PATH] = { 0 };
        own_exe_dir(dir, sizeof(dir));
        if (!dir[0])
            return;

        char path[MAX_PATH * 2] = { 0 };
        snprintf(path, sizeof(path), "%s\\injector.log", dir);

        if (fopen_s(&g_log, path, "a") != 0)
            g_log = nullptr;

        if (!g_log)
            return;

        SYSTEMTIME now{};
        GetLocalTime(&now);
        fprintf(g_log, "\n=== injector %04d-%02d-%02d %02d:%02d:%02d ===\n",
                now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        fflush(g_log);
    }

    void log_close()
    {
        if (g_log)
        {
            fclose(g_log);
            g_log = nullptr;
        }
    }

    // Печать и в консоль, и в лог — одинаковый текст в обоих местах.
    void note(const char* fmt, ...)
    {
        va_list va;
        va_start(va, fmt);
        vprintf(fmt, va);
        va_end(va);

        if (!g_log)
            return;

        va_start(va, fmt);
        vfprintf(g_log, fmt, va);
        va_end(va);
        fflush(g_log);
    }

    DWORD file_len(const char* path)
    {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data))
            return 0;

        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            return 0;

        return data.nFileSizeLow;
    }

    void cache_dir(char* out, size_t out_size)
    {
        char base[MAX_PATH] = { 0 };
        if (!GetEnvironmentVariableA("LOCALAPPDATA", base, MAX_PATH) || !base[0])
            GetTempPathA(MAX_PATH, base);

        snprintf(out, out_size, "%s\\neverlose", base);
        CreateDirectoryA(out, nullptr);
    }

    // true — в dest лежит рабочий сервер (свежескачанный или прежний из кэша).
    bool fetch_server(const char* dest, bool* downloaded)
    {
        *downloaded = false;

        char tmp[MAX_PATH * 2] = { 0 };
        snprintf(tmp, sizeof(tmp), "%s.new", dest);
        DeleteFileA(tmp);

        note("[*] качаю nl_server.exe из релиза на GitHub...\n");
        const HRESULT hr = URLDownloadToFileA(nullptr, kServerUrl, tmp, 0, nullptr);
        const DWORD size = SUCCEEDED(hr) ? file_len(tmp) : 0;

        if (size >= kServerMinSize)
        {
            if (MoveFileExA(tmp, dest, MOVEFILE_REPLACE_EXISTING))
            {
                *downloaded = true;
                return true;
            }

            // Файл держит живой сервер с прошлого запуска — он тот же самый.
            DeleteFileA(tmp);
            return file_len(dest) >= kServerMinSize;
        }

        DeleteFileA(tmp);

        if (FAILED(hr))
            note("[-] скачать не удалось (0x%08lX), пробую прежний файл\n",
                   static_cast<unsigned long>(hr));
        else
            note("[-] пришло %lu байт вместо exe, пробую прежний файл\n", size);

        return file_len(dest) >= kServerMinSize;
    }

    // true — в dest лежит рабочий DLL (свежескачанный или прежний из кэша).
    bool fetch_dll(const char* dest, bool* downloaded)
    {
        *downloaded = false;

        char tmp[MAX_PATH * 2] = { 0 };
        snprintf(tmp, sizeof(tmp), "%s.new", dest);
        DeleteFileA(tmp);

        note("[*] качаю neverlose.dll из релиза на GitHub...\n");
        const HRESULT hr = URLDownloadToFileA(nullptr, kDllUrl, tmp, 0, nullptr);
        const DWORD size = SUCCEEDED(hr) ? file_len(tmp) : 0;

        if (size >= kDllMinSize)
        {
            if (MoveFileExA(tmp, dest, MOVEFILE_REPLACE_EXISTING))
            {
                *downloaded = true;
                return true;
            }

            DeleteFileA(tmp);
            return file_len(dest) >= kDllMinSize;
        }

        DeleteFileA(tmp);

        if (FAILED(hr))
            note("[-] скачать не удалось (0x%08lX), пробую прежний файл\n",
                   static_cast<unsigned long>(hr));
        else
            note("[-] пришло %lu байт вместо dll, пробую прежний файл\n", size);

        return file_len(dest) >= kDllMinSize;
    }

    // Убедиться, что neverlose.dll лежит рядом с инжектором. Если нет —
    // качаем из релиза. Возвращает true, если dll найдена или скачана.
    bool ensure_dll()
    {
        char exe_dir[MAX_PATH] = { 0 };
        own_exe_dir(exe_dir, sizeof(exe_dir));

        char dll_path[MAX_PATH * 2] = { 0 };
        snprintf(dll_path, sizeof(dll_path), "%s\\%s", exe_dir, kDllName);

        if (file_len(dll_path) >= kDllMinSize)
            return true;

        bool downloaded = false;
        if (fetch_dll(dll_path, &downloaded))
        {
            note("[*] neverlose.dll %s: %s\n",
                 downloaded ? "скачан" : "взят из кэша", dll_path);
            return true;
        }

        note("[!] neverlose.dll не скачался: инъекция невозможна\n");
        return false;
    }

    bool is_dir(const char* path)
    {
        if (!path || !*path)
            return false;

        const DWORD attrs = GetFileAttributesA(path);
        return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
    }

    // Папка облака: сначала <игра>\nl_cloud, потом <игра>\csgo\nl_cloud.
    // Пустая строка — пусть сервер решает сам (создаст рядом с собой).
    void cloud_path_for(const char* game_dir, char* out, size_t out_size)
    {
        out[0] = 0;
        if (!game_dir || !*game_dir)
            return;

        char candidate[MAX_PATH * 2] = { 0 };
        snprintf(candidate, sizeof(candidate), "%s\\nl_cloud", game_dir);

        if (!is_dir(candidate))
        {
            char nested[MAX_PATH * 2] = { 0 };
            snprintf(nested, sizeof(nested), "%s\\csgo\\nl_cloud", game_dir);

            if (is_dir(nested))
                lstrcpynA(candidate, nested, sizeof(candidate));
        }

        lstrcpynA(out, candidate, static_cast<int>(out_size));
    }

    bool game_dir_from_pid(DWORD pid, char* out, size_t out_size)
    {
        out[0] = 0;

        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process)
            return false;

        char path[MAX_PATH * 2] = { 0 };
        DWORD size = static_cast<DWORD>(sizeof(path));
        const bool ok = QueryFullProcessImageNameA(process, 0, path, &size) != 0;
        CloseHandle(process);

        if (!ok)
            return false;

        char* slash = strrchr(path, '\\');
        if (!slash)
            return false;

        *slash = 0;
        lstrcpynA(out, path, static_cast<int>(out_size));
        return true;
    }

    void start_cloud_server(const char* game_dir)
    {
        char exe_dir[MAX_PATH] = { 0 };
        own_exe_dir(exe_dir, sizeof(exe_dir));

        char cloud[MAX_PATH * 2] = { 0 };
        cloud_path_for(game_dir, cloud, sizeof(cloud));

        // 1. Сервер уже лежит рядом с инжектором (комплект из артефакта) —
        //    сеть не нужна, запускаем как есть.
        if (nlsrv::exe_present(exe_dir))
        {
            const nlsrv::state st = nlsrv::ensure_running(exe_dir, cloud);
            note("[*] nl_server.exe: %s\n", nlsrv::describe(st));

            if (cloud[0])
                note("[*] облако: %s\n", cloud);

            return;
        }

        // 2. Иначе качаем в %LOCALAPPDATA%\neverlose и запускаем оттуда скрыто.
        char cache[MAX_PATH] = { 0 };
        cache_dir(cache, sizeof(cache));

        char dest[MAX_PATH * 2] = { 0 };
        snprintf(dest, sizeof(dest), "%s\\nl_server.exe", cache);

        bool downloaded = false;
        if (fetch_server(dest, &downloaded))
        {
            note("[*] nl_server.exe %s: %s\n", downloaded ? "скачан" : "взят из кэша", dest);

            const nlsrv::state st = nlsrv::ensure_running(cache, cloud);
            note("[*] nl_server.exe: %s\n", nlsrv::describe(st));
        }
        else
        {
            note("[!] сервер не скачался: облако поднимет встроенный HTTP в DLL (30031)" "\n");
        }

        if (cloud[0])
            note("[*] облако: %s\n", cloud);
    }
    constexpr DWORD kProcessAccess = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
        PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ;

    void print_banner()
    {
        SetConsoleTitleA("neverpastelite");
        note("fixed by bob and spiny <3" "\n");
        note("            best loader                 " "\n");
        note(">.<" "\n");
        note("" "\n");
    }

    void print_status(const char* label, const char* message)
    {
        note("%s %s\n", label, message);
    }

    LPVOID GetModBase(DWORD pid, const wchar_t* name)
    {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snap == INVALID_HANDLE_VALUE) return nullptr;

        MODULEENTRY32W me = { sizeof(me) };
        LPVOID base = nullptr;
        for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
        {
            if (!_wcsicmp(me.szModule, name))
            {
                base = me.modBaseAddr;
                break;
            }
        }
        CloseHandle(snap);
        return base;
    }

    void RestoreNtOpenFile(HANDLE hProcess)
    {
        HMODULE hNtdll = GetModuleHandleW(L"ntdll");
        LPVOID pLocal = GetProcAddress(hNtdll, "NtOpenFile");
        if (!pLocal) return;

        DWORD pid = GetProcessId(hProcess);
        LPVOID pRemote = GetModBase(pid, L"ntdll.dll");
        if (!pRemote) return;

        LPVOID target = (void*)((uintptr_t)pRemote + ((uintptr_t)pLocal - (uintptr_t)hNtdll));

        char orig[5] = { 0 };

        wchar_t path[MAX_PATH];
        GetSystemDirectoryW(path, MAX_PATH);
        wcscat_s(path, L"\\ntdll.dll");

        HMODULE hFresh = LoadLibraryExW(path, nullptr, DONT_RESOLVE_DLL_REFERENCES);
        if (hFresh)
        {
            LPVOID pFn = GetProcAddress(hFresh, "NtOpenFile");
            if (pFn) memcpy(orig, pFn, 5);
            FreeLibrary(hFresh);
        }

        if (!*(DWORD*)orig)
            return;

        DWORD oldProt;
        if (VirtualProtectEx(hProcess, target, 5, PAGE_EXECUTE_READWRITE, &oldProt))
        {
            WriteProcessMemory(hProcess, target, orig, 5, nullptr);
            VirtualProtectEx(hProcess, target, 5, oldProt, &oldProt);
        }
    }

    bool do_inject(DWORD process_id)
    {
        char full_dll_path[MAX_PATH]{};
        GetModuleFileNameA(nullptr, full_dll_path, MAX_PATH);
        char* s = strrchr(full_dll_path, '\\');
        if (!s) s = strrchr(full_dll_path, '/');
        if (s) {
            *s = 0;
            char temp[MAX_PATH];
            snprintf(temp, sizeof(temp), "%s\\%s", full_dll_path, kDllName);
            lstrcpynA(full_dll_path, temp, MAX_PATH);
        } else {
            lstrcpynA(full_dll_path, kDllName, MAX_PATH);
        }

        note("[+] DLL path: %s\n", full_dll_path);

        HANDLE process = OpenProcess(kProcessAccess, FALSE, process_id);
        if (!process || process == INVALID_HANDLE_VALUE)
        {
            print_status("[-]", "Failed to open process. Run as administrator.");
            return false;
        }

        RestoreNtOpenFile(process);

        const SIZE_T path_length = strlen(full_dll_path) + 1;
        LPVOID remote_path = VirtualAllocEx(process, nullptr, path_length, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!remote_path)
        {
            print_status("[-]", "VirtualAllocEx failed.");
            CloseHandle(process);
            return false;
        }

        note("[+] Allocated remote memory at 0x%p\n", remote_path);

        if (!WriteProcessMemory(process, remote_path, full_dll_path, path_length, nullptr))
        {
            print_status("[-]", "WriteProcessMemory failed.");
            VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
            CloseHandle(process);
            return false;
        }

        FARPROC load_library = GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");
        if (!load_library)
        {
            print_status("[-]", "Failed to locate LoadLibraryA.");
            VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
            CloseHandle(process);
            return false;
        }

        note("[+] LoadLibraryA at 0x%p\n", (void*)(load_library));

        HANDLE remote_thread = CreateRemoteThread(
            process,
            nullptr,
            0,
            (LPTHREAD_START_ROUTINE)(load_library),
            remote_path,
            0,
            nullptr
        );

        if (!remote_thread || remote_thread == INVALID_HANDLE_VALUE)
        {
            print_status("[-]", "CreateRemoteThread failed.");
            VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
            CloseHandle(process);
            return false;
        }

        print_status("[*]", "Waiting for remote thread...");
        WaitForSingleObject(remote_thread, INFINITE);

        DWORD exit_code = 0;
        GetExitCodeThread(remote_thread, &exit_code);
        note("[+] LoadLibrary returned 0x%lX\n", exit_code);

        if (exit_code == 0)
            print_status("[-]", "DLL failed to load. Check the path and architecture.");
        else
            print_status("[+]", "DLL injected successfully.");

        VirtualFreeEx(process, remote_path, 0, MEM_RELEASE);
        CloseHandle(remote_thread);
        CloseHandle(process);

        return exit_code != 0;
    }

    const char* CLIENT_VERSION = "2000258";

    LPSTR skip_token(LPSTR p) {
        if (*p == '"') { ++p; while (*p && *p != '"') ++p; if (*p == '"') ++p; }
        else           { while (*p && *p != ' ') ++p; }
        while (*p == ' ') ++p;
        return p;
    }

    void first_path(LPSTR p, char* out, size_t cap) {
        const char *b, *e;
        if (*p == '"') { b = p + 1; e = b; while (*e && *e != '"') ++e; }
        else           { b = p;     e = b; while (*e && *e != ' ') ++e; }
        size_t len = (size_t)(e - b); if (len >= cap) len = cap - 1;
        memcpy(out, b, len); out[len] = 0;
    }

    void pin_client_version(const char* gamedir) {
        char path[MAX_PATH * 2];
        snprintf(path, sizeof(path), "%s\\csgo\\steam.inf", gamedir);

        SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
        HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
        char in[16384]; DWORD n = 0;
        ReadFile(f, in, sizeof(in) - 1, &n, nullptr); in[n] = 0; CloseHandle(f);

        char out[16384]; size_t o = 0; bool done = false;
        auto append_fmt = [&](const char* fmt, const char* arg) {
            if (o >= sizeof(out)) return;
            int written = snprintf(out + o, sizeof(out) - o, fmt, arg);
            if (written > 0) {
                size_t avail = sizeof(out) - o - 1;
                o += static_cast<size_t>(written) < avail ? static_cast<size_t>(written) : avail;
            }
        };
        for (const char* p = in; *p; ) {
            const char* eol = p; while (*eol && *eol != '\n') ++eol;
            size_t len = static_cast<size_t>(eol - p);
            while (len > 0 && p[len - 1] == '\r') --len;
            if (_strnicmp(p, "ClientVersion=", 14) == 0) {
                append_fmt("ClientVersion=%s\r\n", CLIENT_VERSION);
                done = true;
            } else if (o + len + 2 < sizeof(out)) {
                memcpy(out + o, p, len); o += len; out[o++] = '\r'; out[o++] = '\n';
            }
            p = *eol ? eol + 1 : eol;
        }
        if (!done) append_fmt("ClientVersion=%s\r\n", CLIENT_VERSION);

        f = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(f, out, static_cast<DWORD>(o), &w, nullptr); CloseHandle(f); }
    }

    bool get_steam_install_path(char* out_path, DWORD size) {
        if (!out_path || size == 0) return false;
        HKEY hKey;
        if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD type = REG_SZ;
            DWORD buf_size = size - 1;
            if (RegQueryValueExA(hKey, "SteamPath", nullptr, &type, (LPBYTE)out_path, &buf_size) == ERROR_SUCCESS &&
                (type == REG_SZ || type == REG_EXPAND_SZ)) {
                out_path[buf_size] = '\0';
                RegCloseKey(hKey);
                return true;
            }
            RegCloseKey(hKey);
        }
        return false;
    }

    bool get_steam_active_user(char* out_user, DWORD size) {
        HKEY hKey;
        if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Valve\\Steam\\ActiveProcess", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD type = REG_DWORD;
            DWORD user_id = 0;
            DWORD val_size = sizeof(user_id);
            if (RegQueryValueExA(hKey, "ActiveUser", nullptr, &type, (LPBYTE)&user_id, &val_size) == ERROR_SUCCESS) {
                RegCloseKey(hKey);
                if (user_id != 0) {
                    snprintf(out_user, size, "%u", user_id);
                    return true;
                }
            }
            RegCloseKey(hKey);
        }
        return false;
    }

    bool get_steam_launch_options(const char* appid, char* out_options, DWORD size) {
        char steam_path[MAX_PATH] = {0};
        if (!get_steam_install_path(steam_path, sizeof(steam_path))) return false;

        for (int i = 0; steam_path[i]; i++) {
            if (steam_path[i] == '/') steam_path[i] = '\\';
        }

        char user_id[64] = {0};
        if (!get_steam_active_user(user_id, sizeof(user_id))) {
            char search_path[MAX_PATH];
            snprintf(search_path, sizeof(search_path), "%s\\userdata\\*", steam_path);
            WIN32_FIND_DATAA fd;
            HANDLE hFind = FindFirstFileA(search_path, &fd);
            if (hFind != INVALID_HANDLE_VALUE) {
                do {
                    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] >= '0' && fd.cFileName[0] <= '9') {
                        lstrcpynA(user_id, fd.cFileName, sizeof(user_id));
                        break;
                    }
                } while (FindNextFileA(hFind, &fd));
                FindClose(hFind);
            }
        }

        if (!user_id[0]) return false;

        char vdf_path[MAX_PATH * 2];
        snprintf(vdf_path, sizeof(vdf_path), "%s\\userdata\\%s\\config\\localconfig.vdf", steam_path, user_id);

        HANDLE f = CreateFileA(vdf_path, GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;

        DWORD file_size = GetFileSize(f, nullptr);
        if (file_size == INVALID_FILE_SIZE || file_size == 0) {
            CloseHandle(f);
            return false;
        }

        char* buf = (char*)HeapAlloc(GetProcessHeap(), 0, file_size + 1);
        if (!buf) {
            CloseHandle(f);
            return false;
        }

        DWORD n = 0;
        ReadFile(f, buf, file_size, &n, nullptr);
        buf[n] = 0;
        CloseHandle(f);

        char app_key[32];
        snprintf(app_key, sizeof(app_key), "\"%s\"", appid);

        const char* p = strstr(buf, app_key);
        bool found = false;
        if (p) {
            const char* opt = strstr(p, "\"LaunchOptions\"");
            const char* brace = strchr(p, '{');
            if (brace && opt && opt > brace) {
                int depth = 1;
                const char* check = brace + 1;
                while (*check && check < opt && depth > 0) {
                    if (*check == '{') depth++;
                    else if (*check == '}') depth--;
                    check++;
                }
                if (depth > 0) {
                    opt = strchr(opt + 15, '"');
                    if (opt) {
                        opt++;
                        const char* end = strchr(opt, '"');
                        if (end) {
                            size_t len = (size_t)(end - opt);
                            if (len < size) {
                                memcpy(out_options, opt, len);
                                out_options[len] = 0;
                                found = true;
                            }
                        }
                    }
                }
            }
        }

        HeapFree(GetProcessHeap(), 0, buf);
        return found;
    }

    bool get_game_install_path(const char* game_name, char* out_path, DWORD size) {
        char cur[MAX_PATH];
        if (GetCurrentDirectoryA(MAX_PATH, cur)) {
            char exe_check[MAX_PATH];
            snprintf(exe_check, sizeof(exe_check), "%s\\csgo.exe", cur);
            if (GetFileAttributesA(exe_check) != INVALID_FILE_ATTRIBUTES) {
                lstrcpynA(out_path, cur, size);
                return true;
            }
        }

        char steam_path[MAX_PATH] = {0};
        if (!get_steam_install_path(steam_path, sizeof(steam_path))) return false;

        for (int i = 0; steam_path[i]; i++) {
            if (steam_path[i] == '/') steam_path[i] = '\\';
        }

        auto CheckPath = [&](const char* lib) -> bool {
            char full_path[MAX_PATH * 2];
            snprintf(full_path, sizeof(full_path), "%s\\steamapps\\common\\%s", lib, game_name);
            char exe_check[MAX_PATH * 2];
            snprintf(exe_check, sizeof(exe_check), "%s\\csgo.exe", full_path);
            return GetFileAttributesA(exe_check) != INVALID_FILE_ATTRIBUTES;
        };

        if (CheckPath(steam_path)) {
            snprintf(out_path, size, "%s\\steamapps\\common\\%s", steam_path, game_name);
            return true;
        }

        char vdf_path[MAX_PATH * 2];
        snprintf(vdf_path, sizeof(vdf_path), "%s\\steamapps\\libraryfolders.vdf", steam_path);

        HANDLE f = CreateFileA(vdf_path, GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;

        char buf[16384];
        DWORD n = 0;
        bool found = false;
        if (ReadFile(f, buf, sizeof(buf) - 1, &n, nullptr)) {
            buf[n] = 0;
            const char* p = buf;
            while (true) {
                p = strstr(p, "\"path\"");
                if (!p) break;
                p += 6;
                p = strchr(p, '"');
                if (!p) break;
                p++;
                const char* end = strchr(p, '"');
                if (!end) break;

                char lib_path[MAX_PATH] = {0};
                size_t len = (size_t)(end - p);
                if (len < sizeof(lib_path)) {
                    memcpy(lib_path, p, len);
                    char clean_path[MAX_PATH] = {0};
                    int c_idx = 0;
                    for (size_t j = 0; j < len; j++) {
                        if (lib_path[j] == '\\' && lib_path[j+1] == '\\') {
                            clean_path[c_idx++] = '\\';
                            j++;
                        } else {
                            clean_path[c_idx++] = lib_path[j];
                        }
                    }
                    if (CheckPath(clean_path)) {
                        snprintf(out_path, size, "%s\\steamapps\\common\\%s", clean_path, game_name);
                        found = true;
                        break;
                    }
                }
                p = end + 1;
            }
        }
        CloseHandle(f);
        return found;
    }

    DWORD FindProcessId(const wchar_t* process_name) {
        PROCESSENTRY32W pe32;
        pe32.dwSize = sizeof(PROCESSENTRY32W);
        HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hSnapshot == INVALID_HANDLE_VALUE) return 0;

        DWORD pid = 0;
        if (Process32FirstW(hSnapshot, &pe32)) {
            do {
                if (_wcsicmp(pe32.szExeFile, process_name) == 0) {
                    pid = pe32.th32ProcessID;
                    break;
                }
            } while (Process32NextW(hSnapshot, &pe32));
        }
        CloseHandle(hSnapshot);
        return pid;
    }

    void write_steam_appid(const char* game_dir, const char* appid) {
        char path[MAX_PATH * 2];
        snprintf(path, sizeof(path), "%s\\steam_appid.txt", game_dir);
        HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD w;
            WriteFile(f, appid, (DWORD)strlen(appid), &w, nullptr);
            CloseHandle(f);
        }
    }

    void delete_steam_appid(const char* game_dir) {
        char path[MAX_PATH * 2];
        snprintf(path, sizeof(path), "%s\\steam_appid.txt", game_dir);
        DeleteFileA(path);
    }

    bool is_wrapper_mode(const char* cmd) {
        if (!cmd || *cmd == 0) return false;
        char token[MAX_PATH] = {0};
        first_path((LPSTR)cmd, token, sizeof(token));
        size_t len = strlen(token);
        if (len >= 4 && _stricmp(token + len - 4, ".exe") == 0) {
            return true;
        }
        if (strstr(token, "csgo") != nullptr) {
            return true;
        }
        return false;
    }
}

int main()
{
    log_open();

    // Сначала гарантируем наличие neverlose.dll рядом с инжектором —
    // качаем из релиза, если нет.
    if (!ensure_dll())
    {
        note("[-] cannot proceed without neverlose.dll\n");
        Sleep(2000);
        return 1;
    }

    // Try to get headless launch choice from environment variable
    char headless_env[32] = {0};
    GetEnvironmentVariableA("INJECTOR_HEADLESS", headless_env, sizeof(headless_env));
    int headless_choice = headless_env[0] ? atoi(headless_env) : 0;

    LPSTR cmd = skip_token(GetCommandLineA());
    bool wrapper_mode = is_wrapper_mode(cmd);

    if (wrapper_mode) {
        // Steam launch option wrapper mode
        SetEnvironmentVariableA("SteamAppId",  "730");
        SetEnvironmentVariableA("SteamGameId", "730");

        char exe[MAX_PATH * 2] = {0}, dir[MAX_PATH * 2] = {0};
        first_path(cmd, exe, sizeof(exe));
        lstrcpynA(dir, exe, sizeof(dir));
        if (char* s = strrchr(dir, '\\')) *s = 0; else dir[0] = 0;

        if (dir[0]) {
            pin_client_version(dir);
            write_steam_appid(dir, "730");
            start_cloud_server(dir);
        }

        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi = {};
        if (!CreateProcessA(nullptr, cmd, nullptr, nullptr, FALSE, 0,
                            nullptr, dir[0] ? dir : nullptr, &si, &pi)) {
            if (dir[0]) delete_steam_appid(dir);
            MessageBoxA(nullptr, "failed to launch the game!\ncheck the path in your launch options.",
                        "neverlose loader", MB_ICONERROR);
            return 1;
        }

        // Wait a small moment for csgo to load steam_appid.txt, then inject neverlose.dll
        Sleep(500);
        do_inject(pi.dwProcessId);

        WaitForSingleObject(pi.hProcess, 40000);
        if (dir[0]) delete_steam_appid(dir);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    // Otherwise, we are either Headless or Interactive
    char legacy_dir[MAX_PATH * 2] = {0};
    bool found_legacy = get_game_install_path("csgo legacy", legacy_dir, sizeof(legacy_dir));

    char normal_dir[MAX_PATH * 2] = {0};
    bool found_normal = get_game_install_path("Counter-Strike Global Offensive 730", normal_dir, sizeof(normal_dir));
    if (!found_normal) {
        found_normal = get_game_install_path("Counter-Strike Global Offensive", normal_dir, sizeof(normal_dir));
    }

    int choice = 0;
    if (headless_choice > 0) {
        choice = headless_choice;
    } else {
        print_banner();
        note("Select launch and inject configuration:" "\n");
        
        int item_num = 1;
        int opt1_map = 0;
        int opt2_map = 0;
        
        if (found_legacy) {
            note("%d. Launch & Inject CS:GO Legacy Standalone (tricks inventory & patches warnings)\n", item_num);
            opt1_map = item_num;
            item_num++;
        }
        if (found_normal) {
            note("%d. Launch & Inject CS:GO Legacy Beta Branch (CS2 version)\n", item_num);
            opt2_map = item_num;
            item_num++;
        }

        note("%d. Scan for running csgo.exe and inject (manual launch)\n", item_num);
        int opt3_map = item_num;
        item_num++;
        
        note("Choice (1-%d): ", item_num - 1);
        char input[16] = {0};
        int user_select = 0;
        if (fgets(input, sizeof(input), stdin)) {
            user_select = atoi(input);
        }
        
        if (opt1_map > 0 && user_select == opt1_map) {
            choice = 1;
        } else if (opt2_map > 0 && user_select == opt2_map) {
            choice = 2;
        } else if (user_select == opt3_map) {
            choice = 3;
        } else {
            note("[-] Invalid choice." "\n");
            Sleep(2000);
            return 1;
        }
    }

    if (choice == 3) {
        note("[*] Manual mode selected. Waiting for csgo.exe to be launched..." "\n");
        DWORD pid = 0;
        while (pid == 0) {
            pid = FindProcessId(L"csgo.exe");
            if (pid == 0) {
                Sleep(500);
            }
        }
        note("[+] Found csgo.exe running (PID: %lu). Injecting neverlose.dll...\n", pid);

        char running_dir[MAX_PATH * 2] = { 0 };
        if (game_dir_from_pid(pid, running_dir, sizeof(running_dir)))
            start_cloud_server(running_dir);
        else
            start_cloud_server(nullptr);

        Sleep(800); // Give it a short moment for initialization
        if (do_inject(pid)) {
            note("[+] Successfully injected neverlose.dll." "\n");
            Sleep(2000);
            return 0;
        } else {
            note("[-] Injection failed." "\n");
            Sleep(2000);
            return 1;
        }
    }

    const char* game_dir = (choice == 1) ? legacy_dir : normal_dir;
    const char* appid = (choice == 1) ? "4465480" : "730";

    if (choice == 1) {
        if (!found_legacy) {
            note("[-] Error: CS:GO Legacy Standalone directory not found. Cannot launch." "\n");
            Sleep(2000);
            return 1;
        }
        note("[*] Pinning client version in steam.inf..." "\n");
        pin_client_version(legacy_dir);

        note("[*] Setting Steam AppID spoof environment variables..." "\n");
        SetEnvironmentVariableA("SteamAppId",  "730");
        SetEnvironmentVariableA("SteamGameId", "730");
    } else {
        if (!found_normal) {
            note("[-] Error: CS:GO Legacy Beta Branch directory not found. Cannot launch." "\n");
            Sleep(2000);
            return 1;
        }
    }

    char steam_opts[512] = {0};
    bool check_opts = get_steam_launch_options(appid, steam_opts, sizeof(steam_opts));
    if (choice == 1 && !check_opts) {
        check_opts = get_steam_launch_options("730", steam_opts, sizeof(steam_opts));
    }

    char final_args[1024] = {0};
    if (check_opts) {
        if (strstr(steam_opts, "-steam") == nullptr) {
            strcpy_s(final_args, "-steam ");
            strcat_s(final_args, steam_opts);
        } else {
            strcpy_s(final_args, steam_opts);
        }

        if (strstr(final_args, "-insecure") == nullptr) {
            strcat_s(final_args, " -insecure");
        }
    } else {
        strcpy_s(final_args, "-steam -insecure");
    }

    if (cmd && *cmd) {
        char temp[1024];
        snprintf(temp, sizeof(temp), "%s %s", final_args, cmd);
        lstrcpynA(final_args, temp, sizeof(final_args));
    }

    char exe_path[MAX_PATH * 3];
    snprintf(exe_path, sizeof(exe_path), "\"%s\\csgo.exe\" %s", game_dir, final_args);

    write_steam_appid(game_dir, "730");

    // Сервер поднимаем до запуска игры: к моменту первого запроса меню он жив.
    start_cloud_server(game_dir);

    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    note("[*] Launching game: %s\n", exe_path);
    if (!CreateProcessA(nullptr, exe_path, nullptr, nullptr, FALSE, 0,
                        nullptr, game_dir, &si, &pi)) {
        note("[-] Error: Failed to launch csgo.exe." "\n");
        delete_steam_appid(game_dir);
        Sleep(2000);
        return 1;
    }

    note("[+] Spawned process. Injecting neverlose.dll..." "\n");
    Sleep(500);
    do_inject(pi.dwProcessId);
    Sleep(1500);
    delete_steam_appid(game_dir);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log_close();
    return 0;
}
