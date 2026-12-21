#include <Windows.h>
#include <TlHelp32.h>
#include <cstdio>
#include <cstring>

namespace
{
    constexpr const char* kDllName = "neverlose.dll";
    constexpr DWORD kProcessAccess = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
        PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ;

    void print_banner()
    {
        SetConsoleTitleA("neverpastelite");
        puts("fixed by bob and spiny <3");
        puts("            best loader                 ");
        puts(">.<");
        puts("");
    }

    void print_status(const char* label, const char* message)
    {
        printf("%s %s\n", label, message);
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

        printf("[+] DLL path: %s\n", full_dll_path);

        HANDLE process = OpenProcess(kProcessAccess, FALSE, process_id);
        if (!process || process == INVALID_HANDLE_VALUE)
        {
            print_status("[-]", GetLastError() == ERROR_ACCESS_DENIED
                ? "Access denied. Run the injector and target as the same user, without elevation."
                : "Failed to open the target process.");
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

        printf("[+] Allocated remote memory at 0x%p\n", remote_path);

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

        printf("[+] LoadLibraryA at 0x%p\n", (void*)(load_library));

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
        printf("[+] LoadLibrary returned 0x%lX\n", exit_code);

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

    struct GameWindowSearch
    {
        DWORD pid;
        HWND window;
    };

    BOOL CALLBACK FindGameWindow(HWND window, LPARAM parameter)
    {
        auto* search = reinterpret_cast<GameWindowSearch*>(parameter);
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (pid != search->pid || !IsWindowVisible(window) || GetWindow(window, GW_OWNER))
            return TRUE;
        wchar_t class_name[64]{};
        if (GetClassNameW(window, class_name, static_cast<int>(sizeof(class_name) / sizeof(class_name[0])))
            && _wcsicmp(class_name, L"Valve001") == 0)
        {
            search->window = window;
            return FALSE;
        }
        return TRUE;
    }

    void ready_log(const char* message, DWORD pid)
    {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        printf("[%02u:%02u:%02u.%03u] [READY] %s (pid=%lu)\n",
            now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, message, pid);
        fflush(stdout);
    }

    // The game may be alive well before its engine and main window are ready.
    // This is a readiness heuristic, not a guarantee about engine thread affinity.
    bool wait_for_game_ready(DWORD pid)
    {
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!process)
        {
            ready_log("Cannot monitor game process", pid);
            return false;
        }
        ready_log("Waiting for the visible game window and engine modules", pid);
        const ULONGLONG begin = GetTickCount64();
        ULONGLONG stable_since = 0;
        ULONGLONG last_status = begin;
        bool ready = false;
        while (GetTickCount64() - begin < 180000)
        {
            if (WaitForSingleObject(process, 0) != WAIT_TIMEOUT)
            {
                ready_log("Game exited before injection", pid);
                break;
            }
            GameWindowSearch search{pid, nullptr};
            EnumWindows(&FindGameWindow, reinterpret_cast<LPARAM>(&search));
            const bool available = search.window && GetModBase(pid, L"engine.dll")
                && GetModBase(pid, L"client.dll") && GetModBase(pid, L"serverbrowser.dll");
            const ULONGLONG now = GetTickCount64();
            if (available)
            {
                if (!stable_since) stable_since = now;
                if (now - stable_since >= 3000)
                {
                    ready_log("Window and modules stable; injecting", pid);
                    ready = true;
                    break;
                }
            }
            else stable_since = 0;
            if (now - last_status >= 15000)
            {
                ready_log("Still waiting for game initialization", pid);
                last_status = now;
            }
            Sleep(500);
        }
        if (!ready && WaitForSingleObject(process, 0) == WAIT_TIMEOUT)
            ready_log("Timed out waiting for game; injection cancelled", pid);
        CloseHandle(process);
        return ready;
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
        puts("Select launch and inject configuration:");
        
        int item_num = 1;
        int opt1_map = 0;
        int opt2_map = 0;
        
        if (found_legacy) {
            printf("%d. Launch & Inject CS:GO Legacy Standalone (tricks inventory & patches warnings)\n", item_num);
            opt1_map = item_num;
            item_num++;
        }
        if (found_normal) {
            printf("%d. Launch & Inject CS:GO Legacy Beta Branch (CS2 version)\n", item_num);
            opt2_map = item_num;
            item_num++;
        }

        printf("%d. Scan for running csgo.exe and inject (manual launch)\n", item_num);
        int opt3_map = item_num;
        item_num++;
        
        printf("Choice (1-%d): ", item_num - 1);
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
            puts("[-] Invalid choice.");
            Sleep(2000);
            return 1;
        }
    }

    if (choice == 3) {
        puts("[*] Manual mode selected. Waiting for csgo.exe to be launched...");
        DWORD pid = 0;
        while (pid == 0) {
            pid = FindProcessId(L"csgo.exe");
            if (pid == 0) {
                Sleep(500);
            }
        }
        printf("[+] Found csgo.exe running (PID: %lu).\n", pid);
        if (!wait_for_game_ready(pid)) {
            puts("[-] Game did not become ready; no DLL was injected.");
            Sleep(5000);
            return 1;
        }
        if (do_inject(pid)) {
            puts("[+] Successfully injected neverlose.dll.");
            Sleep(2000);
            return 0;
        } else {
            puts("[-] Injection failed.");
            Sleep(2000);
            return 1;
        }
    }

    const char* game_dir = (choice == 1) ? legacy_dir : normal_dir;
    const char* appid = (choice == 1) ? "4465480" : "730";

    if (choice == 1) {
        if (!found_legacy) {
            puts("[-] Error: CS:GO Legacy Standalone directory not found. Cannot launch.");
            Sleep(2000);
            return 1;
        }
        puts("[*] Pinning client version in steam.inf...");
        pin_client_version(legacy_dir);

        puts("[*] Setting Steam AppID spoof environment variables...");
        SetEnvironmentVariableA("SteamAppId",  "730");
        SetEnvironmentVariableA("SteamGameId", "730");
    } else {
        if (!found_normal) {
            puts("[-] Error: CS:GO Legacy Beta Branch directory not found. Cannot launch.");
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

    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    printf("[*] Launching game: %s\n", exe_path);
    if (!CreateProcessA(nullptr, exe_path, nullptr, nullptr, FALSE, 0,
                        nullptr, game_dir, &si, &pi)) {
        puts("[-] Error: Failed to launch csgo.exe.");
        delete_steam_appid(game_dir);
        Sleep(2000);
        return 1;
    }

    puts("[+] Spawned process. Waiting for game readiness...");
    const bool injected = wait_for_game_ready(pi.dwProcessId) && do_inject(pi.dwProcessId);
    if (!injected) puts("[-] Injection was not completed.");
    Sleep(injected ? 1500 : 5000);
    delete_steam_appid(game_dir);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return injected ? 0 : 1;
}
